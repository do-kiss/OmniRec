#!/bin/bash
set -eu
cd "$(dirname "$0")"
py=${PYTHON:-python3}
"$py" test.py
"$py" gap.py
"$py" pause.py
"$py" audio_fallback.py
"$py" pin_retry.py
"$py" early_guard.py
"$py" frame_copy.py
"$py" home_resync.py
c++ -O2 -std=c++20 -I../common -I../sysmodules/sys-omnirec/source -I../overlay/source test_features.cpp -o test_features
./test_features
"$py" storage.py
"$py" runtime_log.py
"$py" background.py
"$py" capture_button.py
"$py" shortcut_ui.py
"$py" home_pause.py
"$py" timer.py
"$py" mapping_probe.py
"$py" resident.py
"$py" managed_session.py
"$py" bar_labels.py
if [ -f ../sysmodules/sys-omnirec/out/nintendo_nx_arm64_armv8a/release/sys-omnirec.nsp ]; then
    "$py" hot_update.py
fi
"$py" offline_delete.py
"$py" drain.py
"$py" controller.py
"$py" menu_memory.py
"$py" menu_plane.py
card=$(mktemp -d)
trap 'rm -f "$card/test_menu_card" "$card/test_hud"; rmdir "$card"' EXIT
c++ -O2 -std=c++20 -I../common test_menu_card.cpp -o "$card/test_menu_card"
"$card/test_menu_card"
cc -O2 -std=c11 -I../common test_hud.c -lm -o "$card/test_hud"
"$card/test_hud"
"$py" conflict.py
