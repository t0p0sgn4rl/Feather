/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_QnxDirectSwgl_h
#define mozilla_widget_QnxDirectSwgl_h

#include <stddef.h>
#include <stdint.h>

class nsIWidget;

namespace mozilla::gfx {
class DrawTarget;
}  // namespace mozilla::gfx

namespace mozilla::widget {

bool QnxDirectSwglEnabled();
size_t QnxGetNextBackbufferAge(nsIWidget* aWidget);
bool QnxShouldRequestFullRender(nsIWidget* aWidget);
void QnxCancelRemoteDrawing(nsIWidget* aWidget,
                            mozilla::gfx::DrawTarget* aDrawTarget);

}  // namespace mozilla::widget

#endif  // mozilla_widget_QnxDirectSwgl_h
