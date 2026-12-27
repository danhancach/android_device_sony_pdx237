// Copyright (C) 2026 Evolution X - Sony pdx237 Camera2 API Unlock Extension
// SPDX-License-Identifier: Apache-2.0

#define LOG_TAG "SonyCameraUnlock"

#include "common/CameraProviderExtension.h"

#include <android-base/properties.h>
#include <camera/CameraMetadata.h>
#include <camera/VendorTagDescriptor.h>
#include <log/log.h>
#include <system/camera_metadata.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <sstream>
#include <string>
#include <sys/system_properties.h>

namespace {

using android::CameraMetadata;
using android::OK;
using android::VendorTagDescriptor;
using android::base::GetBoolProperty;
using android::base::GetIntProperty;
using android::base::GetProperty;

// Tien to property thuoc xperia_camera_unlock_prop trong system_ext sepolicy
constexpr const char* kPropPrefix = "persist.somc.cam.";

struct UnlockConfig {
    bool compat = true;
    bool debug = false;

    // -1 = giu nguyen mac dinh cua ung dung / preset; >= 0 = gia tri ep buoc
    int hybridZoom = -1;
    int superRes = -1;
    int stillHdr = -1;
    int mfnr = -1;
    int lowLight = -1;
    int hqSnap = -1;
    int videoStab = -1;
    int videoHdr = -1;
    int videoIsoSmooth = -1;
    int eyeAf = -1;
    int colorTone = -1;
    int cinemaProfile = -1;
    int productReview = -1;
    int afDrive = -1;
    int afSpeed = -1;
    int skinSmooth = -1;
    int wbMode = -1;
    int powerSave = -1;
    int usecase = -1;
    int logicalMode = -1;
    int bokehPercent = -1;
};

std::string propName(const char* suffix) {
    return std::string(kPropPrefix) + suffix;
}

bool isSonyStockPackage(const std::string& pkg) {
    return pkg == "com.sonymobile.photopro" ||
           pkg == "com.sonymobile.cinemapro" ||
           pkg == "com.sonymobile.videopro" ||
           pkg == "jp.co.sony.mc.videopro" ||
           pkg == "com.sonyericsson.android.camera" ||
           pkg == "com.sonyericsson.android.camera3d" ||
           pkg.rfind("com.sonymobile.camera", 0) == 0;
}

bool matchPackagePattern(const std::string& pkg, const std::string& pattern) {
    if (pattern == "*") {
        return true;
    }
    if (pkg.empty()) {
        return false;
    }
    if (!pattern.empty() && pattern.back() == '*') {
        const std::string prefix = pattern.substr(0, pattern.size() - 1);
        return pkg.rfind(prefix, 0) == 0;
    }
    return pkg == pattern;
}

bool shouldApplyToPackage(const std::string& packageName, bool enabled,
        const std::string& allowList) {
    if (!enabled) {
        return false;
    }
    if (isSonyStockPackage(packageName)) {
        return false;
    }

    std::stringstream ss(allowList);
    std::string token;
    while (std::getline(ss, token, ',')) {
        // Bo khoang trang hai dau
        size_t start = token.find_first_not_of(" \t");
        if (start == std::string::npos) {
            continue;
        }
        size_t end = token.find_last_not_of(" \t");
        std::string trimmed = token.substr(start, end - start + 1);
        if (matchPackagePattern(packageName, trimmed)) {
            return true;
        }
    }
    return false;
}

int readOverrideInt(const char* suffix, int fallbackValue) {
    const std::string raw = GetProperty(propName(suffix), "");
    if (raw.empty()) {
        return fallbackValue;
    }
    char* endPtr = nullptr;
    long val = std::strtol(raw.c_str(), &endPtr, 10);
    if (endPtr == raw.c_str() || *endPtr != '\0') {
        return fallbackValue;
    }
    return static_cast<int>(val);
}

UnlockConfig loadConfig() {
    UnlockConfig cfg;
    cfg.debug = GetBoolProperty(propName("debug"), false);

    const std::string preset = GetProperty(propName("preset"), "gcam_safe");
    if (preset == "off") {
        cfg.compat = GetBoolProperty(propName("compat"), true);
    } else if (preset == "sony_full") {
        cfg.compat = true;
        cfg.hybridZoom = 1;     // AUTO (ISZ 48MP 2x-6x)
        cfg.superRes = 2;       // AUTO
        cfg.stillHdr = 2;       // AUTO
        cfg.mfnr = 1;           // AUTO
        cfg.lowLight = 1;       // AUTO
        cfg.hqSnap = 1;         // AUTO
        cfg.videoStab = 2;      // ON_INTELLIGENT_ACTIVE
        cfg.videoHdr = 1;       // ON
        cfg.videoIsoSmooth = 1; // ON
        cfg.eyeAf = 1;          // ALL (Human + Animal)
    } else if (preset == "gcam_safe") {
        cfg.compat = true;
        cfg.hybridZoom = 1;     // AUTO (ISZ 48MP 2x-6x)
        cfg.superRes = 2;       // AUTO
        cfg.mfnr = 1;           // AUTO
        cfg.hqSnap = 1;         // AUTO
        cfg.eyeAf = 2;          // HUMAN
    }
    // preset == "custom": giu tat ca -1 truoc khi doc override rieng le

    cfg.compat = GetIntProperty(propName("compat"), cfg.compat ? 1 : 0) != 0;
    cfg.hybridZoom = readOverrideInt("hybrid_zoom", cfg.hybridZoom);
    cfg.superRes = readOverrideInt("super_res", cfg.superRes);
    cfg.stillHdr = readOverrideInt("still_hdr", cfg.stillHdr);
    cfg.mfnr = readOverrideInt("mfnr", cfg.mfnr);
    cfg.lowLight = readOverrideInt("low_light", cfg.lowLight);
    cfg.hqSnap = readOverrideInt("hq_snap", cfg.hqSnap);
    cfg.videoStab = readOverrideInt("video_stab", cfg.videoStab);
    cfg.videoHdr = readOverrideInt("video_hdr", cfg.videoHdr);
    cfg.videoIsoSmooth = readOverrideInt("video_iso_smooth", cfg.videoIsoSmooth);
    cfg.eyeAf = readOverrideInt("eye_af", cfg.eyeAf);
    cfg.colorTone = readOverrideInt("color_tone", cfg.colorTone);
    cfg.cinemaProfile = readOverrideInt("cinema", cfg.cinemaProfile);
    cfg.productReview = readOverrideInt("product_review", cfg.productReview);
    cfg.afDrive = readOverrideInt("af_drive", cfg.afDrive);
    cfg.afSpeed = readOverrideInt("af_speed", cfg.afSpeed);
    cfg.skinSmooth = readOverrideInt("skin_smooth", cfg.skinSmooth);
    cfg.wbMode = readOverrideInt("wb_mode", cfg.wbMode);
    cfg.powerSave = readOverrideInt("power_save", cfg.powerSave);
    cfg.usecase = readOverrideInt("usecase", cfg.usecase);
    cfg.logicalMode = readOverrideInt("logical_mode", cfg.logicalMode);
    cfg.bokehPercent = readOverrideInt("bokeh", cfg.bokehPercent);

    return cfg;
}

struct CachedState {
    uint32_t serial = UINT32_MAX;
    bool initialized = false;
    bool enabled = true;
    std::string allowList = "*";
    UnlockConfig cfg;
};

void getCachedSnapshot(bool* outEnabled, std::string* outAllowList, UnlockConfig* outCfg) {
    static std::mutex sLock;
    static CachedState sState;

    std::lock_guard<std::mutex> guard(sLock);
    const uint32_t curSerial = __system_property_area_serial();
    if (!sState.initialized || curSerial == static_cast<uint32_t>(-1) ||
            curSerial != sState.serial) {
        sState.enabled = GetBoolProperty(propName("enable"), true);
        sState.allowList = GetProperty(propName("pkgs"), "*");
        sState.cfg = loadConfig();
        sState.serial = curSerial;
        sState.initialized = true;
    }
    *outEnabled = sState.enabled;
    *outAllowList = sState.allowList;
    *outCfg = sState.cfg;
}

bool resolveVendorTag(const VendorTagDescriptor* vendorTags, const char* tagName,
        uint32_t* outTag) {
    if (vendorTags == nullptr || tagName == nullptr || outTag == nullptr) {
        return false;
    }
    return CameraMetadata::getTagFromName(tagName, vendorTags, outTag) == OK;
}

bool isU8Supported(const CameraMetadata& staticInfo, uint32_t availTag, uint8_t value) {
    camera_metadata_ro_entry_t entry = staticInfo.find(availTag);
    if (entry.count == 0) {
        return false;
    }
    for (size_t i = 0; i < entry.count; ++i) {
        if (entry.data.u8[i] == value) {
            return true;
        }
    }
    return false;
}

bool isVendorU8Supported(const CameraMetadata& staticInfo, const VendorTagDescriptor* vendorTags,
        const char* availTagName, uint8_t value) {
    if (availTagName == nullptr) {
        return true;
    }
    uint32_t availTag = 0;
    if (!resolveVendorTag(vendorTags, availTagName, &availTag)) {
        return false;
    }
    return isU8Supported(staticInfo, availTag, value);
}

void setVendorU8IfSupported(CameraMetadata* target, const CameraMetadata& staticInfo,
        const VendorTagDescriptor* vendorTags, const char* reqTagName, const char* availTagName,
        int value, bool debug, const std::string& cameraId) {
    if (value < 0 || target == nullptr) {
        return;
    }
    uint32_t reqTag = 0;
    if (!resolveVendorTag(vendorTags, reqTagName, &reqTag)) {
        return;
    }
    const uint8_t u8Val = static_cast<uint8_t>(value);
    if (!isVendorU8Supported(staticInfo, vendorTags, availTagName, u8Val)) {
        return;
    }
    if (target->update(reqTag, &u8Val, 1) == OK && debug) {
        ALOGI("Cam %s: set %s = %u", cameraId.c_str(), reqTagName, u8Val);
    }
}

void setVendorI32Clamped(CameraMetadata* target, const CameraMetadata& staticInfo,
        const VendorTagDescriptor* vendorTags, const char* reqTagName, const char* rangeTagName,
        int value, bool debug, const std::string& cameraId) {
    if (value < 0 || target == nullptr) {
        return;
    }
    uint32_t reqTag = 0;
    uint32_t rangeTag = 0;
    if (!resolveVendorTag(vendorTags, reqTagName, &reqTag) ||
        !resolveVendorTag(vendorTags, rangeTagName, &rangeTag)) {
        return;
    }
    camera_metadata_ro_entry_t entry = staticInfo.find(rangeTag);
    if (entry.count < 2) {
        return;
    }
    const int32_t minVal = entry.data.i32[0];
    const int32_t maxVal = entry.data.i32[1];
    if (maxVal < minVal) {
        return;
    }
    const int32_t clamped = std::clamp(static_cast<int32_t>(value), minVal, maxVal);
    if (target->update(reqTag, &clamped, 1) == OK && debug) {
        ALOGI("Cam %s: set %s = %d", cameraId.c_str(), reqTagName, clamped);
    }
}

// Loai bo hoac gioi han cac tag Camera2 chuan bi HAL Sony tu choi (-22 EINVAL)
void sanitizeStandardMetadata(CameraMetadata* meta, const CameraMetadata& staticInfo,
        bool debug, const std::string& cameraId) {
    if (meta == nullptr) {
        return;
    }

    // 1. extendedSceneMode: Cam 0/2/3 khong co availableExtendedSceneModeMaxSizes -> HAL tra EINVAL
    if (meta->exists(ANDROID_CONTROL_EXTENDED_SCENE_MODE)) {
        camera_metadata_ro_entry_t maxSizes =
                staticInfo.find(ANDROID_CONTROL_AVAILABLE_EXTENDED_SCENE_MODE_MAX_SIZES);
        bool valid = false;
        if (maxSizes.count >= 3) {
            camera_metadata_entry_t req = meta->find(ANDROID_CONTROL_EXTENDED_SCENE_MODE);
            if (req.count > 0) {
                for (size_t i = 0; i + 2 < maxSizes.count; i += 3) {
                    if (maxSizes.data.i32[i] == static_cast<int32_t>(req.data.u8[0])) {
                        valid = true;
                        break;
                    }
                }
            }
        }
        if (!valid) {
            meta->erase(ANDROID_CONTROL_EXTENDED_SCENE_MODE);
            if (debug) {
                ALOGI("Cam %s: erased unsupported extendedSceneMode", cameraId.c_str());
            }
        }
    }

    // 2. faceDetectMode: GCam thuong gui 128 (EXTENDED), Sony chi ho tro [0, 1]
    if (meta->exists(ANDROID_STATISTICS_FACE_DETECT_MODE)) {
        camera_metadata_entry_t req = meta->find(ANDROID_STATISTICS_FACE_DETECT_MODE);
        if (req.count > 0 && !isU8Supported(staticInfo,
                ANDROID_STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES, req.data.u8[0])) {
            const uint8_t orig = req.data.u8[0];
            uint8_t fallback = isU8Supported(staticInfo,
                    ANDROID_STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES,
                    ANDROID_STATISTICS_FACE_DETECT_MODE_SIMPLE)
                    ? ANDROID_STATISTICS_FACE_DETECT_MODE_SIMPLE
                    : ANDROID_STATISTICS_FACE_DETECT_MODE_OFF;
            meta->update(ANDROID_STATISTICS_FACE_DETECT_MODE, &fallback, 1);
            if (debug) {
                ALOGI("Cam %s: clamped faceDetectMode %u -> %u",
                        cameraId.c_str(), orig, fallback);
            }
        }
    }

    // 3. opticalStabilizationMode: Cam 1 (Front) va Cam 3 (UW) khong co OIS
    if (meta->exists(ANDROID_LENS_OPTICAL_STABILIZATION_MODE)) {
        camera_metadata_entry_t req = meta->find(ANDROID_LENS_OPTICAL_STABILIZATION_MODE);
        if (req.count > 0 && !isU8Supported(staticInfo,
                ANDROID_LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION, req.data.u8[0])) {
            const uint8_t orig = req.data.u8[0];
            uint8_t off = ANDROID_LENS_OPTICAL_STABILIZATION_MODE_OFF;
            meta->update(ANDROID_LENS_OPTICAL_STABILIZATION_MODE, &off, 1);
            if (debug) {
                ALOGI("Cam %s: clamped OIS %u -> 0", cameraId.c_str(), orig);
            }
        }
    }

    // 4. videoStabilizationMode: dam bao nam trong danh sach ho tro cua HAL
    if (meta->exists(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE)) {
        camera_metadata_entry_t req = meta->find(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE);
        if (req.count > 0 && !isU8Supported(staticInfo,
                ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES, req.data.u8[0])) {
            const uint8_t orig = req.data.u8[0];
            uint8_t off = ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF;
            meta->update(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE, &off, 1);
            if (debug) {
                ALOGI("Cam %s: clamped EIS %u -> 0", cameraId.c_str(), orig);
            }
        }
    }
}

}  // namespace

int getFallbackRequestTemplateExt(
        const std::string& cameraId, const std::string& packageName, int failedTemplateId) {
    bool enabled = true;
    std::string allowList;
    UnlockConfig cfg;
    getCachedSnapshot(&enabled, &allowList, &cfg);
    if (!shouldApplyToPackage(packageName, enabled, allowList)) {
        return -1;
    }
    if (!cfg.compat) {
        return -1;
    }
    // Template 5 (TEMPLATE_ZERO_SHUTTER_LAG) khong duoc Sony HAL ho tro -> fallback STILL_CAPTURE (2)
    if (failedTemplateId == 5) {
        if (cfg.debug) {
            ALOGI("Cam %s (%s): template 5 -> fallback 2", cameraId.c_str(), packageName.c_str());
        }
        return 2;
    }
    return -1;
}

void transformSessionParametersExt(
        const std::string& cameraId, const std::string& packageName,
        CameraMetadata* sessionParams, const CameraMetadata& staticInfo,
        const VendorTagDescriptor* vendorTags) {
    if (sessionParams == nullptr) {
        return;
    }
    bool enabled = true;
    std::string allowList;
    UnlockConfig cfg;
    getCachedSnapshot(&enabled, &allowList, &cfg);
    if (!shouldApplyToPackage(packageName, enabled, allowList)) {
        return;
    }
    if (cfg.compat) {
        sanitizeStandardMetadata(sessionParams, staticInfo, cfg.debug, cameraId);
    }

    // Cac Session Keys Sony bat buoc khai bao luc configureStreams
    setVendorU8IfSupported(sessionParams, staticInfo, vendorTags,
            "com.sonymobile.control.multiFrameNrMode",
            "com.sonymobile.control.availableMultiFrameNrModes",
            cfg.mfnr, cfg.debug, cameraId);
    setVendorU8IfSupported(sessionParams, staticInfo, vendorTags,
            "com.sonymobile.control.videoStabilizationMode",
            "com.sonymobile.control.availableVideoStabilizationModes",
            cfg.videoStab, cfg.debug, cameraId);
    setVendorU8IfSupported(sessionParams, staticInfo, vendorTags,
            "com.sonymobile.control.highQualitySnapshotMode",
            "com.sonymobile.control.availableHighQualitySnapshotModes",
            cfg.hqSnap, cfg.debug, cameraId);
    setVendorU8IfSupported(sessionParams, staticInfo, vendorTags,
            "com.sonymobile.control.videoMultiFrameHdrMode",
            "com.sonymobile.control.availableVideoMultiFrameHdrModes",
            cfg.videoHdr, cfg.debug, cameraId);
    setVendorU8IfSupported(sessionParams, staticInfo, vendorTags,
            "com.sonymobile.control.usecase",
            "com.sonymobile.control.availableUsecases",
            cfg.usecase, cfg.debug, cameraId);
    setVendorU8IfSupported(sessionParams, staticInfo, vendorTags,
            "com.sonymobile.logicalMultiCamera.mode",
            "com.sonymobile.logicalMultiCamera.availableModes",
            cfg.logicalMode, cfg.debug, cameraId);
}

void transformCaptureRequestExt(
        const std::string& cameraId, const std::string& packageName,
        CameraMetadata* requestSettings, const CameraMetadata& staticInfo,
        const VendorTagDescriptor* vendorTags) {
    if (requestSettings == nullptr) {
        return;
    }
    bool enabled = true;
    std::string allowList;
    UnlockConfig cfg;
    getCachedSnapshot(&enabled, &allowList, &cfg);
    if (!shouldApplyToPackage(packageName, enabled, allowList)) {
        return;
    }
    if (cfg.compat) {
        sanitizeStandardMetadata(requestSettings, staticInfo, cfg.debug, cameraId);
    }

    // Mo khoa cac API doc quyen Sony theo kha nang tung camera
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.hybridZoomMode",
            "com.sonymobile.control.availableHybridZoomModes",
            cfg.hybridZoom, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.scaler.superResolutionZoomMode",
            "com.sonymobile.scaler.availableSuperResolutionZoomModes",
            cfg.superRes, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.stillHdrMode",
            "com.sonymobile.control.availableStillHdrModes",
            cfg.stillHdr, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.multiFrameNrMode",
            "com.sonymobile.control.availableMultiFrameNrModes",
            cfg.mfnr, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.lowLightShotMode",
            "com.sonymobile.control.availableLowLightShotModes",
            cfg.lowLight, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.highQualitySnapshotMode",
            "com.sonymobile.control.availableHighQualitySnapshotModes",
            cfg.hqSnap, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.videoStabilizationMode",
            "com.sonymobile.control.availableVideoStabilizationModes",
            cfg.videoStab, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.videoMultiFrameHdrMode",
            "com.sonymobile.control.availableVideoMultiFrameHdrModes",
            cfg.videoHdr, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.videoSensitivitySmoothingMode",
            "com.sonymobile.control.availableVideoSensitivitySmoothingModes",
            cfg.videoIsoSmooth, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.statistics.eyeDetectMode",
            "com.sonymobile.statistics.info.availableEyeDetectMode",
            cfg.eyeAf, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.colorToneProfile",
            "com.sonymobile.control.availableColorToneProfiles",
            cfg.colorTone, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.cinemaProfile",
            "com.sonymobile.control.availableCinemaProfiles",
            cfg.cinemaProfile, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.productReviewMode",
            "com.sonymobile.control.availableProductReviewModes",
            cfg.productReview, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.afDriveMode",
            "com.sonymobile.control.afAvailableDriveModes",
            cfg.afDrive, cfg.debug, cameraId);
    setVendorI32Clamped(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.afSpeed",
            "com.sonymobile.control.availableAfSpeedRange",
            cfg.afSpeed, cfg.debug, cameraId);
    setVendorI32Clamped(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.stillSkinSmoothLevel",
            "com.sonymobile.control.availableStillSkinSmoothLevelRange",
            cfg.skinSmooth, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.wbMode",
            "com.sonymobile.control.wbAvailableModes",
            cfg.wbMode, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.powerSaveMode",
            "com.sonymobile.control.availablePowerSaveModes",
            cfg.powerSave, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.control.usecase",
            "com.sonymobile.control.availableUsecases",
            cfg.usecase, cfg.debug, cameraId);
    setVendorU8IfSupported(requestSettings, staticInfo, vendorTags,
            "com.sonymobile.logicalMultiCamera.mode",
            "com.sonymobile.logicalMultiCamera.availableModes",
            cfg.logicalMode, cfg.debug, cameraId);

    // Bokeh strength chi ap dung khi che do logicalMultiCamera.mode == 2 (BOKEH)
    if (cfg.logicalMode == 2 && cfg.bokehPercent >= 0 &&
        isVendorU8Supported(staticInfo, vendorTags,
                "com.sonymobile.logicalMultiCamera.availableModes", 2)) {
        uint32_t bokehTag = 0;
        if (resolveVendorTag(vendorTags, "com.sonymobile.logicalMultiCamera.bokehStrength",
                &bokehTag)) {
            const float strength = std::clamp(cfg.bokehPercent, 0, 100) / 100.0f;
            requestSettings->update(bokehTag, &strength, 1);
        }
    }
}
