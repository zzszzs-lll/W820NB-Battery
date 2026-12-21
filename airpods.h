// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace pods {
constexpr UINT sampleMessage = WM_APP+3, statusMessage = WM_APP+4;
constexpr UINT expireTimer = 4;
constexpr DWORD staleMs = 20000;
enum Action { togglePause = 400, playPause, previous, next, pauseOnly, changeHeadset, toggleConversation,
              retryControl, toggleAirRestore, verifyControl, toggleSingle, togglePersonal };
enum Status { listening, unavailable, noPlayer, notConfirmed };

struct Device {
    BTH_ADDR address = 0;
    USHORT product = 0;
    GUID container{};
};

// 蓝牙名称可以改，按已连接设备的地址匹配 Apple 音频端点的产品 ID。
constexpr DEVPROPKEY containerKey = {
    {0x8c7ed206,0x3f8a,0x4827,{0xb3,0xab,0xae,0x9e,0x1f,0xae,0xfc,0x6c}},2};

Device identify(BTH_ADDR address) {
    constexpr ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
    ULONG size = 0;
    if (!address || CM_Get_Device_ID_List_SizeW(&size,L"BTHENUM",flags) != CR_SUCCESS ||
        size < 2 || size > 1024*1024) return {};
    auto list = static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,size*sizeof(wchar_t)));
    if (!list) return {};
    wchar_t suffix[20];
    StringCchPrintfW(suffix,ARRAYSIZE(suffix),L"&%012llX_",address);
    Device found;
    if (CM_Get_Device_ID_ListW(L"BTHENUM",list,size,flags) == CR_SUCCESS) {
        for (auto p=list; *p; p+=lstrlenW(p)+1) {
            CharUpperBuffW(p,lstrlenW(p));
            if (!wcsstr(p,suffix)) continue;
            USHORT pid = wcsstr(p,L"_VID&0001004C_PID&2024\\") ? 0x2024 :
                         wcsstr(p,L"_VID&0001004C_PID&2014\\") ? 0x2014 : 0;
            if (!pid) continue;
            found = {address,pid};
            DEVINST node;
            DEVPROPTYPE type;
            ULONG bytes = sizeof(GUID);
            if (CM_Locate_DevNodeW(&node,p,CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
                CM_Get_DevNode_PropertyW(node,&containerKey,&type,
                    reinterpret_cast<BYTE*>(&found.container),&bytes,0) == CR_SUCCESS &&
                type == DEVPROP_TYPE_GUID && bytes == sizeof(GUID)) break;
            found.container = {};
        }
    }
    HeapFree(GetProcessHeap(),0,list);
    return found;
}

struct Bud {
    int level = -1;
    bool worn = false, charging = false;
};

struct Reading {
    Bud left, right;
    int box = -1;
    bool boxCharging = false;

    int level() const {
        if (left.level < 0) return right.level;
        if (right.level < 0) return left.level;
        return left.level < right.level ? left.level : right.level;
    }
    int worn() const { return int(left.worn) | (int(right.worn)<<1); }
};

// 只解析 Apple 0x07 已配对广播的公开状态字段。低四位是发报耳机的电量。
bool packet(const BYTE* b, UINT size, USHORT product, DWORD& bits) {
    if (size != 27 || !b || b[0]!=7 || b[1]!=25 || b[2]==0 ||
        (product!=0x2024 && product!=0x2014) ||
        (b[3] | (b[4]<<8)) != product) return false;
    for (int v : {b[6]&15, b[6]>>4, b[7]&15})
        if (v>10 && v!=15) return false;
    if (b[6] == 0xff && (b[7]&15)==15) return false;
    bits = b[5] | (DWORD(b[6])<<8) | (DWORD(b[7])<<16);
    return true;
}

Reading decode(DWORD bits) {
    auto percent = [](int v) { return v<=10 ? v*10 : -1; };
    auto bud = [&](int value, int sensor, int charging) {
        bool power = (bits & charging) != 0;
        return Bud{percent(value), value<=10 && !power && !(bits&4) && (bits&sensor), power};
    };
    Bud sender = bud((bits>>8)&15,2,0x100000);
    Bud other = bud((bits>>12)&15,8,0x200000);
    bool leftSends = (bits&0x20)!=0;
    return {leftSends ? sender : other, leftSends ? other : sender,
            percent((bits>>16)&15), (bits&0x400000)!=0};
}

struct Tracker {
    Reading reading;
    ULONGLONG source = 0, last = 0, candidate = 0, candidateTime = 0;
    int confirmed = -1, pending = -1, lastBox = -1;
    ULONGLONG pendingSince = 0;
    DWORD previousBits = 0;

    // 随机广播地址可能变化。新来源需连收两帧，旧来源有效时不混用附近同款耳机。
    bool accept(ULONGLONG sender, DWORD bits, ULONGLONG now, bool& pause) {
        pause = false;
        if (!sender) return false;
        if (source && now-last >= staleMs) *this = {};
        if (source && source != sender) return false;
        if (!source) {
            if (candidate != sender || now-candidateTime > 5000) {
                candidate = sender;
                candidateTime = now;
                return false;
            }
            source = sender;
        }
        bool changed = !last || previousBits != bits;
        if (now-last > 6000) confirmed = pending = -1;
        previousBits = bits;
        last = now;
        reading = decode(bits);
        if (reading.box >= 0) lastBox = reading.box;
        int worn = reading.worn();
        // 电量缺报不能当成摘下。佩戴变化稳定两帧后才发单向暂停，绝不自动播放。
        int known = int(reading.left.level>=0) | (int(reading.right.level>=0)<<1);
        if (confirmed >= 0 && (confirmed & ~known)) {
            pending = -1;
        } else if (pending != worn) {
            pending = worn;
            pendingSince = now;
        } else if (now-pendingSince >= 300 && confirmed != worn) {
            pause = confirmed > 0 && (confirmed & ~worn) && !(worn & ~confirmed);
            confirmed = worn;
        }
        return changed;
    }
};
} // namespace pods
