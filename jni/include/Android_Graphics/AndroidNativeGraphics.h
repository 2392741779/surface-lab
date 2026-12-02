/*
 * Create By MaySnowL (2025-08-15)
 * Android Native Graphics Renderer for ImGui
 * 卡顿请自行优化，该项目仅供参考
 */

#ifndef ANDROIDIMGUI_ANDROIDNATIVEGRAPHICS_H
#define ANDROIDIMGUI_ANDROIDNATIVEGRAPHICS_H

#include "AndroidImgui.h"
#include "imgui.h"
#include <android/native_window.h>
#include <memory>
#include <vector>

class AndroidNativeGraphics : public AndroidImgui
{
private:
    struct AndroidNativeTextureData : BaseTexData
    {
        uint32_t *pixels = nullptr;
        int stride = 0;

        ~AndroidNativeTextureData()
        {
            if (pixels)
            {
                delete[] pixels;
                pixels = nullptr;
            }
        }
    };


    ANativeWindow_Buffer m_WindowBuffer;
    uint32_t *m_Framebuffer = nullptr;  // 帧缓冲区指针
    bool m_IsLocked = false;            // 缓冲区锁定状态
    int m_BufferWidth = 0;              // 缓冲区宽度
    int m_BufferHeight = 0;             // 缓冲区高度
    int m_BufferStride = 0;             // 缓冲区步长


    inline void SetPixelFast(int x, int y, uint32_t color);
    void FillTriangleFast(const ImDrawVert &v1, const ImDrawVert &v2, const ImDrawVert &v3, int clip_x1, int clip_y1, int clip_x2, int clip_y2);
    void DrawTexturedTriangleFast(const ImDrawVert &v1, const ImDrawVert &v2, const ImDrawVert &v3, AndroidNativeTextureData *texture, int clip_x1, int clip_y1, int clip_x2, int clip_y2);
    inline uint32_t SampleTextureFast(AndroidNativeTextureData *texture, float u, float v);
    

    bool IsTriangleInClipRect(const ImVec2 &p1, const ImVec2 &p2, const ImVec2 &p3, int clip_x1, int clip_y1, int clip_x2, int clip_y2);
    void GetBarycentricCoords(float x, float y, const ImVec2 &p1, const ImVec2 &p2, const ImVec2 &p3, float &w1, float &w2, float &w3);
    uint32_t InterpolateColor(ImU32 c1, ImU32 c2, ImU32 c3, float w1, float w2, float w3);
    uint32_t BlendColors(uint32_t tex_color, uint32_t vert_color);

public:
    AndroidNativeGraphics()
    {
        // 初始化
        m_Framebuffer = nullptr;
        m_IsLocked = false;
        m_BufferWidth = 0;
        m_BufferHeight = 0;
        m_BufferStride = 0;

        // 清空缓冲区
        memset(&m_WindowBuffer, 0, sizeof(m_WindowBuffer));
        memset(RenderName, 0, sizeof(RenderName));
        strncpy(RenderName, "Android", sizeof(RenderName) - 1);
    }

    virtual ~AndroidNativeGraphics() = default;

    // 虚函数
    bool Create() override;                                                        // 创建渲染器
    void Setup() override;                                                         // 设置渲染器
    void PrepareFrame(bool resize) override;                                       // 准备帧
    void Render(ImDrawData *drawData) override;                                    // 渲染帧
    void PrepareShutdown() override;                                               // 准备关闭
    void Cleanup() override;                                                       // 清理资源
    BaseTexData *LoadTexture(BaseTexData *tex_data, void *pixel_data) override;    // 加载纹理
    void RemoveTexture(BaseTexData *tex_data) override;                            // 移除纹理
    bool UpdateFontTexture() override;                                             // 更新字体纹理

private:
    // 处理绘制
    void ProcessDrawCmd(const ImDrawCmd *pcmd, const ImDrawVert *vtx_buffer, const ImDrawIdx *idx_buffer);
};

#endif // ANDROIDIMGUI_ANDROIDNATIVEGRAPHICS_H
