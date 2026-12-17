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
        float w = level == 100 ? 14.6f : level >= 10 ? 13.5f : 7.4f;
        float h = level == 100 ? 9.1f : level < 0 ? 1.8f : 10.5f;
        // 用 16 × 16 逻辑坐标绘制圆角、上沿高光和磨砂色阶，低电量时切换为琥珀色。
        COLORREF tint = level < 0 ? RGB(171,187,208) :
                        level <= 20 ? RGB(255,128,65) : RGB(77,224,195);
        constexpr int samples = 6;
        constexpr int count = samples*samples;
        for (int py = 0; py < size; ++py) for (int px = 0; px < size; ++px) {
            int a = 0, r = 0, g = 0, b = 0;
            for (int j = 0; j < samples; ++j) for (int i = 0; i < samples; ++i) {
                float x = ((px*samples+i+.5f)*16)/(size*samples);
                float y = ((py*samples+j+.5f)*16)/(size*samples);
                float dx = x < 4.3f ? 4.3f-x : x > 11.7f ? x-11.7f : 0;
                float dy = y < 4.3f ? 4.3f-y : y > 11.7f ? y-11.7f : 0;
                float radius2 = dx*dx+dy*dy;
                if (radius2 > 18.49f) continue;
                float blend = (y*.8f+x*.2f)/16;
                if (radius2 > 14.1f) blend *= .48f;
                float u = (x-8)/w+.5f, v = (y-8)/h+.5f;
                int ink = 0;
                if (u >= 0 && u < 1 && v >= 0 && v < 1 && right > left && bottom > top)
                    ink = glyph[(top+int(v*(bottom-top)))*n + left+int(u*(right-left))] & 255;
                auto channel = [=](int base, int text) {
                    return (int(255-(255-base)*blend)*(255-ink) + text*ink)/255;
                };
                a += 255;
                r += channel(GetRValue(tint), 7);
                g += channel(GetGValue(tint), 26);
                b += channel(GetBValue(tint), 37);
            }
            out[py*size+px] = (DWORD(a/count)<<24) | ((r/count)<<16) | ((g/count)<<8) | (b/count);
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
