#!/bin/sh
set -eu
cd "$1"
mkdir -p build/tests build/preview
python3 tools/embed_assets.py --output build/generated/surface_lab/demo_font.h
export ASAN_OPTIONS=detect_leaks=1
export UBSAN_OPTIONS=halt_on_error=1
g++ -std=c++20 -DIMGUI_ENABLE_TEST_ENGINE -O0 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Ibuild/generated -Ijni/include -Ijni/include/ImGui -Ijni/src \
    tests/ui_smoke.cpp jni/src/ui/overlay_ui.cpp \
    jni/src/ImGui/imgui.cpp jni/src/ImGui/imgui_draw.cpp jni/src/ImGui/imgui_tables.cpp jni/src/ImGui/imgui_widgets.cpp \
    -o build/tests/ui
build/tests/ui build/preview
