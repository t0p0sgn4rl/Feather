/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "QnxInput.h"

#include <algorithm>
#include <cstdlib>

#include "InputData.h"
#include "mozilla/BasicEvents.h"
#include "mozilla/MouseEvents.h"
#include "mozilla/TextEventDispatcher.h"
#include "mozilla/TextEvents.h"
#include "mozilla/TimeStamp.h"
#include "mozilla/WidgetUtils.h"
#include "nsWindow.h"

#include <sys/keycodes.h>

// Avoid leaking QNX <sys/keycodes.h> KEY_DOWN macro into KeyboardInput::KEY_DOWN
// across unified translation units.
static constexpr int kQnxKeyDown = KEY_DOWN;
#undef KEY_DOWN

namespace mozilla::widget {

namespace {

constexpr int32_t kTapSlopPx = 12;

Modifiers QnxModsToGecko(int aQnxMods) {
  Modifiers mods = MODIFIER_NONE;
  if (aQnxMods & (KEYMOD_SHIFT | KEYMOD_SHIFT_LOCK)) {
    mods |= MODIFIER_SHIFT;
  }
  if (aQnxMods & (KEYMOD_CTRL | KEYMOD_CTRL_LOCK)) {
    mods |= MODIFIER_CONTROL;
  }
  if (aQnxMods & (KEYMOD_ALT | KEYMOD_ALT_LOCK)) {
    mods |= MODIFIER_ALT;
  }
  if (aQnxMods & (KEYMOD_ALTGR | KEYMOD_ALTGR_LOCK)) {
    mods |= MODIFIER_ALTGRAPH;
  }
  if (aQnxMods & KEYMOD_CAPS_LOCK) {
    mods |= MODIFIER_CAPSLOCK;
  }
  if (aQnxMods & KEYMOD_NUM_LOCK) {
    mods |= MODIFIER_NUMLOCK;
  }
  if (aQnxMods & KEYMOD_SCROLL_LOCK) {
    mods |= MODIFIER_SCROLLLOCK;
  }
  return mods;
}

int16_t QnxButtonsToGeckoFlags(int aQnxButtons) {
  int16_t flags = 0;
  if (aQnxButtons & SCREEN_LEFT_MOUSE_BUTTON) {
    flags |= MouseButtonsFlag::ePrimaryFlag;
  }
  if (aQnxButtons & SCREEN_RIGHT_MOUSE_BUTTON) {
    flags |= MouseButtonsFlag::eSecondaryFlag;
  }
  if (aQnxButtons & SCREEN_MIDDLE_MOUSE_BUTTON) {
    flags |= MouseButtonsFlag::eMiddleFlag;
  }
  return flags;
}

bool IsPrivateUseKeycode(int aCode) {
  return aCode >= 0xE000 && aCode <= 0xF8FF;
}

struct QnxSpecialKeyMapping {
  int qnxKey;
  uint32_t domKeyCode;
  KeyNameIndex keyNameIndex;
  uint32_t location;
  bool isModifierOnly;
};

const QnxSpecialKeyMapping kSpecialKeys[] = {
    {KEYCODE_RETURN, NS_VK_RETURN, KEY_NAME_INDEX_Enter, eKeyLocationStandard,
     false},
    {KEYCODE_KP_ENTER, NS_VK_RETURN, KEY_NAME_INDEX_Enter, eKeyLocationNumpad,
     false},
    {KEYCODE_BACKSPACE, NS_VK_BACK, KEY_NAME_INDEX_Backspace,
     eKeyLocationStandard, false},
    {KEYCODE_TAB, NS_VK_TAB, KEY_NAME_INDEX_Tab, eKeyLocationStandard, false},
    {KEYCODE_BACK_TAB, NS_VK_TAB, KEY_NAME_INDEX_Tab, eKeyLocationStandard,
     false},
    {KEYCODE_ESCAPE, NS_VK_ESCAPE, KEY_NAME_INDEX_Escape,
     eKeyLocationStandard, false},
    {KEYCODE_DELETE, NS_VK_DELETE, KEY_NAME_INDEX_Delete,
     eKeyLocationStandard, false},
    {KEYCODE_KP_DELETE, NS_VK_DELETE, KEY_NAME_INDEX_Delete,
     eKeyLocationNumpad, false},
    {KEYCODE_INSERT, NS_VK_INSERT, KEY_NAME_INDEX_Insert,
     eKeyLocationStandard, false},
    {KEYCODE_KP_INSERT, NS_VK_INSERT, KEY_NAME_INDEX_Insert,
     eKeyLocationNumpad, false},
    {KEYCODE_HOME, NS_VK_HOME, KEY_NAME_INDEX_Home, eKeyLocationStandard,
     false},
    {KEYCODE_KP_HOME, NS_VK_HOME, KEY_NAME_INDEX_Home, eKeyLocationNumpad,
     false},
    {KEYCODE_END, NS_VK_END, KEY_NAME_INDEX_End, eKeyLocationStandard, false},
    {KEYCODE_KP_END, NS_VK_END, KEY_NAME_INDEX_End, eKeyLocationNumpad, false},
    {KEYCODE_PG_UP, NS_VK_PAGE_UP, KEY_NAME_INDEX_PageUp,
     eKeyLocationStandard, false},
    {KEYCODE_KP_PG_UP, NS_VK_PAGE_UP, KEY_NAME_INDEX_PageUp,
     eKeyLocationNumpad, false},
    {KEYCODE_PG_DOWN, NS_VK_PAGE_DOWN, KEY_NAME_INDEX_PageDown,
     eKeyLocationStandard, false},
    {KEYCODE_KP_PG_DOWN, NS_VK_PAGE_DOWN, KEY_NAME_INDEX_PageDown,
     eKeyLocationNumpad, false},
    {KEYCODE_LEFT, NS_VK_LEFT, KEY_NAME_INDEX_ArrowLeft, eKeyLocationStandard,
     false},
    {KEYCODE_KP_LEFT, NS_VK_LEFT, KEY_NAME_INDEX_ArrowLeft, eKeyLocationNumpad,
     false},
    {KEYCODE_RIGHT, NS_VK_RIGHT, KEY_NAME_INDEX_ArrowRight,
     eKeyLocationStandard, false},
    {KEYCODE_KP_RIGHT, NS_VK_RIGHT, KEY_NAME_INDEX_ArrowRight,
     eKeyLocationNumpad, false},
    {KEYCODE_UP, NS_VK_UP, KEY_NAME_INDEX_ArrowUp, eKeyLocationStandard, false},
    {KEYCODE_KP_UP, NS_VK_UP, KEY_NAME_INDEX_ArrowUp, eKeyLocationNumpad,
     false},
    {KEYCODE_DOWN, NS_VK_DOWN, KEY_NAME_INDEX_ArrowDown, eKeyLocationStandard,
     false},
    {KEYCODE_KP_DOWN, NS_VK_DOWN, KEY_NAME_INDEX_ArrowDown, eKeyLocationNumpad,
     false},
    {KEYCODE_F1, NS_VK_F1, KEY_NAME_INDEX_F1, eKeyLocationStandard, false},
    {KEYCODE_F2, NS_VK_F2, KEY_NAME_INDEX_F2, eKeyLocationStandard, false},
    {KEYCODE_F3, NS_VK_F3, KEY_NAME_INDEX_F3, eKeyLocationStandard, false},
    {KEYCODE_F4, NS_VK_F4, KEY_NAME_INDEX_F4, eKeyLocationStandard, false},
    {KEYCODE_F5, NS_VK_F5, KEY_NAME_INDEX_F5, eKeyLocationStandard, false},
    {KEYCODE_F6, NS_VK_F6, KEY_NAME_INDEX_F6, eKeyLocationStandard, false},
    {KEYCODE_F7, NS_VK_F7, KEY_NAME_INDEX_F7, eKeyLocationStandard, false},
    {KEYCODE_F8, NS_VK_F8, KEY_NAME_INDEX_F8, eKeyLocationStandard, false},
    {KEYCODE_F9, NS_VK_F9, KEY_NAME_INDEX_F9, eKeyLocationStandard, false},
    {KEYCODE_F10, NS_VK_F10, KEY_NAME_INDEX_F10, eKeyLocationStandard, false},
    {KEYCODE_F11, NS_VK_F11, KEY_NAME_INDEX_F11, eKeyLocationStandard, false},
    {KEYCODE_F12, NS_VK_F12, KEY_NAME_INDEX_F12, eKeyLocationStandard, false},
    {KEYCODE_LEFT_SHIFT, NS_VK_SHIFT, KEY_NAME_INDEX_Shift, eKeyLocationLeft,
     true},
    {KEYCODE_RIGHT_SHIFT, NS_VK_SHIFT, KEY_NAME_INDEX_Shift,
     eKeyLocationRight, true},
    {KEYCODE_LEFT_CTRL, NS_VK_CONTROL, KEY_NAME_INDEX_Control,
     eKeyLocationLeft, true},
    {KEYCODE_RIGHT_CTRL, NS_VK_CONTROL, KEY_NAME_INDEX_Control,
     eKeyLocationRight, true},
    {KEYCODE_LEFT_ALT, NS_VK_ALT, KEY_NAME_INDEX_Alt, eKeyLocationLeft, true},
    {KEYCODE_RIGHT_ALT, NS_VK_ALT, KEY_NAME_INDEX_Alt, eKeyLocationRight, true},
    {KEYCODE_CAPS_LOCK, NS_VK_CAPS_LOCK, KEY_NAME_INDEX_CapsLock,
     eKeyLocationStandard, true},
    {KEYCODE_NUM_LOCK, NS_VK_NUM_LOCK, KEY_NAME_INDEX_NumLock,
     eKeyLocationStandard, true},
    {KEYCODE_SCROLL_LOCK, NS_VK_SCROLL_LOCK, KEY_NAME_INDEX_ScrollLock,
     eKeyLocationStandard, true},
    {KEYCODE_MENU, NS_VK_CONTEXT_MENU, KEY_NAME_INDEX_ContextMenu,
     eKeyLocationStandard, false},
    {KEYCODE_PAUSE, NS_VK_PAUSE, KEY_NAME_INDEX_Pause, eKeyLocationStandard,
     false},
};

const QnxSpecialKeyMapping* FindSpecialKey(int aKeyCode) {
  for (const auto& entry : kSpecialKeys) {
    if (entry.qnxKey == aKeyCode) {
      return &entry;
    }
  }
  return nullptr;
}

bool GetTouchPosition(screen_event_t aEvent, ScreenIntPoint* aOutPoint) {
  int pos[2] = {0, 0};
  if (screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_SOURCE_POSITION,
                                   pos) == 0) {
    aOutPoint->x = pos[0];
    aOutPoint->y = pos[1];
    return true;
  }
  if (screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_POSITION, pos) ==
      0) {
    aOutPoint->x = pos[0];
    aOutPoint->y = pos[1];
    return true;
  }
  return false;
}

}  // namespace

  NS_IMPL_ISUPPORTS(QnxTextEventDispatcherListener, TextEventDispatcherListener,
                    nsISupportsWeakReference)

  NS_IMETHODIMP QnxTextEventDispatcherListener::NotifyIME(
      TextEventDispatcher* aTextEventDispatcher,
      const IMENotification& aNotification) {
    return NS_OK;
  }

  IMENotificationRequests
  QnxTextEventDispatcherListener::GetIMENotificationRequests() {
    return IMENotificationRequests{};
  }

  void QnxTextEventDispatcherListener::OnRemovedFrom(
      TextEventDispatcher* aTextEventDispatcher) {}

  void QnxTextEventDispatcherListener::WillDispatchKeyboardEvent(
      TextEventDispatcher* aTextEventDispatcher,
      WidgetKeyboardEvent& aKeyboardEvent, uint32_t aIndexOfKeypress,
      void* aData) {}

  void QnxInputState::Reset() {
  mActiveTouches.Clear();
  mLastPointerButtons = 0;
  mMultiTouchUsed = false;
}

void QnxInputState::HandleScreenEvent(nsWindow* aWindow, screen_event_t aEvent,
                                      int aEvType) {
  if (!aWindow || aWindow->Destroyed() || !aEvent) {
    return;
  }
  switch (aEvType) {
    case SCREEN_EVENT_KEYBOARD:
      HandleKeyboardEvent(aWindow, aEvent);
      break;
    case SCREEN_EVENT_MTOUCH_TOUCH:
    case SCREEN_EVENT_MTOUCH_MOVE:
    case SCREEN_EVENT_MTOUCH_RELEASE:
      HandleTouchEvent(aWindow, aEvent, aEvType);
      break;
    case SCREEN_EVENT_POINTER:
      HandlePointerEvent(aWindow, aEvent);
      break;
    case SCREEN_EVENT_JOG:
      HandleJogEvent(aWindow, aEvent);
      break;
    default:
      break;
  }
}

void QnxInputState::HandleKeyboardEvent(nsWindow* aWindow,
                                        screen_event_t aEvent) {
  int flags = 0;
  int sym = 0;
  int cap = 0;
  int scan = 0;
  int qnxMods = 0;
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_KEY_FLAGS, &flags);
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_KEY_SYM, &sym);
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_KEY_CAP, &cap);
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_KEY_SCAN, &scan);
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_KEY_MODIFIERS, &qnxMods);

  const bool isDown = (flags & kQnxKeyDown) != 0;
  const bool isRepeat = (flags & KEY_REPEAT) != 0;
  const EventMessage msg = isDown ? eKeyDown : eKeyUp;

  Modifiers geckoMods = QnxModsToGecko(qnxMods);
  uint32_t domKeyCode = 0;
  KeyNameIndex keyNameIndex = KEY_NAME_INDEX_Unidentified;
  uint32_t location = eKeyLocationStandard;
  char16_t printableChar = 0;
  bool isModifierOnly = false;

  const int specialCandidate = (flags & KEY_SYM_VALID) && sym
                                   ? sym
                                   : ((flags & KEY_CAP_VALID) ? cap : 0);
  if (const QnxSpecialKeyMapping* mapped = FindSpecialKey(specialCandidate)) {
    domKeyCode = mapped->domKeyCode;
    keyNameIndex = mapped->keyNameIndex;
    location = mapped->location;
    isModifierOnly = mapped->isModifierOnly;
    if (specialCandidate == KEYCODE_BACK_TAB) {
      geckoMods |= MODIFIER_SHIFT;
    }
  } else {
    int ch = 0;
    if ((flags & KEY_SYM_VALID) && sym > 0 && !IsPrivateUseKeycode(sym)) {
      ch = sym;
    } else if ((flags & KEY_CAP_VALID) && cap > 0 &&
               !IsPrivateUseKeycode(cap)) {
      ch = cap;
    }

    // QNX delivers ASCII control codes (0x01..0x1A) in KEY_SYM for Ctrl+<letter>.
    if ((geckoMods & MODIFIER_CONTROL) && ch >= 1 && ch <= 26) {
      if ((flags & KEY_CAP_VALID) && cap >= 0x20 && !IsPrivateUseKeycode(cap)) {
        ch = cap;
      } else {
        ch = 'a' + (ch - 1);
      }
    }

    // Control characters without a mapped special key still cover LF/CR/BS/Tab/Esc.
    if (ch == '\n' || ch == '\r') {
      domKeyCode = NS_VK_RETURN;
      keyNameIndex = KEY_NAME_INDEX_Enter;
    } else if (ch == '\b' || ch == 0x7F) {
      domKeyCode = NS_VK_BACK;
      keyNameIndex = KEY_NAME_INDEX_Backspace;
    } else if (ch == '\t') {
      domKeyCode = NS_VK_TAB;
      keyNameIndex = KEY_NAME_INDEX_Tab;
    } else if (ch == 0x1B) {
      domKeyCode = NS_VK_ESCAPE;
      keyNameIndex = KEY_NAME_INDEX_Escape;
    } else if (ch >= 0x20 && ch <= 0xFFFF && !IsPrivateUseKeycode(ch)) {
      printableChar = static_cast<char16_t>(ch);
      keyNameIndex = KEY_NAME_INDEX_USE_STRING;
      domKeyCode = WidgetUtils::ComputeKeyCodeFromChar(printableChar);
      // BB10 physical Alt layer produces numeric/punctuation symbols (e.g.
      // Alt+E -> '1') with KEYMOD_ALT set; clear MODIFIER_ALT so <input>
      // inserts the symbol cleanly instead of routing it as an Alt shortcut.
      if ((geckoMods & MODIFIER_ALT) && (flags & KEY_SYM_VALID) &&
          (flags & KEY_CAP_VALID) && sym != cap) {
        geckoMods &= ~MODIFIER_ALT;
      }
    } else if (scan != 0) {
      keyNameIndex = KEY_NAME_INDEX_Unidentified;
    }
  }

  RefPtr<TextEventDispatcher> dispatcher = aWindow->GetTextEventDispatcher();
  if (!dispatcher) {
    return;
  }

  WidgetKeyboardEvent keyEvent(true, msg, aWindow);
  keyEvent.mModifiers = geckoMods;
  keyEvent.mKeyCode = domKeyCode;
  keyEvent.mCharCode = printableChar ? printableChar : 0;
  keyEvent.mKeyNameIndex = keyNameIndex;
  keyEvent.mCodeNameIndex = CODE_NAME_INDEX_UNKNOWN;
  if (keyNameIndex == KEY_NAME_INDEX_USE_STRING && printableChar) {
    keyEvent.mKeyValue.Assign(printableChar);
  }
  keyEvent.mLocation = location;
  keyEvent.mIsRepeat = isRepeat;
  keyEvent.mTimeStamp = TimeStamp::Now();

  nsresult rv = dispatcher->BeginNativeInputTransaction();
  if (NS_FAILED(rv)) {
    return;
  }

  nsEventStatus status = nsEventStatus_eIgnore;
  if (!dispatcher->DispatchKeyboardEvent(msg, keyEvent, status) ||
      aWindow->Destroyed()) {
    return;
  }

  if (isDown && !isModifierOnly && status != nsEventStatus_eConsumeNoDefault) {
    dispatcher->MaybeDispatchKeypressEvents(keyEvent, status);
  }
}

void QnxInputState::HandleTouchEvent(nsWindow* aWindow, screen_event_t aEvent,
                                     int aEvType) {
  int touchId = 0;
  if (screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_TOUCH_ID,
                                   &touchId) != 0) {
    return;
  }

  ScreenIntPoint pt;
  if (!GetTouchPosition(aEvent, &pt)) {
    return;
  }

  int sz[2] = {10, 10};
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_SIZE, sz);
  ScreenSize radius(std::max(1, sz[0]) * 0.5f, std::max(1, sz[1]) * 0.5f);

  int pressure = 0;
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_TOUCH_PRESSURE,
                               &pressure);
  float force = pressure > 0 ? std::min(1.0f, pressure / 255.0f) : 1.0f;

  int qnxMods = 0;
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_MODIFIERS, &qnxMods);
  Modifiers geckoMods = QnxModsToGecko(qnxMods);

  MultiTouchInput::MultiTouchType mtType = MultiTouchInput::MULTITOUCH_MOVE;
  int32_t dragDeltaX = 0;
  int32_t dragDeltaY = 0;
  bool tapCandidateReleased = false;
  ScreenIntPoint releasePt = pt;

  size_t foundIdx = nsTArray<ActiveTouch>::NoIndex;
  for (size_t i = 0; i < mActiveTouches.Length(); ++i) {
    if (mActiveTouches[i].mId == touchId) {
      foundIdx = i;
      break;
    }
  }

  if (aEvType == SCREEN_EVENT_MTOUCH_TOUCH) {
    mtType = MultiTouchInput::MULTITOUCH_START;
    ActiveTouch t;
    t.mId = touchId;
    t.mPoint = pt;
    t.mStartPoint = pt;
    t.mLastPoint = pt;
    t.mRadius = radius;
    t.mForce = force;
    if (foundIdx != nsTArray<ActiveTouch>::NoIndex) {
      mActiveTouches[foundIdx] = t;
    } else {
      mActiveTouches.AppendElement(t);
    }
    if (mActiveTouches.Length() > 1) {
      mMultiTouchUsed = true;
    } else {
      mMultiTouchUsed = false;
    }
  } else if (aEvType == SCREEN_EVENT_MTOUCH_MOVE) {
    mtType = MultiTouchInput::MULTITOUCH_MOVE;
    if (foundIdx == nsTArray<ActiveTouch>::NoIndex) {
      ActiveTouch t;
      t.mId = touchId;
      t.mPoint = pt;
      t.mStartPoint = pt;
      t.mLastPoint = pt;
      t.mRadius = radius;
      t.mForce = force;
      mActiveTouches.AppendElement(t);
      foundIdx = mActiveTouches.Length() - 1;
    }
    ActiveTouch& t = mActiveTouches[foundIdx];
    dragDeltaX = pt.x - t.mLastPoint.x;
    dragDeltaY = pt.y - t.mLastPoint.y;
    t.mLastPoint = t.mPoint;
    t.mPoint = pt;
    t.mRadius = radius;
    t.mForce = force;
    if (std::abs(pt.x - t.mStartPoint.x) > kTapSlopPx ||
        std::abs(pt.y - t.mStartPoint.y) > kTapSlopPx) {
      t.mMovedBeyondTap = true;
    }
  } else if (aEvType == SCREEN_EVENT_MTOUCH_RELEASE) {
    mtType = MultiTouchInput::MULTITOUCH_END;
    if (foundIdx != nsTArray<ActiveTouch>::NoIndex) {
      ActiveTouch& t = mActiveTouches[foundIdx];
      if (!t.mMovedBeyondTap && !mMultiTouchUsed &&
          mActiveTouches.Length() == 1 &&
          std::abs(pt.x - t.mStartPoint.x) <= kTapSlopPx &&
          std::abs(pt.y - t.mStartPoint.y) <= kTapSlopPx) {
        tapCandidateReleased = true;
      }
      t.mPoint = pt;
      t.mRadius = radius;
      t.mForce = 0.0f;
    }
  }

  MultiTouchInput mti(mtType, 0, TimeStamp::Now(), geckoMods);
  mti.mTouches.SetCapacity(mActiveTouches.Length());
  for (const ActiveTouch& t : mActiveTouches) {
    mti.mTouches.AppendElement(
        SingleTouchData(t.mId, t.mPoint, t.mRadius, 0.0f, t.mForce));
  }

  nsIWidget::ContentAndAPZEventStatus status =
      aWindow->DispatchQnxTouchInput(mti);

  if (aEvType == SCREEN_EVENT_MTOUCH_RELEASE &&
      foundIdx != nsTArray<ActiveTouch>::NoIndex) {
    mActiveTouches.RemoveElementAt(foundIdx);
    if (mActiveTouches.IsEmpty()) {
      mMultiTouchUsed = false;
    }
  }

  if (aWindow->Destroyed()) {
    return;
  }

  // If APZ is inactive or did not consume touch interactions, synthesize mouse
  // tap clicks and pixel-delta drag scrolling so content buttons/inputs and
  // scroll containers remain fully interactive without double-firing under APZ.
  if (!aWindow->AsyncPanZoomEnabled() &&
      status.mApzStatus == nsEventStatus_eIgnore &&
      status.mContentStatus != nsEventStatus_eConsumeNoDefault &&
      !mMultiTouchUsed) {
    LayoutDeviceIntPoint lp(releasePt.x, releasePt.y);
    if (aEvType == SCREEN_EVENT_MTOUCH_RELEASE && tapCandidateReleased) {
      SynthesizeMouseEvent(aWindow, eMouseMove, lp, MouseButton::eNotPressed,
                           0, 0, geckoMods);
      SynthesizeMouseEvent(aWindow, eMouseDown, lp, MouseButton::ePrimary,
                           MouseButtonsFlag::ePrimaryFlag, 1, geckoMods);
      SynthesizeMouseEvent(aWindow, eMouseUp, lp, MouseButton::ePrimary, 0, 1,
                           geckoMods);
    } else if (aEvType == SCREEN_EVENT_MTOUCH_MOVE &&
               mActiveTouches.Length() == 1 &&
               (dragDeltaX != 0 || dragDeltaY != 0) &&
               mActiveTouches[0].mMovedBeyondTap) {
      SynthesizeWheelEvent(aWindow, lp, static_cast<double>(-dragDeltaX),
                           static_cast<double>(-dragDeltaY),
                           0 /* DOM_DELTA_PIXEL */, 0, 0, geckoMods);
    }
  }
}

void QnxInputState::HandlePointerEvent(nsWindow* aWindow,
                                       screen_event_t aEvent) {
  int pos[2] = {mLastPointerPos.x, mLastPointerPos.y};
  if (screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_SOURCE_POSITION,
                                   pos) != 0) {
    screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_POSITION, pos);
  }
  int buttons = 0;
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_BUTTONS, &buttons);
  int qnxMods = 0;
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_MODIFIERS, &qnxMods);
  int wheelV = 0;
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_MOUSE_WHEEL, &wheelV);
  int wheelH = 0;
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_MOUSE_HORIZONTAL_WHEEL,
                               &wheelH);

  LayoutDeviceIntPoint pt(pos[0], pos[1]);
  Modifiers geckoMods = QnxModsToGecko(qnxMods);
  int16_t geckoButtons = QnxButtonsToGeckoFlags(buttons);

  if (!mHasPointerPos || pt != mLastPointerPos) {
    mHasPointerPos = true;
    mLastPointerPos = pt;
    SynthesizeMouseEvent(aWindow, eMouseMove, pt, MouseButton::eNotPressed,
                         geckoButtons, 0, geckoMods);
    if (aWindow->Destroyed()) {
      return;
    }
  }

  struct ButtonPair {
    int qnxMask;
    MouseButton geckoBtn;
  };
  const ButtonPair kPairs[] = {
      {SCREEN_LEFT_MOUSE_BUTTON, MouseButton::ePrimary},
      {SCREEN_RIGHT_MOUSE_BUTTON, MouseButton::eSecondary},
      {SCREEN_MIDDLE_MOUSE_BUTTON, MouseButton::eMiddle},
  };
  for (const auto& pair : kPairs) {
    const bool wasDown = (mLastPointerButtons & pair.qnxMask) != 0;
    const bool isDown = (buttons & pair.qnxMask) != 0;
    if (isDown != wasDown) {
      SynthesizeMouseEvent(aWindow, isDown ? eMouseDown : eMouseUp, pt,
                           pair.geckoBtn, geckoButtons, 1, geckoMods);
      if (aWindow->Destroyed()) {
        return;
      }
    }
  }
  mLastPointerButtons = buttons;

  if (wheelV != 0 || wheelH != 0) {
    SynthesizeWheelEvent(aWindow, pt, static_cast<double>(wheelH) * 3.0,
                         static_cast<double>(wheelV) * 3.0,
                         1 /* DOM_DELTA_LINE */, wheelH, wheelV, geckoMods);
  }
}

void QnxInputState::HandleJogEvent(nsWindow* aWindow, screen_event_t aEvent) {
  int jog[2] = {0, 0};
  if (screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_JOG_COUNT, jog) !=
          0 ||
      jog[0] == 0) {
    return;
  }
  int qnxMods = 0;
  screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_MODIFIERS, &qnxMods);
  LayoutDeviceIntPoint pt =
      mHasPointerPos
          ? mLastPointerPos
          : LayoutDeviceIntPoint(aWindow->GetBounds().width / 2,
                                 aWindow->GetBounds().height / 2);
  SynthesizeWheelEvent(aWindow, pt, 0.0, static_cast<double>(jog[0]) * 3.0,
                       1 /* DOM_DELTA_LINE */, 0, jog[0],
                       QnxModsToGecko(qnxMods));
}

void QnxInputState::SynthesizeMouseEvent(nsWindow* aWindow,
                                         EventMessage aMessage,
                                         const LayoutDeviceIntPoint& aPoint,
                                         mozilla::MouseButton aButton,
                                         int16_t aButtons,
                                         uint32_t aClickCount,
                                         Modifiers aModifiers) {
  if (!aWindow || aWindow->Destroyed()) {
    return;
  }
  WidgetMouseEvent event(true, aMessage, aWindow, WidgetMouseEvent::eReal);
  event.mRefPoint = aPoint;
  event.mButton = aButton;
  event.mButtons = aButtons;
  event.mClickCount = aClickCount;
  event.mModifiers = aModifiers;
  event.mInputSource = 1 /* MOZ_SOURCE_MOUSE */;
  event.mTimeStamp = TimeStamp::Now();
  aWindow->DispatchInputEvent(&event);
}

void QnxInputState::SynthesizeWheelEvent(nsWindow* aWindow,
                                         const LayoutDeviceIntPoint& aPoint,
                                         double aDeltaX, double aDeltaY,
                                         uint32_t aDeltaMode,
                                         int32_t aLineDeltaX,
                                         int32_t aLineDeltaY,
                                         Modifiers aModifiers) {
  if (!aWindow || aWindow->Destroyed()) {
    return;
  }
  WidgetWheelEvent event(true, eWheel, aWindow);
  event.mRefPoint = aPoint;
  event.mDeltaX = aDeltaX;
  event.mDeltaY = aDeltaY;
  event.mDeltaMode = aDeltaMode;
  event.mLineOrPageDeltaX = aLineDeltaX;
  event.mLineOrPageDeltaY = aLineDeltaY;
  event.mWheelTicksX = static_cast<double>(aLineDeltaX);
  event.mWheelTicksY = static_cast<double>(aLineDeltaY);
  event.mModifiers = aModifiers;
  event.mTimeStamp = TimeStamp::Now();
  aWindow->DispatchInputEvent(&event);
}

}  // namespace mozilla::widget
