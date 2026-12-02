LOCAL_PATH := $(call my-dir)

# SurfaceLab overlay. The existing hosting/input implementation is kept intact.
include $(CLEAR_VARS)
LOCAL_MODULE := surface_lab
LOCAL_CPPFLAGS := -std=c++20 -fvisibility=hidden
LOCAL_CPPFLAGS += -DSURFACELAB_SF_HOSTED=1 -DSURFACELAB_INPUT_RELAY=1
LOCAL_CPPFLAGS += -DVK_USE_PLATFORM_ANDROID_KHR -DIMGUI_IMPL_VULKAN_NO_PROTOTYPES
LOCAL_CPPFLAGS += -DIMGUI_DISABLE_DEBUG_TOOLS -DIMGUI_DISABLE_DEMO_WINDOWS
LOCAL_LDFLAGS := -Wl,-z,nodelete -Wl,--exclude-libs,ALL
LOCAL_C_INCLUDES := $(LOCAL_PATH)/include $(LOCAL_PATH)/src
LOCAL_C_INCLUDES += $(LOCAL_PATH)/include/Android_Graphics
LOCAL_C_INCLUDES += $(LOCAL_PATH)/include/Android_my_imgui
LOCAL_C_INCLUDES += $(LOCAL_PATH)/include/Android_touch
LOCAL_C_INCLUDES += $(LOCAL_PATH)/include/My_Utils
LOCAL_C_INCLUDES += $(LOCAL_PATH)/include/ImGui $(LOCAL_PATH)/include/ImGui/backends
LOCAL_SRC_FILES := src/main.cpp src/overlay_runtime.cpp src/ui/overlay_ui.cpp
LOCAL_SRC_FILES += src/Android_touch/SfTouch.cpp src/sf_input_client.cpp src/sf_input_broker.cpp
LOCAL_SRC_FILES += src/Android_Graphics/AndroidNativeGraphics.cpp
LOCAL_SRC_FILES += src/Android_Graphics/GraphicsManager.cpp src/Android_Graphics/OpenGLGraphics.cpp
LOCAL_SRC_FILES += src/Android_Graphics/VulkanGraphics.cpp src/Android_Graphics/vulkan_wrapper.cpp
LOCAL_SRC_FILES += src/Android_my_imgui/AndroidImgui.cpp src/Android_my_imgui/my_imgui_impl_android.cpp
LOCAL_SRC_FILES += src/ImGui/imgui.cpp src/ImGui/imgui_draw.cpp
LOCAL_SRC_FILES += src/ImGui/imgui_tables.cpp src/ImGui/imgui_widgets.cpp
LOCAL_SRC_FILES += src/ImGui/backends/imgui_impl_opengl3.cpp src/ImGui/backends/imgui_impl_vulkan.cpp
LOCAL_SRC_FILES += src/My_Utils/stb_image.cpp
LOCAL_LDLIBS := -llog -landroid -lEGL -lGLESv3 -ldl -lm
include $(BUILD_SHARED_LIBRARY)

# Launcher. Build the shared library first, then embed its exact bytes.
include $(CLEAR_VARS)
LOCAL_MODULE := surface-lab
LOCAL_SRC_FILES := src/sf_loader.cpp src/sf_input_server.cpp src/sf_input_broker.cpp
LOCAL_CPPFLAGS := -std=c++20 -Wall -Wextra -fvisibility=hidden -DSURFACELAB_INPUT_RELAY=1
SURFACELAB_EMBED ?= 1
ifeq ($(SURFACELAB_EMBED),1)
LOCAL_SRC_FILES += src/sf_payload.S
LOCAL_CPPFLAGS += -DSURFACELAB_EMBED_PAYLOAD=1
endif
SURFACELAB_DEMO_AUTH ?= 1
ifeq ($(SURFACELAB_DEMO_AUTH),1)
LOCAL_CPPFLAGS += -DSURFACELAB_DEMO_AUTH=1
endif
LOCAL_LDLIBS := -ldl
include $(BUILD_EXECUTABLE)
