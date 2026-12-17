// SPDX-License-Identifier: Apache-2.0
#pragma once

// 在黑白画布上取得数字的实际轮廓，裁去字体留白，给 16 像素的托盘留足空间。
static HBITMAP bitmap32(HDC dc, int size, DWORD*& pixels) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* raw = nullptr;
    HBITMAP image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
    pixels = static_cast<DWORD*>(raw);
    return image;
}

// 采样点到矩形的距离平方，用半径阈值生成圆角和描边。
static float cornerDistance(float x, float y, float l, float t, float r, float b) {
    float dx = x < l ? l-x : x > r ? x-r : 0;
    float dy = y < t ? t-y : y > b ? y-b : 0;
    return dx*dx + dy*dy;
}

struct Sample {
    COLORREF color;
    int alpha;
};

// 以 16 × 16 为逻辑坐标。耳机与电池分别合成，保留头梁内的透明区域。
static Sample badge(float x, float y, int level) {
    constexpr Sample outline{RGB(24,34,57), 205};
    constexpr Sample pearl{RGB(250,252,255), 248};
    float dx = x - 7.45f, dy = y - 4.8f;
    float band = dx*dx + dy*dy;
    float side = dx < 0 ? -dx : dx;
    float pad = cornerDistance(side,y,3.42f,3.89f,3.7f,5.44f);
    float shell = cornerDistance(side,y,4.13f,4.62f,4.20f,4.79f);
    if (pad < 1.34f || shell < 3.14f) {
        if (pad > .61f && (shell > 1.92f || side < 4.67f)) return outline;
        return y < 4.65f ? pearl : Sample{RGB(221,228,242),235};
    }
    if (y < 4.7f && band < 23.03f && band > 6.8f)
        return band > 19.4f || band < 9.5f ? outline : pearl;

    float body = cornerDistance(x,y,2.8f,8.1f,11.85f,13.2f);
    if (body > 2.8f*2.8f) {
        float tip = cornerDistance(x,y,14.85f,10.05f,14.85f,11.25f);
        if (x < 14.85f || tip > 1.15f*1.15f) return {0,0};
        return {RGB(232,235,244),145};
    }
    // 按电量从左向右填充，未填充部分透出任务栏的颜色。
    bool charged = x < 14.65f*level/100;
    if (body > 2.56f*2.56f) return {RGB(255,255,255),charged ? 250 : 185};
    if (charged) return {RGB(255,255,255),247};
    return {RGB(223,227,238),int(161 - (y-5.3f)*3)};
}

static HICON makeIcon(int level, int size) {
    constexpr int n = 144;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return nullptr;
    DWORD *glyph, *out;
    HBITMAP canvas = bitmap32(dc, n, glyph);
    HBITMAP color = bitmap32(dc, size, out);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    HFONT font = CreateFontW(-72,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,
                             DEFAULT_PITCH,L"Segoe UI");
    HICON icon = nullptr;
    if (canvas && color && mask && font) {
        auto old = SelectObject(dc, canvas);
        auto oldFont = SelectObject(dc, font);
        PatBlt(dc,0,0,n,n,BLACKNESS);
        SetTextColor(dc, RGB(255,255,255));
        SetBkMode(dc, TRANSPARENT);
        wchar_t label[8];
        if (level >= 0) StringCchPrintfW(label, ARRAYSIZE(label), L"%d", level);
        else StringCchCopyW(label, ARRAYSIZE(label), L"–");
        RECT rect{0,0,n,n};
        DrawTextW(dc, label, -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        SelectObject(dc, oldFont);
        SelectObject(dc, mask);
        PatBlt(dc,0,0,size,size,BLACKNESS);
        SelectObject(dc, old);
        GdiFlush();

        int left = n, top = n, right = 0, bottom = 0;
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
            if (!(glyph[y*n+x] & 255)) continue;
            if (x < left) left = x;
            if (x >= right) right = x+1;
            if (y < top) top = y;
            if (y >= bottom) bottom = y+1;
        }
        float w = level == 100 ? 12.9f : level >= 10 ? 11.3f : 5.9f;
        float h = level < 0 ? 1.65f : 7.65f;
        // 半透明深灰数字保留背景色，小尺寸下加深字形以保证对比度。
        int inkAlpha = size <= 24 ? 180 : 134;
        constexpr int samples = 6;
        constexpr int count = samples*samples;
        for (int py = 0; py < size; ++py) for (int px = 0; px < size; ++px) {
            int a = 0, r = 0, g = 0, b = 0;
            for (int j = 0; j < samples; ++j) for (int i = 0; i < samples; ++i) {
                float x = ((px*samples+i+.5f)*16)/(size*samples);
                float y = ((py*samples+j+.5f)*16)/(size*samples);
                Sample fill = badge(x,y,level);
                if (!fill.alpha) continue;
                float u = (x-7.4f)/w+.5f, v = (y-10.9f)/h+.5f;
                int ink = 0;
                if (u >= 0 && u < 1 && v >= 0 && v < 1 && right > left && bottom > top)
                    ink = glyph[(top+int(v*(bottom-top)))*n + left+int(u*(right-left))] & 255;
                // 数字从玻璃中镂出，按预乘 Alpha 对子像素求和。
                int background = fill.alpha*(255-ink);
                int foreground = inkAlpha*ink;
                auto channel = [=](int base, int text) {
                    return (base*background + text*foreground)/(255*255);
                };
                a += (background + foreground)/255;
                r += channel(GetRValue(fill.color), 24);
                g += channel(GetGValue(fill.color), 26);
                b += channel(GetBValue(fill.color), 35);
            }
            // CreateIconIndirect 的 32 位颜色位图需要独立的颜色与透明度。
            out[py*size+px] = a == 0 ? 0 : (DWORD(a/count)<<24) |
                ((r*255/a)<<16) | ((g*255/a)<<8) | (b*255/a);
        }
        ICONINFO info{TRUE,0,0,mask,color};
        icon = CreateIconIndirect(&info);
    }
    DeleteObject(font);
    DeleteObject(canvas);
    DeleteObject(color);
    DeleteObject(mask);
    DeleteDC(dc);
    return icon;
}
