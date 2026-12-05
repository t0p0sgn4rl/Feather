/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "QnxAppShell.h"

#include <bps/event.h>
#include <bps/navigator.h>
#include <bps/navigator_invoke.h>
#include <bps/screen.h>
#include <bps/virtualkeyboard.h>
#include <ctype.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>

#include "HeadlessScreenHelper.h"
#include "QnxScreenHelper.h"
#include "gfxPlatform.h"
#include "mozilla/Hal.h"
#include "mozilla/Services.h"
#include "mozilla/widget/ScreenManager.h"
#include "nsIAppStartup.h"
#include "nsIObserverService.h"
#include "nsServiceManagerUtils.h"
#include "nsString.h"
#include "nsThreadUtils.h"
#include "nsWindow.h"
#include "nsXULAppAPI.h"

namespace mozilla::widget {

namespace {
constexpr unsigned int kWakeupEventCode = 1;
int sSigTermPipe[2] = {-1, -1};
std::atomic<bool> sSigTermDispatched{false};

void SigTermSignalHandler(int /*aSig*/) {
  if (sSigTermPipe[1] >= 0) {
    const char b = 'T';
    ssize_t r = write(sSigTermPipe[1], &b, 1);
    (void)r;
  }
}

int SigTermIoHandler(int aFd, int /*aIoEvents*/, void* /*aData*/) {
  char buf[32];
  while (read(aFd, buf, sizeof(buf)) > 0) {
  }
  if (!sSigTermDispatched.exchange(true)) {
    NS_DispatchToMainThread(NS_NewRunnableFunction(
        "QnxAppShell::SigTermQuit", []() {
          if (nsCOMPtr<nsIAppStartup> appStartup =
                  do_GetService("@mozilla.org/toolkit/app-startup;1")) {
            appStartup->Quit(nsIAppStartup::eForceQuit, 0);
          }
        }));
  }
  return BPS_SUCCESS;
}

int HexDigitValue(char aCh) {
  if (aCh >= '0' && aCh <= '9') return aCh - '0';
  if (aCh >= 'a' && aCh <= 'f') return aCh - 'a' + 10;
  if (aCh >= 'A' && aCh <= 'F') return aCh - 'A' + 10;
  return -1;
}

bool PercentDecodePath(const nsACString& aIn, nsACString& aOut) {
  aOut.Truncate();
  const char* data = aIn.BeginReading();
  size_t len = aIn.Length();
  for (size_t i = 0; i < len; ++i) {
    char ch = data[i];
    if (ch == '%') {
      if (i + 2 >= len) {
        return false;
      }
      int hi = HexDigitValue(data[i + 1]);
      int lo = HexDigitValue(data[i + 2]);
      if (hi < 0 || lo < 0) {
        return false;
      }
      unsigned char decoded = static_cast<unsigned char>((hi << 4) | lo);
      if (decoded == 0) {
        return false;
      }
      aOut.Append(static_cast<char>(decoded));
      i += 2;
    } else {
      aOut.Append(ch);
    }
  }
  return true;
}

bool HasDotDotSegment(const nsACString& aPath) {
  const char* p = aPath.BeginReading();
  size_t len = aPath.Length();
  size_t i = 0;
  while (i < len) {
    while (i < len && p[i] == '/') {
      ++i;
    }
    size_t start = i;
    while (i < len && p[i] != '/') {
      ++i;
    }
    if (i - start == 2 && p[start] == '.' && p[start + 1] == '.') {
      return true;
    }
  }
  return false;
}

bool HasAllowedLocalExtension(const char* aPath) {
  if (!aPath) return false;
  const char* dot = strrchr(aPath, '.');
  if (!dot) return false;
  return strcasecmp(dot, ".html") == 0 || strcasecmp(dot, ".htm") == 0 ||
         strcasecmp(dot, ".txt") == 0;
}

bool IsAllowedLocalMime(const char* aMimeType) {
  if (!aMimeType || !*aMimeType || strcmp(aMimeType, "*") == 0) {
    return true;
  }
  nsAutoCString mime(aMimeType);
  int32_t semi = mime.FindChar(';');
  if (semi >= 0) {
    mime.Truncate(semi);
  }
  mime.Trim(" \t\r\n");
  return mime.LowerCaseEqualsLiteral("text/html") ||
         mime.LowerCaseEqualsLiteral("text/plain");
}

void AppendEncodedFileUri(const char* aResolvedPath, nsAString& aOutUri) {
  static const char kHex[] = "0123456789ABCDEF";
  nsAutoCString uri("file://");
  for (const unsigned char* p =
           reinterpret_cast<const unsigned char*>(aResolvedPath);
       *p; ++p) {
    unsigned char c = *p;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_' ||
        c == '.' || c == '~') {
      uri.Append(static_cast<char>(c));
    } else {
      uri.Append('%');
      uri.Append(kHex[(c >> 4) & 0xF]);
      uri.Append(kHex[c & 0xF]);
    }
  }
  CopyUTF8toUTF16(uri, aOutUri);
}
}  // namespace

QnxAppShell* QnxAppShell::sAppShell = nullptr;

QnxAppShell::QnxAppShell() { sAppShell = this; }

QnxAppShell::~QnxAppShell() {
  ShutdownNative();
  if (mHalInitialized) {
    mozilla::hal::Shutdown();
    mHalInitialized = false;
  }
  if (sAppShell == this) {
    sAppShell = nullptr;
  }
}

nsresult QnxAppShell::Init() {
  if (!mHalInitialized) {
    mozilla::hal::Init();
    mHalInitialized = true;
  }
  if (gfxPlatform::IsHeadless()) {
    mHeadless = true;
    if (XRE_IsParentProcess()) {
      ScreenManager::GetSingleton().SetHelper(
          std::make_unique<HeadlessScreenHelper>());
    }
    return nsBaseAppShell::Init();
  }

  if (XRE_IsParentProcess()) {
    if (bps_initialize() != BPS_SUCCESS) {
      fprintf(stderr, "[QNX-APPSHELL] bps_initialize() failed\n");
      return NS_ERROR_FAILURE;
    }

    mBpsChannel = bps_channel_get_active();
    mWakeupDomain = bps_register_domain();

    sSigTermDispatched.store(false);
    if (pipe(sSigTermPipe) == 0) {
      for (int i = 0; i < 2; ++i) {
        int flags = fcntl(sSigTermPipe[i], F_GETFL, 0);
        if (flags >= 0) {
          fcntl(sSigTermPipe[i], F_SETFL, flags | O_NONBLOCK);
        }
        int fdFlags = fcntl(sSigTermPipe[i], F_GETFD, 0);
        if (fdFlags >= 0) {
          fcntl(sSigTermPipe[i], F_SETFD, fdFlags | FD_CLOEXEC);
        }
      }
      if (bps_add_fd(sSigTermPipe[0], BPS_IO_INPUT, &SigTermIoHandler,
                     nullptr) == BPS_SUCCESS) {
        struct sigaction sa{};
        sa.sa_handler = &SigTermSignalHandler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = 0;
        sigaction(SIGTERM, &sa, nullptr);
      } else {
        close(sSigTermPipe[0]);
        close(sSigTermPipe[1]);
        sSigTermPipe[0] = -1;
        sSigTermPipe[1] = -1;
      }
    }

    if (screen_create_context(&mScreenCtx, SCREEN_APPLICATION_CONTEXT) != 0) {
      fprintf(stderr, "[QNX-APPSHELL] screen_create_context() failed\n");
      bps_shutdown();
      return NS_ERROR_FAILURE;
    }

    screen_request_events(mScreenCtx);
    navigator_request_events(0);
    virtualkeyboard_request_events(0);

    mScreenDomain = screen_get_domain();
    mNavigatorDomain = navigator_get_domain();
    mVkbDomain = virtualkeyboard_get_domain();

    int32_t w = 720;
    int32_t h = 720;
    float dpi = 96.0f;
    int32_t hz = 60;
    QnxScreenHelper::QueryPrimaryDisplay(mScreenCtx, &w, &h, &dpi, &hz);
    mSquareDisplay = (w > 0 && w == h);
    if (mSquareDisplay) {
      navigator_rotation_lock(true);
    }

    ScreenManager::GetSingleton().SetHelper(
        std::make_unique<QnxScreenHelper>(mScreenCtx));

    if (nsCOMPtr<nsIObserverService> obs =
            mozilla::services::GetObserverService()) {
      obs->AddObserver(this, "qnx-browser-ready", false);
    }

    mBpsReady = true;
    fprintf(stderr,
            "[QNX-APPSHELL] Initialized BPS+Screen chid=%d wakeupDomain=%d "
            "display=%dx%d@%dHz dpi=%.0f\n",
            mBpsChannel, mWakeupDomain, w, h, hz, dpi);
    fflush(stderr);
  }

  return nsBaseAppShell::Init();
}

void QnxAppShell::ShutdownNative() {
  mBpsReady = false;
  mBrowserReady = false;
  mPendingInvokeUris.Clear();
  mPrimaryWindow = nullptr;
  mWindows.Clear();
  if (mHeadless || !mScreenCtx) {
    return;
  }
  struct sigaction saDfl{};
  saDfl.sa_handler = SIG_DFL;
  sigemptyset(&saDfl.sa_mask);
  sigaction(SIGTERM, &saDfl, nullptr);
  if (sSigTermPipe[0] >= 0) {
    bps_remove_fd(sSigTermPipe[0]);
    close(sSigTermPipe[0]);
    sSigTermPipe[0] = -1;
  }
  if (sSigTermPipe[1] >= 0) {
    close(sSigTermPipe[1]);
    sSigTermPipe[1] = -1;
  }
  virtualkeyboard_stop_events(0);
  navigator_stop_events(0);
  screen_stop_events(mScreenCtx);
  screen_destroy_context(mScreenCtx);
  mScreenCtx = nullptr;
  bps_shutdown();
}

NS_IMETHODIMP QnxAppShell::Observe(nsISupports* aSubject, const char* aTopic,
                                   const char16_t* aData) {
  if (aTopic && !strcmp(aTopic, NS_XPCOM_SHUTDOWN_OBSERVER_ID)) {
    mBpsReady = false;
    mBrowserReady = false;
    mPendingInvokeUris.Clear();
    if (nsCOMPtr<nsIObserverService> obs =
            mozilla::services::GetObserverService()) {
      obs->RemoveObserver(this, "qnx-browser-ready");
    }
  } else if (aTopic && !strcmp(aTopic, "qnx-browser-ready")) {
    mBrowserReady = true;
    if (!mPendingInvokeUris.IsEmpty()) {
      nsTArray<nsString> pending = std::move(mPendingInvokeUris);
      if (nsCOMPtr<nsIObserverService> obs =
              mozilla::services::GetObserverService()) {
        for (const nsString& uri : pending) {
          obs->NotifyObservers(nullptr, "qnx-navigator-invoke", uri.get());
        }
      }
    }
    return NS_OK;
  }
  return nsBaseAppShell::Observe(aSubject, aTopic, aData);
}

void QnxAppShell::ScheduleNativeEventCallback() {
  if (mHeadless || !mBpsReady || mBpsChannel < 0 || mWakeupDomain < 0) {
    return;
  }
  bps_event_t* ev = nullptr;
  if (bps_event_create(&ev, static_cast<unsigned int>(mWakeupDomain),
                       kWakeupEventCode, nullptr, nullptr) == BPS_SUCCESS &&
      ev) {
    if (bps_channel_push_event(mBpsChannel, ev) != BPS_SUCCESS) {
      bps_event_destroy(ev);
    }
  }
}

bool QnxAppShell::ProcessNextNativeEvent(bool aMayWait) {
  if (mHeadless || !mBpsReady) {
    return false;
  }

  bps_event_t* ev = nullptr;
  int rc = bps_get_event(&ev, aMayWait ? -1 : 0);
  if (rc != BPS_SUCCESS || !ev) {
    return false;
  }

  const int domain = bps_event_get_domain(ev);
  if (domain == mWakeupDomain) {
    NativeEventCallback();
  } else if (domain == mScreenDomain) {
    HandleScreenEvent(screen_event_get_event(ev));
  } else if (domain == mNavigatorDomain) {
    HandleNavigatorEvent(ev);
  } else if (domain == mVkbDomain) {
    HandleVirtualKeyboardEvent(ev);
  }
  return true;
}

void QnxAppShell::RegisterWindow(nsWindow* aWindow) {
  if (aWindow && !mWindows.Contains(aWindow)) {
    mWindows.AppendElement(aWindow);
  }
}

void QnxAppShell::UnregisterWindow(nsWindow* aWindow) {
  if (mPrimaryWindow == aWindow) {
    mPrimaryWindow = nullptr;
  }
  mWindows.RemoveElement(aWindow);
}

bool QnxAppShell::ClaimPrimaryWindow(nsWindow* aWindow) {
  if (!aWindow || (mPrimaryWindow && mPrimaryWindow != aWindow)) {
    return false;
  }
  mPrimaryWindow = aWindow;
  return true;
}

void QnxAppShell::ReleasePrimaryWindow(nsWindow* aWindow) {
  if (mPrimaryWindow == aWindow) {
    mPrimaryWindow = nullptr;
  }
}

nsWindow* QnxAppShell::FindWindow(screen_window_t aHandle) const {
  if (aHandle) {
    for (nsWindow* win : mWindows) {
      if (win->GetScreenWindow() == aHandle) {
        return win;
      }
    }
  }
  return GetTopLevelWindow();
}

nsWindow* QnxAppShell::GetTopLevelWindow() const {
  if (mPrimaryWindow) {
    return mPrimaryWindow;
  }
  for (size_t i = mWindows.Length(); i > 0; --i) {
    nsWindow* win = mWindows[i - 1];
    if (win->IsTopLevel()) {
      return win;
    }
  }
  return mWindows.IsEmpty() ? nullptr : mWindows.LastElement();
}

void QnxAppShell::HandleScreenEvent(screen_event_t aEvent) {
  if (!aEvent) {
    return;
  }
  void* winPtr = nullptr;
  screen_get_event_property_pv(aEvent, SCREEN_PROPERTY_WINDOW, &winPtr);
  RefPtr<nsWindow> target =
      FindWindow(reinterpret_cast<screen_window_t>(winPtr));
  if (target) {
    target->OnScreenEvent(aEvent);
  }
}

/* static */
bool QnxAppShell::SanitizeLocalFileInvokeUri(const char* aRaw,
                                             const char* aMimeType,
                                             nsAString& aOutUri) {
  aOutUri.Truncate();
  if (!aRaw || !IsAllowedLocalMime(aMimeType)) {
    return false;
  }
  nsAutoCString raw(aRaw);
  raw.Trim(" \t\r\n");
  if (!StringBeginsWith(raw, "file://"_ns,
                        nsCaseInsensitiveCStringComparator)) {
    return false;
  }
  nsAutoCString afterScheme(Substring(raw, 7));
  if (StringBeginsWith(afterScheme, "localhost/"_ns,
                       nsCaseInsensitiveCStringComparator)) {
    afterScheme.Cut(0, 9);
  }
  int32_t qPos = afterScheme.FindChar('?');
  if (qPos >= 0) {
    afterScheme.Truncate(qPos);
  }
  int32_t hPos = afterScheme.FindChar('#');
  if (hPos >= 0) {
    afterScheme.Truncate(hPos);
  }
  nsAutoCString decoded;
  if (!PercentDecodePath(afterScheme, decoded) || decoded.IsEmpty() ||
      decoded[0] != '/' || HasDotDotSegment(decoded)) {
    return false;
  }
  char resolved[PATH_MAX];
  if (!realpath(decoded.get(), resolved)) {
    return false;
  }
  static constexpr const char kAllowedPrefix[] = "/accounts/1000/shared/";
  if (strncmp(resolved, kAllowedPrefix, sizeof(kAllowedPrefix) - 1) != 0) {
    return false;
  }
  struct stat st;
  if (stat(resolved, &st) != 0 || !S_ISREG(st.st_mode)) {
    return false;
  }
  if (!HasAllowedLocalExtension(resolved)) {
    return false;
  }
  AppendEncodedFileUri(resolved, aOutUri);
  return true;
}

/* static */
bool QnxAppShell::SanitizeExternalInvokeUri(const char* aRaw,
                                            const char* aMimeType,
                                            nsAString& aOutUri) {
  aOutUri.Truncate();
  if (!aRaw) {
    return false;
  }
  nsAutoCString trimmed(aRaw);
  trimmed.Trim(" \t\r\n");
  if (trimmed.IsEmpty() || trimmed.Length() > 4096) {
    return false;
  }
  for (size_t i = 0; i < trimmed.Length(); ++i) {
    unsigned char ch = static_cast<unsigned char>(trimmed[i]);
    if (ch < 0x20 || ch == 0x7F) {
      return false;
    }
  }
  if (StringBeginsWith(trimmed, "file://"_ns,
                       nsCaseInsensitiveCStringComparator)) {
    return SanitizeLocalFileInvokeUri(trimmed.get(), aMimeType, aOutUri);
  }
  if (!StringBeginsWith(trimmed, "http://"_ns,
                        nsCaseInsensitiveCStringComparator) &&
      !StringBeginsWith(trimmed, "https://"_ns,
                        nsCaseInsensitiveCStringComparator)) {
    return false;
  }
  CopyUTF8toUTF16(trimmed, aOutUri);
  return true;
}

void QnxAppShell::DispatchOrQueueInvokeUri(const char* aRawUri,
                                           const char* aMimeType) {
  nsAutoString safeUri;
  if (!SanitizeExternalInvokeUri(aRawUri, aMimeType, safeUri)) {
    return;
  }
  if (!mBrowserReady) {
    mPendingInvokeUris.AppendElement(safeUri);
    return;
  }
  if (nsCOMPtr<nsIObserverService> obs =
          mozilla::services::GetObserverService()) {
    obs->NotifyObservers(nullptr, "qnx-navigator-invoke", safeUri.get());
  }
}

void QnxAppShell::HandleNavigatorEvent(bps_event_t* aEvent) {
  if (!aEvent) {
    return;
  }
  const unsigned int code = bps_event_get_code(aEvent);
  switch (code) {
    case NAVIGATOR_WINDOW_STATE: {
      navigator_window_state_t state =
          navigator_event_get_window_state(aEvent);
      const char16_t* label = u"unknown";
      if (state == NAVIGATOR_WINDOW_FULLSCREEN) {
        label = u"fullscreen";
      } else if (state == NAVIGATOR_WINDOW_THUMBNAIL) {
        label = u"thumbnail";
      } else if (state == NAVIGATOR_WINDOW_INVISIBLE) {
        label = u"invisible";
      }
      AutoTArray<RefPtr<nsWindow>, 4> windows;
      for (nsWindow* win : mWindows) {
        windows.AppendElement(win);
      }
      for (const RefPtr<nsWindow>& win : windows) {
        if (win && win->IsTopLevel()) {
          win->OnNavigatorWindowState(state);
        }
      }
      if (nsCOMPtr<nsIObserverService> obs =
              mozilla::services::GetObserverService()) {
        obs->NotifyObservers(nullptr, "qnx-window-state", label);
      }
      break;
    }
    case NAVIGATOR_WINDOW_ACTIVE:
      if (RefPtr<nsWindow> win = GetTopLevelWindow()) {
        win->OnNavigatorActiveChanged(true);
      }
      break;
    case NAVIGATOR_WINDOW_INACTIVE:
      if (RefPtr<nsWindow> win = GetTopLevelWindow()) {
        win->OnNavigatorActiveChanged(false);
      }
      break;
    case NAVIGATOR_EXIT: {
      NS_DispatchToMainThread(NS_NewRunnableFunction(
          "QnxAppShell::NavigatorExit", []() {
            if (nsCOMPtr<nsIAppStartup> appStartup =
                    do_GetService("@mozilla.org/toolkit/app-startup;1")) {
              appStartup->Quit(nsIAppStartup::eAttemptQuit, 0);
            }
          }));
      break;
    }
    case NAVIGATOR_SWIPE_DOWN:
      if (nsCOMPtr<nsIObserverService> obs =
              mozilla::services::GetObserverService()) {
        obs->NotifyObservers(nullptr, "qnx-navigator-swipe-down", nullptr);
      }
      break;
    case NAVIGATOR_BACK:
      if (nsCOMPtr<nsIObserverService> obs =
              mozilla::services::GetObserverService()) {
        obs->NotifyObservers(nullptr, "qnx-navigator-back", nullptr);
      }
      break;
    case NAVIGATOR_INVOKE: {
      const char* data = navigator_event_get_data(aEvent);
      DispatchOrQueueInvokeUri(data);
      break;
    }
    case NAVIGATOR_INVOKE_TARGET: {
      const navigator_invoke_invocation_t* inv =
          navigator_invoke_event_get_invocation(aEvent);
      const char* mimeType =
          inv ? navigator_invoke_invocation_get_type(inv) : nullptr;
      const char* uri =
          inv ? navigator_invoke_invocation_get_uri(inv) : nullptr;
      if (uri && *uri) {
        DispatchOrQueueInvokeUri(uri, mimeType);
      } else if (inv) {
        int dataLen = navigator_invoke_invocation_get_data_length(inv);
        const void* rawData = navigator_invoke_invocation_get_data(inv);
        if (rawData && dataLen > 0 && dataLen <= 4096) {
          nsAutoCString dataUri(static_cast<const char*>(rawData), dataLen);
          DispatchOrQueueInvokeUri(dataUri.get(), mimeType);
        }
      }
      break;
    }
    case NAVIGATOR_ORIENTATION_CHECK:
      navigator_orientation_check_response(aEvent, !mSquareDisplay);
      break;
    case NAVIGATOR_LOW_MEMORY:
      if (nsCOMPtr<nsIObserverService> obs =
              mozilla::services::GetObserverService()) {
        obs->NotifyObservers(nullptr, "memory-pressure", u"low-memory");
      }
      break;
    default:
      break;
  }
}

void QnxAppShell::HandleVirtualKeyboardEvent(bps_event_t* aEvent) {
  if (!aEvent) {
    return;
  }
  const unsigned int code = bps_event_get_code(aEvent);
  int height = 0;
  if (code == VIRTUALKEYBOARD_EVENT_INFO) {
    height = virtualkeyboard_event_get_height(aEvent);
    if (height <= 0 &&
        (virtualkeyboard_get_height(&height) != BPS_SUCCESS || height < 0)) {
      height = 0;
    }
  } else if (code == VIRTUALKEYBOARD_EVENT_VISIBLE) {
    if (virtualkeyboard_get_height(&height) != BPS_SUCCESS || height < 0) {
      height = 0;
    }
  }
  nsAutoString heightStr;
  if (code != VIRTUALKEYBOARD_EVENT_HIDDEN && height > 0) {
    heightStr.AppendInt(height);
  } else {
    heightStr.AssignLiteral("0");
  }
  if (nsCOMPtr<nsIObserverService> obs =
          mozilla::services::GetObserverService()) {
    obs->NotifyObservers(nullptr, "qnx-virtual-keyboard", heightStr.get());
  }
}

}  // namespace mozilla::widget
