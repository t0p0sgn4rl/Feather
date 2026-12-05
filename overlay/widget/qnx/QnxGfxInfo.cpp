/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "QnxGfxInfo.h"

#include "MediaKeysEventSourceFactory.h"
#include "gfxPlatform.h"
#include "nsPrintSettingsImpl.h"

namespace mozilla::widget {

#ifdef DEBUG
NS_IMPL_ISUPPORTS_INHERITED(QnxGfxInfo, GfxInfoBase, nsIGfxInfoDebug)
#endif

NS_IMETHODIMP QnxGfxInfo::GetDWriteEnabled(bool* aEnabled) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetHasBattery(bool* aHasBattery) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

NS_IMETHODIMP QnxGfxInfo::GetDWriteVersion(nsAString& aDwriteVersion) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetCleartypeParameters(nsAString& aCleartypeParams) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetWindowProtocol(nsAString& aWindowProtocol) {
  if (gfxPlatform::IsHeadless()) {
    aWindowProtocol.AssignLiteral("headless");
  } else {
    aWindowProtocol.AssignLiteral("qnx-screen");
  }
  return NS_OK;
}

NS_IMETHODIMP QnxGfxInfo::GetTestType(nsAString& aTestType) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDescription(nsAString& aDesc) {
  if (!gfxPlatform::IsHeadless()) {
    aDesc.AssignLiteral("QNX Screen SWGL");
    return NS_OK;
  }
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDescription2(nsAString& aDesc) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterRAM(uint32_t* aAdapterRAM) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterRAM2(uint32_t* aAdapterRAM) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDriverVendor(nsAString& aVendor) {
  aVendor.AssignLiteral("");
  return NS_OK;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDriverVendor2(nsAString& aVendor2) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDriver(nsAString& aDriver) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDriver2(nsAString& aDriver) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDriverVersion(nsAString& aVersion) {
  aVersion = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDriverVersion2(nsAString& aVersion) {
  aVersion = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDriverDate(nsAString& aDate) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDriverDate2(nsAString& aDate) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterVendorID(nsAString& aVendorID) {
  aVendorID = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterVendorID2(nsAString& aVendorID) {
  aVendorID = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDeviceID(nsAString& aDeviceID) {
  aDeviceID = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterDeviceID2(nsAString& aDeviceID) {
  aDeviceID = EmptyString();
  return NS_OK;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterSubsysID(nsAString& aSubsysID) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetAdapterSubsysID2(nsAString& aSubsysID) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetIsGPU2Active(bool* aIsGPU2Active) {
  return NS_ERROR_FAILURE;
}

NS_IMETHODIMP QnxGfxInfo::GetDrmRenderDevice(nsACString& aDrmRenderDevice) {
  return NS_ERROR_NOT_IMPLEMENTED;
}

const nsTArray<RefPtr<GfxDriverInfo>>& QnxGfxInfo::GetGfxDriverInfo() {
  return *sDriverInfo;
}

nsresult QnxGfxInfo::GetFeatureStatusImpl(
    int32_t aFeature, int32_t* aStatus, nsAString& aSuggestedDriverVersion,
    const nsTArray<RefPtr<GfxDriverInfo>>& aDriverInfo, nsACString& aFailureId,
    OperatingSystem* aOS) {
  NS_ENSURE_ARG_POINTER(aStatus);
  aSuggestedDriverVersion.SetIsVoid(true);
  *aStatus = nsIGfxInfo::FEATURE_STATUS_UNKNOWN;
  if (aOS) {
    *aOS = OperatingSystem::Unknown;
  }
  if (aFeature == nsIGfxInfo::FEATURE_WEBRENDER ||
      aFeature == nsIGfxInfo::FEATURE_WEBRENDER_COMPOSITOR ||
      aFeature == nsIGfxInfo::FEATURE_GPU_PROCESS) {
    *aStatus = nsIGfxInfo::FEATURE_BLOCKED_PLATFORM_TEST;
    aFailureId.AssignLiteral("FEATURE_FAILURE_QNX_SWGL_ONLY");
    return NS_OK;
  }
  return GfxInfoBase::GetFeatureStatusImpl(
      aFeature, aStatus, aSuggestedDriverVersion, aDriverInfo, aFailureId, aOS);
}

#ifdef DEBUG
NS_IMETHODIMP QnxGfxInfo::SpoofVendorID(const nsAString& aVendorID) {
  return NS_ERROR_FAILURE;
}
NS_IMETHODIMP QnxGfxInfo::SpoofDeviceID(const nsAString& aDeviceID) {
  return NS_ERROR_FAILURE;
}
NS_IMETHODIMP QnxGfxInfo::SpoofDriverVersion(const nsAString& aDriverVersion) {
  return NS_ERROR_FAILURE;
}
NS_IMETHODIMP QnxGfxInfo::SpoofOSVersion(uint32_t aVersion) {
  return NS_ERROR_FAILURE;
}
NS_IMETHODIMP QnxGfxInfo::SpoofOSVersionEx(uint32_t aMajor, uint32_t aMinor,
                                           uint32_t aBuild,
                                           uint32_t aRevision) {
  return NS_ERROR_FAILURE;
}
#endif

mozilla::dom::MediaControlKeySource* CreateMediaControlKeySource() {
  return nullptr;
}

}  // namespace mozilla::widget

already_AddRefed<nsIPrintSettings> CreatePlatformPrintSettings(
    const mozilla::PrintSettingsInitializer& aSettings) {
  auto settings = mozilla::MakeRefPtr<nsPrintSettings>();
  settings->InitWithInitializer(aSettings);
  return settings.forget();
}
