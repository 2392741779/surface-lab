// GraphicsManager.cpp
#include "GraphicsManager.h"
#include "VulkanGraphics.h"
#include "OpenGLGraphics.h"
#include "AndroidNativeGraphics.h"

std::unique_ptr<AndroidImgui> GraphicsManager::getGraphicsInterface(GraphicsAPI api) {
    switch (api) {
        case OPENGL: {
            std::unique_ptr<AndroidImgui> at = std::make_unique<OpenGLGraphics>();
            return at;
        }
        case VULKAN: {
            std::unique_ptr<AndroidImgui> at = std::make_unique<VulkanGraphics>();
            return at;
        }
        case ANDROID_NATIVE: { // 炒鸡无敌爆炸卡顿
            std::unique_ptr<AndroidImgui> at = std::make_unique<AndroidNativeGraphics>();
            return at;
        }
    }
    return nullptr;
}