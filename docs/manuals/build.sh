#!/bin/sh
# SPDX-License-Identifier: MIT
# Builds both manuals. Needs a C compiler, Python with "typst" and "matplotlib",
# and the fonts IBM Plex Sans and Mono (Ubuntu: fonts-ibm-plex).
set -eu
cd "$(dirname "$0")/../.."
out=build/manuals
mkdir -p "$out"

# The curves are calculated with the code of the driver and of the service.
"${CC:-cc}" -std=gnu11 -O2 -Wall -Wextra -Ilinux/tests/clock -Ilinux/driver -Iservice/src \
	-o "$out/data" docs/manuals/figures/data.c service/src/dsp.c -lm
"$out/data" "$out"
python3 docs/manuals/figures/plot.py "$out"

python3 - <<'END'
import typst

for source, pdf in (("reference-manual", "MCM-RM-002_Technical_Reference_Manual"),
                    ("user-manual", "MCM-UM-002_User_Manual")):
    typst.compile(f"docs/manuals/{source}.typ", output=f"docs/{pdf}.pdf", root=".")
    print(f"docs/{pdf}.pdf")
END
