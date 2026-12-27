// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace pods {
// WPods 服务与 MagicAAP 驱动各自提供 AAP 通道。两者都不可用时仅接收 BLE。
// 帧格式参见 librepods-org/librepods 的 docs/AAP Definitions.md。
constexpr UINT detailMessage = WM_APP+5, confirmTimer = 5, restoreTimer = 6, wearTimer = 7;
constexpr int noiseBase = 420, conversationBase = 430, singleBase = 440, personalBase = 450,
              pressBase = 460, holdBase = 470, toneBase = 500;
enum Detail { lost, noise, conversation, leftBattery, rightBattery, caseBattery, transport,
              singleANC, personalVolume, pressSpeed, holdTime, toneVolume, primaryHint, primary, wear };
enum LinkState { passive, connecting, linked, occupied, retrying };

struct Settings {
    int mode = 0, awareness = 0, single = 0, personal = 0;
    int press = -1, hold = -1, tone = -1;
};

// 只收发本型号已知的设置。读回、菜单命令及本地偏好共用同一份范围检查。
struct Setting {
    Detail field;
    BYTE code;
    int base, low, high;
    int Settings::*member;
    bool valid(int v) const { return v>=low && v<=high; }
};
constexpr Setting settings[]{
    {noise,0x0d,noiseBase,1,4,&Settings::mode},
    {conversation,0x28,conversationBase,1,2,&Settings::awareness},
    {singleANC,0x1b,singleBase,1,2,&Settings::single},
    {personalVolume,0x26,personalBase,1,2,&Settings::personal},
    {pressSpeed,0x17,pressBase,0,2,&Settings::press},
    {holdTime,0x18,holdBase,0,2,&Settings::hold},
    {toneVolume,0x1f,toneBase,0,100,&Settings::tone}
};

const Setting* settingFor(int choice) {
    for (const auto& item:settings)
        if (choice>=item.base+item.low && choice<=item.base+item.high) return &item;
    return nullptr;
}

struct Details : Settings {
    LinkState link = passive;
    int precise[3]{-1,-1,-1};
    bool charging[3]{};
    ULONGLONG stamp[3]{};
    int primarySide = 0, ear[2]{-1,-1};
    bool explicitSide = false;
    int lastBox = -1;

    int wornCount() const {
        if (ear[0]<0 || ear[1]<0) return -1;
        return int(ear[0]==0)+int(ear[1]==0);
    }
    bool hasWear() const { return primarySide && wornCount()>=0; }
    bool direct() const { return link==linked && hasWear() && (precise[0]>=0 || precise[1]>=0); }

    void update(Detail field, int value, bool power, ULONGLONG now) {
        if (field==lost) *this = {};
        if (field==transport && value>=passive && value<=retrying) link=LinkState(value);
        for (const auto& item:settings)
            if (item.field==field && item.valid(value)) this->*item.member=value;
        if ((field==primary || (field==primaryHint && !explicitSide)) && (value==1 || value==2)) {
            primarySide=value;
            explicitSide=field==primary;
        }
        if (field==wear) {
            // 4 表示耳机正在移动，保留上次明确状态，避免误暂停。
            if (LOBYTE(value)<4) ear[0]=LOBYTE(value);
            if (HIBYTE(value)<4) ear[1]=HIBYTE(value);
        }
        if (field<leftBattery || field>caseBattery || value>100 || value < -1) return;
        int index=field-leftBattery;
        if (field==caseBattery && value>=0) lastBox=value;
        precise[index]=value;
        charging[index]=power;
        stamp[index]=now;
    }

    Reading combine(Reading result, ULONGLONG now) const {
        for (int i=0;i<3;++i) {
            if (link!=linked && (precise[i]<0 || now-stamp[i]>120000)) continue;
            if (link==linked && !stamp[i]) continue;
            Bud& bud=i==0 ? result.left : result.right;
            int& level=i==2 ? result.box : bud.level;
            bool& power=i==2 ? result.boxCharging : bud.charging;
            if (link!=linked && level>=0 && (abs(level-precise[i])>10 || power!=charging[i])) continue;
            level=precise[i];
            power=charging[i];
        }
        if (hasWear()) {
            result.left.worn=ear[primarySide==1 ? 0 : 1]==0 && !result.left.charging;
            result.right.worn=ear[primarySide==1 ? 1 : 0]==0 && !result.right.charging;
        }
        return result;
    }
};

template<class Notify>
void parseAAP(const BYTE* b, DWORD size, Notify notify) {
    if (size<7 || b[0]!=4 || b[1] || b[2]!=4 || b[3] || b[5]) return;
    if (b[4]==9 && size>=8 && size<=11) {
        for (const auto& item:settings)
            if (b[6]==item.code && item.valid(b[7])) notify(item.field,b[7],false);
    }
    if (b[4]==8 && (b[6]==1 || b[6]==2)) notify(primary,b[6],false);
    if (b[4]==6 && size>=8 && b[6]<=4 && b[7]<=4) notify(wear,MAKEWORD(b[6],b[7]),false);
    if (b[4]!=4 || b[6]>3 || size!=7u+5u*b[6]) return;
    bool hinted=false;
    for (DWORD i=7; i<size; i+=5) {
        Detail part = b[i]==4 ? leftBattery : b[i]==2 ? rightBattery : b[i]==8 ? caseBattery : lost;
        if (part==lost || b[i+1]!=1 || b[i+4]!=1) continue;
        if (!hinted && part!=caseBattery) {
            notify(primaryHint,part==leftBattery ? 1 : 2,false);
            hinted=true;
        }
        if (b[i+3]==4 || b[i+2]==0xff) notify(part,-1,false);
        else if ((b[i+3]==1 || b[i+3]==2 || b[i+3]==5) && b[i+2]<=100)
            notify(part,b[i+2],b[i+3]!=2);
    }
}

bool controlFrame(int choice, BYTE (&out)[11]) {
    auto item=settingFor(choice);
    if (!item) return false;
    const BYTE data[11]{4,0,4,0,9,0,item->code,BYTE(choice-item->base),
                        BYTE(item->field==toneVolume ? 0x50 : 0),0,0};
    CopyMemory(out,data,sizeof(data));
    return true;
}

bool aapPath(const Device& device, wchar_t (&path)[320]) {
    if (!device.address || (device.product!=0x2024 && device.product!=0x2014)) return false;
    constexpr wchar_t guid[]=L"{9eec98bb-3c54-45d4-a843-7900c4635e08}";
    wchar_t key[130],prefix[110],address[20];
    StringCchPrintfW(key,ARRAYSIZE(key),L"SYSTEM\\CurrentControlSet\\Control\\DeviceClasses\\%s",guid);
    HKEY devices;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,key,0,KEY_ENUMERATE_SUB_KEYS,&devices)!=ERROR_SUCCESS) return false;
    StringCchPrintfW(prefix,ARRAYSIZE(prefix),
        L"##?#BTHENUM#{74ec2172-0bad-4d01-8f77-997b2be0722a}_VID&0001004C_PID&%04X#",device.product);
    StringCchPrintfW(address,ARRAYSIZE(address),L"&%012llX_",device.address);
    bool found=false;
    for (DWORD i=0;i<256;++i) {
        DWORD length=ARRAYSIZE(path);
        LSTATUS status=RegEnumKeyExW(devices,i,path,&length,nullptr,nullptr,nullptr,nullptr);
        if (status==ERROR_NO_MORE_ITEMS) break;
        if (status!=ERROR_SUCCESS || length<ARRAYSIZE(guid) || _wcsnicmp(path,prefix,lstrlenW(prefix))) continue;
        auto end=path+length-lstrlenW(guid);
        if (end[-1]!=L'#' || _wcsicmp(end,guid) || wcspbrk(path,L"\\/")) continue;
        wchar_t upper[ARRAYSIZE(path)];
        StringCchCopyW(upper,ARRAYSIZE(upper),path);
        CharUpperBuffW(upper,length);
        if (!wcsstr(upper,address)) continue;
        path[0]=path[1]=path[3]=L'\\';
        CopyMemory(end,guid,sizeof(guid));
        found=true;
        break;
    }
    RegCloseKey(devices);
    return found;
}

// 本机消息管道，协议见 FPNDev/wpods v0.4.5 的 src/WPods.Service/Protocol.cs。
// 只连接服务控制管理器登记的进程，不启动服务，也不修改适配器或系统策略。
DWORD wPodsProcess(bool& installed) {
    installed=false;
    SC_HANDLE manager=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);
    if (!manager) return 0;
    SC_HANDLE service=OpenServiceW(manager,L"WPodsService",SERVICE_QUERY_STATUS);
    CloseServiceHandle(manager);
    if (!service) return 0;
    installed=true;
    SERVICE_STATUS_PROCESS status{};
    DWORD size=0;
    bool ok=QueryServiceStatusEx(service,SC_STATUS_PROCESS_INFO,reinterpret_cast<BYTE*>(&status),
                                 sizeof(status),&size)!=FALSE;
    CloseServiceHandle(service);
    return ok && status.dwCurrentState==SERVICE_RUNNING ? status.dwProcessId : 0;
}

HANDLE openPipe(const wchar_t* path, DWORD expectedServer) {
    if (!expectedServer) return INVALID_HANDLE_VALUE;
    constexpr DWORD access=FILE_READ_DATA|FILE_WRITE_DATA|FILE_READ_ATTRIBUTES|FILE_WRITE_ATTRIBUTES|SYNCHRONIZE;
    HANDLE pipe=CreateFileW(path,access,0,nullptr,OPEN_EXISTING,
                            FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
    if (pipe==INVALID_HANDLE_VALUE) return pipe;
    ULONG owner=0;
    DWORD mode=PIPE_READMODE_MESSAGE;
    if (!GetNamedPipeServerProcessId(pipe,&owner) || owner!=expectedServer ||
        !SetNamedPipeHandleState(pipe,&mode,nullptr,nullptr)) {
        CloseHandle(pipe);
        return INVALID_HANDLE_VALUE;
    }
    return pipe;
}

// 短消息的重叠读写。超时后等取消完成再释放栈上的缓冲区和事件。
bool pipeMessage(HANDLE file, const BYTE* out, BYTE* in, DWORD size, DWORD timeout) {
    OVERLAPPED io{};
    io.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if (!io.hEvent) return false;
    DWORD count=0;
    BOOL ok=out ? WriteFile(file,out,size,&count,&io) : ReadFile(file,in,size,&count,&io);
    if (!ok && GetLastError()==ERROR_IO_PENDING) {
        if (WaitForSingleObject(io.hEvent,timeout)!=WAIT_OBJECT_0) CancelIoEx(file,&io);
        ok=GetOverlappedResult(file,&io,&count,TRUE);
    }
    CloseHandle(io.hEvent);
    return ok && count==size;
}

// WPods 0.4.5 会在客户端退出后继续发布上次的虚拟输入。只读服务保存的配对，
// 排除其他耳机和 HD Voice，绝不直接修改服务注册表或系统默认设备。
bool matchingMic(BTH_ADDR address, HKEY root=HKEY_LOCAL_MACHINE,
                 const wchar_t* key=L"SOFTWARE\\WPods\\Service") {
    BTH_ADDR saved=0;
    DWORD bytes=sizeof(saved);
    if (!address || RegGetValueW(root,key,L"MicAddress",RRF_RT_REG_QWORD,nullptr,&saved,&bytes)
        !=ERROR_SUCCESS || bytes!=sizeof(saved) || saved!=address) return false;
    DWORD hd=0;
    bytes=sizeof(hd);
    auto result=RegGetValueW(root,key,L"MicHd",RRF_RT_REG_DWORD,nullptr,&hd,&bytes);
    return result==ERROR_FILE_NOT_FOUND || (result==ERROR_SUCCESS && hd==0);
}

// WPods.Mic 只允许一个客户端。先读服务的录音状态，再复核目标，任何不确定都不动。
template<class Confirm>
bool clearIdleMic(HANDLE pipe, Confirm confirm) {
    BYTE state[2]{};
    if (!pipeMessage(pipe,nullptr,state,sizeof(state),250) || state[0]!=0x12 || state[1]!=0 ||
        !confirm()) return false;
    DWORD pending=0;
    if (!PeekNamedPipe(pipe,nullptr,0,nullptr,&pending,nullptr) || pending) return false;
    constexpr BYTE clear[10]{0x10}; // MicDevice，地址 0 表示不提供虚拟麦克风。
    return pipeMessage(pipe,clear,nullptr,sizeof(clear),250);
}

class Channel {
    enum Phase { driver, opening, handshake, ready } phase = driver;
    HANDLE file = INVALID_HANDLE_VALUE;
    OVERLAPPED io{};
    BYTE buffer[1692]{};
    bool reading = false;
    ULONGLONG deadline = 0;
    LinkState state = passive;
    static constexpr BYTE hello[16]{0,0,4,0,1,0,2};
    static constexpr BYTE features[14]{4,0,4,0,0x4d,0,0xff};
    static constexpr BYTE subscribe[]{4,0,4,0,0xf,0,0xff,0xff,0xff,0xff};
    void cancel() {
        CancelIoEx(file,&io);
        DWORD ignored;
        GetOverlappedResult(file,&io,&ignored,TRUE);
        reading=false;
    }
    bool send(const BYTE* data, DWORD size) {
        // 管道读写相互独立，发送命令时不要丢掉立即到达的状态通知。
        return pipeMessage(file,data,nullptr,size,1000);
    }
    bool beginRead() {
        io.Internal=io.InternalHigh=0;
        ResetEvent(io.hEvent);
        BOOL done=ReadFile(file,buffer,sizeof(buffer),nullptr,&io);
        reading = done || GetLastError()==ERROR_IO_PENDING;
        if (done) SetEvent(io.hEvent);
        return reading;
    }
    bool subscribeToState() {
        return send(features,sizeof(features)) && send(subscribe,sizeof(subscribe));
    }
public:
    Channel() = default;
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
    ~Channel() { close(); }
    void close() {
        if (reading) cancel();
        if (file!=INVALID_HANDLE_VALUE) CloseHandle(file);
        if (io.hEvent) CloseHandle(io.hEvent);
        file=INVALID_HANDLE_VALUE;
        io={};
        deadline=0;
        if (state!=occupied && state!=passive) state=retrying;
    }
    HANDLE event() const { return reading ? io.hEvent : nullptr; }
    LinkState status() const { return state; }
    HANDLE openMicPipe() const {
        ULONG server=0;
        if (state!=linked || phase!=ready || !GetNamedPipeServerProcessId(file,&server))
            return INVALID_HANDLE_VALUE;
        return openPipe(L"\\\\.\\pipe\\WPods.Mic",server);
    }
    bool expired() const { return deadline && GetTickCount64()>=deadline; }
    bool attachPipe(HANDLE pipe, BTH_ADDR address) {
        file=pipe;
        phase=opening;
        state=connecting;
        deadline=GetTickCount64()+12000;
        io.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        BYTE request[10]{'A','P'};
        CopyMemory(request+2,&address,sizeof(address));
        if (file!=INVALID_HANDLE_VALUE && address && io.hEvent &&
            send(request,sizeof(request)) && beginRead()) return true;
        close();
        return false;
    }
    void open(const Device& device) {
        close();
        state=passive;
        if (!device.address || (device.product!=0x2024 && device.product!=0x2014)) return;
        bool installed;
        DWORD server=wPodsProcess(installed);
        if (server) {
            attachPipe(openPipe(L"\\\\.\\pipe\\WPods.Aap",server),device.address);
            return;
        }
        if (installed) state=retrying;
        phase=driver;
        wchar_t path[320];
        if (!aapPath(device,path)) return;
        file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if (file==INVALID_HANDLE_VALUE) return;
        io.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!io.hEvent || !send(hello,sizeof(hello)) || !subscribeToState() || !beginRead()) close();
        else state=passive;
    }
    bool change(int action) {
        BYTE frame[11];
        if (!reading || !controlFrame(action,frame)) return false;
        if (phase==ready) return send(frame,sizeof(frame));
        if (phase!=driver) return false;
        cancel();
        return send(frame,sizeof(frame)) && beginRead();
    }
    bool refresh() {
        return phase!=ready || send(subscribe,sizeof(subscribe));
    }
    template<class Notify>
    bool receive(Notify notify) {
        DWORD size=0;
        reading=false;
        if (!GetOverlappedResult(file,&io,&size,FALSE) || !size) return false;
        if (phase==driver) {
            parseAAP(buffer,size,notify);
        } else if (phase==opening) {
            if (size!=5 || buffer[0]!=2) return false;
            DWORD result;
            CopyMemory(&result,buffer+1,sizeof(result));
            if (result==ERROR_BUSY) state=occupied;
            if (result || !send(hello,sizeof(hello))) return false;
            phase=handshake;
            deadline=GetTickCount64()+10000;
        } else if (buffer[0]==0 && size>1) {
            if (phase==handshake) {
                Sleep(100);
                if (!subscribeToState()) return false;
                phase=ready;
                deadline=GetTickCount64()+45000;
            }
            parseAAP(buffer+1,size-1,[&](Detail field,int value,bool power) {
                if (field==noise) {
                    deadline=0;
                    state=linked;
                }
                notify(field,value,power);
            });
        } else if (buffer[0]==1 || buffer[0]<3 || buffer[0]>5) return false;
        return beginRead();
    }
};
} // namespace pods
