# SPDX-License-Identifier: GPL-3.0-only
# Meshtastic's ESP-IDF include list alone can exceed the old GCC driver's
# CreateProcess limit on Windows, even when SCons uses a response file.
# Shorten only existing include-directory spellings, not files or contents.
import os
from functools import lru_cache

Import("env")

if os.name == "nt":
    import ctypes
    from ctypes import wintypes

    get_short_path = ctypes.WinDLL("kernel32", use_last_error=True).GetShortPathNameW
    get_short_path.argtypes = (wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD)
    get_short_path.restype = wintypes.DWORD

    @lru_cache(maxsize=2048)
    def short_directory(path):
        output = ctypes.create_unicode_buffer(32768)
        count = get_short_path(path, output, len(output))
        return output.value if 0 < count < len(output) else path

    def short_includes(env):
        return [short_directory(env.Dir(env.subst(str(path))).get_abspath())
                for path in env.get("CPPPATH", [])]

    # This lazy expression is inherited by library/framework clones and reads
    # each clone's final CPPPATH, after PlatformIO has populated SDK includes.
    env.Replace(
        OMX_SHORT_CPPPATH=short_includes,
        _CPPINCFLAGS="${_concat(INCPREFIX, OMX_SHORT_CPPPATH(__env__), INCSUFFIX, __env__, RDirs, TARGET, SOURCE, affect_signature=False)}",
    )
