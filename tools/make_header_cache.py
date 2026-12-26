"""Merge the ESP32 SDK's ~370 include folders into one, so the compiler finds headers at once.

Without this, GCC looks for every header in up to 370 folders. On Windows each of those
failed lookups is slow, and it repeats about 1,300 times for every source file.

Only headers with a unique relative path are copied. A name that exists in more than one
folder is left out, so the compiler still finds it through the original folders in the
original order. The original folders all stay on the command line after these ones.

Usage: make_header_cache.py <compiler.sdk.path> <g++ path> <output folder>
Writes sdk/, cxx/, flags_c.txt and flags_cpp.txt (GCC response files).
"""
import os
import shutil
import subprocess
import sys

HEADER_TYPES = {'.h', '.hpp', '.hh', '.inc', '.ipp', '.tcc', '.def', ''}


def system_dirs(gxx, sdk):
    # The real flags matter: -fno-rtti selects a different C++ library folder.
    flags = os.path.join(sdk, 'flags', 'cpp_flags').replace('\\', '/')
    text = subprocess.run([gxx, '@' + flags, '-E', '-v', '-x', 'c++', os.devnull, '-o', os.devnull],
                          capture_output=True, text=True, check=True).stderr
    block = text.split('#include <...> search starts here:')[1].split('End of search list.')[0]
    return [os.path.normpath(line.strip()) for line in block.splitlines() if line.strip()]


def main():
    sdk, gxx, out = sys.argv[1:4]
    tokens = open(os.path.join(sdk, 'flags', 'includes')).read().split()
    sdk_dirs = [os.path.join(sdk, 'include', tokens[i + 1])
                for i in range(len(tokens) - 1) if tokens[i] == '-iwithprefixbefore']
    if len(sdk_dirs) < 50:
        sys.exit('unexpected SDK layout')
    found = {}
    for kind, dirs in (('sdk', sdk_dirs), ('cxx', system_dirs(gxx, sdk))):
        for base in map(os.path.normpath, dirs):
            for root, _, names in os.walk(base):
                for name in names:
                    if os.path.splitext(name)[1].lower() in HEADER_TYPES:
                        path = os.path.join(root, name)
                        rel = os.path.relpath(path, base)
                        found.setdefault(rel.lower(), {})[os.path.normcase(path)] = (kind, path, rel)
    shutil.rmtree(out, ignore_errors=True)
    copied = 0
    for places in found.values():
        if len(places) == 1:
            kind, path, rel = next(iter(places.values()))
            target = os.path.join(out, kind, rel)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            shutil.copy2(path, target)
            copied += 1
    base = os.path.abspath(out).replace('\\', '/')
    with open(os.path.join(out, 'flags_c.txt'), 'w') as f:
        f.write('"-I%s/sdk"\n' % base)
    # Written last: the build script takes this file to mean the cache is complete.
    with open(os.path.join(out, 'flags_cpp.txt'), 'w') as f:
        f.write('"-I%s/sdk" "-I%s/cxx"\n' % (base, base))
    print('Header cache: %d headers copied, %d shared names left in place' % (copied, len(found) - copied))


main()
