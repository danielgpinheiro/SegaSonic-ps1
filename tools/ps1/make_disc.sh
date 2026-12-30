#!/bin/bash
# The PS1's disc image from your own ROM set, with everything on the way to it. From the repository, or a fresh clone of it:
#   tools/ps1/make_disc.sh FOLDER_OR_ZIP_OF_THE_ROM_SET
# It is not asked again once rom/ has the set. The image is made from your ROM: it is yours alone, never share it.
set -euo pipefail
cd "$(dirname "$0")/../.."
rom=${1:-}
for tool in cmake cc git python3 mipsel-none-elf-gcc mipsel-none-elf-g++; do
    command -v "$tool" >/dev/null || { echo "$tool is not there: docs/ps1/BUILD.md says where to get it" >&2; exit 1; }
done
python3 -c 'import numpy' 2>/dev/null || { echo "Python's numpy is not there: python3 -m pip install numpy" >&2; exit 1; }
python3 -c 'import sys; sys.path.insert(0, "tools/ps1/pack"); import liblz4; liblz4.load()'
python3 -c 'import sys; sys.path.insert(0, "tools/ps1/exe"); import disc; sys.exit(not disc.MKPSXISO.exists())' ||
    { echo "mkpsxiso is not there: on the PATH, or MKPSXISO=its/path (docs/ps1/BUILD.md)" >&2; exit 1; }
if [ -n "$rom" ]; then
    mkdir -p rom
    if [ -d "$rom" ]; then
        for file in "$rom"/*; do [ -f "$file" ] && cp -n "$file" rom/ || true; done
    else
        unzip -qnj "$rom" -d rom
    fi
fi
ls rom/*.ic* >/dev/null 2>&1 || { echo "which ROM set? tools/ps1/make_disc.sh FOLDER_OR_ZIP" >&2; exit 1; }
[ -f tools/core/data_formats.py ] && [ -f lan/CMakeLists.txt ] || git submodule update --init
make host
make ps1-data
make ps1
echo "The disc: $PWD/build/ps1/release/segasonic.cue"
