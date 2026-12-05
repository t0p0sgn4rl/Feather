/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_QnxScreenSurface_h
#define mozilla_widget_QnxScreenSurface_h

#include <screen/screen.h>

#include "mozilla/Monitor.h"
#include "nsString.h"

namespace mozilla::widget {

/**
 * Owns a QNX Screen native window and its double-buffered CPU-writable
 * pixel buffers, presenting SWGL B8G8R8A8/B8G8R8X8 frames via
 * screen_post_window().
 */
class QnxScreenSurface final {
 public:
  struct DirectBackbufferLease {
    screen_buffer_t handle = nullptr;
    void* ptr = nullptr;
    int32_t stride = 0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t format = 0;
    uint64_t generation = 0;
    size_t bufferAge = 0;
    uint64_t leaseToken = 0;
    int64_t acquireTsUs = 0;
    uint64_t lifecycleGen = 0;
  };

  enum class AcquireStatus : uint8_t { Ok, Unavailable, Error };
  enum class PostStatus : uint8_t {
    Ok,
    CancelledLifecycle,
    CancelledInactive,
    StaleLease,
    ScreenError
  };

  QnxScreenSurface() = default;
  ~QnxScreenSurface();

  bool Create(screen_context_t aCtx, int32_t aX, int32_t aY, int32_t aWidth,
              int32_t aHeight, bool aIsPopup, const char* aParentGroup,
              bool aEnableDirect = false, bool aIsPrimary = false,
              void* aOwnerWindow = nullptr);
  void MarkDestroying();
  void Destroy();

  bool Resize(int32_t aWidth, int32_t aHeight);
  void SetPosition(int32_t aX, int32_t aY);
  void SetVisible(bool aVisible);
  void SetSuspended(bool aSuspended);
  void SetKeepAwake(bool aKeepAwake);

  bool PresentBGRA(const uint8_t* aBgra, int32_t aWidth, int32_t aHeight,
                   int32_t aSrcStride, const int32_t aDirtyRect[4]);

  AcquireStatus AcquireDirectBackbuffer(int32_t aWidth, int32_t aHeight,
                                          DirectBackbufferLease* aOutLease,
                                          uint64_t aLifecycleGen = 0);
  PostStatus PostDirectBackbuffer(uint64_t aLeaseToken,
                                  const int32_t aDirtyRect[4],
                                  int* aOutErrno = nullptr);
  void CancelDirectBackbuffer(uint64_t aLeaseToken, const char* aReason);
  size_t PeekNextBackbufferAge() const;

  screen_window_t GetWindow() const { return mWindow; }
  const char* GetGroupName() const { return mGroupName.get(); }
  int32_t GetWidth() const { return mWidth; }
  int32_t GetHeight() const { return mHeight; }
  bool IsDirectModeConfigured() const { return mDirectModeConfigured; }
  bool IsPrimary() const { return mIsPrimary; }
 private:
  struct DirectBufferSlot {
    screen_buffer_t handle = nullptr;
    void* ptr = nullptr;
    int32_t stride = 0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t format = 0;
    uint64_t generation = 0;
    uint64_t lastPostedSeq = 0;
    bool valid = false;
    bool inFlight = false;
    bool cancelled = false;
  };

  static constexpr int kMaxRenderBuffers = 8;
  static constexpr size_t kMaxTrackedBuffers = 8;

  bool CreateBuffersLocked(int32_t aWidth, int32_t aHeight);
  void DestroyBuffersLocked();
  void WaitForNoFrameInFlightLocked(mozilla::MonitorAutoLock& aLock);
  void InvalidateBufferHistoryLocked();
  DirectBufferSlot* FindOrAllocSlotLocked(screen_buffer_t aHandle);
  bool QueryFrontRenderBufferLocked(screen_buffer_t* aOutBuf0,
                                    screen_buffer_t* aOutBuf1, int* aOutRbc,
                                    int* aOutErrno) const;

  mutable mozilla::Monitor mMonitor{"QnxScreenSurface::mMonitor"};
  screen_context_t mCtx = nullptr;
  screen_window_t mWindow = nullptr;
  nsCString mGroupName;
  int32_t mWidth = 0;
  int32_t mHeight = 0;
  bool mHasBuffers = false;
  bool mVisible = false;
  bool mSuspended = false;
  bool mIsPopup = false;
  bool mDestroying = false;
  bool mDestroyed = false;
  bool mDestroyCompleted = false;
  bool mFrameInFlight = false;
  uint32_t mPendingLifecycleOps = 0;
  bool mDirectModeConfigured = false;
  bool mIsPrimary = false;
  void* mOwnerWindow = nullptr;
  DirectBackbufferLease mActiveLease;
  DirectBufferSlot mBufferSlots[kMaxTrackedBuffers];
  uint64_t mBufferGeneration = 0;
  uint64_t mSuccessfulPostSeq = 0;
  uint64_t mValidFramesSinceReset = 0;
};

}  // namespace mozilla::widget

#endif  // mozilla_widget_QnxScreenSurface_h
