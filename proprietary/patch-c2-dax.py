#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Patch Sony pdx256 vendor.dolby.media.c2-default-service-dax for Android 17.

In Android 17, ComponentStore::mMultiAccessUnitReflector grows:
- aidl::android::hardware::media::c2::utils::ComponentStore from 0x150 to 0x160
- android::hardware::media::c2::V1_0::utils::ComponentStore from 0x110 to 0x120

Patch both allocation sizes before the respective constructors run.
"""

import hashlib
import sys
from pathlib import Path

IN_SHA256 = "e9717dc7400199be97c874c30a25c022b6a82c208d50caae93ac88fb276ca148"
OUT_SHA256 = "fff076e68d9baa033db6d7cb4d41cb9799e001f4c27ce5396aa5ba76436e65cb"

PATCHES = [
    (0x49E8, bytes.fromhex("002a8052"), bytes.fromhex("002c8052")),
    (0x4B5C, bytes.fromhex("00228052"), bytes.fromhex("00248052")),
]


def main():
    if len(sys.argv) != 3:
        sys.exit(f"usage: {sys.argv[0]} <in> <out>")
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
