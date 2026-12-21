// SPDX-License-Identifier: Apache-2.0
#pragma once

constexpr wchar_t settingsKey[] = L"Software\\W820NB-Battery";

BTH_ADDR connectedHeadset(pods::Device* apple = nullptr) {
    // 改名后仍可通过原来的地址识别设备。
    BTH_ADDR saved = 0;
    DWORD bytes = sizeof(saved);
    RegGetValueW(HKEY_CURRENT_USER, settingsKey, L"RenamedHeadset", RRF_RT_REG_QWORD,
                 nullptr, &saved, &bytes);
    BLUETOOTH_DEVICE_SEARCH_PARAMS search{};
    search.dwSize = sizeof(search);
    search.fReturnConnected = TRUE;
    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);
    auto it = BluetoothFindFirstDevice(&search, &info);
    if (!it) return 0;
    BTH_ADDR address = 0;
    do {
        if (!info.fConnected || !info.fAuthenticated) continue;
        if (apple && !apple->address) {
            *apple = pods::identify(info.Address.ullLong);
            if (apple->address) continue;
        }
        if (saved && info.Address.ullLong == saved) address = saved;
        if (!address && wcscmp(info.szName, model) == 0) address = info.Address.ullLong;
    } while (BluetoothFindNextDevice(it, &info));
    BluetoothFindDeviceClose(it);
    return address;
}

bool waitSocket(SOCKET s, bool writing, DWORD ms) {
    fd_set ready{}, error{};
    FD_SET(s, &ready);
    FD_SET(s, &error);
    timeval timeout{long(ms / 1000), long(ms % 1000) * 1000};
    int count = select(0, writing ? nullptr : &ready, writing ? &ready : nullptr, &error, &timeout);
    return count > 0 && !FD_ISSET(s, &error) && FD_ISSET(s, &ready);
}

// 帧格式与应答类型参考 wh201906/mEDIFIER 的 doc/KnownCommands/W820NB_Double_Gold.txt。
constexpr int maxName = 30;
constexpr int maxPayload = 64;

unsigned checksum(const BYTE* p, int length) {
    unsigned sum = 0x2019;
    for (int i = 0; i < length; ++i) sum += p[i];
    return sum;
}

struct Reply {
    int count = -1;
    BYTE data[maxPayload]{};
};

// 跳过噪声、残帧、异步上报和无效校验。写入回执有 BB 和 CC 两类。
bool parseReply(const BYTE* data, int size, BYTE op, bool ack, Reply& reply) {
    for (int i = 0; i + 5 <= size; ++i) {
        const BYTE* p = data+i;
        if (p[0] != 0xbb && !(ack && p[0] == 0xcc)) continue;
        int len = p[1];
        if (len < 1 || len > maxPayload+1 || size-i < len+4 || p[2] != op) continue;
        if (checksum(p, len+2) != unsigned(p[len+2]*256 + p[len+3])) continue;
        reply.count = len-1;
        CopyMemory(reply.data, p+3, reply.count);
        return true;
    }
    return false;
}

int frame(BYTE* out, BYTE op, const BYTE* payload, int length) {
    if (length < 0 || length > maxPayload || (length && !payload)) return 0;
    out[0] = 0xaa;
    out[1] = BYTE(length+1);
    out[2] = op;
    if (length) CopyMemory(out+3, payload, length);
    unsigned sum = checksum(out, length+3);
    out[length+3] = BYTE(sum >> 8);
    out[length+4] = BYTE(sum);
    return length+5;
}

struct Link {
    SOCKET s = INVALID_SOCKET;
    Link() = default;
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;
    ~Link() { if (s != INVALID_SOCKET) closesocket(s); }

    bool open(BTH_ADDR address, DWORD timeout) {
        if (!address) return false;
        s = socket(AF_BTH, SOCK_STREAM, BTHPROTO_RFCOMM);
        if (s == INVALID_SOCKET) return false;
        SOCKADDR_BTH remote{};
        remote.addressFamily = AF_BTH;
        remote.btAddr = address;
        remote.serviceClassId = service;
        u_long nonblocking = 1;
        if (ioctlsocket(s, FIONBIO, &nonblocking)) return false;
        if (connect(s, reinterpret_cast<sockaddr*>(&remote), sizeof(remote)) == 0) return true;
        return WSAGetLastError() == WSAEWOULDBLOCK && waitSocket(s, true, timeout);
    }

    bool sendFrame(BYTE op, const BYTE* payload, int length) {
        BYTE packet[maxPayload+5];
        int total = frame(packet, op, payload, length);
        return total && send(s, reinterpret_cast<char*>(packet), total, 0) == total;
    }

    Reply receive(BYTE op, DWORD timeout, bool ack = false) {
        BYTE data[512];
        int used = 0;
        ULONGLONG start = GetTickCount64();
        Reply result;
        while (used < int(sizeof(data))) {
            DWORD elapsed = DWORD(GetTickCount64() - start);
            if (elapsed >= timeout || !waitSocket(s, false, timeout-elapsed)) break;
            int n = recv(s, reinterpret_cast<char*>(data+used), int(sizeof(data))-used, 0);
            if (n <= 0) break;
            used += n;
            if (parseReply(data, used, op, ack, result)) break;
        }
        return result;
    }

    Reply read(BYTE op, DWORD timeout = 400) {
        const BYTE selector = 0x0a;
        if (!sendFrame(op, &selector, op == 0xf0 ? 1 : 0)) return {};
        return receive(op, timeout);
    }
};

int oneByte(const Reply& r, int max) {
    return r.count == 1 && r.data[0] <= max ? r.data[0] : -1;
}

int readLevel() {
    pods::Device air;
    BTH_ADDR address = connectedHeadset(&air);
    if (!address) return air.address ? pods::readOnce(air) : offline;
    Link link;
    if (!link.open(address, 5000)) return failed;
    int percent = oneByte(link.read(0xd0, 4000), 100);
    return percent < 0 ? failed : percent;
}

// 只持久保存长期偏好。电量、定时关机、设备名称等不参与恢复。
struct Preferences {
    int mode = -1, ambient = -1, game = -1, eq = -1, voice = -1, buttons = -1;
};

struct State : Preferences {
    BTH_ADDR address = 0;
    int battery = -1, minutes = -1;
    wchar_t firmware[20]{}, name[maxName+1]{};
};

bool decode(State& state, BYTE op, const Reply& r) {
    const BYTE* b = r.data;
    switch (op) {
    case 0xd0: return (state.battery = oneByte(r,100)) >= 0;
    case 0xcc:
        if (r.count != 2 || b[0] < 1 || b[0] > 3) return false;
        state.mode = b[0];
        state.ambient = b[1] >= 3 && b[1] <= 9 ? b[1] : -1;
        return true;
    case 0x08: return (state.game = oneByte(r,1)) >= 0;
    case 0xd5: return (state.eq = oneByte(r,3)) >= 0;
    case 0x05: return (state.voice = oneByte(r,15)) >= 0;
    case 0xd3:
        if (r.count == 1 && !b[0]) state.minutes = 0;
        else if (r.count == 2 && !b[0] && b[1] <= 180) state.minutes = b[1];
        else return false;
        return true;
    case 0xf0:
        if (r.count != 2 || b[0] != 10 || b[1] > 7) return false;
        state.buttons = b[1];
        return true;
    case 0xc6:
        if (r.count != 3) return false;
        StringCchPrintfW(state.firmware, ARRAYSIZE(state.firmware), L"%u.%u.%u", b[0],b[1],b[2]);
        return true;
    case 0xc9: {
        if (r.count <= 0 || r.count > maxName) return false;
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                    reinterpret_cast<const char*>(b), r.count, state.name, maxName);
        state.name[n] = 0;
        return n > 0;
    }
    }
    return false;
}

State readSettings(Link& link, bool details, const State& last, pods::Device* apple = nullptr) {
    State state;
    state.address = connectedHeadset(apple);
    if (!link.open(state.address,1200)) return state;
    if (!decode(state, 0xd0, link.read(0xd0,650))) return state;
    // 在原有的每分钟电量连接中读取偏好，记住实体按键或手机上的改动。
    bool first = last.address != state.address || last.battery < 0;
    constexpr BYTE preferences[]{0xcc,0x08,0xd5,0x05,0xf0};
    ULONGLONG start = GetTickCount64();
    for (BYTE op : preferences) {
        if (!decode(state,op,link.read(op,250)) && first && GetTickCount64()-start < 1000)
            decode(state,op,link.read(op,350));
    }
    if (!first && !details) {
        state.minutes = last.minutes;
        CopyMemory(state.firmware,last.firmware,sizeof(state.firmware));
        CopyMemory(state.name,last.name,sizeof(state.name));
        return state;
    }
    constexpr BYTE extra[]{0xd3,0xc6,0xc9};
    for (BYTE op : extra) {
        if (GetTickCount64()-start > 1500) break;
        decode(state, op, link.read(op,250));
    }
    return state;
}

// 各控制项只允许本型号公开记录中的参数。操作完成后重新查询相应状态。
enum Command {
    refreshNow = 1, exitProgram, unconfirmed, powerSent, noDevice, readError,
    toggleRestore, restoreFailed, saveFailed,
    changeName = 20, powerOff, gameToggle,
    modeBase = 100, ambientBase = 110, eqBase = 120, voiceBase = 130,
    buttonsBase = 150, timerBase = 200
};

struct Request {
    BYTE write = 0, read = 0;
    BYTE bytes[maxName]{};
    int length = 0;
};

int nameBytes(const wchar_t* name, BYTE* out) {
    if (!name || !*name) return 0;
    bool visible = false;
    for (auto p = name; *p; ++p) {
        if (*p < 32 || *p == 127) return 0;
        if (*p != L' ' && *p != 0x3000) visible = true;
    }
    if (!visible) return 0;
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name, lstrlenW(name),
                               reinterpret_cast<char*>(out), maxName, nullptr, nullptr);
}

bool makeRequest(int choice, const State& state, const wchar_t* name, Request& req) {
    req = {};
    if (state.battery < 0) return false;
    if (choice == powerOff) {
        req.write = 0xce;
    } else if (choice == changeName && state.name[0]) {
        req.write = 0xca;
        req.read = 0xc9;
        req.length = nameBytes(name, req.bytes);
        return req.length > 0;
    } else if (choice == gameToggle && state.game >= 0) {
        req = {0x09,0x08,{BYTE(!state.game)},1};
    } else if (choice > modeBase && choice <= modeBase+3 && state.mode >= 0) {
        req = {0xc1,0xcc,{BYTE(choice-modeBase)},1};
    } else if (choice >= ambientBase+3 && choice <= ambientBase+9 && state.ambient >= 0) {
        req = {0xc1,0xcc,{3,BYTE(choice-ambientBase)},2};
    } else if (choice >= eqBase && choice < eqBase+4 && state.eq >= 0) {
        req = {0xc4,0xd5,{BYTE(choice-eqBase)},1};
    } else if (choice >= voiceBase && choice <= voiceBase+15 && state.voice >= 0) {
        req = {0x06,0x05,{BYTE(choice-voiceBase)},1};
    } else if (choice >= buttonsBase+3 && choice <= buttonsBase+7 &&
               choice != buttonsBase+4 && state.buttons >= 0) {
        req = {0xf1,0xf0,{10,BYTE(choice-buttonsBase)},2};
    } else if (choice >= timerBase && choice <= timerBase+180 && state.minutes >= 0) {
        if (choice == timerBase) req = {0xd2,0xd3,{},0};
        else req = {0xd1,0xd3,{0,BYTE(choice-timerBase)},2};
    } else return false;
    return true;
}

bool matches(const Request& req, const Reply& reply) {
    State check;
    if (!decode(check, req.read, reply)) return false;
    switch (req.read) {
    case 0xcc: return check.mode == req.bytes[0] &&
                      (req.length == 1 || check.ambient == req.bytes[1]);
    case 0xd3: return req.write == 0xd2 ? check.minutes == 0 :
                      (check.minutes == req.bytes[1] || check.minutes == req.bytes[1]-1);
    default: return reply.count == req.length && !memcmp(reply.data,req.bytes,req.length);
    }
}

int sendSetting(Link& link, State& state, int choice, const wchar_t* name = nullptr) {
    Request req;
    if (!makeRequest(choice, state, name, req)) return unconfirmed;
    if (choice == changeName) {
        if (RegSetKeyValueW(HKEY_CURRENT_USER, settingsKey, L"RenamedHeadset", REG_QWORD,
                            &state.address, sizeof(state.address)) != ERROR_SUCCESS) return unconfirmed;
    }
    if (!link.sendFrame(req.write, req.bytes, req.length)) return unconfirmed;
    if (choice == powerOff) return powerSent;
    // 某些固件不发写入回执。只重读，避免重复切换或重设计时。
    Reply ack = link.receive(req.write, 600, true);
    for (int i = 0; i < 2; ++i) {
        if (i) Sleep(120);
        Reply reply = link.read(req.read, 600);
        if (matches(req, reply)) {
            decode(state,req.read,reply);
            return refreshNow;
        }
    }
    // 改名有时在下次重连时生效。固件明确确认后仍应保留地址。
    if (choice == changeName && ack.count == 1 && ack.data[0] == 1) {
        StringCchCopyW(state.name,ARRAYSIZE(state.name),name);
        return refreshNow;
    }
    return unconfirmed;
}

int applySetting(State& state, int choice, const wchar_t* name = nullptr) {
    // 菜单停留期间如果耳机被替换，不得将命令发给另一副设备。
    if (!state.address || connectedHeadset() != state.address) return noDevice;
    Link link;
    if (!link.open(state.address,3000)) return unconfirmed;
    return sendSetting(link,state,choice,name);
}
