/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "I18N.h"

#include "common/Constants.h"
#include "common/Settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QList>
#include <QLocale>
#include <QMap>
#include <QObject>
#include <QTranslator>

namespace {
QString languageCode(const QString &locale)
{
  if (locale.startsWith(QStringLiteral("zh")) || locale.startsWith(QStringLiteral("pt")))
    return locale;
  return locale.left(2);
}
} // namespace

I18N *I18N::instance()
{
  static I18N m;
  return &m;
}

I18N::I18N(QObject *parent) : QObject{parent}
{
  const auto appDir = QCoreApplication::applicationDirPath();
  const auto homeDir = QDir::homePath();

  const QList<QDir> appTrDirs{
      {QStringLiteral("%1/%2").arg(appDir, QStringLiteral("translations"))},
      {QStringLiteral("%1/../translations").arg(appDir)},
      {QStringLiteral("%1/../Resources/translations").arg(appDir)},
      {QStringLiteral("%1/../share/%2/translations").arg(appDir, kAppId)},
      {QStringLiteral("%1/.local/share/%2/translations").arg(homeDir, kAppId)},
      {QStringLiteral("/usr/local/share/%1/translations").arg(kAppId)},
      {QStringLiteral("/usr/share/%1/translations").arg(kAppId)}
  };
  const QStringList appTrFilter{QStringLiteral("%1*.qm").arg(kAppId)};

  for (const auto &dir : appTrDirs) {
    if (!dir.entryList(appTrFilter, QDir::Files, QDir::Name).isEmpty()) {
      m_appTrPath = dir.absolutePath();
      break;
    }
  }

  if (m_appTrPath.isEmpty()) {
    qInfo() << "no app translations found";
  }

  const auto qt = QStringLiteral("qt");
  const auto qt6 = QStringLiteral("qt6");

  const QList<QDir> qtTrDirs{
      {QStringLiteral("%1/%2").arg(appDir, QStringLiteral("translations"))},
      {QStringLiteral("%1/../Resources/translations").arg(appDir)},
      {QStringLiteral("%1/../qt-depends/translations").arg(appDir)},
      {QStringLiteral("%1/../share/%2/translations").arg(appDir, qt6)},
      {QStringLiteral("%1/../share/%2/translations").arg(appDir, qt)},
      {QStringLiteral("%1/.local/share/%2/translations").arg(homeDir, qt6)},
      {QStringLiteral("%1/.local/share/%2/translations").arg(homeDir, qt)},
      {QStringLiteral("/usr/local/share/%2/translations").arg(qt6)},
      {QStringLiteral("/usr/local/share/%2/translations").arg(qt)},
      {QStringLiteral("/usr/share/%2/translations").arg(qt6)},
      {QStringLiteral("/usr/share/%2/translations").arg(qt)}
  };
  const QStringList qtTrFilter{QStringLiteral("qt_*.qm")};

  for (const auto &dir : qtTrDirs) {
    if (!dir.entryList(qtTrFilter, QDir::Files, QDir::Name).isEmpty()) {
      m_qtTrPath = dir.absolutePath();
      break;
    }
  }

  if (m_qtTrPath.isEmpty()) {
    qInfo() << "no qt translations found";
  }

  const QString saved = Settings::value(Settings::Core::Language).toString();
  const QLocale locale = saved.isEmpty() ? QLocale() : QLocale(saved);
  const QString prefix = QStringLiteral("_");
  if (!m_appTrPath.isEmpty()) {
    auto *appTranslator = new QTranslator(this);
    if (appTranslator->load(locale, kAppId, prefix, m_appTrPath)) {
      m_currentLang = languageCode(appTranslator->language());
      m_currentTranslations.append(appTranslator);
      QCoreApplication::installTranslator(appTranslator);
    } else {
      delete appTranslator;
    }
  }
  if (!m_qtTrPath.isEmpty()) {
    auto *qtTranslator = new QTranslator(this);
    if (qtTranslator->load(locale, QStringLiteral("qt"), prefix, m_qtTrPath)) {
      m_currentTranslations.append(qtTranslator);
      QCoreApplication::installTranslator(qtTranslator);
    } else {
      delete qtTranslator;
    }
  }
}

QStringList I18N::detectedLanguages()
{
  instance()->ensureLanguagesDetected();
  return instance()->m_nameMap.values();
}

QString I18N::nativeTo639Name(QString nativeName)
{
  instance()->ensureLanguagesDetected();
  return instance()->m_nameMap.key(nativeName);
}

QString I18N::toNativeName(QString shortName)
{
  instance()->ensureLanguagesDetected();
  return instance()->m_nameMap.value(shortName);
}

QString I18N::currentLanguage()
{
  return instance()->m_currentLang;
}

void I18N::setLanguage(const QString &langName)
{
  if (langName == instance()->m_currentLang) {
    return;
  }

  instance()->ensureLanguagesDetected();
  if (!instance()->m_translations.contains(langName)) {
    return;
  }

  instance()->m_currentLang = langName;
  Settings::setValue(Settings::Core::Language, langName);

  for (const auto &translation : std::as_const(instance()->m_currentTranslations))
    QCoreApplication::removeTranslator(translation);

  qDeleteAll(instance()->m_currentTranslations);
  instance()->m_currentTranslations.clear();

  const auto translations = instance()->m_translations.value(langName);
  for (const auto &translation : translations) {
    auto translator = new QTranslator(instance());
    if (translator->load(translation)) {
      instance()->m_currentTranslations.append(translator);
      QCoreApplication::installTranslator(translator);
    } else {
      delete translator;
    }
  }

  Q_EMIT instance()->languageChanged(langName);
}

void I18N::reDetectLanguages()
{
  instance()->detectLanguages();
}

void I18N::ensureLanguagesDetected()
{
  if (!m_languagesDetected)
    detectLanguages();
}

void I18N::detectLanguages()
{
  m_languagesDetected = true;
  const auto oldList = m_translations;
  m_translations.clear();
  m_nameMap.clear();

  QStringList nameFilter = {QStringLiteral("%1_*.qm").arg(kAppId)};
  QMap<QString, QString> appTranslations;
  QStringList detectedLangCodes;
  QDir dir(m_appTrPath);
  QStringList langList = m_appTrPath.isEmpty() ? QStringList{} : dir.entryList(nameFilter, QDir::Files, QDir::Name);

  for (const QString &translation : std::as_const(langList)) {
    QTranslator translator;
    if (!translator.load(translation, dir.absolutePath()))
      continue;
    const auto longCode = translator.language();
    //: Replace with your Language name
    //: This is a required string
    QString nativeLang = translator.translate("i18n", "LocalizedName");
    if (nativeLang.isEmpty())
      nativeLang = QStringLiteral("English");

    const QString shortCode = languageCode(longCode);
    appTranslations.insert(shortCode, translator.filePath());
    m_nameMap.insert(shortCode, nativeLang);
    detectedLangCodes.append(QStringLiteral("qt_%1.qm").arg(shortCode));
  }

  dir.setPath(m_qtTrPath);
  const static auto qtTrNameLen = 3; // length of qt_
  langList.clear();
  if (!m_qtTrPath.isEmpty() && !detectedLangCodes.isEmpty())
    langList = dir.entryList(detectedLangCodes, QDir::Files, QDir::Name);

  QMap<QString, QString> qtTranslations;
  for (const QString &translation : std::as_const(langList)) {
    QString lang = translation.mid(qtTrNameLen, translation.lastIndexOf(QLatin1Char('.')) - qtTrNameLen);
    qtTranslations.insert(lang, QStringLiteral("%1/%2").arg(m_qtTrPath, translation));
  }

  const QStringList keys = appTranslations.keys();
  for (const QString &lang : keys) {
    QStringList catalogs{appTranslations.value(lang)};
    if (qtTranslations.contains(lang))
      catalogs.append(qtTranslations.value(lang));
    m_translations.insert(lang, catalogs);
  }

  if (oldList != m_translations)
    Q_EMIT languagesChanged(m_translations.keys());
}
