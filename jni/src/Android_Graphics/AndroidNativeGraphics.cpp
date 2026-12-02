/*
 * Create By MaySnowL (2025-08-15)
 * Android Native Graphics Renderer for ImGui
 * 卡顿请自行优化，该项目仅供参考
 */

#include "AndroidNativeGraphics.h"
#include <cstring>
#include <algorithm>
#include <cmath>

bool AndroidNativeGraphics::Create() {
    // 安卓原生窗口缓冲区设置
    int32_t result = ANativeWindow_setBuffersGeometry(m_Window, (int32_t)m_Width, (int32_t)m_Height, WINDOW_FORMAT_RGBA_8888);
    return result == 0;
}

void AndroidNativeGraphics::Setup() {
}

void AndroidNativeGraphics::PrepareFrame(bool resize) {
    if (!m_Window) {
        return;
    }
    
    if (resize) {
        // 重新设置缓冲区
        ANativeWindow_setBuffersGeometry(m_Window, (int32_t)m_Width, (int32_t)m_Height, WINDOW_FORMAT_RGBA_8888);
    }
    
    // 锁定窗口
    int lock_result = ANativeWindow_lock(m_Window, &m_WindowBuffer, nullptr);
    if (lock_result == 0) {
        if (!m_WindowBuffer.bits) {
            return;
        }
        
        // 获取帧缓冲区信息
        m_Framebuffer = static_cast<uint32_t*>(m_WindowBuffer.bits);
        m_BufferWidth = m_WindowBuffer.width;
        m_BufferHeight = m_WindowBuffer.height;
        m_BufferStride = m_WindowBuffer.stride;
        
        if (m_BufferWidth <= 0 || m_BufferHeight <= 0 || m_BufferStride <= 0) {
            ANativeWindow_unlockAndPost(m_Window);
            return;
        }
        
        size_t buffer_size = (size_t)m_BufferStride * m_BufferHeight * sizeof(uint32_t);
        if (buffer_size > 100 * 1024 * 1024) { 
            ANativeWindow_unlockAndPost(m_Window);
            return;
        }
        
        m_IsLocked = true;
        
        // 清空缓冲区
        memset(m_Framebuffer, 0, buffer_size);
    } else {
        m_IsLocked = false;
    }
}

void AndroidNativeGraphics::Render(ImDrawData* draw_data) {
    if (!m_IsLocked || !m_Framebuffer || !draw_data) {
        if (m_IsLocked && m_Window) {
            ANativeWindow_unlockAndPost(m_Window);
            m_IsLocked = false;
        }
        return;
    }
    
    // 处理绘制
    for (int n = 0; n < draw_data->CmdListsCount; n++) {
        const ImDrawList* cmd_list = draw_data->CmdLists[n];
        if (!cmd_list) continue;
        
        const ImDrawVert* vtx_buffer = cmd_list->VtxBuffer.Data;
        const ImDrawIdx* idx_buffer = cmd_list->IdxBuffer.Data;
        
        if (!vtx_buffer || !idx_buffer) continue;
        
        for (int cmd_i = 0; cmd_i < cmd_list->CmdBuffer.Size; cmd_i++) {
            const ImDrawCmd* pcmd = &cmd_list->CmdBuffer[cmd_i];
            
            if (pcmd->UserCallback != nullptr) {
                if (pcmd->UserCallback != ImDrawCallback_ResetRenderState) {
                    pcmd->UserCallback(cmd_list, pcmd);
                }
            } else {
                ProcessDrawCmd(pcmd, vtx_buffer, idx_buffer);
            }
            
            idx_buffer += pcmd->ElemCount;
        }
    }
    
    // 解锁并渲染
    if (m_IsLocked && m_Window) {
        ANativeWindow_unlockAndPost(m_Window);
        m_IsLocked = false;
    }
}

void AndroidNativeGraphics::ProcessDrawCmd(const ImDrawCmd* pcmd, const ImDrawVert* vtx_buffer, const ImDrawIdx* idx_buffer)
{
    int clip_x1 = (int)std::max(0.0f, pcmd->ClipRect.x);
    int clip_y1 = (int)std::max(0.0f, pcmd->ClipRect.y);
    int clip_x2 = (int)std::min((float)m_BufferWidth, pcmd->ClipRect.z);
    int clip_y2 = (int)std::min((float)m_BufferHeight, pcmd->ClipRect.w);
    
    if (clip_x1 >= clip_x2 || clip_y1 >= clip_y2) {
        return; 
    }
    
    AndroidNativeTextureData* texture = nullptr;
    if (pcmd->TextureId != 0) {
        for (auto* tex_data : m_Textures) {
            if ((uintptr_t)tex_data->DS == (uintptr_t)pcmd->TextureId) {
                texture = static_cast<AndroidNativeTextureData*>(tex_data);
                break;
            }
        }
    }
    
    for (unsigned int i = 0; i < pcmd->ElemCount; i += 3) {
        const ImDrawVert& v1 = vtx_buffer[idx_buffer[i]];
        const ImDrawVert& v2 = vtx_buffer[idx_buffer[i + 1]];
        const ImDrawVert& v3 = vtx_buffer[idx_buffer[i + 2]];
        
        if (!IsTriangleInClipRect(v1.pos, v2.pos, v3.pos, clip_x1, clip_y1, clip_x2, clip_y2)) {
            continue;
        }
        
        if (texture != nullptr) {
            DrawTexturedTriangleFast(v1, v2, v3, texture, clip_x1, clip_y1, clip_x2, clip_y2);
        } else {
            FillTriangleFast(v1, v2, v3, clip_x1, clip_y1, clip_x2, clip_y2);
        }
    }
}


void AndroidNativeGraphics::FillTriangleFast(const ImDrawVert& v1, const ImDrawVert& v2, const ImDrawVert& v3, int clip_x1, int clip_y1, int clip_x2, int clip_y2)
{
    const ImDrawVert* verts[3] = {&v1, &v2, &v3};
    if (verts[0]->pos.y > verts[1]->pos.y) std::swap(verts[0], verts[1]);
    if (verts[1]->pos.y > verts[2]->pos.y) std::swap(verts[1], verts[2]);
    if (verts[0]->pos.y > verts[1]->pos.y) std::swap(verts[0], verts[1]);
    
    int y_min = (int)std::max((float)clip_y1, verts[0]->pos.y);
    int y_max = (int)std::min((float)clip_y2 - 1, verts[2]->pos.y);
    
    if (y_min > y_max) return;
    
    for (int y = y_min; y <= y_max; y++) {
        float fy = (float)y + 0.5f;
        
        float x_intersections[2];
        int intersection_count = 0;

        for (int edge = 0; edge < 3 && intersection_count < 2; edge++) {
            const ImVec2& p1 = verts[edge]->pos;
            const ImVec2& p2 = verts[(edge + 1) % 3]->pos;
            
            if ((p1.y <= fy && fy < p2.y) || (p2.y <= fy && fy < p1.y)) {
                if (fabs(p2.y - p1.y) > 1e-6f) {
                    float t = (fy - p1.y) / (p2.y - p1.y);
                    float x = p1.x + t * (p2.x - p1.x);
                    x_intersections[intersection_count++] = x;
                }
            }
        }
        
        if (intersection_count == 2) {
            int x_start = (int)std::max((float)clip_x1, std::min(x_intersections[0], x_intersections[1]));
            int x_end = (int)std::min((float)clip_x2 - 1, std::max(x_intersections[0], x_intersections[1]));
            
            for (int x = x_start; x <= x_end; x++) {
                float w1, w2, w3;
                GetBarycentricCoords((float)x + 0.5f, fy, v1.pos, v2.pos, v3.pos, w1, w2, w3);
                
                uint32_t color = InterpolateColor(v1.col, v2.col, v3.col, w1, w2, w3);
                SetPixelFast(x, y, color);
            }
        }
    }
}


void AndroidNativeGraphics::DrawTexturedTriangleFast(const ImDrawVert& v1, const ImDrawVert& v2, const ImDrawVert& v3, AndroidNativeTextureData* texture, int clip_x1, int clip_y1, int clip_x2, int clip_y2) {
    if (!texture || !texture->pixels) return;

    int min_x = (int)std::max((float)clip_x1, std::min({v1.pos.x, v2.pos.x, v3.pos.x}));
    int max_x = (int)std::min((float)clip_x2 - 1, std::max({v1.pos.x, v2.pos.x, v3.pos.x}));
    int min_y = (int)std::max((float)clip_y1, std::min({v1.pos.y, v2.pos.y, v3.pos.y}));
    int max_y = (int)std::min((float)clip_y2 - 1, std::max({v1.pos.y, v2.pos.y, v3.pos.y}));

    float area = (v2.pos.x - v1.pos.x) * (v3.pos.y - v1.pos.y) - (v3.pos.x - v1.pos.x) * (v2.pos.y - v1.pos.y);
    if (fabs(area) < 1e-6f) return;
    float inv_area = 1.0f / area;
    
    for (int y = min_y; y <= max_y; y++) {
        for (int x = min_x; x <= max_x; x++) {
            float px = (float)x + 0.5f;
            float py = (float)y + 0.5f;

            float w1 = ((v2.pos.x - px) * (v3.pos.y - py) - (v3.pos.x - px) * (v2.pos.y - py)) * inv_area;
            float w2 = ((v3.pos.x - px) * (v1.pos.y - py) - (v1.pos.x - px) * (v3.pos.y - py)) * inv_area;
            float w3 = 1.0f - w1 - w2;

            if (w1 >= 0 && w2 >= 0 && w3 >= 0) {
                float u = v1.uv.x * w1 + v2.uv.x * w2 + v3.uv.x * w3;
                float v = v1.uv.y * w1 + v2.uv.y * w2 + v3.uv.y * w3;

                uint32_t tex_color = SampleTextureFast(texture, u, v);

                uint32_t vert_color = InterpolateColor(v1.col, v2.col, v3.col, w1, w2, w3);

                uint32_t final_color = BlendColors(tex_color, vert_color);
                SetPixelFast(x, y, final_color);
            }
        }
    }
}


inline void AndroidNativeGraphics::SetPixelFast(int x, int y, uint32_t color) {
    if (x < 0 || y < 0 || x >= m_BufferWidth || y >= m_BufferHeight) return;
    
    uint32_t* dst = &m_Framebuffer[y * m_BufferStride + x];
    uint8_t src_a = (color >> 24) & 0xFF;
    
    if (src_a == 255) {
        *dst = color;
    } else if (src_a > 0) {
        uint32_t dst_color = *dst;
        uint8_t inv_a = 255 - src_a;
        
        uint8_t final_r = ((color & 0xFF) * src_a + (dst_color & 0xFF) * inv_a) >> 8;
        uint8_t final_g = (((color >> 8) & 0xFF) * src_a + ((dst_color >> 8) & 0xFF) * inv_a) >> 8;
        uint8_t final_b = (((color >> 16) & 0xFF) * src_a + ((dst_color >> 16) & 0xFF) * inv_a) >> 8;
        
        *dst = (255 << 24) | (final_b << 16) | (final_g << 8) | final_r;
    }
}


inline uint32_t AndroidNativeGraphics::SampleTextureFast(AndroidNativeTextureData* texture, float u, float v) {
    u = std::max(0.0f, std::min(1.0f, u));
    v = std::max(0.0f, std::min(1.0f, v));
    
    int x = (int)(u * (texture->Width - 1));
    int y = (int)(v * (texture->Height - 1));
    
    return texture->pixels[y * texture->Width + x];
}


bool AndroidNativeGraphics::IsTriangleInClipRect(const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, int clip_x1, int clip_y1, int clip_x2, int clip_y2) {
    float min_x = std::min({p1.x, p2.x, p3.x});
    float max_x = std::max({p1.x, p2.x, p3.x});
    float min_y = std::min({p1.y, p2.y, p3.y});
    float max_y = std::max({p1.y, p2.y, p3.y});
    
    return !(max_x < clip_x1 || min_x > clip_x2 || max_y < clip_y1 || min_y > clip_y2);
}

void AndroidNativeGraphics::GetBarycentricCoords(float x, float y, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, float& w1, float& w2, float& w3) {
    float denom = (p2.y - p3.y) * (p1.x - p3.x) + (p3.x - p2.x) * (p1.y - p3.y);
    if (fabs(denom) < 1e-6f) {
        w1 = w2 = w3 = 1.0f / 3.0f;
        return;
    }
    
    w1 = ((p2.y - p3.y) * (x - p3.x) + (p3.x - p2.x) * (y - p3.y)) / denom;
    w2 = ((p3.y - p1.y) * (x - p3.x) + (p1.x - p3.x) * (y - p3.y)) / denom;
    w3 = 1.0f - w1 - w2;
}

uint32_t AndroidNativeGraphics::InterpolateColor(ImU32 c1, ImU32 c2, ImU32 c3, float w1, float w2, float w3) {
    uint8_t r = (uint8_t)((c1 & 0xFF) * w1 + (c2 & 0xFF) * w2 + (c3 & 0xFF) * w3);
    uint8_t g = (uint8_t)(((c1 >> 8) & 0xFF) * w1 + ((c2 >> 8) & 0xFF) * w2 + ((c3 >> 8) & 0xFF) * w3);
    uint8_t b = (uint8_t)(((c1 >> 16) & 0xFF) * w1 + ((c2 >> 16) & 0xFF) * w2 + ((c3 >> 16) & 0xFF) * w3);
    uint8_t a = (uint8_t)(((c1 >> 24) & 0xFF) * w1 + ((c2 >> 24) & 0xFF) * w2 + ((c3 >> 24) & 0xFF) * w3);
    
    return (a << 24) | (b << 16) | (g << 8) | r;
}

uint32_t AndroidNativeGraphics::BlendColors(uint32_t tex_color, uint32_t vert_color) {
    uint8_t tr = tex_color & 0xFF;
    uint8_t tg = (tex_color >> 8) & 0xFF;
    uint8_t tb = (tex_color >> 16) & 0xFF;
    uint8_t ta = (tex_color >> 24) & 0xFF;

    uint8_t vr = vert_color & 0xFF;
    uint8_t vg = (vert_color >> 8) & 0xFF;
    uint8_t vb = (vert_color >> 16) & 0xFF;
    uint8_t va = (vert_color >> 24) & 0xFF;
    
    uint8_t r = (tr * vr) >> 8;
    uint8_t g = (tg * vg) >> 8;
    uint8_t b = (tb * vb) >> 8;
    uint8_t a = (ta * va) >> 8;
    
    return (a << 24) | (b << 16) | (g << 8) | r;
}


bool AndroidNativeGraphics::UpdateFontTexture() {
    ImGuiIO &io = ImGui::GetIO();
    unsigned char* pixels;
    int tex_w, tex_h;

    // 获取字体纹理
    io.Fonts->GetTexDataAsRGBA32(&pixels, &tex_w, &tex_h);
    if (!pixels || tex_w <= 0 || tex_h <= 0) {
        return false;
    }

    AndroidNativeTextureData* texture = new AndroidNativeTextureData();
    texture->Width = tex_w;
    texture->Height = tex_h;
    texture->Channels = 4;
    texture->stride = tex_w;

    int pixel_count = tex_w * tex_h;
    texture->pixels = new uint32_t[pixel_count];

    // 转换像素
    for (int i = 0; i < pixel_count; i++) {
        uint8_t r = pixels[i * 4 + 0];
        uint8_t g = pixels[i * 4 + 1];
        uint8_t b = pixels[i * 4 + 2];
        uint8_t a = pixels[i * 4 + 3];
        
        texture->pixels[i] = (a << 24) | (b << 16) | (g << 8) | r;
    }

    texture->DS = (void*)(uintptr_t)texture;
    io.Fonts->SetTexID((ImTextureID)texture);

    m_Textures.push_back(texture);
    return true;
}

BaseTexData* AndroidNativeGraphics::LoadTexture(BaseTexData* tex_data, void* pixel_data) {
    auto* texture = new AndroidNativeTextureData();
    texture->Width = tex_data->Width;
    texture->Height = tex_data->Height;
    texture->Channels = tex_data->Channels;
    texture->stride = texture->Width;
    
    int pixel_count = texture->Width * texture->Height;
    texture->pixels = new uint32_t[pixel_count];
    
    unsigned char* input_pixels = static_cast<unsigned char*>(pixel_data);
    
    // 转换像素数据
    for (int i = 0; i < pixel_count; i++) {
        uint8_t r = input_pixels[i * 4 + 0];
        uint8_t g = input_pixels[i * 4 + 1];
        uint8_t b = input_pixels[i * 4 + 2];
        uint8_t a = input_pixels[i * 4 + 3];
        
        texture->pixels[i] = (a << 24) | (b << 16) | (g << 8) | r;
    }

    texture->DS = (void*)(uintptr_t)texture;
    return texture;
}

void AndroidNativeGraphics::RemoveTexture(BaseTexData* tex_data) {
    auto* texture = static_cast<AndroidNativeTextureData*>(tex_data);
    if (texture && texture->pixels) {
        delete[] texture->pixels;
        texture->pixels = nullptr;
    }
    delete texture;
}

void AndroidNativeGraphics::Cleanup() {
    for (auto* tex_data : m_Textures) {
        RemoveTexture(tex_data);
    }
    m_Textures.clear();
}

void AndroidNativeGraphics::PrepareShutdown() {

}
