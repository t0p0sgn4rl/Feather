/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "HeadlessGfxInfo.h"
#include "HeadlessScreenHelper.h"
#include "HeadlessWidget.h"
#include "MediaKeysEventSourceFactory.h"
#include "mozilla/widget/ScreenManager.h"
#include "nsPrintSettingsImpl.h"
#include "nsXULAppAPI.h"

namespace mozilla::widget {

#ifdef DEBUG
NS_IMPL_ISUPPORTS_INHERITED(HeadlessGfxInfo, GfxInfoBase, nsIGfxInfoDebug)
#endif

NS_IMETHODIMP
HeadlessGfxInfo::GetDWriteEnabled(bool* aEnabled) { return NS_ERROR_FAILURE; }

NS_IMETHODIMP
HeadlessGfxInfo::GetHasBattery(bool* aHasBattery) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetDWriteVersion(nsAString& aDwriteVersion) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetCleartypeParameters(nsAString& aCleartypeParams) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetWindowProtocol(nsAString& aWindowProtocol) {
  aWindowProtocol.AssignLiteral("headless");
  return NS_OK;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetTestType(nsAString& aTestType) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDescription(nsAString& aAdapterDescription) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDescription2(nsAString& aAdapterDescription) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterRAM(uint32_t* aAdapterRAM) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterRAM2(uint32_t* aAdapterRAM) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDriverVendor(nsAString& aAdapterDriverVendor) {
  aAdapterDriverVendor.AssignLiteral("");
  return NS_OK;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDriverVendor2(nsAString& aAdapterDriverVendor2) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDriver(nsAString& aAdapterDriver) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDriver2(nsAString& aAdapterDriver) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDriverVersion(nsAString& aAdapterDriverVersion) {
  aAdapterDriverVersion = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDriverVersion2(nsAString& aAdapterDriverVersion) {
  aAdapterDriverVersion = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDriverDate(nsAString& aAdapterDriverDate) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDriverDate2(nsAString& aAdapterDriverDate) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterVendorID(nsAString& aAdapterVendorID) {
  aAdapterVendorID = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterVendorID2(nsAString& aAdapterVendorID) {
  aAdapterVendorID = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDeviceID(nsAString& aAdapterDeviceID) {
  aAdapterDeviceID = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterDeviceID2(nsAString& aAdapterDeviceID) {
  aAdapterDeviceID = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterSubsysID(nsAString& aAdapterSubsysID) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetAdapterSubsysID2(nsAString& aAdapterSubsysID) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetIsGPU2Active(bool* aIsGPU2Active) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP
HeadlessGfxInfo::GetDrmRenderDevice(nsACString& aDrmRenderDevice) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

const nsTArray<RefPtr<GfxDriverInfo>>& HeadlessGfxInfo::GetGfxDriverInfo() {
  return *sDriverInfo;
}

nsresult HeadlessGfxInfo::GetFeatureStatusImpl(
    int32_t aFeature, int32_t* aStatus, nsAString& aSuggestedDriverVersion,
    const nsTArray<RefPtr<GfxDriverInfo>>& aDriverInfo, nsACString& aFailureId,
    OperatingSystem* aOS) {
  NS_ENSURE_ARG_POINTER(aStatus);
  aSuggestedDriverVersion.SetIsVoid(true);
  *aStatus = nsIGfxInfo::FEATURE_STATUS_UNKNOWN;
  if (aOS) {
    *aOS = OperatingSystem::Unknown;
  }
#ifdef MOZ_WIDGET_QNX
  if (aFeature == nsIGfxInfo::FEATURE_WEBRENDER ||
      aFeature == nsIGfxInfo::FEATURE_WEBRENDER_COMPOSITOR ||
      aFeature == nsIGfxInfo::FEATURE_GPU_PROCESS) {
    *aStatus = nsIGfxInfo::FEATURE_BLOCKED_PLATFORM_TEST;
    aFailureId.AssignLiteral("FEATURE_FAILURE_QNX_SWGL_ONLY");
    return NS_OK;
  }
#endif
  return GfxInfoBase::GetFeatureStatusImpl(
      aFeature, aStatus, aSuggestedDriverVersion, aDriverInfo, aFailureId, aOS);
}

nsresult HeadlessAppShell::Init() {
  if (XRE_IsParentProcess()) {
    ScreenManager& screenManager = ScreenManager::GetSingleton();
    screenManager.SetHelper(std::make_unique<HeadlessScreenHelper>());
  }
  return nsBaseAppShell::Init();
}

#ifdef DEBUG
NS_IMETHODIMP HeadlessGfxInfo::SpoofVendorID(const nsAString& aVendorID) {
  return NS_ERROR_FAILURE;
}
NS_IMETHODIMP HeadlessGfxInfo::SpoofDeviceID(const nsAString& aDeviceID) {
  return NS_ERROR_FAILURE;
}
NS_IMETHODIMP HeadlessGfxInfo::SpoofDriverVersion(
    const nsAString& aDriverVersion) {
  return NS_ERROR_FAILURE;
}
NS_IMETHODIMP HeadlessGfxInfo::SpoofOSVersion(uint32_t aVersion) {
  return NS_ERROR_FAILURE;
}
NS_IMETHODIMP HeadlessGfxInfo::SpoofOSVersionEx(uint32_t aMajor, uint32_t aMinor,
                                               uint32_t aBuild,
                                               uint32_t aRevision) {
  return NS_ERROR_FAILURE;
}
#endif

mozilla::dom::MediaControlKeySource* CreateMediaControlKeySource() {
  return nullptr;
}

}  // namespace mozilla::widget

already_AddRefed<nsIWidget> nsIWidget::CreateTopLevelWindow() {
  nsCOMPtr<nsIWidget> window = new mozilla::widget::HeadlessWidget();
  return window.forget();
}

already_AddRefed<nsIWidget> nsIWidget::CreateChildWindow() {
  nsCOMPtr<nsIWidget> window = new mozilla::widget::HeadlessWidget();
  return window.forget();
}

already_AddRefed<nsIPrintSettings> CreatePlatformPrintSettings(
    const mozilla::PrintSettingsInitializer& aSettings) {
  auto settings = mozilla::MakeRefPtr<nsPrintSettings>();
  settings->InitWithInitializer(aSettings);
  return settings.forget();
}
