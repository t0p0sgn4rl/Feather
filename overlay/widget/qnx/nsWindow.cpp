/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "nsWindow.h"

#include <bps/virtualkeyboard.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "QnxAppShell.h"
#include "QnxDirectSwgl.h"
#include "QnxScreenHelper.h"
#include "gfxPlatform.h"
#include "mozilla/CheckedInt.h"
#include "mozilla/ClearOnShutdown.h"
#include "mozilla/gfx/2D.h"
#include "mozilla/widget/CompositorWidget.h"
#include "mozilla/widget/HeadlessWidgetTypes.h"
#include "mozilla/widget/PlatformWidgetTypes.h"
#include "mozilla/widget/Screen.h"
#include "nsIAppStartup.h"
#include "nsIScreen.h"
#include "nsServiceManagerUtils.h"
#include "nsThreadUtils.h"
#include "prenv.h"

already_AddRefed<nsIWidget> nsIWidget::CreateTopLevelWindow() {
  if (gfxPlatform::IsHeadless()) {
    return nsIWidget::CreateHeadlessWidget();
  }
  nsCOMPtr<nsIWidget> window = new mozilla::widget::nsWindow();
  return window.forget();
}

already_AddRefed<nsIWidget> nsIWidget::CreateChildWindow() {
  if (gfxPlatform::IsHeadless()) {
    return nsIWidget::CreateHeadlessWidget();
  }
  nsCOMPtr<nsIWidget> window = new mozilla::widget::nsWindow();
  return window.forget();
}

namespace mozilla::widget {

StaticAutoPtr<nsTArray<nsWindow*>> nsWindow::sActiveWindows;

already_AddRefed<nsWindow> nsWindow::GetActiveWindow() {
  if (!sActiveWindows || sActiveWindows->IsEmpty()) {
    return nullptr;
  }
  RefPtr<nsWindow> widget = sActiveWindows->LastElement();
  return widget.forget();
}

nsWindow::nsWindow() {
  mWidgetType = WidgetType::Native;
  if (!sActiveWindows) {
    sActiveWindows = new nsTArray<nsWindow*>();
    ClearOnShutdown(&sActiveWindows);
  }
}

nsWindow::~nsWindow() { Destroy(); }

const char* nsWindow::WindowRoleName(WindowRole aRole) {
  switch (aRole) {
    case WindowRole::PrimaryBrowser:
      return "primary";
    case WindowRole::SecondaryTopLevel:
      return "secondary_toplevel";
    case WindowRole::Popup:
      return "popup";
    case WindowRole::Auxiliary:
      return "auxiliary";
  }
  return "unknown";
}

bool nsWindow::IsDirectSwglEligible() const {
  return QnxDirectSwglEnabled() && mWindowRole == WindowRole::PrimaryBrowser;
}

void* nsWindow::GetNativeData(uint32_t aDataType) {
  if (aDataType == NS_NATIVE_WINDOW && mScreenSurface) {
    return mScreenSurface->GetWindow();
  }
  return nullptr;
}

nsresult nsWindow::Create(nsIWidget* aParent, const LayoutDeviceIntRect& aRect,
                          const widget::InitData& aInitData) {
  BaseCreate(aParent, aInitData);
  mBounds = aRect;
  mRestoreBounds = aRect;
  mAlwaysOnTop = aInitData.mAlwaysOnTop;
  mParentWindow = static_cast<nsWindow*>(aParent);

  QnxAppShell* appShell = QnxAppShell::Get();
  if (mWindowType == WindowType::Popup) {
    mWindowRole = WindowRole::Popup;
  } else if (mWindowType == WindowType::TopLevel && !aParent && appShell &&
             appShell->ClaimPrimaryWindow(this)) {
    mWindowRole = WindowRole::PrimaryBrowser;
  } else if (IsTopLevel()) {
    mWindowRole = WindowRole::SecondaryTopLevel;
  } else {
    mWindowRole = WindowRole::Auxiliary;
  }

  if (IsTopLevel()) {
    int32_t l = 0, t = 0, w = 720, h = 720;
    if (nsCOMPtr<nsIScreen> screen = GetWidgetScreen()) {
      if (NS_FAILED(screen->GetRect(&l, &t, &w, &h)) || w <= 0 || h <= 0) {
        w = 720;
        h = 720;
      }
    }
    if (mWindowType == WindowType::TopLevel || mBounds.width <= 0 ||
        mBounds.height <= 0 || mBounds.width > w || mBounds.height > h) {
      mBounds.SizeTo(w, h);
      mRestoreBounds = mBounds;
    }
  }

  screen_context_t ctx = appShell ? appShell->GetScreenContext() : nullptr;
  if (ctx && IsTopLevel()) {
    const bool isPrimary = (mWindowRole == WindowRole::PrimaryBrowser);
    bool createAsChild = false;
    const char* parentGroup = nullptr;
    if (!isPrimary) {
      if (nsWindow* primaryWin = appShell->GetPrimaryWindow()) {
        std::shared_ptr<QnxScreenSurface> primarySurf;
        {
          MutexAutoLock lock(primaryWin->mSwglMutex);
          primarySurf = primaryWin->mScreenSurface;
        }
        if (primarySurf && primarySurf->GetGroupName() &&
            *primarySurf->GetGroupName()) {
          createAsChild = true;
          parentGroup = primarySurf->GetGroupName();
        }
      }
    }
    auto surface = std::make_shared<QnxScreenSurface>();
    if (surface->Create(ctx, mBounds.x, mBounds.y, mBounds.width,
                        mBounds.height, createAsChild, parentGroup,
                        isPrimary && QnxDirectSwglEnabled(), isPrimary,
                        this)) {
      mBounds.SizeTo(surface->GetWidth(), surface->GetHeight());
      mRestoreBounds = mBounds;
      {
        MutexAutoLock lock(mSwglMutex);
        mScreenSurface = std::move(surface);
      }
      appShell->RegisterWindow(this);
    }
  }

  return NS_OK;
}

void nsWindow::Destroy() {
  std::shared_ptr<QnxScreenSurface> surfForMark;
  {
    MutexAutoLock lock(mSwglMutex);
    if (mLifecycleState != WindowLifecycleState::Active) {
      return;
    }
    mLifecycleState = WindowLifecycleState::Destroying;
    ++mLifecycleGen;
    mDestroyed = true;
    surfForMark = mScreenSurface;
  }

  if (surfForMark) {
    surfForMark->MarkDestroying();
  }

  if (QnxAppShell* appShell = QnxAppShell::Get()) {
    appShell->ReleasePrimaryWindow(this);
    appShell->UnregisterWindow(this);
  }

  if (sActiveWindows) {
    int32_t index = sActiveWindows->IndexOf(this);
    if (index != -1) {
      RefPtr<nsWindow> activeWindow = GetActiveWindow();
      sActiveWindows->RemoveElementAt(index);
      RefPtr<nsWindow> prevActive = GetActiveWindow();
      if (this == activeWindow && prevActive && prevActive->mWidgetListener) {
        prevActive->mWidgetListener->WindowActivated();
      }
    }
  }

  // Tear down Gecko compositor and RenderCompositorSWGL BEFORE destroying the
  // QNX Screen surface so any active DrawTarget/lease is cancelled cleanly.
  nsIWidget::OnDestroy();
  nsIWidget::Destroy();

  std::shared_ptr<QnxScreenSurface> surfaceToDestroy;
  std::shared_ptr<QnxScreenSurface> orphanSurf;
  uint64_t orphanToken = 0;
  {
    MutexAutoLock lock(mSwglMutex);
    mLifecycleState = WindowLifecycleState::Destroyed;
    surfaceToDestroy = std::move(mScreenSurface);
    if (mActiveDirectFrame.active) {
      orphanSurf = std::move(mActiveDirectFrame.surface);
      orphanToken = mActiveDirectFrame.lease.leaseToken;
      mActiveDirectFrame = ActiveDirectFrame{};
    }
    mSwglBuffer.Clear();
    mSwglBufferSize = gfx::IntSize(0, 0);
  }

  if (orphanSurf) {
    orphanSurf->CancelDirectBackbuffer(orphanToken, "destroy_orphan_safety");
  }
  if (surfaceToDestroy) {
    surfaceToDestroy->Destroy();
  }
}

void nsWindow::GetCompositorWidgetInitData(
    mozilla::widget::CompositorWidgetInitData* aInitData) {
  *aInitData =
      mozilla::widget::HeadlessCompositorWidgetInitData(GetClientSize());
}

void nsWindow::RaiseWindow() {
  RefPtr<nsWindow> activeWindow = GetActiveWindow();
  if (activeWindow == this) {
    return;
  }
  if (activeWindow && activeWindow->mWidgetListener) {
    activeWindow->mWidgetListener->WindowDeactivated();
  }
  int32_t index = sActiveWindows->IndexOf(this);
  if (index != -1) {
    sActiveWindows->RemoveElementAt(index);
  }
  sActiveWindows->AppendElement(this);
  if (mWidgetListener) {
    mWidgetListener->WindowActivated();
  }
}

void nsWindow::Show(bool aState) {
  mVisible = aState;
  if (mScreenSurface) {
    mScreenSurface->SetVisible(aState);
  }
  if (aState && (!mAlwaysOnTop || mPiPType == PiPType::DocumentPiP) &&
      IsTopLevel()) {
    RaiseWindow();
  }
  ApplySizeModeSideEffects();
  if (aState) {
    ForceFullRepaint();
  }
}

bool nsWindow::IsVisible() const { return mVisible; }

void nsWindow::Enable(bool aState) { mEnabled = aState; }

bool nsWindow::IsEnabled() const { return mEnabled; }

void nsWindow::SetFocus(Raise aRaise, mozilla::dom::CallerType aCallerType) {
  if (aRaise == Raise::Yes) {
    nsWindow* topLevel = static_cast<nsWindow*>(GetTopLevelWidget());
    if (topLevel && topLevel->IsVisible()) {
      topLevel->RaiseWindow();
    }
  }
}

void nsWindow::Move(const DesktopPoint& aPoint) {
  auto topLeft =
      LayoutDeviceIntPoint::Round(aPoint * GetDesktopToDeviceScale());
  if (IsTopLevel()) {
    SetSizeMode(nsSizeMode_Normal);
  }
  MoveInternal(topLeft.x, topLeft.y);
}

void nsWindow::MoveInternal(int32_t aX, int32_t aY) {
  if (mBounds.IsEqualXY(aX, aY) && mWindowType != WindowType::Popup) {
    return;
  }
  mBounds.MoveTo(aX, aY);
  if (mScreenSurface && mWindowType == WindowType::Popup) {
    mScreenSurface->SetPosition(aX, aY);
  }
  NotifyWindowMoved(mBounds.TopLeft());
}

void nsWindow::Resize(const DesktopSize& aSize, bool aRepaint) {
  ResizeInternal(NSToIntRound(aSize.width), NSToIntRound(aSize.height),
                 aRepaint);
}

void nsWindow::Resize(const DesktopRect& aRect, bool aRepaint) {
  auto tl =
      LayoutDeviceIntPoint::Round(aRect.TopLeft() * GetDesktopToDeviceScale());
  MoveInternal(tl.x, tl.y);
  Resize(aRect.Size(), aRepaint);
}

void nsWindow::ResizeInternal(int32_t aWidth, int32_t aHeight, bool aRepaint) {
  ConstrainSize(&aWidth, &aHeight);
  if (IsTopLevel()) {
    if (nsCOMPtr<nsIScreen> screen = GetWidgetScreen()) {
      int32_t l = 0, t = 0, sw = 0, sh = 0;
      if (NS_SUCCEEDED(screen->GetRect(&l, &t, &sw, &sh)) && sw > 0 &&
          sh > 0) {
        if (mWindowType == WindowType::TopLevel) {
          aWidth = sw;
          aHeight = sh;
        } else {
          aWidth = std::min(aWidth, sw);
          aHeight = std::min(aHeight, sh);
        }
      }
    }
  }
  mBounds.SizeTo(LayoutDeviceIntSize(aWidth, aHeight));

  if (mScreenSurface) {
    mScreenSurface->Resize(mBounds.Width(), mBounds.Height());
  }
  if (mCompositorWidgetDelegate) {
    mCompositorWidgetDelegate->NotifyClientSizeChanged(mBounds.Size());
  }
  if (mWidgetListener) {
    mWidgetListener->WindowResized(this, mBounds.Size());
  }
  if (mAttachedWidgetListener) {
    mAttachedWidgetListener->WindowResized(this, mBounds.Size());
  }
  if (aRepaint && mVisible) {
    ForceFullRepaint();
  }
}

void nsWindow::SetSizeMode(nsSizeMode aMode) {
  if (aMode == mSizeMode) {
    return;
  }
  if (aMode == nsSizeMode_Normal && mSizeMode == nsSizeMode_Fullscreen) {
    MakeFullScreen(false);
    return;
  }
  mSizeMode = aMode;
  ApplySizeModeSideEffects();
}

void nsWindow::ApplySizeModeSideEffects() {
  if (!mVisible || mEffectiveSizeMode == mSizeMode) {
    return;
  }
  if (mEffectiveSizeMode == nsSizeMode_Normal) {
    mRestoreBounds = mBounds;
  }
  switch (mSizeMode) {
    case nsSizeMode_Normal:
      MoveInternal(mRestoreBounds.X(), mRestoreBounds.Y());
      ResizeInternal(mRestoreBounds.Width(), mRestoreBounds.Height(), false);
      break;
    case nsSizeMode_Minimized:
      break;
    case nsSizeMode_Maximized:
      if (nsCOMPtr<nsIScreen> screen = GetWidgetScreen()) {
        int32_t left = 0, top = 0, width = 0, height = 0;
        if (NS_SUCCEEDED(
                screen->GetRectDisplayPix(&left, &top, &width, &height))) {
          MoveInternal(0, 0);
          ResizeInternal(width, height, true);
        }
      }
      break;
    case nsSizeMode_Fullscreen:
      nsIWidget::InfallibleMakeFullScreen(true);
      break;
    default:
      break;
  }
  mEffectiveSizeMode = mSizeMode;
  if (mWidgetListener) {
    mWidgetListener->SizeModeChanged(mSizeMode);
  }
}

nsresult nsWindow::MakeFullScreen(bool aFullScreen) {
  if (aFullScreen) {
    if (mSizeMode != nsSizeMode_Fullscreen) {
      mLastSizeMode = mSizeMode;
    }
    mSizeMode = nsSizeMode_Fullscreen;
  } else {
    mSizeMode = mLastSizeMode;
  }
  if (mWidgetListener) {
    mWidgetListener->SizeModeChanged(mSizeMode);
  }
  RefPtr<nsWindow> self(this);
  NS_DispatchToCurrentThread(
      NS_NewRunnableFunction("nsWindow::MakeFullScreen", [self, aFullScreen]() {
        self->InfallibleMakeFullScreen(aFullScreen);
      }));
  return NS_OK;
}

void nsWindow::Invalidate(const LayoutDeviceIntRect& aRect) {
  if (mWidgetListener && mVisible && !mSuspended) {
    mWidgetListener->PaintWindow(this);
  }
}

nsresult nsWindow::SetTitle(const nsAString& title) { return NS_OK; }

LayoutDeviceIntPoint nsWindow::WidgetToScreenOffset() {
  if (mWindowType == WindowType::Popup) {
    return mBounds.TopLeft();
  }
  return GetTopLevelWidget()->GetBounds().TopLeft();
}

WindowRenderer* nsWindow::GetWindowRenderer() {
  return nsIWidget::GetWindowRenderer();
}

void nsWindow::SetCompositorWidgetDelegate(
    CompositorWidgetDelegate* aDelegate) {
  mCompositorWidgetDelegate = aDelegate;
}

already_AddRefed<gfx::DrawTarget> nsWindow::StartRemoteDrawing() {
  return StartRemoteDrawingInRegion(LayoutDeviceIntRegion());
}

already_AddRefed<gfx::DrawTarget> nsWindow::StartRemoteDrawingInRegion(
    const LayoutDeviceIntRegion& aInvalidRegion) {
  gfx::IntSize size = GetClientSize().ToUnknownSize();
  if (size.width <= 0 || size.height <= 0) {
    return nullptr;
  }

  if (IsDirectSwglEligible()) {
    std::shared_ptr<QnxScreenSurface> surf;
    uint64_t snapGen = 0;
    bool useDirect = false;
    {
      MutexAutoLock lock(mSwglMutex);
      if (mLifecycleState == WindowLifecycleState::Active &&
          !mDirectStickyFallback && !mActiveDirectFrame.active &&
          mScreenSurface) {
        surf = mScreenSurface;
        snapGen = mLifecycleGen;
        useDirect = true;
      }
    }
    if (useDirect && surf) {
      QnxScreenSurface::DirectBackbufferLease lease;
      const auto acqStatus = surf->AcquireDirectBackbuffer(
          size.width, size.height, &lease, snapGen);
      if (acqStatus == QnxScreenSurface::AcquireStatus::Ok) {
        RefPtr<gfx::DrawTarget> dt = gfx::Factory::CreateDrawTargetForData(
            gfx::BackendType::SKIA, static_cast<uint8_t*>(lease.ptr), size,
            lease.stride, gfx::SurfaceFormat::B8G8R8X8);
        if (!dt) {
          surf->CancelDirectBackbuffer(lease.leaseToken, "dt_create_failed");
          return nullptr;
        }
        bool published = false;
        {
          MutexAutoLock lock(mSwglMutex);
          if (mLifecycleState == WindowLifecycleState::Active &&
              mLifecycleGen == snapGen && mScreenSurface == surf &&
              !mDirectStickyFallback && !mActiveDirectFrame.active) {
            mActiveDirectFrame.active = true;
            mActiveDirectFrame.surface = surf;
            mActiveDirectFrame.lease = lease;
            mActiveDirectFrame.drawTarget = dt.get();
            mActiveDirectFrame.lifecycleGen = snapGen;
            published = true;
          }
        }
        if (!published) {
          dt = nullptr;
          surf->CancelDirectBackbuffer(lease.leaseToken,
                                       "acquire_obsolete_on_publish");
          return nullptr;
        }
        return dt.forget();
      }
      if (acqStatus == QnxScreenSurface::AcquireStatus::Unavailable) {
        return nullptr;
      }
      // Hard Screen error at a clean frame boundary: switch to sticky fallback.
      {
        MutexAutoLock lock(mSwglMutex);
        if (mLifecycleState != WindowLifecycleState::Active) {
          return nullptr;
        }
        mDirectStickyFallback = true;
      }
    }
  }

  MutexAutoLock lock(mSwglMutex);
  if (mLifecycleState != WindowLifecycleState::Active) {
    return nullptr;
  }
  CheckedInt<size_t> stride = CheckedInt<size_t>(size.width) * 4;
  CheckedInt<size_t> bytes = stride * size.height;
  if (!stride.isValid() || !bytes.isValid()) {
    return nullptr;
  }
  if (mSwglBufferSize != size || mSwglBuffer.Length() != bytes.value()) {
    mSwglBuffer.SetLength(bytes.value());
    memset(mSwglBuffer.Elements(), 0xFF, bytes.value());
    mSwglBufferSize = size;
  }
  return gfx::Factory::CreateDrawTargetForData(
      gfx::BackendType::SKIA, mSwglBuffer.Elements(), size,
      static_cast<int32_t>(stride.value()), gfx::SurfaceFormat::B8G8R8A8);
}

void nsWindow::EndRemoteDrawingInRegion(
    gfx::DrawTarget* aDrawTarget, const LayoutDeviceIntRegion& aInvalidRegion) {
  ActiveDirectFrame frame;
  bool windowStillActive = false;
  int32_t directDirtyArr[4] = {0, 0, 0, 0};

  {
    MutexAutoLock lock(mSwglMutex);
    if (mActiveDirectFrame.active) {
      if (aDrawTarget && mActiveDirectFrame.drawTarget != aDrawTarget) {
        return;
      }
      frame = std::move(mActiveDirectFrame);
      mActiveDirectFrame = ActiveDirectFrame{};
      windowStillActive = (mLifecycleState == WindowLifecycleState::Active);

      LayoutDeviceIntRect dirty = aInvalidRegion.GetBounds();
      if (dirty.IsEmpty()) {
        dirty = LayoutDeviceIntRect(0, 0, frame.lease.width,
                                    frame.lease.height);
      }
      directDirtyArr[0] = dirty.x;
      directDirtyArr[1] = dirty.y;
      directDirtyArr[2] = dirty.width;
      directDirtyArr[3] = dirty.height;
    }
  }

  if (frame.active) {
    if (frame.surface) {
      if (!windowStillActive) {
        frame.surface->CancelDirectBackbuffer(frame.lease.leaseToken,
                                              "end_window_destroying");
        return;
      }

      const auto postSt = frame.surface->PostDirectBackbuffer(
          frame.lease.leaseToken, directDirtyArr);
      if (postSt == QnxScreenSurface::PostStatus::ScreenError) {
        MutexAutoLock lock(mSwglMutex);
        if (mLifecycleState == WindowLifecycleState::Active) {
          mDirectStickyFallback = true;
        }
      }
    }
    return;
  }

  MutexAutoLock lock(mSwglMutex);
  if (mLifecycleState != WindowLifecycleState::Active || !mScreenSurface ||
      mSwglBuffer.IsEmpty() || mSwglBufferSize.width <= 0 ||
      mSwglBufferSize.height <= 0) {
    return;
  }

  LayoutDeviceIntRect dirty = aInvalidRegion.GetBounds();
  if (dirty.IsEmpty()) {
    dirty = LayoutDeviceIntRect(0, 0, mSwglBufferSize.width,
                                mSwglBufferSize.height);
  }
  int32_t dirtyArr[4] = {dirty.x, dirty.y, dirty.width, dirty.height};
  mScreenSurface->PresentBGRA(mSwglBuffer.Elements(), mSwglBufferSize.width,
                              mSwglBufferSize.height,
                              mSwglBufferSize.width * 4, dirtyArr);
}

void nsWindow::CleanupRemoteDrawing() {
  ActiveDirectFrame frame;
  {
    MutexAutoLock lock(mSwglMutex);
    if (mActiveDirectFrame.active) {
      frame = std::move(mActiveDirectFrame);
      mActiveDirectFrame = ActiveDirectFrame{};
    }
    mSwglBuffer.Clear();
    mSwglBufferSize = gfx::IntSize(0, 0);
  }
  if (frame.active && frame.surface) {
    frame.surface->CancelDirectBackbuffer(frame.lease.leaseToken,
                                          "cleanup_remote_drawing");
  }
}

void nsWindow::CancelRemoteDrawing(gfx::DrawTarget* aDrawTarget) {
  ActiveDirectFrame frame;
  {
    MutexAutoLock lock(mSwglMutex);
    if (!mActiveDirectFrame.active) {
      return;
    }
    if (aDrawTarget && mActiveDirectFrame.drawTarget != aDrawTarget) {
      return;
    }
    frame = std::move(mActiveDirectFrame);
    mActiveDirectFrame = ActiveDirectFrame{};
  }
  if (frame.active && frame.surface) {
    frame.surface->CancelDirectBackbuffer(frame.lease.leaseToken,
                                          "compositor_cancel");
  }
}

size_t nsWindow::GetNextBackbufferAge() const {
  if (!IsDirectSwglEligible()) {
    return 0;
  }
  std::shared_ptr<QnxScreenSurface> surf;
  {
    MutexAutoLock lock(mSwglMutex);
    if (mLifecycleState != WindowLifecycleState::Active ||
        mDirectStickyFallback || !mScreenSurface) {
      return 0;
    }
    surf = mScreenSurface;
  }
  return surf ? surf->PeekNextBackbufferAge() : 0;
}

bool nsWindow::ShouldRequestFullRender() const {
  if (!IsDirectSwglEligible()) {
    return false;
  }
  {
    MutexAutoLock lock(mSwglMutex);
    if (mLifecycleState != WindowLifecycleState::Active ||
        mDirectStickyFallback || !mScreenSurface) {
      return false;
    }
  }
  return GetNextBackbufferAge() != 1;
}

bool QnxDirectSwglEnabled() {
  static const bool sEnabled = []() -> bool {
    const char* env = PR_GetEnv("MOZ_QNX_DIRECT_SWGL");
    return env && strcmp(env, "1") == 0;
  }();
  return sEnabled;
}

size_t QnxGetNextBackbufferAge(nsIWidget* aWidget) {
  auto* win = static_cast<nsWindow*>(aWidget);
  return win ? win->GetNextBackbufferAge() : 0;
}

bool QnxShouldRequestFullRender(nsIWidget* aWidget) {
  auto* win = static_cast<nsWindow*>(aWidget);
  return win ? win->ShouldRequestFullRender() : false;
}

void QnxCancelRemoteDrawing(nsIWidget* aWidget,
                            mozilla::gfx::DrawTarget* aDrawTarget) {
  if (auto* win = static_cast<nsWindow*>(aWidget)) {
    win->CancelRemoteDrawing(aDrawTarget);
  }
}

void nsWindow::ForceFullRepaint() {
  if (mDestroyed || !mVisible || mSuspended) {
    return;
  }
  if (mWidgetListener) {
    mWidgetListener->PaintWindow(this);
  }
}

void nsWindow::OnScreenEvent(screen_event_t aEvent) {
  int evType = SCREEN_EVENT_NONE;
  if (screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_TYPE, &evType) != 0) {
    return;
  }
  if (evType == SCREEN_EVENT_CLOSE) {
    if (!mWidgetListener || !mWidgetListener->RequestWindowClose(this)) {
      if (nsCOMPtr<nsIAppStartup> appStartup =
              do_GetService("@mozilla.org/toolkit/app-startup;1")) {
        appStartup->Quit(nsIAppStartup::eAttemptQuit, 0);
      }
    }
  } else if (evType == SCREEN_EVENT_PROPERTY) {
    int propName = 0;
    if (screen_get_event_property_iv(aEvent, SCREEN_PROPERTY_NAME, &propName) ==
            0 &&
        propName == SCREEN_PROPERTY_SIZE && mScreenSurface) {
      int sz[2] = {0, 0};
      if (screen_get_window_property_iv(mScreenSurface->GetWindow(),
                                        SCREEN_PROPERTY_SIZE, sz) == 0 &&
          sz[0] > 0 && sz[1] > 0 &&
          (sz[0] != mBounds.width || sz[1] != mBounds.height)) {
        ResizeInternal(sz[0], sz[1], true);
      }
    }
  } else if (evType == SCREEN_EVENT_KEYBOARD ||
             evType == SCREEN_EVENT_MTOUCH_TOUCH ||
             evType == SCREEN_EVENT_MTOUCH_MOVE ||
             evType == SCREEN_EVENT_MTOUCH_RELEASE ||
             evType == SCREEN_EVENT_POINTER || evType == SCREEN_EVENT_JOG) {
    mInputState.HandleScreenEvent(this, aEvent, evType);
  }
}

void nsWindow::OnNavigatorWindowState(navigator_window_state_t aState) {
  if (aState == NAVIGATOR_WINDOW_FULLSCREEN) {
    mSuspended = false;
    if (mScreenSurface) {
      mScreenSurface->SetSuspended(false);
    }
    if (mCompositorPaused) {
      PauseOrResumeCompositor(false);
      mCompositorPaused = false;
    }
    if (mWidgetListener) {
      mWidgetListener->WindowActivated();
    }
    ForceFullRepaint();
  } else if (aState == NAVIGATOR_WINDOW_THUMBNAIL) {
    // Keep the current frontbuffer intact for BB10 Active Frame thumbnail,
    // while pausing the compositor and suppressing further screen posts.
    mSuspended = true;
    if (mScreenSurface) {
      mScreenSurface->SetSuspended(true);
    }
    if (!mCompositorPaused) {
      PauseOrResumeCompositor(true);
      mCompositorPaused = true;
    }
    if (mWidgetListener) {
      mWidgetListener->WindowDeactivated();
    }
  } else if (aState == NAVIGATOR_WINDOW_INVISIBLE) {
    mSuspended = true;
    if (mScreenSurface) {
      mScreenSurface->SetSuspended(true);
    }
    if (!mCompositorPaused) {
      PauseOrResumeCompositor(true);
      mCompositorPaused = true;
    }
    if (mWidgetListener) {
      mWidgetListener->WindowDeactivated();
    }
  }
}

void nsWindow::SetInputContext(const InputContext& aContext,
                               const InputContextAction& aAction) {
  const bool wasEditable = mInputContext.mIMEState.IsEditable();
  mInputContext = aContext;

  QnxAppShell* appShell = QnxAppShell::Get();
  if (!appShell || appShell->IsHeadless()) {
    return;
  }

  if (!aContext.mIMEState.IsEditable()) {
    if (wasEditable) {
      virtualkeyboard_hide();
    }
    return;
  }

  virtualkeyboard_layout_t layout = VIRTUALKEYBOARD_LAYOUT_WEB;
  virtualkeyboard_enter_t enter = VIRTUALKEYBOARD_ENTER_DEFAULT;
  if (aContext.mHTMLInputType.LowerCaseEqualsLiteral("url")) {
    layout = VIRTUALKEYBOARD_LAYOUT_URL;
    enter = VIRTUALKEYBOARD_ENTER_GO;
  } else if (aContext.mHTMLInputType.LowerCaseEqualsLiteral("email")) {
    layout = VIRTUALKEYBOARD_LAYOUT_EMAIL;
  } else if (aContext.mHTMLInputType.LowerCaseEqualsLiteral("number")) {
    layout = VIRTUALKEYBOARD_LAYOUT_NUMBER;
  } else if (aContext.mHTMLInputType.LowerCaseEqualsLiteral("tel")) {
    layout = VIRTUALKEYBOARD_LAYOUT_PHONE;
  } else if (aContext.mHTMLInputType.LowerCaseEqualsLiteral("password")) {
    layout = VIRTUALKEYBOARD_LAYOUT_PASSWORD;
  } else if (aContext.mHTMLInputType.LowerCaseEqualsLiteral("search")) {
    layout = VIRTUALKEYBOARD_LAYOUT_WEB;
    enter = VIRTUALKEYBOARD_ENTER_SEARCH;
  }
  virtualkeyboard_change_options(layout, enter);

  const bool userTappedOrClicked =
      aAction.UserMightRequestOpenVKB() ||
      (aAction.mFocusChange == InputContextAction::GOT_FOCUS &&
       (aAction.mCause == InputContextAction::CAUSE_TOUCH ||
        aAction.mCause == InputContextAction::CAUSE_MOUSE ||
        aAction.mCause ==
            InputContextAction::CAUSE_UNKNOWN_DURING_NON_KEYBOARD_INPUT));
  if (userTappedOrClicked) {
    virtualkeyboard_show();
  }
}

void nsWindow::OnNavigatorActiveChanged(bool aActive) {
  if (!mWidgetListener) {
    return;
  }
  if (aActive) {
    mWidgetListener->WindowActivated();
  } else {
    mWidgetListener->WindowDeactivated();
  }
}

double nsWindow::GetDefaultScaleInternal() {
  return QnxScreenHelper::ComputeDefaultScaleForDPI(GetDPI());
}

TextEventDispatcherListener* nsWindow::GetNativeTextEventDispatcherListener() {
  if (!mTextEventDispatcherListener) {
    mTextEventDispatcherListener = new QnxTextEventDispatcherListener();
  }
  return mTextEventDispatcherListener;
}

}  // namespace mozilla::widget
