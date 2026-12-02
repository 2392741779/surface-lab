#pragma once
#include "overlay_runtime.h"
struct GraphicsManager {
    enum { OPENGL };
    static std::unique_ptr<AndroidImgui> getGraphicsInterface(int) { return std::make_unique<AndroidImgui>(); }
};
