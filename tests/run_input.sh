#!/bin/sh
set -eu
cd "$1"
mkdir -p build/tests
export ASAN_OPTIONS=detect_leaks=1
export UBSAN_OPTIONS=halt_on_error=1
g++ -std=c++20 -O0 -g -fno-exceptions -fsanitize=address,undefined -fno-omit-frame-pointer -pthread -Wno-unused-result \
    -Itests/fixtures/android -Ijni/src -Ijni/include/Android_touch -Ijni/include/ImGui \
    tests/sf_input_test.cpp jni/src/sf_input_client.cpp jni/src/sf_input_broker.cpp \
    jni/src/ImGui/imgui.cpp jni/src/ImGui/imgui_draw.cpp jni/src/ImGui/imgui_tables.cpp jni/src/ImGui/imgui_widgets.cpp \
    -o build/tests/input
build/tests/input
