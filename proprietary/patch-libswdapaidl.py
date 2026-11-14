#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Patch the Sony pdx256 libswdapaidl.so for non-Sony devices.

Input: the blob from the pdx256 dump, after the patchelf of
libaudio_aidl_conversion_common_ndk.so -> *_prebuilt.so
(SHA256 93b4dc3a...).

1. DapSwEffectContext::init() passes the result of the Sony device check
   (dolby::DlbGenClass2::check(), which compares ro.product.brand,
   ro.product.manufacturer and ro.product.vendor_dlkm.{model,name} with
   Sony / pdx256) to Dap2Process. When it fails, Dap2Process clears every
   feature enable in init() and setParam(): the effect runs but its output
   equals its input. 0x2786bc "and w3, w21, #1" -> "mov w3, #1".

2. The effect descriptor type fa81dbde-... is not the Dolby type that
   AudioFlinger exempts from global effect suspension (SL_IID_DAP,
   46d279d9-...). With the Sony type, enabling the DAP while music is
   playing leaves it suspended (the music stream has its own effect).
"""

import hashlib
import sys
from pathlib import Path

IN_SHA256 = "93b4dc3aa06f4f48a9d116748ff1a12bb2f1c70793f9a5fe7c5cd068cbe05d40"
OUT_SHA256 = "57b903b24204e96dd5c7c7db26af1e1aeb2638f0910b02effaee99a77d44fc92"

PATCHES = [
    (0x2786BC, bytes.fromhex("a3020012"), bytes.fromhex("23008052")),
    (0x13DB9D, b"fa81dbde-588b-11ed-9b6a-0242ac120002",
     b"46d279d9-9be7-453d-9d7c-ef937f675587"),
]


def main():
    if len(sys.argv) != 3:
        sys.exit(f"usage: {sys.argv[0]} <in.so> <out.so>")
    data = bytearray(Path(sys.argv[1]).read_bytes())
    if hashlib.sha256(data).hexdigest() != IN_SHA256:
        sys.exit("unexpected input SHA256")
    for offset, old, new in PATCHES:
        if data[offset:offset + len(old)] != old:
            sys.exit(f"unexpected bytes at {offset:#x}")
        data[offset:offset + len(old)] = new
    if hashlib.sha256(data).hexdigest() != OUT_SHA256:
        sys.exit("unexpected output SHA256")
    Path(sys.argv[2]).write_bytes(data)


if __name__ == "__main__":
    main()
