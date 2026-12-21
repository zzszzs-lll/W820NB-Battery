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
#include <winsvc.h>
#include <shellapi.h>
#include <dbt.h>
#include <ws2bth.h>
#include <bluetoothapis.h>
#include <cfgmgr32.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <roapi.h>
#include <winstring.h>
#include <robuffer.h>
#include <windows.storage.streams.h>
#include <wrl/client.h>
#include <strsafe.h>
#include <atomic>
#include <cstddef>
#include <initializer_list>
#include <new>
#include "icon.h"
// WinRT 接口由系统实现，必须保留外部链接，避免编译器把虚调用优化为不可达。
#include "airpods.h"
#include "airpods_aap.h"
#include "airpods_win.h"

namespace {
constexpr wchar_t model[] = L"EDIFIER W820NB 双金标版";
constexpr GUID service = {0xedf00000,0xedfe,0xdfed,{0xfe,0xdf,0xed,0xfe,0xdf,0xed,0xfe,0xdf}};
constexpr int offline = -1, failed = -2, initial = -3;
constexpr UINT trayMessage = WM_APP + 1, resultMessage = WM_APP + 2;
constexpr UINT levelMessage = WM_APP + 6;
constexpr UINT timerId = 1, powerCheck = 2, reconnectCheck = 3;
constexpr DWORD interval = 60000;

#include "headset.h"
#include "preferences.h"
#include "controls.h"

NOTIFYICONDATAW tray{};
int level = initial;
UINT taskbarCreated;
int warning = 0;
bool version4 = false;
State current;
HMENU activeMenu = nullptr;
bool pickingName = false;
ULONGLONG settingsTime = 0;
pods::Device air;
airMenu::Display display;
AirProfile airProfile;
pods::ComPtr<pods::Monitor> monitor;
UINT generation = 0;
bool showAir = false, menuAir = false, menuBoth = false;
bool menuAdvanced = false;
int pendingControl = 0;
bool verifying = false;
int beforeRemoval = 0;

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
    if (showAir) {
        display.tip(tray.szTip,ARRAYSIZE(tray.szTip));
        value = display.values().level();
    } else if (value == offline && !current.address) {
        StringCchCopyW(tray.szTip,ARRAYSIZE(tray.szTip),L"W820NB  ·  AirPods Pro 2\n耳机未连接");
    } else if (warning) {
        StringCchCatW(tray.szTip,ARRAYSIZE(tray.szTip),L"\n");
        StringCchCatW(tray.szTip,ARRAYSIZE(tray.szTip),warningText(warning));
    }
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
    pods::Device air{};
};
Job job, pendingWrite;
Work pendingRead = Work::idle;
BTH_ADDR disconnectedDuringJob = 0;

bool writing() {
    return job.kind == Work::write || pendingWrite.kind == Work::write;
}

bool bothConnected() { return air.address && current.address; }

HMENU trayMenu(HMENU existing) {
    if (showAir) return display.menu(existing,bothConnected());
    return buildMenu(current,warning,existing,writing(),job.kind!=Work::idle,bothConnected());
}

void updateMenu() {
    if (!activeMenu) return;
    // 菜单结构发生变化时结束旧菜单，不能把漫步者命令映射到 AirPods 行。
    if (menuAir!=showAir || menuBoth!=bothConnected() || (showAir && menuAdvanced!=display.advanced())) EndMenu();
    else trayMenu(activeMenu);
}

void selectDevice(HWND window, bool useAir, bool restart = false) {
    if (showAir==useAir && !restart) return;
    ++generation;
    if (monitor) { monitor->stop(); monitor.Reset(); }
    KillTimer(window,pods::expireTimer);
    KillTimer(window,pods::confirmTimer);
    KillTimer(window,pods::restoreTimer);
    KillTimer(window,pods::wearTimer);
    airProfile.flush();
    airProfile.load(useAir ? air.address : 0);
    display.restore = airProfile.data.enabled!=0;
    pendingControl = 0;
    display.applying = false;
    showAir = useAir;
    display.tracker = {};
    display.details = {};
    display.status = pods::listening;
    display.saveError = false;
    if (useAir) {
        monitor.Attach(pods::Monitor::create(window,air,generation));
        if (!monitor || !monitor->start()) {
            monitor.Reset();
            display.status = pods::unavailable;
        }
    }
}

void receiveAir(HWND window, WPARAM sender, LPARAM payload) {
    if (!showAir || UINT(UINT64(payload)>>32)!=generation || display.details.direct()) return;
    bool pause = false;
    bool changed = display.tracker.accept(sender,DWORD(payload),GetTickCount64(),pause);
    if (pause && !display.details.hasWear() && display.autoPause && monitor) monitor->request(pods::pauseOnly);
    if (display.tracker.source != sender) return;
    SetTimer(window,pods::expireTimer,pods::staleMs,nullptr);
    if (changed || display.status==pods::unavailable) {
        if (display.status==pods::unavailable) display.status = pods::listening;
        updateLevel(level);
        updateMenu();
    }
}

void sendAirSetting(HWND window, int choice) {
    const auto* item=pods::settingFor(choice);
    if (!item || !monitor || pendingControl || !display.advanced()) return;
    int currentValue=display.details.*item->member;
    if (!item->valid(currentValue)) return;
    airProfile.queued&=~(1u<<item->field);
    if (choice==item->base+currentValue) {
        airProfile.observe(*item,currentValue,true);
        display.saveError=!airProfile.flush();
        return;
    }
    if (!monitor->request(choice)) {
        display.status=pods::notConfirmed;
    } else {
        pendingControl=choice;
        verifying=false;
        display.applying=true;
        display.status=pods::listening;
        SetTimer(window,pods::confirmTimer,1800,nullptr);
    }
    updateLevel(level);
    updateMenu();
}

void receiveDetail(HWND window, pods::Detail field, int value, bool power) {
    auto& details=display.details;
    int worn=details.wornCount();
    auto removed = [](int oldState,int newState) {
        return oldState==0 && (newState==1 || newState==2);
    };
    bool takenOut=field==pods::wear && (removed(details.ear[0],LOBYTE(value)) ||
                                         removed(details.ear[1],HIBYTE(value)));
    details.update(field,value,power,GetTickCount64());
    if (field==pods::lost) {
        KillTimer(window,pods::wearTimer);
        KillTimer(window,pods::restoreTimer);
        airProfile.queued=0;
        airProfile.flush();
    }
    if (takenOut && worn>0 && details.wornCount()<worn && display.autoPause) {
        beforeRemoval=worn;
        SetTimer(window,pods::wearTimer,350,nullptr);
    }
    if (details.direct() && display.tracker.last) {
        KillTimer(window,pods::expireTimer);
        display.tracker={};
    }
    bool confirmed=false;
    for (const auto& item:pods::settings) {
        if (field!=item.field || !item.valid(value)) continue;
        confirmed=pendingControl==item.base+value;
        airProfile.observe(item,value,confirmed);
        if (confirmed) display.saveError=!airProfile.flush();
        if (airProfile.queued || airProfile.dirty)
            SetTimer(window,pods::restoreTimer,confirmed ? 300 : 1200,nullptr);
        break;
    }
    if (pendingControl && (field==pods::lost || confirmed)) {
        KillTimer(window,pods::confirmTimer);
        pendingControl=0;
        display.applying=false;
        display.status=confirmed ? pods::listening : pods::notConfirmed;
    }
    updateLevel(level);
    updateMenu();
}

DWORD WINAPI worker(void* window) {
    static Profile profile;
    if (job.kind == Work::write) {
        int choice = profile.menuChoice(job.state,job.choice);
        job.result = applySetting(job.state,choice,job.name);
        if (job.result == refreshNow && !profile.remember(job.state,choice))
            job.result = saveFailed;
    } else {
        if (!job.state.address) profile = {};
        Link link;
        job.state = readSettings(link,job.kind == Work::settings,job.state,&job.air);
        job.result = profile.synchronize(job.state,[&](int choice) {
            return !autoRestore || sendSetting(link,job.state,choice) == refreshNow;
        });
    }
    PostMessageW(static_cast<HWND>(window),resultMessage,0,0);
    return 0;
}

void startJob(HWND window, const Job& task) {
    job = task;
    disconnectedDuringJob = 0;
    HANDLE thread = CreateThread(nullptr,0,worker,window,0,nullptr);
    if (thread) CloseHandle(thread);
    else {
        warning = unconfirmed;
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
    if (disconnectedDuringJob && job.state.address == disconnectedDuringJob) {
        job.state = {};
        job.result = noDevice;
    }
    if (job.air.address == disconnectedDuringJob) job.air = {};
    bool wasWrite = job.kind == Work::write;
    if (!wasWrite) {
        if (job.result == restoreFailed || job.result == saveFailed) warning = job.result;
        if (job.kind == Work::settings || current.address != job.state.address || current.battery < 0)
            settingsTime = GetTickCount64();
        bool newAir = job.air.address && job.air.address!=air.address;
        bool newEdifier = job.state.address && job.state.address!=current.address;
        air = job.air;
        current = job.state;
        selectDevice(window,air.address && (!current.address || newAir || (showAir && !newEdifier)),
                     newAir && showAir);
        updateLevel(current.address ? (current.battery >= 0 ? current.battery : failed) : offline);
    } else {
        warning = job.result == unconfirmed || job.result == saveFailed ? job.result : 0;
        if (job.result == powerSent) {
            SetTimer(window,powerCheck,2500,nullptr);
        } else if (job.result == noDevice) {
            current = {};
            updateLevel(offline);
        } else if (job.result == unconfirmed) {
            pendingRead = Work::settings;
        } else {
            current = job.state;
            settingsTime = GetTickCount64();
            if (warning) updateLevel(current.battery);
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
    if (choice == pods::changeHeadset && bothConnected()) {
        selectDevice(window,!showAir);
        updateLevel(current.battery);
        return;
    }
    if (choice == refreshNow) {
        if (showAir && (!monitor || (display.status==pods::unavailable && !display.advanced())))
            selectDevice(window,true,true);
        else if (showAir && !pendingControl) monitor->request(pods::retryControl);
        refresh(window,true);
        return;
    }
    if (showAir) {
        if (choice==pods::toggleConversation)
            choice=pods::conversationBase+(display.details.awareness==1 ? 2 : 1);
        if (choice==pods::toggleSingle)
            choice=pods::singleBase+(display.details.single==1 ? 2 : 1);
        if (choice==pods::togglePersonal)
            choice=pods::personalBase+(display.details.personal==1 ? 2 : 1);
        if (pods::settingFor(choice)) {
            sendAirSetting(window,choice);
        } else if (choice==pods::toggleAirRestore && !pendingControl) {
            airProfile.toggle();
            display.restore=airProfile.data.enabled!=0;
            display.saveError=!airProfile.flush();
            updateLevel(level);
        } else if (choice == pods::togglePause) {
            DWORD enabled = !display.autoPause;
            display.saveError = RegSetKeyValueW(HKEY_CURRENT_USER,settingsKey,L"AirPodsAutoPause",
                                                 REG_DWORD,&enabled,sizeof(enabled))!=ERROR_SUCCESS;
            if (!display.saveError) display.autoPause=enabled;
            updateLevel(level);
        } else if (monitor && choice>=pods::playPause && choice<=pods::next) {
            monitor->request(choice);
        }
        return;
    }
    if (choice == toggleRestore) {
        bool enabled = !autoRestore;
        if (setRestoreEnabled(enabled)) autoRestore = enabled;
        else {
            warning = saveFailed;
            updateLevel(level);
        }
        return;
    }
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
    if (!showAir && !writing() && (current.battery < 0 || GetTickCount64()-settingsTime >= 1500))
        refresh(window,true);
    menuAir = showAir;
    menuBoth = bothConnected();
    menuAdvanced = display.advanced();
    activeMenu = trayMenu(nullptr);
    if (!activeMenu) return;
    SetForegroundWindow(window);
    int choice = TrackPopupMenu(activeMenu,TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON |
                                TPM_BOTTOMALIGN,pt.x,pt.y,0,window,nullptr);
    PostMessageW(window,WM_NULL,0,0);
    DestroyMenu(activeMenu);
    activeMenu = nullptr;
    Shell_NotifyIconW(NIM_SETFOCUS,&tray);
    if (!menuAir) warning = 0;
    if (showAir && (display.status==pods::noPlayer || display.status==pods::notConfirmed)) {
        display.status = pods::listening;
        updateLevel(level);
    }
    if (menuAir == showAir && menuBoth == bothConnected() && menuAdvanced == display.advanced())
        choose(window,choice);
}

// 只监听蓝牙设备的实际连接变化。关闭短期 RFCOMM 查询不会触发配置恢复。
HANDLE radio = nullptr;
HDEVNOTIFY radioEvents = nullptr;

void stopWatchingRadio() {
    if (radioEvents) UnregisterDeviceNotification(radioEvents);
    if (radio) CloseHandle(radio);
    radioEvents = nullptr;
    radio = nullptr;
}

void watchRadio(HWND window) {
    if (radioEvents) return;
    BLUETOOTH_FIND_RADIO_PARAMS params{sizeof(params)};
    HANDLE found = nullptr;
    auto iter = BluetoothFindFirstRadio(&params,&found);
    if (!iter) return;
    BluetoothFindRadioClose(iter);
    radio = found;
    DEV_BROADCAST_HANDLE filter{};
    filter.dbch_size = sizeof(filter);
    filter.dbch_devicetype = DBT_DEVTYP_HANDLE;
    filter.dbch_handle = radio;
    radioEvents = RegisterDeviceNotificationW(window,&filter,DEVICE_NOTIFY_WINDOW_HANDLE);
    if (!radioEvents) stopWatchingRadio();
}

void radioChange(HWND window, WPARAM event, const DEV_BROADCAST_HANDLE* data) {
    constexpr size_t offset = offsetof(DEV_BROADCAST_HANDLE,dbch_data);
    constexpr size_t bytes = offsetof(BTH_HCI_EVENT_INFO,connected)+1;
    if (!radioEvents || !data || data->dbch_size < offset ||
        data->dbch_devicetype != DBT_DEVTYP_HANDLE || data->dbch_hdevnotify != radioEvents) return;
    if (event == DBT_DEVICEQUERYREMOVE || event == DBT_DEVICEREMOVECOMPLETE) {
        stopWatchingRadio();
        SetTimer(window,reconnectCheck,1500,nullptr);
        return;
    }
    if (event != DBT_CUSTOMEVENT || data->dbch_size < offset+bytes ||
        !IsEqualGUID(data->dbch_eventguid,GUID_BLUETOOTH_HCI_EVENT)) return;
    BTH_HCI_EVENT_INFO info{};
    CopyMemory(&info,data->dbch_data,bytes);
    if (info.connectionType != HCI_CONNNECTION_TYPE_ACL || !info.bthAddress) return;
    if (info.connected) {
        // 留出音频和控制服务启动时间，未就绪时仍有定时刷新兜底。
        SetTimer(window,reconnectCheck,1500,nullptr);
    } else {
        if (job.kind != Work::idle) disconnectedDuringJob = info.bthAddress;
        if (air.address == info.bthAddress) {
            air = {};
            selectDevice(window,false);
        } else if (current.address == info.bthAddress) {
            current = {};
            pendingWrite = {};
            pendingRead = Work::idle;
            selectDevice(window,air.address!=0);
        } else return;
        updateLevel(current.address ? current.battery : offline);
        updateMenu();
    }
}

LRESULT CALLBACK windowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == taskbarCreated && taskbarCreated) { publishIcon(true); return 0; }
    switch (msg) {
    case WM_CREATE: {
        autoRestore = restoreEnabled();
        DWORD enabled = 1, bytes = sizeof(enabled);
        if (RegGetValueW(HKEY_CURRENT_USER,settingsKey,L"AirPodsAutoPause",RRF_RT_REG_DWORD,
                         nullptr,&enabled,&bytes)==ERROR_SUCCESS) display.autoPause=enabled==1;
        tray.cbSize = sizeof(tray);
        tray.hWnd = window;
        tray.uID = 1;
        tray.uCallbackMessage = trayMessage;
        StringCchCopyW(tray.szTip, ARRAYSIZE(tray.szTip), L"正在识别耳机…");
        publishIcon(true);
        SetTimer(window, timerId, interval, nullptr);
        watchRadio(window);
        refresh(window);
        return 0;
    }
    case WM_DEVICECHANGE:
        if (wp == DBT_CUSTOMEVENT || wp == DBT_DEVICEQUERYREMOVE || wp == DBT_DEVICEREMOVECOMPLETE)
            radioChange(window,wp,reinterpret_cast<const DEV_BROADCAST_HANDLE*>(lp));
        return TRUE;
    case WM_TIMER:
        if (wp==pods::wearTimer) {
            KillTimer(window,pods::wearTimer);
            int count=display.details.wornCount();
            if (showAir && display.autoPause && monitor && count>=0 && count<beforeRemoval)
                monitor->request(pods::pauseOnly);
        }
        if (wp==pods::restoreTimer) {
            KillTimer(window,pods::restoreTimer);
            if (showAir && !pendingControl) {
                display.saveError=!airProfile.flush();
                int choice=airProfile.next(display.details);
                if (choice) sendAirSetting(window,choice);
            }
        }
        if (wp == pods::confirmTimer && pendingControl) {
            KillTimer(window,pods::confirmTimer);
            if (!verifying && monitor && display.details.link==pods::linked &&
                monitor->request(pods::verifyControl)) {
                verifying=true;
                SetTimer(window,pods::confirmTimer,5000,nullptr);
                return 0;
            }
            pendingControl=0;
            display.applying=false;
            display.status=pods::notConfirmed;
            if (airProfile.queued || airProfile.dirty) SetTimer(window,pods::restoreTimer,500,nullptr);
            updateLevel(level);
            updateMenu();
        }
        if (wp == pods::expireTimer && showAir && GetTickCount64()-display.tracker.last>=pods::staleMs) {
            KillTimer(window,pods::expireTimer);
            display.tracker = {};
            updateLevel(level);
            updateMenu();
        }
        if (wp == timerId || wp == reconnectCheck) {
            if (wp == reconnectCheck) KillTimer(window,reconnectCheck);
            watchRadio(window);
            if (wp == reconnectCheck && job.kind != Work::idle) pendingRead = Work::settings;
            else refresh(window,wp == reconnectCheck);
        }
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
        if (wp == PBT_APMRESUMEAUTOMATIC) {
            if (showAir) selectDevice(window,true,true);
            refresh(window,true);
        }
        return TRUE;
    case pods::sampleMessage:
        receiveAir(window,wp,lp);
        return 0;
    case pods::detailMessage:
        if (showAir && wp==generation && LOBYTE(lp)<=pods::wear)
            receiveDetail(window,pods::Detail(LOBYTE(lp)),SHORT(HIWORD(lp)),HIBYTE(lp)!=0);
        return 0;
    case pods::statusMessage:
        if (showAir && wp==generation && lp>=pods::listening && lp<=pods::noPlayer) {
            display.status = pods::Status(lp);
            updateLevel(level);
            updateMenu();
        }
        return 0;
    case resultMessage:
        completeJob(window);
        return 0;
    case levelMessage:
        return level>=0 ? level+1 : 0;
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
            if (showAir) choose(window,refreshNow);
            else refresh(window);
            break;
        case WM_CONTEXTMENU:
            menu(window,{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)});
            break;
        }
        return 0;
    case WM_DESTROY:
        selectDevice(window,false);
        stopWatchingRadio();
        KillTimer(window, reconnectCheck);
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
        // 托盘已经连接时复用当前显示值，避免另开连接或退回十档电量广播。
        HWND owner=FindWindowW(L"Edifier.W820NB.Battery",L"W820NB");
        DWORD_PTR reading=0;
        bool available=owner && SendMessageTimeoutW(owner,levelMessage,0,0,
                       SMTO_ABORTIFHUNG|SMTO_BLOCK,500,&reading) && reading>=1 && reading<=101;
        int value = available ? int(reading)-1 : readLevel();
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
