#!/bin/sh
set -eu
cd "$1"
host=build/tests/lifecycle
mkdir -p "$host"
stubs=tests/fixtures/android
old=tests/fixtures/lifecycle
flags='-std=c++20 -fno-exceptions -fsanitize=address,undefined -fno-omit-frame-pointer -g -Wno-attributes'
export ASAN_OPTIONS=detect_leaks=1
export UBSAN_OPTIONS=halt_on_error=1
g++ $flags '-D__attribute(x)=' -fPIC -shared -Wl,-z,nodelete -fvisibility=hidden -DSURFACELAB_SF_HOSTED -DSURFACELAB_INPUT_RELAY -Itests/sf_entry_stubs -I"$stubs" -Ijni/src jni/src/main.cpp jni/src/sf_input_client.cpp "$old/late_init.cpp" -pthread -ldl -o "$host/libsf_entry_fixture.so"
g++ $flags -Ijni/src tests/sf_entry_fixture.cpp -ldl -o "$host/surfaceflinger"
cp "$host/surfaceflinger" "$host/not_surfaceflinger"
"$host/not_surfaceflinger" "$host/libsf_entry_fixture.so" 0 none
"$host/surfaceflinger" "$host/libsf_entry_fixture.so" 2 none
"$host/surfaceflinger" "$host/libsf_entry_fixture.so" 2 input
"$host/surfaceflinger" "$host/libsf_entry_fixture.so" -19 display
"$host/surfaceflinger" "$host/libsf_entry_fixture.so" -5 window
"$host/surfaceflinger" "$host/libsf_entry_fixture.so" -5 renderer
"$host/surfaceflinger" "$host/libsf_entry_fixture.so" -38 api
g++ $flags -DSURFACELAB_INPUT_RELAY -Ijni "$old/loader_regression.cpp" jni/src/sf_input_server.cpp jni/src/sf_input_broker.cpp -ldl -o "$host/loader_regression"
"$host/loader_regression" dist/arm64-v8a/libsurface_lab.so dist/arm64-v8a/surface-lab
for mode in hosted standalone; do
    mode_flags=''
    if [ "$mode" = hosted ]; then mode_flags=-DSURFACELAB_SF_HOSTED; fi
    g++ $flags $mode_flags -include cstdio -I"$stubs" -Ijni/include/ImGui -Ijni/include/ImGui/backends -Ijni/include/Android_my_imgui -Ijni/include/Android_Graphics "$old/egl_regression.cpp" jni/src/Android_Graphics/OpenGLGraphics.cpp -o "$host/egl_$mode"
    "$host/egl_$mode"
done
g++ $flags -DSURFACELAB_INPUT_RELAY -Itests/fixtures/trace -Ijni "$old/trace_regression.cpp" jni/src/sf_input_server.cpp jni/src/sf_input_broker.cpp -ldl -o "$host/trace_regression"
"$host/trace_regression"
mkdir -p "$host/server-fixture"
g++ $flags -Ijni/src tests/sf_input_server_test.cpp jni/src/sf_input_client.cpp jni/src/sf_input_broker.cpp -pthread -o "$host/server-fixture/surfaceflinger"
"$host/server-fixture/surfaceflinger"

g++ $flags -fPIC -shared -Wl,-z,nodelete -Ijni/src tests/sf_loader_fixture.cpp -o "$host/libsf_loader_fixture.so"
g++ $flags -DSURFACELAB_INPUT_RELAY -Ijni tests/sf_loader_startup.cpp -ldl -o "$host/sf_loader_startup"
cp "$host/libsf_loader_fixture.so" "$host/libsf_loader_previous.so"
cp "$host/libsf_loader_fixture.so" "$host/libsf_loader_older.so"
"$host/sf_loader_startup" "$host/libsf_loader_fixture.so" "$host/libsf_loader_previous.so" "$host/libsf_loader_older.so"
g++ $flags -DSURFACELAB_INPUT_RELAY -Ijni tests/sf_launch_lock.cpp jni/src/sf_input_server.cpp jni/src/sf_input_broker.cpp -ldl -o "$host/sf_launch_lock"
"$host/sf_launch_lock"
