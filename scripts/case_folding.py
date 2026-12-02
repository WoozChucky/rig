#!/usr/bin/env python3
# case_folding.py: writes src/case_folding.h, the table archive.cpp folds
# names' case with (issue #253), from the Unicode Character Database's
# CaseFolding.txt:
#
#   python3 scripts/case_folding.py CaseFolding.txt src/case_folding.h
#
# CaseFolding.txt is https://www.unicode.org/Public/UCD/latest/ucd/CaseFolding.txt.
# The table is its simple case folding: the mappings of status C (common)
# and S (simple), one code point to one, leaving out F (full, one to
# several, as German's sharp s to "ss") and T (Turkic, which only Turkish
# and Azeri text use).
#
# One mapping is added: U+0131, the dotless i, to U+0069, i. Its simple
# case folding is itself, but its upper case is I, as i's is, so a file
# system that compares names by their upper case could take the two for
# one. It's the only letter whose upper case folds to another letter than
# it does (checked against Python's unicodedata), so with it, two names
# that are the same in upper case fold to one here.
#
# rig refuses two names of an archive that fold alike, on every host. That
# is more than NTFS takes for one: it compares names in upper case by a
# table of its own, which keeps ı and i, ς and σ, ſ and s, and K and the
# Kelvin sign apart. But every pair NTFS takes for one folds alike, so each
# is refused, and refusing the rest too keeps the same archives unpacking
# on every host, and on other file systems that ignore case.
#
# The table is runs, to keep it short: code points `first` to `last`, every
# `step`th one (1, or 2 where upper and lower case alternate, as in Latin
# Extended-A), each folding to itself plus `delta`.

import sys

# The Unicode License v3's notice, which goes with every copy of the data.
LICENCE = '''UNICODE LICENSE V3

COPYRIGHT AND PERMISSION NOTICE

Copyright © 1991-2026 Unicode, Inc.

NOTICE TO USER: Carefully read the following legal agreement. BY
DOWNLOADING, INSTALLING, COPYING OR OTHERWISE USING DATA FILES, AND/OR
SOFTWARE, YOU UNEQUIVOCALLY ACCEPT, AND AGREE TO BE BOUND BY, ALL OF THE
TERMS AND CONDITIONS OF THIS AGREEMENT. IF YOU DO NOT AGREE, DO NOT
DOWNLOAD, INSTALL, COPY, DISTRIBUTE OR USE THE DATA FILES OR SOFTWARE.

Permission is hereby granted, free of charge, to any person obtaining a
copy of data files and any associated documentation (the "Data Files") or
software and any associated documentation (the "Software") to deal in the
Data Files or Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, and/or sell
copies of the Data Files or Software, and to permit persons to whom the
Data Files or Software are furnished to do so, provided that either (a)
this copyright and permission notice appear with all copies of the Data
Files or Software, or (b) this copyright and permission notice appear in
associated Documentation.

THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF
THIRD PARTY RIGHTS.

IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS NOTICE
BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT OR CONSEQUENTIAL DAMAGES,
OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THE DATA
FILES OR SOFTWARE.

Except as contained in this notice, the name of a copyright holder shall
not be used in advertising or otherwise to promote the sale, use or other
dealings in these Data Files or Software without prior written
authorization of the copyright holder.'''


def read_mappings(path):
    mappings = {}
    version = None
    for line in open(path, encoding='utf-8'):
        if version is None and line.startswith('# CaseFolding-'):
            version = line[len('# CaseFolding-'):].strip()
            if version.endswith('.txt'):
                version = version[:-len('.txt')]
        line = line.split('#', 1)[0].strip()
        if not line:
            continue
        code, status, mapping = [field.strip() for field in line.split(';')[:3]]
        if status in ('C', 'S'):
            mappings[int(code, 16)] = int(mapping, 16)
    mappings[0x0131] = 0x0069
    return version, mappings


def runs(mappings):
    out = []
    for code in sorted(mappings):
        delta = mappings[code] - code
        if out:
            first, last, step, run_delta = out[-1]
            gap = code - last
            if run_delta == delta and ((step == 0 and gap in (1, 2)) or gap == step):
                out[-1] = (first, code, gap, run_delta)
                continue
        out.append((code, code, 0, delta))
    return [(first, last, step or 1, delta) for first, last, step, delta in out]


def main():
    version, mappings = read_mappings(sys.argv[1])
    table = runs(mappings)
    licence = '\n'.join(('// ' + line).rstrip() for line in LICENCE.split('\n'))
    out = open(sys.argv[2], 'w', encoding='utf-8', newline='\n')
    print(f'''// case_folding.h: Unicode's simple case folding, for archive.cpp, which
// refuses two names of an archive that fold alike, on every host (issue
// #253): more pairs than Windows takes for one, every one of those among
// them. Written by scripts/case_folding.py from the Unicode Character
// Database's CaseFolding.txt, version {version}: its mappings of status C and
// S, and U+0131 to U+0069 (the script says why). Don't edit it: run the
// script again, as its header says.
//
// The data is Unicode's, under the Unicode License v3
// (https://www.unicode.org/license.txt), whose notice follows, as the
// licence asks of every copy:
//
{licence}
//
// Each run is the code points `first` to `last`, every `step`th one, each
// folding to itself plus `delta`; a code point in no run folds to itself.
// The runs are in order, and don't overlap.

#pragma once

#include "common.h"

struct Case_Fold_Run {{
    u32 first, last;
    u32 step;
    s32 delta;
}};

static const Case_Fold_Run CASE_FOLD_RUNS[] = {{''', file=out)
    for first, last, step, delta in table:
        print(f'    {{0x{first:04X}, 0x{last:04X}, {step}, {delta}}},', file=out)
    print('};', file=out)
    out.close()


main()
