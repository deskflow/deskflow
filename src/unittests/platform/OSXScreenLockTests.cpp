/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2027 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXScreenLockTests.h"

#include "platform/OSXComputer.h"

void OSXScreenLockTests::isSessionScreenLocked_nullDictionary_false()
{
  QVERIFY(!OSXComputer::isSessionScreenLocked(nullptr));
}

void OSXScreenLockTests::isSessionScreenLocked_missingKey_false()
{
  CFDictionaryRef dict = CFDictionaryCreate(
      kCFAllocatorDefault, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks
  );
  QVERIFY(dict != nullptr);
  QVERIFY(!OSXComputer::isSessionScreenLocked(dict));
  CFRelease(dict);
}

void OSXScreenLockTests::isSessionScreenLocked_booleanValues_matchKey()
{
  const void *key = CFSTR("CGSSessionScreenIsLocked");

  const void *falseVal = kCFBooleanFalse;
  CFDictionaryRef unlockedDict = CFDictionaryCreate(
      kCFAllocatorDefault, &key, &falseVal, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks
  );
  QVERIFY(unlockedDict != nullptr);
  QVERIFY(!OSXComputer::isSessionScreenLocked(unlockedDict));
  CFRelease(unlockedDict);

  const void *trueVal = kCFBooleanTrue;
  CFDictionaryRef lockedDict = CFDictionaryCreate(
      kCFAllocatorDefault, &key, &trueVal, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks
  );
  QVERIFY(lockedDict != nullptr);
  QVERIFY(OSXComputer::isSessionScreenLocked(lockedDict));
  CFRelease(lockedDict);
}

void OSXScreenLockTests::isSessionScreenLocked_numberValues_matchKey()
{
  const void *key = CFSTR("CGSSessionScreenIsLocked");

  int zero = 0;
  CFNumberRef zeroNum = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &zero);
  const void *zeroVal = zeroNum;
  CFDictionaryRef unlockedDict = CFDictionaryCreate(
      kCFAllocatorDefault, &key, &zeroVal, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks
  );
  QVERIFY(unlockedDict != nullptr);
  QVERIFY(!OSXComputer::isSessionScreenLocked(unlockedDict));
  CFRelease(unlockedDict);
  CFRelease(zeroNum);

  int one = 1;
  CFNumberRef oneNum = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &one);
  const void *oneVal = oneNum;
  CFDictionaryRef lockedDict = CFDictionaryCreate(
      kCFAllocatorDefault, &key, &oneVal, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks
  );
  QVERIFY(lockedDict != nullptr);
  QVERIFY(OSXComputer::isSessionScreenLocked(lockedDict));
  CFRelease(lockedDict);
  CFRelease(oneNum);
}

void OSXScreenLockTests::isSessionScreenLocked_unexpectedType_false()
{
  const void *key = CFSTR("CGSSessionScreenIsLocked");
  const void *val = CFSTR("true");
  CFDictionaryRef dict = CFDictionaryCreate(
      kCFAllocatorDefault, &key, &val, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks
  );
  QVERIFY(dict != nullptr);
  QVERIFY(!OSXComputer::isSessionScreenLocked(dict));
  CFRelease(dict);
}

void OSXScreenLockTests::shouldSuppressPrimaryMotion_matrix_data()
{
  QTest::addColumn<bool>("isOnComputer");
  QTest::addColumn<bool>("screenLocked");
  QTest::addColumn<bool>("expected");

  QTest::newRow("onPrimary_unlocked") << true << false << false;
  QTest::newRow("onPrimary_locked") << true << true << true;
  QTest::newRow("onSecondary_unlocked") << false << false << false;
  QTest::newRow("onSecondary_locked") << false << true << false;
}

void OSXScreenLockTests::shouldSuppressPrimaryMotion_matrix()
{
  QFETCH(bool, isOnComputer);
  QFETCH(bool, screenLocked);
  QFETCH(bool, expected);

  QCOMPARE(OSXComputer::shouldSuppressPrimaryMotion(isOnComputer, screenLocked), expected);
}

QTEST_MAIN(OSXScreenLockTests)
