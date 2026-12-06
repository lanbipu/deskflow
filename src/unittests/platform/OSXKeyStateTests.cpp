/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Symless Ltd.
 * SPDX-FileCopyrightText: (C) 2011 Nick Bolton
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXKeyStateTests.h"

#include "base/EventQueue.h"

#define SHIFT_ID_L kKeyShift_L
#define SHIFT_ID_R kKeyShift_R
#define SHIFT_BUTTON 57
#define A_CHAR_ID 0x00000061
#define A_CHAR_BUTTON 001

void OSXKeyStateTests::initTestCase()
{
  m_arch.init();
  m_log.setFilter(LogLevel::Debug2);
}

void OSXKeyStateTests::mapModifiersFromOSX_OSXMask()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);

  KeyModifierMask outMask = 0;

  uint32_t shiftMask = 0 | kCGEventFlagMaskShift;
  outMask = keyState.mapModifiersFromOSX(shiftMask);
  QCOMPARE(outMask, KeyModifierShift);

  uint32_t ctrlMask = 0 | kCGEventFlagMaskControl;
  outMask = keyState.mapModifiersFromOSX(ctrlMask);
  QCOMPARE(outMask, KeyModifierControl);

  uint32_t altMask = 0 | kCGEventFlagMaskAlternate;
  outMask = keyState.mapModifiersFromOSX(altMask);
  QCOMPARE(outMask, KeyModifierAlt);

  uint32_t cmdMask = 0 | kCGEventFlagMaskCommand;
  outMask = keyState.mapModifiersFromOSX(cmdMask);
  QCOMPARE(outMask, KeyModifierSuper);

  uint32_t capsMask = 0 | kCGEventFlagMaskAlphaShift;
  outMask = keyState.mapModifiersFromOSX(capsMask);
  QCOMPARE(outMask, KeyModifierCapsLock);

  uint32_t numMask = 0 | kCGEventFlagMaskNumericPad;
  outMask = keyState.mapModifiersFromOSX(numMask);
  QCOMPARE(outMask, KeyModifierNumLock);
}

void OSXKeyStateTests::handleModifierKeys_leftAndRightSides()
{
  class RecordingEventQueue : public EventQueue
  {
  public:
    struct RecordedKeyEvent
    {
      EventTypes type;
      KeyID key;
      KeyModifierMask mask;
      KeyButton button;
    };

    void addEvent(Event &&event) override
    {
      if (event.getType() == EventTypes::KeyStateKeyDown || event.getType() == EventTypes::KeyStateKeyUp) {
        auto *info = static_cast<IKeyState::KeyInfo *>(event.getData());
        m_keyEvents.push_back({event.getType(), info->m_key, info->m_mask, info->m_button});
      }
      Event::deleteData(event);
    }

    std::vector<RecordedKeyEvent> m_keyEvents;
  };

  deskflow::KeyMap keyMap;
  RecordingEventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  void *target = &keyState;

  size_t nextIndex = 0;
  auto popKeyEvent = [&](EventTypes &type, KeyID &key, KeyModifierMask &mask, KeyButton &button) {
    if (nextIndex >= eventQueue.m_keyEvents.size()) {
      return false;
    }
    const auto &recorded = eventQueue.m_keyEvents[nextIndex++];
    type = recorded.type;
    key = recorded.key;
    mask = recorded.mask;
    button = recorded.button;
    return true;
  };

  EventTypes type = EventTypes::Unknown;
  KeyID key = kKeyNone;
  KeyModifierMask mask = 0;
  KeyButton button = 0;

  // Press and release Right Command -> kKeySuper_R
  CGEventFlags rightCmdFlags = kCGEventFlagMaskCommand | NX_DEVICERCMDKEYMASK;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(rightCmdFlags), kVK_RightCommand,
      rightCmdFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeySuper_R);
  QCOMPARE(mask, KeyModifierSuper);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightCommand + 1));
  QVERIFY(!popKeyEvent(type, key, mask, button));

  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightCommand, 0);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeySuper_R);
  QCOMPARE(mask, static_cast<KeyModifierMask>(0));
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightCommand + 1));
  QVERIFY(!popKeyEvent(type, key, mask, button));

  // Press Left Command, then Right Command simultaneously, release Left, then release Right
  CGEventFlags leftCmdFlags = kCGEventFlagMaskCommand | NX_DEVICELCMDKEYMASK;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(leftCmdFlags), kVK_Command, leftCmdFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeySuper_L);
  QCOMPARE(button, static_cast<KeyButton>(kVK_Command + 1));

  CGEventFlags bothCmdFlags = kCGEventFlagMaskCommand | NX_DEVICELCMDKEYMASK | NX_DEVICERCMDKEYMASK;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(bothCmdFlags), kVK_RightCommand, bothCmdFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeySuper_R);
  QCOMPARE(mask, KeyModifierSuper);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightCommand + 1));

  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(rightCmdFlags), kVK_Command, rightCmdFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeySuper_L);
  QCOMPARE(mask, KeyModifierSuper);
  QCOMPARE(button, static_cast<KeyButton>(kVK_Command + 1));

  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightCommand, 0);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeySuper_R);
  QCOMPARE(mask, static_cast<KeyModifierMask>(0));
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightCommand + 1));

  // Right Option -> kKeyAlt_R, Right Shift -> kKeyShift_R, Right Control -> kKeyControl_R
  CGEventFlags rightOptFlags = kCGEventFlagMaskAlternate | NX_DEVICERALTKEYMASK;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(rightOptFlags), kVK_RightOption, rightOptFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyAlt_R);
  QCOMPARE(mask, KeyModifierAlt);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightOption + 1));
  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightOption, 0);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyAlt_R);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightOption + 1));

  CGEventFlags rightShiftFlags = kCGEventFlagMaskShift | NX_DEVICERSHIFTKEYMASK;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(rightShiftFlags), kVK_RightShift,
      rightShiftFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyShift_R);
  QCOMPARE(mask, KeyModifierShift);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightShift + 1));
  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightShift, 0);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyShift_R);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightShift + 1));

  CGEventFlags rightCtrlFlags = kCGEventFlagMaskControl | NX_DEVICERCTLKEYMASK;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(rightCtrlFlags), kVK_RightControl,
      rightCtrlFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, KeyModifierControl);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightControl + 1));
  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightControl, 0);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightControl + 1));

  // Synthetic event without device-side flags falls back to virtualKey and preserves active sides on other changes
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), KeyModifierSuper, kVK_RightCommand, kCGEventFlagMaskCommand
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeySuper_R);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightCommand + 1));

  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), KeyModifierSuper | KeyModifierShift, kVK_Shift,
      kCGEventFlagMaskCommand | kCGEventFlagMaskShift
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyShift_L);
  QCOMPARE(mask, KeyModifierSuper | KeyModifierShift);
  QVERIFY(!popKeyEvent(type, key, mask, button));

  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightCommand, 0);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyShift_L);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeySuper_R);
  QVERIFY(!popKeyEvent(type, key, mask, button));

  // Recover if m_mask diverged from tracked button state
  keyState.onKey(static_cast<KeyButton>(kVK_RightCommand + 1), true, 0);
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), KeyModifierSuper, kVK_RightCommand, rightCmdFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeySuper_R);
  QCOMPARE(keyState.getActiveModifiers(), KeyModifierSuper);
  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightCommand, 0);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(keyState.getActiveModifiers(), static_cast<KeyModifierMask>(0));
}

void OSXKeyStateTests::handleModifierKeys_rightOptionAsControl()
{
  class RecordingEventQueue : public EventQueue
  {
  public:
    struct RecordedKeyEvent
    {
      EventTypes type;
      KeyID key;
      KeyModifierMask mask;
      KeyButton button;
    };

    void addEvent(Event &&event) override
    {
      if (event.getType() == EventTypes::KeyStateKeyDown || event.getType() == EventTypes::KeyStateKeyUp) {
        auto *info = static_cast<IKeyState::KeyInfo *>(event.getData());
        m_keyEvents.push_back({event.getType(), info->m_key, info->m_mask, info->m_button});
      }
      Event::deleteData(event);
    }

    std::vector<RecordedKeyEvent> m_keyEvents;
  };

  deskflow::KeyMap keyMap;
  RecordingEventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  keyState.setRightOptionAsControl(true);
  QVERIFY(keyState.isRightOptionAsControl());
  void *target = &keyState;

  size_t nextIndex = 0;
  auto popKeyEvent = [&](EventTypes &type, KeyID &key, KeyModifierMask &mask, KeyButton &button) {
    if (nextIndex >= eventQueue.m_keyEvents.size()) {
      return false;
    }
    const auto &recorded = eventQueue.m_keyEvents[nextIndex++];
    type = recorded.type;
    key = recorded.key;
    mask = recorded.mask;
    button = recorded.button;
    return true;
  };

  EventTypes type = EventTypes::Unknown;
  KeyID key = kKeyNone;
  KeyModifierMask mask = 0;
  KeyButton button = 0;

  // 1. Right Option alone -> Right Control (kKeyControl_R, KeyModifierControl)
  const CGEventFlags rightOptFlags = kCGEventFlagMaskAlternate | NX_DEVICERALTKEYMASK | 0x100;
  uint32_t vk = kVK_RightOption;
  CGEventFlags flags = rightOptFlags;
  QVERIFY(keyState.remapModifierEvent(vk, flags));
  QCOMPARE(vk, static_cast<uint32_t>(kVK_RightControl));
  QCOMPARE(keyState.mapModifiersFromOSX(flags), KeyModifierControl);
  // Idempotent on second call
  QVERIFY(!keyState.remapModifierEvent(vk, flags));

  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(flags), vk, flags);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, KeyModifierControl);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightControl + 1));
  QVERIFY(!popKeyEvent(type, key, mask, button));

  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightOption, 0x100);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, static_cast<KeyModifierMask>(0));
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightControl + 1));
  QVERIFY(!popKeyEvent(type, key, mask, button));

  // 2. Left Option remains Left Option (kKeyAlt_L, KeyModifierAlt)
  const CGEventFlags leftOptFlags = kCGEventFlagMaskAlternate | NX_DEVICELALTKEYMASK | 0x100;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(leftOptFlags), kVK_Option, leftOptFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyAlt_L);
  QCOMPARE(mask, KeyModifierAlt);
  QCOMPARE(button, static_cast<KeyButton>(kVK_Option + 1));

  // 3. Left Option + Right Option simultaneously -> Alt_L + Control_R
  const CGEventFlags bothOptFlags = kCGEventFlagMaskAlternate | NX_DEVICELALTKEYMASK | NX_DEVICERALTKEYMASK | 0x100;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(bothOptFlags), kVK_RightOption, bothOptFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, KeyModifierAlt | KeyModifierControl);
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightControl + 1));
  QVERIFY(!popKeyEvent(type, key, mask, button));

  // Release Left Option first while Right Option stays down
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(rightOptFlags), kVK_Option, rightOptFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyAlt_L);
  QCOMPARE(mask, KeyModifierControl);
  QCOMPARE(button, static_cast<KeyButton>(kVK_Option + 1));
  QVERIFY(!popKeyEvent(type, key, mask, button));

  // Release Right Option
  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightOption, 0x100);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, static_cast<KeyModifierMask>(0));
  QCOMPARE(button, static_cast<KeyButton>(kVK_RightControl + 1));

  // 4. Left Control + Right Option simultaneously -> Control_L + Control_R
  const CGEventFlags leftCtrlFlags = kCGEventFlagMaskControl | NX_DEVICELCTLKEYMASK | 0x100;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(leftCtrlFlags), kVK_Control, leftCtrlFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyControl_L);
  QCOMPARE(mask, KeyModifierControl);

  const CGEventFlags leftCtrlAndRightOptFlags = leftCtrlFlags | rightOptFlags;
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(leftCtrlAndRightOptFlags), kVK_RightOption,
      leftCtrlAndRightOptFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, KeyModifierControl);
  QVERIFY(!popKeyEvent(type, key, mask, button));

  // Release Left Control while Right Option remains down
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(rightOptFlags), kVK_Control, rightOptFlags
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyControl_L);
  QCOMPARE(mask, KeyModifierControl);
  QVERIFY(!popKeyEvent(type, key, mask, button));

  // Release Right Option
  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightOption, 0x100);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, static_cast<KeyModifierMask>(0));

  // 5. Synthetic Right Option without device-side bits
  keyState.handleModifierKeys(
      target, keyState.getActiveModifiers(), KeyModifierAlt, kVK_RightOption, kCGEventFlagMaskAlternate
  );
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyDown);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, KeyModifierControl);
  keyState.handleModifierKeys(target, keyState.getActiveModifiers(), 0, kVK_RightOption, 0);
  QVERIFY(popKeyEvent(type, key, mask, button));
  QCOMPARE(type, EventTypes::KeyStateKeyUp);
  QCOMPARE(key, kKeyControl_R);
  QCOMPARE(mask, static_cast<KeyModifierMask>(0));
}

void OSXKeyStateTests::mapKeyFromEvent_rightOptionAsControlCombo()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  keyState.setRightOptionAsControl(true);

  const CGEventFlags rightOptFlags = kCGEventFlagMaskAlternate | NX_DEVICERALTKEYMASK | 0x100;
  keyState.handleModifierKeys(
      &keyState, keyState.getActiveModifiers(), keyState.mapModifiersFromOSX(rightOptFlags), kVK_RightOption,
      rightOptFlags
  );

  CGEventRef keyEvent = CGEventCreateKeyboardEvent(nullptr, kVK_ANSI_C, true);
  QVERIFY(keyEvent != nullptr);
  CGEventSetFlags(keyEvent, rightOptFlags);

  OSXKeyState::KeyIDs ids;
  KeyModifierMask maskOut = 0;
  const KeyButton button = keyState.mapKeyFromEvent(ids, &maskOut, keyEvent);
  CFRelease(keyEvent);

  QCOMPARE(button, static_cast<KeyButton>(kVK_ANSI_C + 1));
  QCOMPARE(ids.size(), static_cast<size_t>(1));
  QCOMPARE(ids[0], static_cast<KeyID>('c'));
  QCOMPARE(maskOut, KeyModifierControl);
}

void OSXKeyStateTests::parseRightOptionAsControlEnvValue()
{
  QVERIFY(!OSXKeyState::parseRightOptionAsControlEnvValue(nullptr));
  QVERIFY(!OSXKeyState::parseRightOptionAsControlEnvValue(""));
  QVERIFY(!OSXKeyState::parseRightOptionAsControlEnvValue("0"));
  QVERIFY(!OSXKeyState::parseRightOptionAsControlEnvValue("false"));
  QVERIFY(!OSXKeyState::parseRightOptionAsControlEnvValue("off"));
  QVERIFY(OSXKeyState::parseRightOptionAsControlEnvValue("1"));
  QVERIFY(OSXKeyState::parseRightOptionAsControlEnvValue("true"));
  QVERIFY(OSXKeyState::parseRightOptionAsControlEnvValue(" YES "));
  QVERIFY(OSXKeyState::parseRightOptionAsControlEnvValue("On"));
}

void OSXKeyStateTests::fakePollShift()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  keyState.updateKeyMap();

  keyState.fakeKeyDown(SHIFT_ID_L, 0, 1, "en");
  QVERIFY(isKeyPressed(keyState, SHIFT_BUTTON));

  keyState.fakeKeyUp(1);
  QVERIFY(!isKeyPressed(keyState, SHIFT_BUTTON));

  keyState.fakeKeyDown(SHIFT_ID_R, 0, 2, "en");
  QVERIFY(isKeyPressed(keyState, SHIFT_BUTTON));

  keyState.fakeKeyUp(2);
  QVERIFY(!isKeyPressed(keyState, SHIFT_BUTTON));
}

void OSXKeyStateTests::fakePollChar()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  keyState.updateKeyMap();

  keyState.fakeKeyDown(A_CHAR_ID, 0, 1, "en");
  QVERIFY(isKeyPressed(keyState, A_CHAR_BUTTON));

  keyState.fakeKeyUp(1);
  QVERIFY(!isKeyPressed(keyState, A_CHAR_BUTTON));

  // HACK: delete the key in case it was typed into a text editor.
  // we should really set focus to an invisible window.
  keyState.fakeKeyDown(kKeyBackSpace, 0, 2, "en");
  keyState.fakeKeyUp(2);
}

void OSXKeyStateTests::fakePollCharWithModifier()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  keyState.updateKeyMap();

  keyState.fakeKeyDown(A_CHAR_ID, KeyModifierShift, 1, "en");
  QVERIFY(isKeyPressed(keyState, A_CHAR_BUTTON));

  keyState.fakeKeyUp(1);
  QVERIFY(!isKeyPressed(keyState, A_CHAR_BUTTON));

  // HACK: delete the key in case it was typed into a text editor.
  // we should really set focus to an invisible window.
  keyState.fakeKeyDown(kKeyBackSpace, 0, 2, "en");
  keyState.fakeKeyUp(2);
}

bool OSXKeyStateTests::isKeyPressed(const OSXKeyState &keyState, KeyButton button)
{
  // HACK: allow os to realize key state changes.
  Arch::sleep(.2);

  IKeyState::KeyButtonSet pressed;
  keyState.pollPressedKeys(pressed);

  IKeyState::KeyButtonSet::const_iterator it;
  for (it = pressed.begin(); it != pressed.end(); ++it) {
    LOG_DEBUG("checking key %d", *it);
    if (*it == button) {
      return true;
    }
  }
  return false;
}

QTEST_MAIN(OSXKeyStateTests)
