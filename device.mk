#
# Copyright (C) 2018 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#

# Feature flags (set before inheriting common — common.mk may override defaults)
# SomcCameraApp-Chikugo does not work on pdx237; keep Pro camera extras.
TARGET_SHIPS_SONY_CAMERA_APP := false
TARGET_SUPPORTS_360RA := true
TARGET_SUPPORTS_SOUND_ENHANCEMENT_ADDON := false
TARGET_SUPPORTS_SOUND_ENHANCEMENT_DTS := false
TARGET_SHIPS_SOUND_ENHANCEMENT := false
TARGET_SUPPORTS_CAMERA_API_UNLOCK := true
TARGET_SUPPORTS_SD_STORAGE_REDIRECT := true

# Evolution userdebug sets PRODUCT_NOT_DEBUGGABLE_IN_USERDEBUG → ro.debuggable=0,
# adb root/remount không hoạt động. Bật để dev push system_ext (m XperiaDisplay).
WITH_ADB_INSECURE := true

# Inherit sm8550-common
$(call inherit-product, device/sony/sm8550-common/common.mk)

# Overrides after common.mk
TARGET_SUPPORTS_SOUND_ENHANCEMENT_ADDON := false
AUDIO_FEATURE_ENABLED_LSM_HIDL := false

# Display
TARGET_SCREEN_HEIGHT := 2520
TARGET_SCREEN_WIDTH := 1080
PRODUCT_AAPT_CONFIG := normal
PRODUCT_AAPT_PREF_CONFIG := xxhdpi

# HIDL base (device-specific)
PRODUCT_PACKAGES += \
    android.hidl.base@1.0 \
    android.hidl.manager@1.0

# NFC
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/nfc/libnfc-nxp-typef.conf:$(TARGET_COPY_OUT_VENDOR)/etc/libnfc-nxp-typef.conf

# Overlays (RRO)
PRODUCT_PACKAGES += \
    EvolutionSettingsResTarget \
    SonyPDX237NfcNciRes \
    SonyPDX237NoEuiccRes \
    SonyPDX237SystemUIRes

# Tat eSIM cho cac SKU XQ-DE72/XQ-DE72_CN (khong co chip eUICC tich hop)
PDX237_NO_EUICC_SKUS := c001435 c001526 c001707 c001884 c999996
PRODUCT_COPY_FILES += $(foreach sku,$(PDX237_NO_EUICC_SKUS),\
    $(LOCAL_PATH)/configs/android.hardware.telephony.euicc.unavailable.xml:$(TARGET_COPY_OUT_PRODUCT)/etc/permissions/sku_$(sku)/android.hardware.telephony.euicc.unavailable.xml)

DEVICE_PACKAGE_OVERLAYS += \
    $(LOCAL_PATH)/overlay-frameworks \
    $(LOCAL_PATH)/overlay-evolution

PRODUCT_SOONG_NAMESPACES += \
    $(LOCAL_PATH)

# Remove unwanted AOSP/GMS/Sony packages (see RemovePackages/Android.mk)
PRODUCT_PACKAGES += \
    RemovePackages \
    disable_audio_hardening.sh \
    init.pdx237.rc \
    somc-cam-unlock

# Sony extras
TARGET_SHIPS_SONY_FRAMEWORK := true
TARGET_SHIPS_SONY_CAMERA := true
TARGET_SUPPORTS_GAME_CONTROLLERS := true
TARGET_SUPPORTS_XPERIA_STREAM := true
TARGET_SHIPS_XPERIA_LWP_SELECTED := true
TARGET_XPERIA_LWP_VERSION := LWP-5V

$(call inherit-product, vendor/sony/extra/Common/apps/apps.mk)
$(call inherit-product, vendor/sony/extra/Yodo/extra.mk)

# Vendor blobs
$(call inherit-product, vendor/sony/pdx237/pdx237-vendor.mk)

# Strip Sony Yodo Dolby stack (use vendor/sony/audio stock A15 port instead)
PRODUCT_PACKAGES := $(filter-out \
    DolbySound \
    ThreeSixtyRASettings \
    SoundEnhancementPDX237 \
    XperiaAudioAddon \
    XperiaAudioDTS \
    XperiaAudioPlus \
    XperiaAudioPlusOverlay \
    XperiaTSRA \
    vendor.dolby.hardware.dms@2.0-service \
    vendor.dolby.hardware.dms@2.0-impl \
    vendor.dolby.hardware.dms@2.0_prebuilt \
    vendor.dolby.hardware.dms.xml \
    vendor.dolby.media.c2@1.0-service.xml,$(PRODUCT_PACKAGES))

# Sony stock A15 audio (Dolby via vendor/sony/audio)
$(call inherit-product, vendor/sony/audio/config.mk)

# SoundEnhancement build tu source (hardware/sony/XperiaModules/Audio/SoundEnhancement)
PRODUCT_PACKAGES += \
    SoundEnhancement

# KT VoLTE (imported device + Korea SIM)
$(call inherit-product, device/sony/pdx237/volte-kt.mk)
