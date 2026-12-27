#!/bin/bash
set -eu
cd "$(dirname "$0")"
ams=${AMS_TREE:-deps/Atmosphere}
: "${DEVKITPRO:?Set DEVKITPRO to your devkitPro installation}"
if [ ! -e "$ams/.git" ] || [ ! -f deps/libultrahand/ultrahand.mk ]; then
    echo "Missing dependencies. Run git submodule update --init --recursive" >&2
    exit 1
fi
export LC_ALL=C
if [ -n "${OMNI_LIBNX:-}" ]; then
    export LIBNX="$(cd "$OMNI_LIBNX" && pwd)"
else
    nx=deps/libnx/nx
    if [ ! -f "$nx/Makefile" ]; then
        echo 'Run git submodule update --init --recursive' >&2
        exit 1
    fi
    make -C "$nx" -j6 lib/libnx.a
    export LIBNX="$PWD/build/libnx"
    mkdir -p "$LIBNX/include" "$LIBNX/lib"
    rsync -a "$nx/include/" "$nx/external/bsd/include/" "$LIBNX/include/"
    rsync -a "$nx/lib/libnx.a" "$LIBNX/lib/"
fi
export GIT_DIR="$(git -C "$ams" rev-parse --absolute-git-dir)"
export GIT_WORK_TREE="$(cd "$ams" && pwd)"

if [ -f libraries/libstratosphere/lib/nintendo_nx_arm64_armv8a/release/libstratosphere.a ]; then
    export ATMOSPHERE_CHECKED_LIBSTRATOSPHERE=1
fi
if [ ! -d libraries ]; then
  mkdir -p libraries
  rsync -a --exclude build --exclude out "$ams"/libraries/{config,libstratosphere,libvapours,libexosphere} libraries/
  cp "$ams"/atmosphere.mk .
  python3 - <<'PYTHON'
from pathlib import Path
p=Path("libraries/config/common.mk")
p.write_text(p.read_text().replace("git symbolic-ref --short HEAD","git symbolic-ref -q --short HEAD || git describe --tags --always"))
PYTHON
fi
python3 tools/patch_libstrat.py .
make -C sysmodules/sys-omnirec -j6
make -C sysmodules/omnirec-launch -j4
make -C sysmodules/omnirec-donor -j4
unset GIT_DIR GIT_WORK_TREE
make -C overlay -j5 NPROC=5
python3 tools/package.py
