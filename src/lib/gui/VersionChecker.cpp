/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "VersionChecker.h"

#include "common/UrlConstants.h"
#include "common/VersionInfo.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QVersionNumber>

VersionChecker::VersionChecker(QObject *parent) : QObject(parent), m_network{new QNetworkAccessManager(this)}
{
  connect(m_network, &QNetworkAccessManager::finished, this, &VersionChecker::replyFinished, Qt::UniqueConnection);
}

void VersionChecker::checkLatest() const
{
  const QString url = kUrlUpdateCheck;
  qDebug().noquote() << "checking for updates at:" << url;
  auto request = QNetworkRequest(url);
  m_network->get(request);
}

void VersionChecker::replyFinished(QNetworkReply *reply)
{
  const auto newestVersion = QJsonDocument::fromJson(reply->readAll()).object().value("name").toString().remove('v');
  reply->deleteLater();

  if (newestVersion.isEmpty()) {
    qWarning() << "version check is response is empty";
    return;
  }

  qDebug("version check response: %s", qPrintable(newestVersion));

  if (QVersionNumber::compare(QVersionNumber::fromString(newestVersion), QVersionNumber::fromString(kVersion)) > 0) {
    qWarning().noquote() //
        << QStringLiteral("current version %1 out of date, update available: %2").arg(kVersion, newestVersion);
    Q_EMIT updateFound(newestVersion);
  } else {
    qDebug().noquote() << QStringLiteral("current version %1 is upto date").arg(kVersion);
  }
}
