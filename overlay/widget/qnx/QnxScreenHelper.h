/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_QnxScreenHelper_h
#define mozilla_widget_QnxScreenHelper_h

#include <screen/screen.h>

#include "mozilla/widget/ScreenManager.h"

namespace mozilla::widget {

class QnxScreenHelper final : public ScreenManager::Helper {
 public:
  explicit QnxScreenHelper(screen_context_t aCtx);
  ~QnxScreenHelper() override = default;

  void RefreshScreens(screen_context_t aCtx);

  static bool QueryPrimaryDisplay(screen_context_t aCtx, int32_t* aWidth,
                                  int32_t* aHeight, float* aDpi,
                                  int32_t* aRefreshHz);
  static double ComputeDefaultScaleForDPI(float aDpi);
};

}  // namespace mozilla::widget

#endif  // mozilla_widget_QnxScreenHelper_h
