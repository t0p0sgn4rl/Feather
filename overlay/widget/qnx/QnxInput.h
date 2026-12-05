/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_qnx_QnxInput_h
#define mozilla_widget_qnx_QnxInput_h

#include <screen/screen.h>

#include "Units.h"
#include "mozilla/EventForwards.h"
#include "mozilla/TextEventDispatcherListener.h"
#include "nsTArray.h"

namespace mozilla::widget {

class nsWindow;

class QnxTextEventDispatcherListener final
    : public TextEventDispatcherListener {
 public:
  NS_DECL_ISUPPORTS

  NS_IMETHOD NotifyIME(TextEventDispatcher* aTextEventDispatcher,
                       const IMENotification& aNotification) override;
  NS_IMETHOD_(IMENotificationRequests) GetIMENotificationRequests() override;
  NS_IMETHOD_(void)
  OnRemovedFrom(TextEventDispatcher* aTextEventDispatcher) override;
  NS_IMETHOD_(void)
  WillDispatchKeyboardEvent(TextEventDispatcher* aTextEventDispatcher,
                            WidgetKeyboardEvent& aKeyboardEvent,
                            uint32_t aIndexOfKeypress, void* aData) override;

 private:
  ~QnxTextEventDispatcherListener() = default;
};

class QnxInputState {
 public:
  void HandleScreenEvent(nsWindow* aWindow, screen_event_t aEvent, int aEvType);
  void Reset();

 private:
  struct ActiveTouch {
    int32_t mId = -1;
    ScreenIntPoint mPoint;
    ScreenIntPoint mStartPoint;
    ScreenIntPoint mLastPoint;
    ScreenSize mRadius;
    float mForce = 1.0f;
    bool mMovedBeyondTap = false;
  };

  void HandleKeyboardEvent(nsWindow* aWindow, screen_event_t aEvent);
  void HandleTouchEvent(nsWindow* aWindow, screen_event_t aEvent, int aEvType);
  void HandlePointerEvent(nsWindow* aWindow, screen_event_t aEvent);
  void HandleJogEvent(nsWindow* aWindow, screen_event_t aEvent);

  void SynthesizeMouseEvent(nsWindow* aWindow, EventMessage aMessage,
                            const LayoutDeviceIntPoint& aPoint,
                            mozilla::MouseButton aButton, int16_t aButtons,
                            uint32_t aClickCount, Modifiers aModifiers);
  void SynthesizeWheelEvent(nsWindow* aWindow,
                            const LayoutDeviceIntPoint& aPoint,
                            double aDeltaX, double aDeltaY,
                            uint32_t aDeltaMode, int32_t aLineDeltaX,
                            int32_t aLineDeltaY, Modifiers aModifiers);

  nsTArray<ActiveTouch> mActiveTouches;
  LayoutDeviceIntPoint mLastPointerPos{0, 0};
  int mLastPointerButtons = 0;
  bool mHasPointerPos = false;
  bool mMultiTouchUsed = false;
};

}  // namespace mozilla::widget

#endif  // mozilla_widget_qnx_QnxInput_h
