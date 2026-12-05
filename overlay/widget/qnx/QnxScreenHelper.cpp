/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "QnxScreenHelper.h"

#include "mozilla/RefPtr.h"
#include "nsTArray.h"

namespace mozilla::widget {

/* static */
bool QnxScreenHelper::QueryPrimaryDisplay(screen_context_t aCtx,
                                          int32_t* aWidth, int32_t* aHeight,
                                          float* aDpi, int32_t* aRefreshHz) {
  int32_t width = 720;
  int32_t height = 720;
  float dpi = 96.0f;
  int32_t refresh = 60;
  bool found = false;

  if (aCtx) {
    int count = 0;
    if (screen_get_context_property_iv(aCtx, SCREEN_PROPERTY_DISPLAY_COUNT,
                                       &count) == 0 &&
        count > 0) {
      nsTArray<screen_display_t> displays;
      displays.SetLength(count);
      if (screen_get_context_property_pv(
              aCtx, SCREEN_PROPERTY_DISPLAYS,
              reinterpret_cast<void**>(displays.Elements())) == 0) {
        for (int i = 0; i < count; ++i) {
          int sz[2] = {0, 0};
          if (screen_get_display_property_iv(displays[i], SCREEN_PROPERTY_SIZE,
                                             sz) == 0 &&
              sz[0] > 0 && sz[1] > 0) {
            width = sz[0];
            height = sz[1];
            found = true;

            int rawDpi[2] = {0, 0};
            if (screen_get_display_property_iv(displays[i],
                                               SCREEN_PROPERTY_DPI, rawDpi) ==
                    0 &&
                rawDpi[0] > 0) {
              dpi = static_cast<float>(rawDpi[0]);
            }

            screen_display_mode_t mode{};
            if (screen_get_display_property_cv(
                    displays[i], SCREEN_PROPERTY_MODE, sizeof(mode),
                    reinterpret_cast<char*>(&mode)) == 0 &&
                mode.refresh > 0) {
              refresh = mode.refresh;
            }
            break;
          }
        }
      }
    }
  }

  if (aWidth) *aWidth = width;
  if (aHeight) *aHeight = height;
  if (aDpi) *aDpi = dpi;
  if (aRefreshHz) *aRefreshHz = refresh;
  return found;
}

/* static */
double QnxScreenHelper::ComputeDefaultScaleForDPI(float aDpi) {
  if (aDpi >= 240.0f) {
    return 2.0;
  }
  if (aDpi >= 160.0f) {
    return 1.5;
  }
  return 1.0;
}

QnxScreenHelper::QnxScreenHelper(screen_context_t aCtx) {
  RefreshScreens(aCtx);
}

void QnxScreenHelper::RefreshScreens(screen_context_t aCtx) {
  int32_t width = 720;
  int32_t height = 720;
  float dpi = 96.0f;
  int32_t refresh = 60;
  QueryPrimaryDisplay(aCtx, &width, &height, &dpi, &refresh);
  const double cssScale = ComputeDefaultScaleForDPI(dpi);

  LayoutDeviceIntRect rect(0, 0, width, height);
  AutoTArray<RefPtr<Screen>, 1> screenList;
  auto screen = MakeRefPtr<Screen>(
      rect, rect, 24, 24, static_cast<uint32_t>(refresh),
      DesktopToLayoutDeviceScale(1.0), CSSToLayoutDeviceScale(cssScale), dpi,
      Screen::IsPseudoDisplay::No, Screen::IsHDR::No, 80.0f, 1000.0f);
  screenList.AppendElement(screen.forget());
  ScreenManager::Refresh(std::move(screenList));
}

}  // namespace mozilla::widget
