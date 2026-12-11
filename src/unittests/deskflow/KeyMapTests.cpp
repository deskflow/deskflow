/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2016 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */
#include "KeyMapTests.h"

#include "deskflow/KeyMap.h"

#include <algorithm>

using namespace deskflow;
using KeyItemList = KeyMap::KeyItemList;
using KeyEntryList = std::vector<KeyItemList>;

void KeyMapTests::findBestKey_requiredDown_matchExactFirstItem()
{
  KeyMap keyMap;
  KeyEntryList entryList;
  KeyItemList itemList;
  KeyMap::KeyItem item;
  item.m_required = KeyModifierShift;
  item.m_sensitive = KeyModifierShift;
  KeyModifierMask desiredState = KeyModifierShift;
  itemList.push_back(item);
  entryList.push_back(itemList);

  QCOMPARE(keyMap.findBestKey(entryList, desiredState), 0);
}

void KeyMapTests::findBestKey_requiredAndExtraSensitiveDown_matchExactFirstItem()
{
  KeyMap keyMap;
  KeyEntryList entryList;
  KeyItemList itemList;
  KeyMap::KeyItem item;
  item.m_required = KeyModifierShift;
  item.m_sensitive = KeyModifierShift | KeyModifierAlt;
  KeyModifierMask desiredState = KeyModifierShift;
  itemList.push_back(item);
  entryList.push_back(itemList);

  QCOMPARE(keyMap.findBestKey(entryList, desiredState), 0);
}

void KeyMapTests::findBestKey_requiredAndExtraSensitiveDown_matchExactSecondItem()
{
  KeyMap keyMap;
  KeyEntryList entryList;
  KeyItemList itemList1;
  KeyMap::KeyItem item1;
  item1.m_required = KeyModifierAlt;
  item1.m_sensitive = KeyModifierShift | KeyModifierAlt;
  KeyMap::KeyItemList itemList2;
  KeyMap::KeyItem item2;
  item2.m_required = KeyModifierShift;
  item2.m_sensitive = KeyModifierShift | KeyModifierAlt;
  KeyModifierMask desiredState = KeyModifierShift;
  itemList1.push_back(item1);
  itemList2.push_back(item2);
  entryList.push_back(itemList1);
  entryList.push_back(itemList2);
  QCOMPARE(keyMap.findBestKey(entryList, desiredState), 1);
}

void KeyMapTests::findBestKey_extraSensitiveDown_matchExactSecondItem()
{
  KeyMap keyMap;
  KeyEntryList entryList;
  KeyItemList itemList1;
  KeyMap::KeyItem item1;
  item1.m_required = 0;
  item1.m_sensitive = KeyModifierAlt;
  KeyMap::KeyItemList itemList2;
  KeyMap::KeyItem item2;
  item2.m_required = 0;
  item2.m_sensitive = KeyModifierShift;
  KeyModifierMask desiredState = KeyModifierAlt;
  itemList1.push_back(item1);
  itemList2.push_back(item2);
  entryList.push_back(itemList1);
  entryList.push_back(itemList2);

  QCOMPARE(keyMap.findBestKey(entryList, desiredState), 1);
}

void KeyMapTests::findBestKey_noRequiredDown_matchOneRequiredChangeItem()
{
  KeyMap keyMap;
  KeyEntryList entryList;
  KeyItemList itemList1;
  KeyMap::KeyItem item1;
  item1.m_required = KeyModifierShift | KeyModifierAlt;
  item1.m_sensitive = KeyModifierShift | KeyModifierAlt;
  KeyMap::KeyItemList itemList2;
  KeyMap::KeyItem item2;
  item2.m_required = KeyModifierShift;
  item2.m_sensitive = KeyModifierShift | KeyModifierAlt;
  KeyModifierMask desiredState = 0;
  itemList1.push_back(item1);
  itemList2.push_back(item2);
  entryList.push_back(itemList1);
  entryList.push_back(itemList2);

  QCOMPARE(keyMap.findBestKey(entryList, desiredState), 1);
}

void KeyMapTests::findBestKey_onlyOneRequiredDown_matchTwoRequiredChangesItem()
{
  KeyMap keyMap;
  KeyEntryList entryList;
  KeyItemList itemList1;
  KeyMap::KeyItem item1;
  item1.m_required = KeyModifierShift | KeyModifierAlt | KeyModifierControl;
  item1.m_sensitive = KeyModifierShift | KeyModifierAlt | KeyModifierControl;
  KeyItemList itemList2;
  KeyMap::KeyItem item2;
  item2.m_required = KeyModifierShift | KeyModifierAlt;
  item2.m_sensitive = KeyModifierShift | KeyModifierAlt | KeyModifierControl;
  KeyModifierMask desiredState = 0;
  itemList1.push_back(item1);
  itemList2.push_back(item2);
  entryList.push_back(itemList1);
  entryList.push_back(itemList2);

  QCOMPARE(keyMap.findBestKey(entryList, desiredState), 1);
}

void KeyMapTests::findBestKey_noRequiredDown_cannotMatch()
{
  KeyMap keyMap;
  KeyEntryList entryList;
  KeyItemList itemList;
  KeyMap::KeyItem item;
  item.m_required = 0xffffffff;
  item.m_sensitive = 0xffffffff;
  KeyModifierMask desiredState = 0;
  itemList.push_back(item);
  entryList.push_back(itemList);

  QCOMPARE(keyMap.findBestKey(entryList, desiredState), -1);
}

void KeyMapTests::isCommand()
{
  KeyMap keyMap;
  KeyModifierMask mask = KeyModifierShift;
  QVERIFY(!keyMap.isCommand(mask));

  mask = KeyModifierControl;
  QVERIFY(keyMap.isCommand(mask));

  mask = KeyModifierAlt;
  QVERIFY(keyMap.isCommand(mask));

  mask = KeyModifierAltGr;
  QVERIFY(keyMap.isCommand(mask));

  mask = KeyModifierMeta;
  QVERIFY(keyMap.isCommand(mask));

  mask = KeyModifierSuper;
  QVERIFY(keyMap.isCommand(mask));
}

void KeyMapTests::mapkey()
{
  KeyMap keyMap{};
  KeyMap::Keystroke stroke('A', true, false, 1);
  KeyMap::KeyItem keyItem;
  keyItem.m_button = 'A';
  keyItem.m_group = 1;
  keyItem.m_id = 'A';
  keyMap.addKeyEntry(keyItem);
  keyMap.finish();
  KeyMap::Keystrokes strokes{stroke};
  KeyMap::ModifierToKeys activeModifiers{};
  KeyModifierMask currentState{};
  KeyModifierMask desiredMask{};
  auto result = keyMap.mapKey(strokes, kKeySetModifiers, 1, activeModifiers, currentState, desiredMask, false, "en");
  QVERIFY(result != nullptr);
  desiredMask = KeyModifierControl;
  result = keyMap.mapKey(strokes, kKeySetModifiers, 1, activeModifiers, currentState, desiredMask, false, "en");
  QVERIFY(result == nullptr);
}

namespace {

// buttons of a Windows key map where AltGr (Ctrl+Alt) + E gives é
const KeyButton kButtonControlL = 0x01d;
const KeyButton kButtonAltL = 0x038;
const KeyButton kButtonAltR = 0x138;
const KeyButton kButtonE = 0x012;
const KeyID kKeyEAcute = 0x00e9;

KeyMap::KeyItem makeModifierItem(KeyID id, KeyButton button, KeyModifierMask generates)
{
  KeyMap::KeyItem item;
  item.m_id = id;
  item.m_button = button;
  item.m_generates = generates;
  return item;
}

void addWindowsAltGrKeys(KeyMap &keyMap)
{
  keyMap.addKeyEntry(makeModifierItem(kKeyControl_L, kButtonControlL, KeyModifierControl));
  keyMap.addKeyEntry(makeModifierItem(kKeyAlt_L, kButtonAltL, KeyModifierAlt));
  keyMap.addKeyEntry(makeModifierItem(kKeyAlt_R, kButtonAltR, KeyModifierAlt));

  KeyMap::KeyItem item;
  item.m_button = kButtonE;
  item.m_sensitive = KeyModifierShift | KeyModifierCapsLock | KeyModifierControl | KeyModifierAlt;
  item.m_id = 'e';
  keyMap.addKeyEntry(item);
  item.m_id = kKeyEAcute;
  item.m_required = KeyModifierControl | KeyModifierAlt;
  keyMap.addKeyEntry(item);
  keyMap.finish();
}

bool hasKeystroke(const KeyMap::Keystrokes &keys, KeyButton button, bool press)
{
  return std::any_of(keys.begin(), keys.end(), [button, press](const KeyMap::Keystroke &key) {
    return key.m_type == KeyMap::Keystroke::KeyType::Button && key.m_data.m_button.m_button == button &&
           key.m_data.m_button.m_press == press;
  });
}

} // namespace

void KeyMapTests::mapKey_ctrlAltLevelWithCtrlAltDown_keepsCtrlAndAlt()
{
  // a Windows server sends AltGr (left Ctrl + right Alt) as modifier key
  // presses, then the AltGr character with Ctrl+Alt cleared from the mask.
  KeyMap keyMap;
  addWindowsAltGrKeys(keyMap);

  KeyMap::ModifierToKeys activeModifiers;
  activeModifiers.emplace(KeyModifierControl, makeModifierItem(kKeyControl_L, kButtonControlL, KeyModifierControl));
  activeModifiers.emplace(KeyModifierAlt, makeModifierItem(kKeyAlt_R, kButtonAltR, KeyModifierAlt));
  KeyModifierMask currentState = KeyModifierControl | KeyModifierAlt;

  KeyMap::Keystrokes keys;
  const auto *item = keyMap.mapKey(keys, kKeyEAcute, 0, activeModifiers, currentState, 0, false, "");

  QVERIFY(item != nullptr);
  QCOMPARE(item->m_button, kButtonE);
  QVERIFY(hasKeystroke(keys, kButtonE, true));
  // releasing either one would turn AltGr into plain Alt or Ctrl
  QVERIFY(!hasKeystroke(keys, kButtonControlL, false));
  QVERIFY(!hasKeystroke(keys, kButtonAltR, false));
  QCOMPARE(currentState, static_cast<KeyModifierMask>(KeyModifierControl | KeyModifierAlt));
}

void KeyMapTests::mapKey_ctrlAltLevelWithNothingDown_pressesCtrlAndAlt()
{
  // a server with a real AltGr modifier (e.g. Linux) sends the AltGr
  // character with AltGr in the mask, which a Windows client turns into
  // Ctrl+Alt.
  KeyMap keyMap;
  addWindowsAltGrKeys(keyMap);

  KeyMap::ModifierToKeys activeModifiers;
  KeyModifierMask currentState = 0;

  KeyMap::Keystrokes keys;
  const auto *item = keyMap.mapKey(
      keys, kKeyEAcute, 0, activeModifiers, currentState, KeyModifierControl | KeyModifierAlt, false, ""
  );

  QVERIFY(item != nullptr);
  QCOMPARE(item->m_button, kButtonE);
  QVERIFY(hasKeystroke(keys, kButtonControlL, true));
  QVERIFY(hasKeystroke(keys, kButtonAltL, true) || hasKeystroke(keys, kButtonAltR, true));
  QVERIFY(hasKeystroke(keys, kButtonE, true));
}

void KeyMapTests::parseModifiers_plusKey_keepsPlusAsKey()
{
  std::string keystroke = "Control+Shift++";
  KeyModifierMask mask = 0;

  QVERIFY(KeyMap::parseModifiers(keystroke, mask));
  QCOMPARE(mask, static_cast<KeyModifierMask>(KeyModifierControl | KeyModifierShift));
  QCOMPARE(keystroke, std::string("+"));
}

void KeyMapTests::parseKey_plusSymbol_parsesAsAsciiKey()
{
  KeyID key = kKeyNone;

  QVERIFY(KeyMap::parseKey("+", key));
  QCOMPARE(key, static_cast<KeyID>('+'));
}

QTEST_MAIN(KeyMapTests)
