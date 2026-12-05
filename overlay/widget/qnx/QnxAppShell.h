/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_QnxAppShell_h
#define mozilla_widget_QnxAppShell_h

#include <bps/bps.h>
#include <screen/screen.h>

#include "mozilla/Atomics.h"
#include "nsBaseAppShell.h"
#include "nsTArray.h"

namespace mozilla::widget {

class nsWindow;

class QnxAppShell final : public nsBaseAppShell {
 public:
  QnxAppShell();

  nsresult Init();

  NS_IMETHOD Observe(nsISupports* aSubject, const char* aTopic,
                     const char16_t* aData) override;

  static QnxAppShell* Get() { return sAppShell; }
  screen_context_t GetScreenContext() const { return mScreenCtx; }
  bool IsHeadless() const { return mHeadless; }

  void RegisterWindow(nsWindow* aWindow);
  void UnregisterWindow(nsWindow* aWindow);
  bool ClaimPrimaryWindow(nsWindow* aWindow);
  void ReleasePrimaryWindow(nsWindow* aWindow);
  nsWindow* GetPrimaryWindow() const { return mPrimaryWindow; }
  nsWindow* FindWindow(screen_window_t aHandle) const;
  nsWindow* GetTopLevelWindow() const;

 protected:
  ~QnxAppShell() override;

  void ScheduleNativeEventCallback() override;
  bool ProcessNextNativeEvent(bool aMayWait) override;

 private:
  void ShutdownNative();
  void HandleScreenEvent(screen_event_t aEvent);
  void HandleNavigatorEvent(bps_event_t* aEvent);
  void HandleVirtualKeyboardEvent(bps_event_t* aEvent);
  void DispatchOrQueueInvokeUri(const char* aRawUri,
                                const char* aMimeType = nullptr);
  static bool SanitizeExternalInvokeUri(const char* aRaw,
                                        const char* aMimeType,
                                        nsAString& aOutUri);
  static bool SanitizeLocalFileInvokeUri(const char* aRaw,
                                         const char* aMimeType,
                                         nsAString& aOutUri);

  static QnxAppShell* sAppShell;

  bool mHeadless = false;
  bool mHalInitialized = false;
  bool mBrowserReady = false;
  mozilla::Atomic<bool> mBpsReady{false};
  int mBpsChannel = -1;
  int mWakeupDomain = -1;
  int mScreenDomain = -1;
  int mNavigatorDomain = -1;
  int mVkbDomain = -1;
  bool mSquareDisplay = false;
  screen_context_t mScreenCtx = nullptr;
  nsWindow* mPrimaryWindow = nullptr;
  nsTArray<nsWindow*> mWindows;
  nsTArray<nsString> mPendingInvokeUris;
};

}  // namespace mozilla::widget

#endif  // mozilla_widget_QnxAppShell_h
