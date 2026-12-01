#!/usr/bin/env python3
#
# Generates the seed corpus for mvg_fuzzer: structurally-valid Magick
# Vector Graphics snippets. MVG is keyword-gated, so mutation from scratch
# almost never enters the parser; these structured seeds open it.
#
# Usage: gen_mvg_seeds.py <output.zip>

import sys
import zipfile

SEEDS = [
    "push graphic-context\nviewbox 0 0 64 64\nfill red\n"
    "rectangle 1,1 63,63\npop graphic-context",
    "push graphic-context\nstroke blue stroke-width 2\n"
    "polyline 1,1 32,32 63,1\npop graphic-context",
    "push graphic-context\nfill 'rgba(0,255,0,0.5)'\n"
    "circle 32,32 10,10\nellipse 32,32 20,10 0,360\npop graphic-context",
    "push graphic-context\nfont-size 12\ntext 2,30 'Hello MVG'\n"
    "pop graphic-context",
    "push graphic-context\naffine 1,0.1,-0.1,1,0,0\n"
    "roundrect 4,4 60,60 8,8\npop graphic-context",
    "push clip-path 'myclip'\npush graphic-context\n"
    "polygon 2,2 62,2 32,62\npop graphic-context\npop clip-path",
    "push graphic-context\ngradient linear 0,0 0,64\n"
    "image over 0,0 0,0 'xc:red'\npop graphic-context",
    "push graphic-context\nstroke-dasharray 4,2\nline 0,0 64,64\n"
    "arc 10,10 50,50 0,180\npop graphic-context",
    "push graphic-context\nstroke-antialias 0\nfill-opacity 0.5\n"
    "fill '#ff0000'\ncolor 32,32 point\npop graphic-context",
    "viewbox 0 0 64 64\npush graphic-context\ngravity center\n"
    "font-size 8\ntext 0,0 '%[filename]'\nrotate 45\n"
    "rectangle 4,4 60,60\npop graphic-context",
]


def main():
    if len(sys.argv) != 2:
        print('usage: gen_mvg_seeds.py <output.zip>')
        return 2
    with zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED) as archive:
        for index, seed in enumerate(SEEDS):
            archive.writestr('seed_%03d.mvg' % index, seed)
    print('mvg_fuzzer seed corpus: %d seeds -> %s' % (len(SEEDS), sys.argv[1]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
