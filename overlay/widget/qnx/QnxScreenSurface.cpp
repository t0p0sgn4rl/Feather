/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "QnxScreenSurface.h"

#include "QnxDirectSwgl.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>

namespace mozilla::widget {

namespace {
std::atomic<uint32_t> sGroupCounter{0};
std::atomic<uint64_t> sNextLeaseToken{1};
}  // namespace

QnxScreenSurface::~QnxScreenSurface() { Destroy(); }

bool QnxScreenSurface::Create(screen_context_t aCtx, int32_t aX, int32_t aY,
                              int32_t aWidth, int32_t aHeight, bool aIsPopup,
                              const char* aParentGroup, bool aEnableDirect,
                              bool aIsPrimary, void* aOwnerWindow) {
  MonitorAutoLock lock(mMonitor);
  if (!aCtx) {
    return false;
  }
  if (mWindow) {
    return true;
  }
  mDestroying = false;
  mDestroyed = false;
  mDestroyCompleted = false;

  mCtx = aCtx;
  mIsPopup = aIsPopup;
  mIsPrimary = aIsPrimary;
  mOwnerWindow = aOwnerWindow;

  screen_window_t win = nullptr;
  int type = aIsPopup ? SCREEN_CHILD_WINDOW : SCREEN_APPLICATION_WINDOW;
  if (screen_create_window_type(&win, aCtx, type) != 0 || !win) {
    fprintf(stderr, "[QNX-SCREEN] screen_create_window_type(%d) failed: %s\n",
            type, strerror(errno));
    return false;
  }
  mWindow = win;

  if (!aIsPopup) {
    uint32_t seq = ++sGroupCounter;
    mGroupName.Truncate();
    mGroupName.AppendPrintf("gecko_qnx_%d_%u", static_cast<int>(getpid()), seq);
    if (screen_create_window_group(mWindow, mGroupName.get()) != 0) {
      fprintf(stderr, "[QNX-SCREEN] screen_create_window_group warning: %s\n",
              strerror(errno));
    }
    screen_set_window_property_cv(mWindow, SCREEN_PROPERTY_ID_STRING,
                                  static_cast<int>(mGroupName.Length()),
                                  mGroupName.get());
  } else if (aParentGroup && *aParentGroup) {
    if (screen_join_window_group(mWindow, aParentGroup) != 0) {
      fprintf(stderr, "[QNX-SCREEN] screen_join_window_group warning: %s\n",
              strerror(errno));
    }
    int zorder = 1;
    screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_ZORDER, &zorder);
  }

  mDirectModeConfigured = (aEnableDirect && !aIsPopup && QnxDirectSwglEnabled());
  int format = SCREEN_FORMAT_RGBX8888;
  int usage = mDirectModeConfigured
                  ? (SCREEN_USAGE_READ | SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE)
                  : (SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE);
  int swapInterval = 1;
  int visible = 0;

  screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_FORMAT, &format);
  const int usageSetRc =
      screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_USAGE, &usage);
  const int swapSetRc = screen_set_window_property_iv(
      mWindow, SCREEN_PROPERTY_SWAP_INTERVAL, &swapInterval);
  (void)usageSetRc;
  (void)swapSetRc;
  screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_VISIBLE, &visible);

  if (aIsPopup) {
    int pos[2] = {aX, aY};
    screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_POSITION, pos);
  }

  int32_t w = aWidth;
  int32_t h = aHeight;
  if (w <= 0 || h <= 0) {
    int curSize[2] = {0, 0};
    if (screen_get_window_property_iv(mWindow, SCREEN_PROPERTY_SIZE,
                                      curSize) == 0 &&
        curSize[0] > 0 && curSize[1] > 0) {
      w = curSize[0];
      h = curSize[1];
    } else {
      w = 720;
      h = 720;
    }
  }

  if (!CreateBuffersLocked(w, h)) {
    screen_destroy_window(mWindow);
    mWindow = nullptr;
    return false;
  }

  fprintf(stderr,
          "[QNX-SCREEN] Window created (%s) primary=%d direct=%d size=%dx%d "
          "format=RGBX8888 group=%s\n",
          aIsPopup ? "popup" : "toplevel", mIsPrimary ? 1 : 0,
          mDirectModeConfigured ? 1 : 0, mWidth, mHeight,
          mGroupName.IsEmpty() ? "(child)" : mGroupName.get());
  fflush(stderr);
  return true;
}

bool QnxScreenSurface::CreateBuffersLocked(int32_t aWidth, int32_t aHeight) {
  if (!mWindow || aWidth <= 0 || aHeight <= 0) {
    return false;
  }
  DestroyBuffersLocked();

  int size[2] = {aWidth, aHeight};
  int zeroPos[2] = {0, 0};
  if (screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_SIZE, size) != 0) {
    fprintf(stderr, "[QNX-SCREEN] SCREEN_PROPERTY_SIZE(%dx%d) failed: %s\n",
            aWidth, aHeight, strerror(errno));
  }
  if (screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_BUFFER_SIZE,
                                    size) != 0) {
    fprintf(stderr,
            "[QNX-SCREEN] SCREEN_PROPERTY_BUFFER_SIZE(%dx%d) failed: %s\n",
            aWidth, aHeight, strerror(errno));
    return false;
  }
  screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_SOURCE_POSITION,
                                zeroPos);
  screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_SOURCE_SIZE, size);
  if (screen_create_window_buffers(mWindow, 2) != 0) {
    fprintf(stderr, "[QNX-SCREEN] screen_create_window_buffers(2) failed: %s\n",
            strerror(errno));
    return false;
  }
  mWidth = aWidth;
  mHeight = aHeight;
  mHasBuffers = true;
  InvalidateBufferHistoryLocked();
  return true;
}

void QnxScreenSurface::DestroyBuffersLocked() {
  MOZ_ASSERT(!mFrameInFlight);
  InvalidateBufferHistoryLocked();
  if (mWindow && mHasBuffers) {
    screen_destroy_window_buffers(mWindow);
    mHasBuffers = false;
  }
}

void QnxScreenSurface::WaitForNoFrameInFlightLocked(
    MonitorAutoLock& aLock) {
  ++mPendingLifecycleOps;
  while (mFrameInFlight) {
    aLock.Wait();
  }
  --mPendingLifecycleOps;
  aLock.NotifyAll();
}

void QnxScreenSurface::InvalidateBufferHistoryLocked() {
  ++mBufferGeneration;
  mValidFramesSinceReset = 0;
  for (auto& slot : mBufferSlots) {
    slot = DirectBufferSlot{};
  }
}

QnxScreenSurface::DirectBufferSlot* QnxScreenSurface::FindOrAllocSlotLocked(
    screen_buffer_t aHandle) {
  if (!aHandle) {
    return nullptr;
  }
  DirectBufferSlot* emptySlot = nullptr;
  for (auto& slot : mBufferSlots) {
    if (slot.handle == aHandle && slot.generation == mBufferGeneration) {
      return &slot;
    }
    if (!emptySlot && (slot.handle == nullptr ||
                       slot.generation != mBufferGeneration)) {
      emptySlot = &slot;
    }
  }
  if (!emptySlot) {
    emptySlot = &mBufferSlots[0];
    for (auto& slot : mBufferSlots) {
      if (!slot.inFlight && slot.lastPostedSeq < emptySlot->lastPostedSeq) {
        emptySlot = &slot;
      }
    }
  }
  *emptySlot = DirectBufferSlot{};
  emptySlot->handle = aHandle;
  emptySlot->generation = mBufferGeneration;
  return emptySlot;
}

void QnxScreenSurface::MarkDestroying() {
  MonitorAutoLock lock(mMonitor);
  mDestroying = true;
  lock.NotifyAll();
}

void QnxScreenSurface::Destroy() {
  MonitorAutoLock lock(mMonitor);
  if (mDestroyCompleted) {
    return;
  }
  mDestroying = true;
  mDestroyed = true;
  WaitForNoFrameInFlightLocked(lock);
  DestroyBuffersLocked();
  if (mWindow) {
    screen_destroy_window(mWindow);
    mWindow = nullptr;
  }
  mWidth = 0;
  mHeight = 0;
  mVisible = false;
  mDestroyCompleted = true;
}

bool QnxScreenSurface::QueryFrontRenderBufferLocked(screen_buffer_t* aOutBuf0,
                                                    screen_buffer_t* aOutBuf1,
                                                    int* aOutRbc,
                                                    int* aOutErrno) const {
  if (!aOutBuf0 || !mWindow) {
    return false;
  }
  *aOutBuf0 = nullptr;
  if (aOutBuf1) {
    *aOutBuf1 = nullptr;
  }
  int rbc = -1;
  const int rbcRc = screen_get_window_property_iv(
      mWindow, SCREEN_PROPERTY_RENDER_BUFFER_COUNT, &rbc);
  const int rbcErr = rbcRc != 0 ? errno : 0;
  if (aOutRbc) {
    *aOutRbc = rbc;
  }
  if (aOutErrno) {
    *aOutErrno = rbcErr;
  }
  if (rbcRc != 0 || rbc < 1 || rbc > kMaxRenderBuffers) {
    fprintf(stderr,
            "[QNX-SCREEN] unsupported render_buffer_count rbc=%d max=%d "
            "rc=%d errno=%d\n",
            rbc, kMaxRenderBuffers, rbcRc, rbcErr);
    return false;
  }
  screen_buffer_t bufs[kMaxRenderBuffers] = {};
  const int bufRc = screen_get_window_property_pv(
      mWindow, SCREEN_PROPERTY_RENDER_BUFFERS,
      reinterpret_cast<void**>(bufs));
  const int bufErr = bufRc != 0 ? errno : 0;
  if (bufRc != 0 || !bufs[0]) {
    if (aOutErrno) {
      *aOutErrno = bufErr;
    }
    return false;
  }
  *aOutBuf0 = bufs[0];
  if (aOutBuf1 && rbc >= 2) {
    *aOutBuf1 = bufs[1];
  }
  return true;
}

bool QnxScreenSurface::Resize(int32_t aWidth, int32_t aHeight) {
  MonitorAutoLock lock(mMonitor);
  if (mDestroyed || !mWindow || aWidth <= 0 || aHeight <= 0) {
    return false;
  }
  if (aWidth == mWidth && aHeight == mHeight && mHasBuffers) {
    return true;
  }
  WaitForNoFrameInFlightLocked(lock);
  if (mDestroyed || !mWindow) {
    return false;
  }
  return CreateBuffersLocked(aWidth, aHeight);
}

void QnxScreenSurface::SetPosition(int32_t aX, int32_t aY) {
  MonitorAutoLock lock(mMonitor);
  if (!mWindow) {
    return;
  }
  int pos[2] = {aX, aY};
  screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_POSITION, pos);
}

void QnxScreenSurface::SetVisible(bool aVisible) {
  MonitorAutoLock lock(mMonitor);
  if (!aVisible) {
    WaitForNoFrameInFlightLocked(lock);
  } else if (!mVisible) {
    InvalidateBufferHistoryLocked();
  }
  mVisible = aVisible;
  if (!mWindow) {
    return;
  }
  int vis = aVisible ? 1 : 0;
  screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_VISIBLE, &vis);
}

void QnxScreenSurface::SetSuspended(bool aSuspended) {
  MonitorAutoLock lock(mMonitor);
  if (aSuspended) {
    WaitForNoFrameInFlightLocked(lock);
  } else if (mSuspended) {
    InvalidateBufferHistoryLocked();
  }
  mSuspended = aSuspended;
}

void QnxScreenSurface::SetKeepAwake(bool aKeepAwake) {
  MonitorAutoLock lock(mMonitor);
  if (!mWindow) {
    return;
  }
  int idle = aKeepAwake ? SCREEN_IDLE_MODE_KEEP_AWAKE : SCREEN_IDLE_MODE_NORMAL;
  screen_set_window_property_iv(mWindow, SCREEN_PROPERTY_IDLE_MODE, &idle);
}

bool QnxScreenSurface::PresentBGRA(const uint8_t* aBgra, int32_t aWidth,
                                   int32_t aHeight, int32_t aSrcStride,
                                   const int32_t aDirtyRect[4]) {
  MonitorAutoLock lock(mMonitor);
  if (!mWindow || !mHasBuffers || !aBgra || aWidth <= 0 || aHeight <= 0) {
    return false;
  }
  if (!mVisible || mSuspended) {
    return false;
  }
  if (aWidth != mWidth || aHeight != mHeight) {
    if (!CreateBuffersLocked(aWidth, aHeight)) {
      return false;
    }
  }

  screen_buffer_t buf0 = nullptr;
  screen_buffer_t buf1 = nullptr;
  int rbc = -1;
  int rbcErrno = 0;
  if (!QueryFrontRenderBufferLocked(&buf0, &buf1, &rbc, &rbcErrno) || !buf0) {
    fprintf(stderr,
            "[QNX-SCREEN] SCREEN_PROPERTY_RENDER_BUFFERS failed (rbc=%d): %s\n",
            rbc, strerror(rbcErrno));
    return false;
  }

  void* dstPtr = nullptr;
  int dstStride = 0;
  if (screen_get_buffer_property_pv(
          buf0, SCREEN_PROPERTY_POINTER, &dstPtr) != 0 ||
      screen_get_buffer_property_iv(buf0, SCREEN_PROPERTY_STRIDE,
                                    &dstStride) != 0 ||
      !dstPtr || dstStride < mWidth * 4) {
    fprintf(stderr, "[QNX-SCREEN] screen buffer lock failed\n");
    return false;
  }

  const int32_t copyW = std::min(aWidth, mWidth);
  const int32_t copyH = std::min(aHeight, mHeight);
  uint8_t* dst = static_cast<uint8_t*>(dstPtr);
  if (aSrcStride == copyW * 4 && dstStride == copyW * 4) {
    memcpy(dst, aBgra, static_cast<size_t>(copyH) * dstStride);
  } else {
    for (int32_t y = 0; y < copyH; ++y) {
      memcpy(dst + static_cast<size_t>(y) * dstStride,
             aBgra + static_cast<size_t>(y) * aSrcStride,
             static_cast<size_t>(copyW) * 4);
    }
  }

  int fullDirty[4] = {0, 0, mWidth, mHeight};
  (void)aDirtyRect;
  if (screen_post_window(mWindow, buf0, 1, fullDirty, 0) != 0) {
    fprintf(stderr, "[QNX-SCREEN] screen_post_window failed: %s\n",
            strerror(errno));
    return false;
  }
  return true;
}

size_t QnxScreenSurface::PeekNextBackbufferAge() const {
  MonitorAutoLock lock(mMonitor);
  if (!mDirectModeConfigured || mDestroying || mDestroyed || !mWindow ||
      !mHasBuffers || !mVisible || mSuspended || mPendingLifecycleOps > 0 ||
      mFrameInFlight || mValidFramesSinceReset < 2) {
    return 0;
  }
  screen_buffer_t buf0 = nullptr;
  if (!QueryFrontRenderBufferLocked(&buf0, nullptr, nullptr, nullptr) ||
      !buf0) {
    return 0;
  }
  for (const auto& slot : mBufferSlots) {
    if (slot.handle == buf0 && slot.generation == mBufferGeneration) {
      if (!slot.valid || slot.cancelled || slot.inFlight ||
          slot.lastPostedSeq == 0 || mSuccessfulPostSeq < slot.lastPostedSeq) {
        return 0;
      }
      return static_cast<size_t>(mSuccessfulPostSeq - slot.lastPostedSeq + 1);
    }
  }
  return 0;
}

QnxScreenSurface::AcquireStatus QnxScreenSurface::AcquireDirectBackbuffer(
    int32_t aWidth, int32_t aHeight, DirectBackbufferLease* aOutLease,
    uint64_t aLifecycleGen) {
  if (!aOutLease || aWidth <= 0 || aHeight <= 0) {
    return AcquireStatus::Error;
  }

  MonitorAutoLock lock(mMonitor);
  if (!mDirectModeConfigured || mDestroying || mDestroyed || !mWindow ||
      !mHasBuffers || !mVisible || mSuspended || mPendingLifecycleOps > 0 ||
      mFrameInFlight || aWidth != mWidth || aHeight != mHeight) {
    return AcquireStatus::Unavailable;
  }

  screen_buffer_t buf0 = nullptr;
  int rbc = -1;
  int rbcErr = 0;
  if (!QueryFrontRenderBufferLocked(&buf0, nullptr, &rbc, &rbcErr) || !buf0) {
    fprintf(stderr,
            "[QNX-SCREEN] Direct acquire render buffer query failed "
            "(rbc=%d, errno=%d: %s)\n",
            rbc, rbcErr, strerror(rbcErr));
    return AcquireStatus::Error;
  }

  void* ptr = nullptr;
  int stride = 0;
  int bsz[2] = {0, 0};
  int bfmt = 0;
  const int ptrRc =
      screen_get_buffer_property_pv(buf0, SCREEN_PROPERTY_POINTER, &ptr);
  const int strideRc =
      screen_get_buffer_property_iv(buf0, SCREEN_PROPERTY_STRIDE, &stride);
  const int bszRc =
      screen_get_buffer_property_iv(buf0, SCREEN_PROPERTY_BUFFER_SIZE, bsz);
  const int bfmtRc =
      screen_get_buffer_property_iv(buf0, SCREEN_PROPERTY_FORMAT, &bfmt);

  if (ptrRc != 0 || strideRc != 0 || bszRc != 0 || bfmtRc != 0 || !ptr ||
      stride < aWidth * 4 || (stride % 4) != 0 || bsz[0] != aWidth ||
      bsz[1] != aHeight || bfmt != SCREEN_FORMAT_RGBX8888) {
    fprintf(stderr,
            "[QNX-SCREEN] Direct acquire validation failed: ptr=%p "
            "stride=%d bsz=%dx%d expected=%dx%d fmt=%d rc=%d/%d/%d/%d\n",
            ptr, stride, bsz[0], bsz[1], aWidth, aHeight, bfmt, ptrRc,
            strideRc, bszRc, bfmtRc);
    return AcquireStatus::Error;
  }

  DirectBufferSlot* slot = FindOrAllocSlotLocked(buf0);
  if (!slot) {
    return AcquireStatus::Error;
  }

  size_t age = 0;
  if (slot->valid && !slot->cancelled &&
      slot->generation == mBufferGeneration && slot->lastPostedSeq > 0 &&
      mValidFramesSinceReset >= 2 && mSuccessfulPostSeq >= slot->lastPostedSeq) {
    age = static_cast<size_t>(mSuccessfulPostSeq - slot->lastPostedSeq + 1);
  }

  slot->ptr = ptr;
  slot->stride = stride;
  slot->width = aWidth;
  slot->height = aHeight;
  slot->format = bfmt;
  slot->inFlight = true;
  slot->cancelled = false;

  const uint64_t leaseToken =
      sNextLeaseToken.fetch_add(1, std::memory_order_relaxed);
  mFrameInFlight = true;
  mActiveLease = DirectBackbufferLease{
      buf0, ptr, stride, aWidth, aHeight, bfmt, mBufferGeneration, age,
      leaseToken, 0, aLifecycleGen};
  *aOutLease = mActiveLease;

  return AcquireStatus::Ok;
}

QnxScreenSurface::PostStatus QnxScreenSurface::PostDirectBackbuffer(
    uint64_t aLeaseToken, const int32_t aDirtyRect[4], int* aOutErrno) {
  if (aOutErrno) {
    *aOutErrno = 0;
  }
  MonitorAutoLock lock(mMonitor);

  if (!mFrameInFlight || !mActiveLease.handle || aLeaseToken == 0 ||
      mActiveLease.leaseToken != aLeaseToken) {
    return PostStatus::StaleLease;
  }

  const DirectBackbufferLease lease = mActiveLease;
  mFrameInFlight = false;
  mActiveLease = DirectBackbufferLease{};

  DirectBufferSlot* slot = FindOrAllocSlotLocked(lease.handle);
  if (slot) {
    slot->inFlight = false;
  }

  if (mDestroying || mDestroyed || !mWindow || !mHasBuffers ||
      lease.generation != mBufferGeneration) {
    if (slot) {
      slot->valid = false;
      slot->cancelled = true;
      slot->lastPostedSeq = 0;
    }
    mValidFramesSinceReset = 0;
    lock.NotifyAll();
    return PostStatus::CancelledLifecycle;
  }

  if (!mVisible || mSuspended) {
    if (slot) {
      slot->valid = false;
      slot->cancelled = true;
      slot->lastPostedSeq = 0;
    }
    mValidFramesSinceReset = 0;
    lock.NotifyAll();
    return PostStatus::CancelledInactive;
  }

  int fullDirty[4] = {0, 0, mWidth, mHeight};
  (void)aDirtyRect;
  const int rc = screen_post_window(mWindow, lease.handle, 1, fullDirty, 0);
  const int postErrno = rc != 0 ? errno : 0;

  if (rc == 0) {
    ++mSuccessfulPostSeq;
    ++mValidFramesSinceReset;
    if (slot) {
      slot->valid = true;
      slot->cancelled = false;
      slot->lastPostedSeq = mSuccessfulPostSeq;
    }
  } else {
    if (aOutErrno) {
      *aOutErrno = postErrno;
    }
    if (slot) {
      slot->valid = false;
      slot->cancelled = true;
      slot->lastPostedSeq = 0;
    }
    mValidFramesSinceReset = 0;
  }

  lock.NotifyAll();
  return rc == 0 ? PostStatus::Ok : PostStatus::ScreenError;
}

void QnxScreenSurface::CancelDirectBackbuffer(uint64_t aLeaseToken,
                                              const char* aReason) {
  MonitorAutoLock lock(mMonitor);
  (void)aReason;
  if (!mFrameInFlight ||
      (aLeaseToken != 0 && mActiveLease.leaseToken != aLeaseToken)) {
    return;
  }
  if (mActiveLease.handle) {
    if (DirectBufferSlot* slot = FindOrAllocSlotLocked(mActiveLease.handle)) {
      slot->inFlight = false;
      slot->valid = false;
      slot->cancelled = true;
      slot->lastPostedSeq = 0;
    }
  }
  mValidFramesSinceReset = 0;
  mFrameInFlight = false;
  mActiveLease = DirectBackbufferLease{};
  lock.NotifyAll();
}

}  // namespace mozilla::widget
