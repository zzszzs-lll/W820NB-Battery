// SPDX-License-Identifier: Apache-2.0
#pragma once

// 32 位透明图标，像素顺序为 BGRA。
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

// 电池.svg 的图形和数字由 tray-art.ps1 在构建时栅格化，运行时只读内嵌的位图。
static const BYTE* trayMasks() {
    HINSTANCE module = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(module,MAKEINTRESOURCEW(200),RT_RCDATA);
    if (!res || SizeofResource(module,res) != 24*448) return nullptr;
    return static_cast<const BYTE*>(LockResource(LoadResource(module,res)));
}

static bool maskBit(const BYTE* bits, int x, int y) {
    return (bits[y*24 + x/8] & (1u << (x%8))) != 0;
}

static bool digitBit(const BYTE* bits, int glyph, float x, float y) {
    int col = int(x+32);
    int row = int(y+32);
    if (unsigned(col) >= 64 || unsigned(row) >= 64) return false;
    return maskBit(bits, (glyph%3)*64+col, 192+(glyph/3)*64+row);
}

static COLORREF trayColor() {
    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
        (hc.dwFlags & HCF_HIGHCONTRASTON)) return GetSysColor(COLOR_WINDOWTEXT);
    DWORD light = 0, bytes = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&bytes);
    return light ? RGB(23,23,23) : RGB(255,255,255);
}

static bool trayPoint(const BYTE* bits, int level, float x, float y, int size) {
    // 以原来的 24 px 竖版为基准。电池保持 14:19，收紧耳机与电池间的留白。
    const float px = (x-.5f)*24, py = y*24;
    constexpr float scale = 20.f/19.f;
    if (py < 4) {
        if (py >= 3.6f) return false;
        float sx = .5f + px*.174f/6.f;
        float sy = py/3.6f*.162f + .012f;
        return sx >= 0 && sx < 1 && maskBit(bits,int(sx*192),int(sy*192));
    }

    float dx = 7.f - (px < 0 ? -px : px)/scale;
    float stroke = size <= 24 ? 1.05f : 1.35f;
    float edge = dx < 2*stroke ? 4-dx/stroke : 0;
    float sx = .5f + (px < 0 ? -edge : edge)/17.7f;
    float sy = (3.45f+(py-4)*14.f/20.f)/17.7f;
    if (maskBit(bits,int(sx*192),int(sy*192))) return true;

    // 对整组数字使用统一的横纵缩放倍率，100 单独留出两侧间隙。
    float zoom = level == 100 ? 1.15f : 1.20f;
    if (size < 20 && level >= 10) zoom -= .09f;
    float tx = px/zoom;
    float v = (py-14.f)*38.f/(7.f*zoom);
    if (level >= 10 && level < 100) {
        float u = (tx<0 ? tx+2.5f : tx-2.5f)*6.4f;
        return digitBit(bits,tx<0 ? level/10 : level%10,u,v);
    }
    if (level == 100) return digitBit(bits,10,tx*56.f/(14.f*.66f),v);
    return digitBit(bits,level < 0 ? 11 : level,tx*24.f/4.2f,v);
}

static HICON makeIcon(int level, int size, COLORREF ink = trayColor()) {
    const BYTE* bits = trayMasks();
    if (!bits || size <= 0 || level > 100) return nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return nullptr;
    DWORD* out;
    HBITMAP color = bitmap32(dc,size,out);
    HBITMAP mask = CreateBitmap(size,size,1,1,nullptr);
    HICON icon = nullptr;
    if (color && mask) {
        auto old = SelectObject(dc,mask);
        PatBlt(dc,0,0,size,size,BLACKNESS);
        SelectObject(dc,old);
        DWORD rgb = RGB(GetBValue(ink),GetGValue(ink),GetRValue(ink));
        constexpr int samples = 8;
        constexpr int count = samples*samples;
        for (int py=0; py<size; ++py) for (int px=0; px<size; ++px) {
            int coverage = 0;
            for (int j=0; j<samples; ++j) for (int i=0; i<samples; ++i) {
                float x = (px*samples+i+.5f)/(size*samples);
                float y = (py*samples+j+.5f)/(size*samples);
                if (trayPoint(bits,level,x,y,size)) ++coverage;
            }
            DWORD alpha = (coverage*255+count/2)/count;
            if (size <= 32 && alpha) alpha += alpha*(255-alpha)/300;
            out[py*size+px] = alpha ? (alpha<<24) | rgb : 0;
        }
        ICONINFO info{TRUE,0,0,mask,color};
        icon = CreateIconIndirect(&info);
    }
    DeleteObject(color);
    DeleteObject(mask);
    DeleteDC(dc);
    return icon;
}
