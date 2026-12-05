/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_qnx_nsWindow_h
#define mozilla_widget_qnx_nsWindow_h

#include <bps/navigator.h>
#include <screen/screen.h>

#include <memory>

#include "QnxInput.h"
#include "QnxScreenSurface.h"
#include "mozilla/Mutex.h"
#include "mozilla/StaticPtr.h"
#include "nsIWidget.h"
#include "nsTArray.h"

namespace mozilla::widget {

class nsWindow final : public nsIWidget {
 public:
  nsWindow();

  NS_INLINE_DECL_REFCOUNTING_INHERITED(nsWindow, nsIWidget)

  void* GetNativeData(uint32_t aDataType) override;

  nsresult Create(nsIWidget* aParent, const LayoutDeviceIntRect& aRect,
                  const widget::InitData&) override;
  using nsIWidget::Create;

  void GetCompositorWidgetInitData(
      mozilla::widget::CompositorWidgetInitData* aInitData) override;

  void Destroy() override;
  void Show(bool aState) override;
  bool IsVisible() const override;
  void Move(const DesktopPoint&) override;
  void Resize(const DesktopSize&, bool aRepaint) override;
  void Resize(const DesktopRect&, bool aRepaint) override;
  nsSizeMode SizeMode() override { return mSizeMode; }
  void SetSizeMode(nsSizeMode aMode) override;
  nsresult MakeFullScreen(bool aFullScreen) override;
  void Enable(bool aState) override;
  bool IsEnabled() const override;
  void SetFocus(Raise, mozilla::dom::CallerType aCallerType) override;
  LayoutDeviceIntRect GetBounds() override { return mBounds; }
  double GetDefaultScaleInternal() override;
  void Invalidate(const LayoutDeviceIntRect& aRect) override;
  nsresult SetTitle(const nsAString& title) override;
  LayoutDeviceIntPoint WidgetToScreenOffset() override;
  void SetInputContext(const InputContext& aContext,
                       const InputContextAction& aAction) override;
  InputContext GetInputContext() override { return mInputContext; }
  TextEventDispatcherListener* GetNativeTextEventDispatcherListener() override;

  WindowRenderer* GetWindowRenderer() override;

  already_AddRefed<mozilla::gfx::DrawTarget> StartRemoteDrawing() override;
  already_AddRefed<mozilla::gfx::DrawTarget> StartRemoteDrawingInRegion(
      const LayoutDeviceIntRegion& aInvalidRegion) override;
  void EndRemoteDrawingInRegion(
      mozilla::gfx::DrawTarget* aDrawTarget,
      const LayoutDeviceIntRegion& aInvalidRegion) override;
  void CleanupRemoteDrawing() override;
  void CancelRemoteDrawing(mozilla::gfx::DrawTarget* aDrawTarget);
  size_t GetNextBackbufferAge() const;
  bool ShouldRequestFullRender() const;

  void SetCompositorWidgetDelegate(CompositorWidgetDelegate* delegate) override;

  // QNX Screen & BB10 Lifecycle integration
  screen_window_t GetScreenWindow() const {
    return mScreenSurface ? mScreenSurface->GetWindow() : nullptr;
  }
  bool IsTopLevel() const {
    return mWindowType == WindowType::TopLevel ||
           mWindowType == WindowType::Dialog;
  }
  bool IsDirectSwglEligible() const;
  void OnScreenEvent(screen_event_t aEvent);
  void OnNavigatorWindowState(navigator_window_state_t aState);
  void OnNavigatorActiveChanged(bool aActive);
  ContentAndAPZEventStatus DispatchQnxTouchInput(
      mozilla::MultiTouchInput& aInput) {
    return DispatchTouchInput(aInput);
  }

 protected:
  ~nsWindow();

 private:
  enum class WindowRole : uint8_t {
    PrimaryBrowser,
    SecondaryTopLevel,
    Popup,
    Auxiliary
  };
  enum class WindowLifecycleState : uint8_t {
    Active,
    Destroying,
    Destroyed
  };
  struct ActiveDirectFrame {
    bool active = false;
    std::shared_ptr<QnxScreenSurface> surface;
    QnxScreenSurface::DirectBackbufferLease lease;
    mozilla::gfx::DrawTarget* drawTarget = nullptr;
    uint64_t lifecycleGen = 0;
  };

  void ResizeInternal(int32_t aWidth, int32_t aHeight, bool aRepaint);
  void MoveInternal(int32_t aX, int32_t aY);
  void RaiseWindow();
  void ApplySizeModeSideEffects();
  void ForceFullRepaint();
  static const char* WindowRoleName(WindowRole aRole);

  bool mEnabled = true;
  bool mVisible = false;
  bool mDestroyed = false;
  bool mAlwaysOnTop = false;
  bool mSuspended = false;
  bool mCompositorPaused = false;
  WindowRole mWindowRole = WindowRole::Auxiliary;
  CompositorWidgetDelegate* mCompositorWidgetDelegate = nullptr;
  nsSizeMode mSizeMode = nsSizeMode_Normal;
  nsSizeMode mLastSizeMode = nsSizeMode_Normal;
  nsSizeMode mEffectiveSizeMode = nsSizeMode_Normal;
  InputContext mInputContext;
  LayoutDeviceIntRect mRestoreBounds{0, 0, 0, 0};
  LayoutDeviceIntRect mBounds{0, 0, 0, 0};
  nsWindow* mParentWindow = nullptr;

  std::shared_ptr<QnxScreenSurface> mScreenSurface;
  RefPtr<QnxTextEventDispatcherListener> mTextEventDispatcherListener;
  QnxInputState mInputState;

  mutable mozilla::Mutex mSwglMutex{"QnxWindow::mSwglMutex"};
  nsTArray<uint8_t> mSwglBuffer MOZ_GUARDED_BY(mSwglMutex);
  mozilla::gfx::IntSize mSwglBufferSize MOZ_GUARDED_BY(mSwglMutex);
  WindowLifecycleState mLifecycleState MOZ_GUARDED_BY(mSwglMutex) =
      WindowLifecycleState::Active;
  uint64_t mLifecycleGen MOZ_GUARDED_BY(mSwglMutex) = 1;
  bool mDirectStickyFallback MOZ_GUARDED_BY(mSwglMutex) = false;
  ActiveDirectFrame mActiveDirectFrame MOZ_GUARDED_BY(mSwglMutex);

  static StaticAutoPtr<nsTArray<nsWindow*>> sActiveWindows;
  static already_AddRefed<nsWindow> GetActiveWindow();
};

}  // namespace mozilla::widget

#endif  // mozilla_widget_qnx_nsWindow_h
