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
#include <initializer_list>
#include "icon.h"

namespace {
constexpr wchar_t model[] = L"EDIFIER W820NB 双金标版";
constexpr GUID service = {0xedf00000,0xedfe,0xdfed,{0xfe,0xdf,0xed,0xfe,0xdf,0xed,0xfe,0xdf}};
constexpr int offline = -1, failed = -2, initial = -3;
constexpr UINT trayMessage = WM_APP + 1, resultMessage = WM_APP + 2;
constexpr UINT timerId = 1, powerCheck = 2;
constexpr DWORD interval = 60000;

#include "headset.h"
#include "controls.h"

NOTIFYICONDATAW tray{};
int level = initial;
UINT taskbarCreated;
bool warning = false, version4 = false;
State current;
HMENU activeMenu = nullptr;
bool pickingName = false;
ULONGLONG settingsTime = 0;

void publishIcon(bool add) {
    HICON icon = makeIcon(level, GetSystemMetrics(SM_CXSMICON));
    if (!icon) return;
    if (tray.hIcon) DestroyIcon(tray.hIcon);
    tray.hIcon = icon;
    tray.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP | NIF_MESSAGE;
    if (!add && Shell_NotifyIconW(NIM_MODIFY, &tray)) return;
    if (Shell_NotifyIconW(NIM_ADD, &tray)) {
        tray.uVersion = NOTIFYICON_VERSION_4;
        version4 = Shell_NotifyIconW(NIM_SETVERSION, &tray);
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
    if (warning) StringCchCatW(tray.szTip,ARRAYSIZE(tray.szTip),L"\n上次操作未确认，请右键核对状态");
    if (level == value) {
        tray.uFlags = NIF_TIP | NIF_SHOWTIP | NIF_MESSAGE;
        if (Shell_NotifyIconW(NIM_MODIFY, &tray)) return;
    }
    level = value;
    publishIcon(false);
}

// 所有蓝牙读写在同一个串行通道中完成。菜单不等待蓝牙，也不等待其他进程。
enum class Work { idle, battery, settings, write };
struct Job {
    Work kind = Work::idle;
    State state;
    int choice = 0;
    wchar_t name[maxName+1]{};
    int result = 0;
};
Job job, pendingWrite;
Work pendingRead = Work::idle;

bool writing() {
    return job.kind == Work::write || pendingWrite.kind == Work::write;
}

void updateMenu() {
    if (activeMenu)
        buildMenu(current,warning,activeMenu,writing(),job.kind != Work::idle);
}

DWORD WINAPI worker(void* window) {
    if (job.kind == Work::write) {
        job.result = applySetting(job.state,job.choice,job.name);
    } else {
        job.state = readSettings(job.kind == Work::settings,job.state);
    }
    PostMessageW(static_cast<HWND>(window),resultMessage,0,0);
    return 0;
}

void startJob(HWND window, const Job& task) {
    job = task;
    HANDLE thread = CreateThread(nullptr,0,worker,window,0,nullptr);
    if (thread) CloseHandle(thread);
    else {
        warning = true;
        job.kind = Work::idle;
        updateLevel(level);
        updateMenu();
    }
}

void refresh(HWND window, bool details = false) {
    Work request = details ? Work::settings : Work::battery;
    if (job.kind != Work::idle) {
        if (job.kind == Work::write || (details && job.kind == Work::battery))
            if (pendingRead != Work::settings) pendingRead = request;
        return;
    }
    startJob(window,{request,current});
}

void completeJob(HWND window) {
    if (job.kind == Work::idle) return;
    bool wasWrite = job.kind == Work::write;
    if (!wasWrite) {
        if (job.kind == Work::settings || current.address != job.state.address || current.battery < 0)
            settingsTime = GetTickCount64();
        current = job.state;
        updateLevel(current.address ? (current.battery >= 0 ? current.battery : failed) : offline);
    } else {
        warning = job.result == unconfirmed;
        if (job.result == powerSent) {
            SetTimer(window,powerCheck,2500,nullptr);
        } else if (job.result == noDevice) {
            current = {};
            updateLevel(offline);
        } else if (warning) {
            pendingRead = Work::settings;
        } else {
            current = job.state;
            settingsTime = GetTickCount64();
        }
    }
    job.kind = Work::idle;
    if (pendingWrite.kind != Work::idle) {
        // 用户在刷新期间选中设置。按点击时的目标提交，不跨设备执行。
        if (current.address && current.address == pendingWrite.state.address && current.battery >= 0) {
            int gameAtClick = pendingWrite.state.game;
            pendingWrite.state = current;
            if (pendingWrite.choice == gameToggle) pendingWrite.state.game = gameAtClick;
            startJob(window,pendingWrite);
        }
        pendingWrite = {};
    }
    if (job.kind == Work::idle && pendingRead != Work::idle) {
        bool details = pendingRead == Work::settings;
        pendingRead = Work::idle;
        refresh(window,details);
    }
    updateMenu();
}

void choose(HWND window, int choice) {
    if (!choice) return;
    if (choice == exitProgram) { DestroyWindow(window); return; }
    if (choice == refreshNow) { refresh(window,true); return; }
    if (writing() || current.battery < 0) return;
    Job task{Work::write,current,choice};
    if (choice == changeName) {
        StringCchCopyW(task.name,ARRAYSIZE(task.name),current.name);
        pickingName = true;
        INT_PTR result = DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(100),window,
                                         nameProc,reinterpret_cast<LPARAM>(task.name));
        pickingName = false;
        if (result != IDOK || !wcscmp(task.name,task.state.name)) return;
    }
    if (job.kind == Work::idle) startJob(window,task);
    else pendingWrite = task;
}

void menu(HWND window, POINT pt) {
    if (pickingName) {
        SetForegroundWindow(GetLastActivePopup(window));
        return;
    }
    if (activeMenu) {
        EndMenu();
        return;
    }
    if (pt.x == -1 && pt.y == -1) GetCursorPos(&pt);
    if (!writing() && (current.battery < 0 || GetTickCount64()-settingsTime >= 1500))
        refresh(window,true);
    activeMenu = buildMenu(current,warning,nullptr,writing(),job.kind != Work::idle);
    if (!activeMenu) return;
    SetForegroundWindow(window);
    int choice = TrackPopupMenu(activeMenu,TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON |
                                TPM_BOTTOMALIGN,pt.x,pt.y,0,window,nullptr);
    PostMessageW(window,WM_NULL,0,0);
    DestroyMenu(activeMenu);
    activeMenu = nullptr;
    Shell_NotifyIconW(NIM_SETFOCUS,&tray);
    warning = false;
    choose(window,choice);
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
        if (wp == powerCheck) {
            KillTimer(window,powerCheck);
            refresh(window);
        }
        return 0;
    case WM_DPICHANGED:
    case WM_DISPLAYCHANGE:
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
        publishIcon(false);
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC) refresh(window,true);
        return TRUE;
    case resultMessage:
        completeJob(window);
        return 0;
    case trayMessage:
        if (!version4 && LOWORD(lp) == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            menu(window,pt);
            return 0;
        }
        switch (LOWORD(lp)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
            refresh(window);
            break;
        case WM_CONTEXTMENU:
            menu(window,{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)});
            break;
        }
        return 0;
    case WM_DESTROY:
        KillTimer(window, timerId);
        KillTimer(window, powerCheck);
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
    HWND window = RegisterClassW(&wc) ? CreateWindowW(wc.lpszClassName, L"W820NB", WS_POPUP,
        0, 0, 0, 0, nullptr, nullptr, instance, nullptr) : nullptr;
    if (!window) {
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
