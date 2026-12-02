#pragma once

#include "AndroidImgui.h"
#include "TouchHelperA.h"
#include "native_surface/ANativeWindowCreator.h"

extern std::unique_ptr<AndroidImgui> graphics;
extern ANativeWindow *overlayWindow;
extern android::ANativeWindowCreator::DisplayInfo displayInfo;
extern int inputLongEdge, inputShortEdge;
extern int surfaceWidth, surfaceHeight;
extern bool overlayRunning;
extern bool secureSurface;

void RefreshDisplayInfo();
void BeginOverlayFrame();
void InitializeOverlayUi();
void RenderOverlayUi(bool *running);
