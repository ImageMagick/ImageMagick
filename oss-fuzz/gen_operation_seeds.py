#!/usr/bin/env python3
#
# Generates the seed corpus for operation_fuzzer from the AFL test-case
# images unpacked in $SRC/afl_testcases.
#
# Seeds are real images with valid magic bytes so MagickReadImageBlob
# succeeds and the MagickWand operation phase is reachable from the first
# fuzzer generations. The mutation-resistant gate here is the decoder
# magic, which is why a seed corpus (and not a dictionary) is the right
# carrying artefact for this target.
#
# Usage: gen_operation_seeds.py <afl_testcases-dir> <output.zip>

import os
import sys
import zipfile

MAX_SIZE = 8192   # must stay within utils.cc IsInvalidSize bounds
MAX_SEEDS = 128
PER_EXT = 20      # diversity cap per extension


def main():
    if len(sys.argv) != 3:
        print('usage: gen_operation_seeds.py <afl_testcases-dir> <output.zip>')
        return 2
    root, out = sys.argv[1], sys.argv[2]
    candidates = []
    for dirpath, _, filenames in os.walk(root):
        for name in sorted(filenames):
            path = os.path.join(dirpath, name)
            try:
                size = os.path.getsize(path)
            except OSError:
                continue
            if size < 8 or size > MAX_SIZE:
                continue
            try:
                with open(path, 'rb') as handle:
                    candidates.append((name, handle.read()))
            except OSError:
                continue
        if len(candidates) >= 1024:
            break
    candidates.sort(key=lambda item: (os.path.splitext(item[0])[1].lower(),
                                      len(item[1])))
    picked = []
    seen_ext = {}
    for name, data in candidates:
        ext = os.path.splitext(name)[1].lower()
        if seen_ext.get(ext, 0) >= PER_EXT:
            continue
        seen_ext[ext] = seen_ext.get(ext, 0) + 1
        picked.append((name, data))
        if len(picked) >= MAX_SEEDS:
            break
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as archive:
        for index, (name, data) in enumerate(picked):
            archive.writestr('seed_%03d_%s' % (index, os.path.basename(name)),
                             data)
    print('operation_fuzzer seed corpus: %d seeds -> %s' % (len(picked), out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
