#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: 2024 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

import importlib.util
import os

from extract_utils.fixups_blob import (
    blob_fixup,
    blob_fixups_user_type,
)
from extract_utils.fixups_lib import (
    lib_fixups,
)
from extract_utils.main import (
    ExtractUtils,
    ExtractUtilsModule,
)

namespace_imports = [
    'hardware/qcom-caf/sm8550',
    'vendor/qcom/opensource/commonsys-intf/display',
    'vendor/sony/sm8550-common',
]


def _load_cammw_snaphandle_fixup():
    # Nap ham patch SnapHandleData dung chung tu sm8550-common
    patch_path = os.path.join(
        os.path.dirname(os.path.abspath(__file__)),
        '..',
        'sm8550-common',
        'blob-patches',
        'libcammw_snaphandle.py',
    )
    spec = importlib.util.spec_from_file_location('libcammw_snaphandle', patch_path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.blob_fixup


blob_fixup_cammw_snaphandle = _load_cammw_snaphandle_fixup()


blob_fixups: blob_fixups_user_type = {
    (
        'odm/etc/customization/SO-53D/config.prop',
        'odm/etc/customization/SOG12_jp_kdi/config.prop',
        'odm/etc/customization/XQ-DE44/config.prop',
        'odm/etc/customization/XQ-DE44_jp_rktn/config.prop',
        'odm/etc/customization/XQ-DE54_EEA/config.prop',
        'odm/etc/customization/XQ-DE72/config.prop',
        'odm/etc/customization/XQ-DE72_CN/config.prop'
    ): blob_fixup().
        regex_replace('vendor', 'odm'),
    'vendor/lib64/libarcsoft_hdr_adapter.so': blob_fixup()
        .add_needed('liblog.so')
        .add_needed('libcutils.so'),
    'vendor/lib64/libcammw.so': blob_fixup()
        .replace_needed('android.hardware.light-V1-ndk_platform.so', 'android.hardware.light-V1-ndk.so')
        .call(blob_fixup_cammw_snaphandle, need_tmp_dir=False),
    'vendor/lib64/libcammw_util.so': blob_fixup()
        .call(blob_fixup_cammw_snaphandle, need_tmp_dir=False),
    'vendor/lib64/camx.provider-impl.so': blob_fixup()
        .replace_needed('libtinyxml2.so', 'libtinyxml2-v34.so'),

}  # fmt: skip

module = ExtractUtilsModule(
    'pdx237',
    'sony',
    blob_fixups=blob_fixups,
    lib_fixups=lib_fixups,
    namespace_imports=namespace_imports,
)

if __name__ == '__main__':
    utils = ExtractUtils.device_with_common(
        module, 'sm8550-common', module.vendor
    )
    utils.run()
