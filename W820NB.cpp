// SPDX-License-Identifier: Apache-2.0
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <ws2bth.h>
#include <bluetoothapis.h>
#include <strsafe.h>
#include "icon.h"

namespace {
constexpr wchar_t model[] = L"EDIFIER W820NB 双金标版";
constexpr GUID service = {0xedf00000,0xedfe,0xdfed,{0xfe,0xdf,0xed,0xfe,0xdf,0xed,0xfe,0xdf}};
constexpr int offline = -1, failed = -2, initial = -3;
constexpr UINT trayMessage = WM_APP + 1, resultMessage = WM_APP + 2;
constexpr UINT timerId = 1;
constexpr DWORD interval = 60000;

BTH_ADDR connectedHeadset() {
    BLUETOOTH_DEVICE_SEARCH_PARAMS search{};
    search.dwSize = sizeof(search);
    search.fReturnConnected = TRUE;
    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);
    auto it = BluetoothFindFirstDevice(&search, &info);
    if (!it) return 0;
    BTH_ADDR address = 0;
    do {
        if (info.fConnected && info.fAuthenticated && wcscmp(info.szName, model) == 0) {
            address = info.Address.ullLong;
            break;
        }
    } while (BluetoothFindNextDevice(it, &info));
    BluetoothFindDeviceClose(it);
    return address;
}

// 只接受完整且校验正确的 D0 回包。协议参考 wh201906/mEDIFIER 的 W820NB_Double_Gold.txt。
int parseLevel(const BYTE* data, int size) {
    for (int i = 0; i + 6 <= size; ++i) {
        const BYTE* p = data + i;
        if (p[0] != 0xbb || p[1] != 2 || p[2] != 0xd0 || p[3] > 100) continue;
        int sum = 0x2019 + p[0] + p[1] + p[2] + p[3];
        if (sum == (p[4] << 8 | p[5])) return p[3];
    }
    return failed;
}

bool waitSocket(SOCKET s, bool writing, DWORD ms) {
    fd_set ready{}, error{};
    FD_SET(s, &ready);
    FD_SET(s, &error);
    timeval timeout{long(ms / 1000), long(ms % 1000) * 1000};
    int count = select(0, writing ? nullptr : &ready, writing ? &ready : nullptr, &error, &timeout);
    return count > 0 && !FD_ISSET(s, &error) && FD_ISSET(s, &ready);
}

int query(SOCKET s, BTH_ADDR address) {
    SOCKADDR_BTH remote{};
    remote.addressFamily = AF_BTH;
    remote.btAddr = address;
    remote.serviceClassId = service;
    u_long nonblocking = 1;
    if (ioctlsocket(s, FIONBIO, &nonblocking)) return failed;
    if (connect(s, reinterpret_cast<sockaddr*>(&remote), sizeof(remote)) == SOCKET_ERROR) {
        if (WSAGetLastError() != WSAEWOULDBLOCK || !waitSocket(s, true, 5000)) return failed;
    }
    constexpr BYTE request[]{0xaa, 0x01, 0xd0, 0x21, 0x94};
    if (send(s, reinterpret_cast<const char*>(request), sizeof(request), 0) != sizeof(request))
        return failed;

    BYTE data[512];
    int used = 0;
    ULONGLONG start = GetTickCount64();
    while (used < int(sizeof(data))) {
        DWORD elapsed = DWORD(GetTickCount64() - start);
        if (elapsed >= 4000 || !waitSocket(s, false, 4000 - elapsed)) break;
        int n = recv(s, reinterpret_cast<char*>(data + used), int(sizeof(data)) - used, 0);
        if (n <= 0) break;
        used += n;
        int level = parseLevel(data, used);
        if (level >= 0) return level;
    }
    return failed;
}

int readLevel() {
    BTH_ADDR address = connectedHeadset();
    if (!address) return offline;
    SOCKET s = socket(AF_BTH, SOCK_STREAM, BTHPROTO_RFCOMM);
    if (s == INVALID_SOCKET) return failed;
    int level = query(s, address);
    closesocket(s);
    return level;
}

NOTIFYICONDATAW tray{};
bool busy = false;
int level = initial;
UINT taskbarCreated;

void publishIcon(bool add) {
    HICON icon = makeIcon(level, GetSystemMetrics(SM_CXSMICON));
    if (!icon) return;
    if (tray.hIcon) DestroyIcon(tray.hIcon);
    tray.hIcon = icon;
    tray.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP | NIF_MESSAGE;
    if (!add && Shell_NotifyIconW(NIM_MODIFY, &tray)) return;
    if (Shell_NotifyIconW(NIM_ADD, &tray)) {
        tray.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &tray);
    }
}

void updateLevel(int value) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t label[32];
    if (value >= 0) StringCchPrintfW(label, ARRAYSIZE(label), L"%d%%", value);
    else StringCchCopyW(label, ARRAYSIZE(label), value == offline ? L"耳机未连接" : L"暂时无法读取");
    StringCchPrintfW(tray.szTip, ARRAYSIZE(tray.szTip), L"%s\n%s  ·  %02u:%02u:%02u 更新",
                     model, label, now.wHour, now.wMinute, now.wSecond);
    if (level == value) {
        tray.uFlags = NIF_TIP | NIF_SHOWTIP;
        if (Shell_NotifyIconW(NIM_MODIFY, &tray)) return;
    }
    level = value;
    publishIcon(false);
}

DWORD WINAPI worker(void* window) {
    int result = readLevel();
    PostMessageW(static_cast<HWND>(window), resultMessage, 0, result);
    return 0;
}

void refresh(HWND window) {
    if (busy) return;
    busy = true;
    HANDLE thread = CreateThread(nullptr, 0, worker, window, 0, nullptr);
    if (thread) CloseHandle(thread);
    else {
        busy = false;
        updateLevel(failed);
    }
}

void menu(HWND window, POINT pt) {
    HMENU popup = CreatePopupMenu();
    if (!popup) return;
    AppendMenuW(popup, busy ? MF_GRAYED : MF_STRING, 1, busy ? L"正在刷新…" : L"刷新电量");
    AppendMenuW(popup, MF_STRING, 2, L"退出");
    SetForegroundWindow(window);
    int choice = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
                                pt.x, pt.y, 0, window, nullptr);
    DestroyMenu(popup);
    PostMessageW(window, WM_NULL, 0, 0);
    if (choice == 1) refresh(window);
    if (choice == 2) DestroyWindow(window);
}

LRESULT CALLBACK windowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == taskbarCreated && taskbarCreated) { publishIcon(true); return 0; }
    switch (msg) {
    case WM_CREATE:
        tray.cbSize = sizeof(tray);
        tray.hWnd = window;
        tray.uID = 1;
        tray.uCallbackMessage = trayMessage;
        StringCchPrintfW(tray.szTip, ARRAYSIZE(tray.szTip), L"%s\n正在读取电量…", model);
        publishIcon(true);
        SetTimer(window, timerId, interval, nullptr);
        refresh(window);
        return 0;
    case WM_TIMER:
        if (wp == timerId) refresh(window);
        return 0;
    case WM_DPICHANGED:
    case WM_DISPLAYCHANGE:
        publishIcon(false);
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC) refresh(window);
        return TRUE;
    case resultMessage:
        busy = false;
        updateLevel(int(lp));
        return 0;
    case trayMessage:
        switch (LOWORD(lp)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
            refresh(window);
            break;
        case WM_CONTEXTMENU:
            menu(window, {GET_X_LPARAM(wp), GET_Y_LPARAM(wp)});
            break;
        }
        return 0;
    case WM_DESTROY:
        KillTimer(window, timerId);
        Shell_NotifyIconW(NIM_DELETE, &tray);
        if (tray.hIcon) DestroyIcon(tray.hIcon);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, wp, lp);
}

int run(HINSTANCE instance) {
    HANDLE guard = CreateMutexW(nullptr, FALSE, L"Local\\Edifier.W820NB.Battery");
    if (!guard || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (guard) CloseHandle(guard);
        return guard ? 0 : 1;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = windowProc;
    wc.lpszClassName = L"Edifier.W820NB.Battery";
    if (!RegisterClassW(&wc) || !CreateWindowW(wc.lpszClassName, L"W820NB", WS_POPUP,
        0, 0, 0, 0, nullptr, nullptr, instance, nullptr)) {
        CloseHandle(guard);
        return 1;
    }
    MSG msg{};
    int status;
    while ((status = GetMessageW(&msg, nullptr, 0, 0)) > 0) DispatchMessageW(&msg);
    CloseHandle(guard);
    return status < 0 ? 1 : 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2,2), &wsa)) return 1;
    int status;
    if (wcscmp(args, L"--once") == 0) {
        int value = readLevel();
        status = value < 0 ? 1 : 0;
        char text[32];
        StringCchPrintfA(text, ARRAYSIZE(text), value < 0 ? "unavailable\r\n" : "%d%%\r\n", value);
        DWORD written;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, lstrlenA(text), &written, nullptr);
    } else {
        status = run(instance);
    }
    WSACleanup();
    return status;
}
