// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace pods {
using Microsoft::WRL::ComPtr;

// MinGW 缺少这两个 WinRT 头文件。以下按 Windows SDK 中接口声明的顺序
// 列出使用到的 ABI，未调用的方法只保留其在虚表中的位置。
namespace api {
using ABI::Windows::Storage::Streams::IBuffer;
using Windows::Storage::Streams::IBufferByteAccess;
constexpr GUID watcherId{0xa6ac336f,0xf3d3,0x4297,{0x8d,0x6c,0xc8,0x1e,0xa6,0x62,0x3f,0x40}};
constexpr GUID receivedId{0x90eb4eca,0xd465,0x5ea0,{0xa6,0x1c,0x03,0x3c,0x8c,0x5e,0xce,0xf2}};
constexpr GUID managerStaticsId{0x2050c4ee,0x11a0,0x57de,{0xae,0xd7,0xc9,0x7c,0x70,0x33,0x82,0x45}};

struct Manufacturer : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CompanyId(USHORT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetCompanyId(USHORT) = 0;
    virtual HRESULT STDMETHODCALLTYPE Data(IBuffer**) = 0;
};
struct Manufacturers : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32,Manufacturer**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Size(UINT32*) = 0;
};
struct Advertisement : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Flags(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFlags(IInspectable*) = 0;
    virtual HRESULT STDMETHODCALLTYPE LocalName(HSTRING*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetLocalName(HSTRING) = 0;
    virtual HRESULT STDMETHODCALLTYPE ServiceUuids(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ManufacturerData(Manufacturers**) = 0;
};
struct ReceivedArgs : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Signal(SHORT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Address(UINT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Type(INT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Timestamp(INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAdvertisement(Advertisement**) = 0;
};
struct Watcher;
struct Receiver : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Invoke(Watcher*,ReceivedArgs*) = 0;
};
struct Watcher : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE MinSamplingInterval(INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE MaxSamplingInterval(INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE MinOutOfRangeTimeout(INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE MaxOutOfRangeTimeout(INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Status(INT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE ScanningMode(INT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetScanningMode(INT) = 0;
    virtual HRESULT STDMETHODCALLTYPE SignalFilter(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetSignalFilter(IInspectable*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Filter(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFilter(IInspectable*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Start() = 0;
    virtual HRESULT STDMETHODCALLTYPE Stop() = 0;
    virtual HRESULT STDMETHODCALLTYPE Received(Receiver*,INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveReceived(INT64) = 0;
};

template<class T> struct Operation : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE SetCompleted(IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCompleted(IUnknown**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Results(T*) = 0;

    bool finish(T* result) {
        ComPtr<IAsyncInfo> info;
        if (FAILED(this->QueryInterface(IID_PPV_ARGS(&info)))) return false;
        ULONGLONG start = GetTickCount64();
        AsyncStatus state = Started;
        while (SUCCEEDED(info->get_Status(&state))) {
            if (state != Started) return state == Completed && SUCCEEDED(Results(result));
            if (GetTickCount64()-start >= 1500) { info->Cancel(); break; }
            Sleep(15);
        }
        return false;
    }
};
struct Playback : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Controls(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Status(INT*) = 0;
};
using Result = Operation<boolean>;
struct MediaSession : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE AppId(HSTRING*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Metadata(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Timeline(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE PlaybackInfo(Playback**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Play(Result**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Pause(Result**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Stop(Result**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Record(Result**) = 0;
    virtual HRESULT STDMETHODCALLTYPE FastForward(Result**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Rewind(Result**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Next(Result**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Previous(Result**) = 0;
};
struct MediaManager : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CurrentSession(MediaSession**) = 0;
};
struct MediaStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Request(Operation<MediaManager*>**) = 0;
};
} // namespace api

bool sameHeadset(IMMDevice* device, const GUID& container) {
    ComPtr<IPropertyStore> props;
    constexpr PROPERTYKEY key{containerKey.fmtid,containerKey.pid};
    PROPVARIANT id{};
    bool same = device && !IsEqualGUID(container,GUID_NULL) &&
                SUCCEEDED(device->OpenPropertyStore(STGM_READ,&props)) &&
                SUCCEEDED(props->GetValue(key,&id)) && id.vt == VT_CLSID && id.puuid &&
                IsEqualGUID(*id.puuid,container);
    PropVariantClear(&id);
    return same;
}

// 摘耳暂停仅作用于以这副耳机为默认媒体输出的电脑。
bool isOutput(const GUID& container) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    return SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,
                                       IID_PPV_ARGS(&enumerator))) &&
           SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender,eMultimedia,&device)) &&
           sameHeadset(device.Get(),container);
}

// 按硬件容器匹配本机蓝牙录音端点，不依赖名称，不打开录音流。
bool hasNativeMic(const GUID& container) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDeviceCollection> inputs;
    UINT count=0;
    if (IsEqualGUID(container,GUID_NULL) ||
        FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->EnumAudioEndpoints(eCapture,DEVICE_STATE_ACTIVE,&inputs)) ||
        FAILED(inputs->GetCount(&count))) return false;
    for (UINT i=0;i<count;++i) {
        ComPtr<IMMDevice> input;
        if (SUCCEEDED(inputs->Item(i,&input)) && sameHeadset(input.Get(),container)) return true;
    }
    return false;
}

// 只在遗留虚拟输入时临时初始化 COM。原生输入就绪前，或服务仍有录音时，稍后再试。
bool releaseUnusedMic(const Device& device, const Channel& channel, const std::atomic_bool& closing) {
    if (!matchingMic(device.address)) return true;
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return false;
    bool ready=hasNativeMic(device.container);
    CoUninitialize();
    if (!ready || closing) return false;
    HANDLE mic=channel.openMicPipe();
    if (mic==INVALID_HANDLE_VALUE) return false;
    bool sent=clearIdleMic(mic,[&] { return !closing && matchingMic(device.address); });
    CloseHandle(mic);
    return sent;
}

bool currentPlayer(api::MediaSession** session) {
    constexpr wchar_t name[] = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
    HSTRING_HEADER header;
    HSTRING cls;
    ComPtr<api::MediaStatics> factory;
    ComPtr<api::Operation<api::MediaManager*>> op;
    ComPtr<api::MediaManager> manager;
    return SUCCEEDED(WindowsCreateStringReference(name,ARRAYSIZE(name)-1,&header,&cls)) &&
           SUCCEEDED(RoGetActivationFactory(cls,api::managerStaticsId,&factory)) &&
           SUCCEEDED(factory->Request(&op)) && op && op->finish(manager.GetAddressOf()) && manager &&
           SUCCEEDED(manager->CurrentSession(session)) && *session;
}

bool media(int action, const GUID& container) {
    if (action == pauseOnly && !isOutput(container)) return true;
    ComPtr<api::MediaSession> session;
    if (!currentPlayer(&session)) return false;
    ComPtr<api::Result> op;
    HRESULT hr;
    if (action == next) hr = session->Next(&op);
    else if (action == previous) hr = session->Previous(&op);
    else {
        ComPtr<api::Playback> info;
        int status = 0;
        if (FAILED(session->PlaybackInfo(&info)) || !info || FAILED(info->Status(&status))) return false;
        if (status == 4) hr = session->Pause(&op);
        else if (action == playPause) hr = session->Play(&op);
        else return true;
    }
    boolean ok = false;
    return SUCCEEDED(hr) && op && op->finish(&ok) && ok;
}

// 监听器只在选择 AirPods 时存在。系统回调把数值发给窗口，不操作菜单和图标。
class Monitor final : public api::Receiver {
    std::atomic<ULONG> refs{1};
    HANDLE wake = CreateEventW(nullptr,FALSE,FALSE,nullptr);
    std::atomic<int> pending{0};
    std::atomic_bool closing{false};
    const HWND window;
    const Device device;
    const UINT cookie;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id!=IID_IUnknown && id!=api::receivedId && id!=__uuidof(IAgileObject)) return E_NOINTERFACE;
        *out = static_cast<api::Receiver*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(api::Watcher*,api::ReceivedArgs* args) override {
        ComPtr<api::Advertisement> adv;
        ComPtr<api::Manufacturers> list;
        UINT32 size;
        SHORT signal;
        if (closing || !args || FAILED(args->Signal(&signal)) || signal < -82 ||
            FAILED(args->GetAdvertisement(&adv)) || !adv || FAILED(adv->ManufacturerData(&list)) ||
            !list || FAILED(list->Size(&size))) return S_OK;
        for (UINT32 i=0;i<size;++i) {
            ComPtr<api::Manufacturer> item;
            ComPtr<api::IBuffer> buffer;
            ComPtr<api::IBufferByteAccess> bytes;
            USHORT company;
            UINT32 length;
            BYTE* raw;
            DWORD bits;
            UINT64 sender;
            if (SUCCEEDED(list->GetAt(i,&item)) && item && SUCCEEDED(item->CompanyId(&company)) &&
                company == 0x004c && SUCCEEDED(item->Data(&buffer)) && buffer &&
                SUCCEEDED(buffer->get_Length(&length)) && length == 27 &&
                SUCCEEDED(buffer.As(&bytes)) && SUCCEEDED(bytes->Buffer(&raw)) &&
                packet(raw,length,device.product,bits) && SUCCEEDED(args->Address(&sender))) {
                PostMessageW(window,sampleMessage,sender,(UINT64(cookie)<<32)|bits);
                break;
            }
        }
        return S_OK;
    }
    void run() {
        ComPtr<api::Watcher> watcher;
        INT64 token{};
        bool runtime=false;
        auto initRuntime = [&] {
            if (!runtime) runtime=SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED));
            return runtime;
        };
        auto scan = [&] {
            constexpr wchar_t name[]=L"Windows.Devices.Bluetooth.Advertisement.BluetoothLEAdvertisementWatcher";
            HSTRING_HEADER header;
            HSTRING cls;
            ComPtr<IInspectable> instance;
            ComPtr<api::Watcher> receiver;
            if (!initRuntime() || FAILED(WindowsCreateStringReference(name,ARRAYSIZE(name)-1,&header,&cls)) ||
                FAILED(RoActivateInstance(cls,&instance)) || FAILED(instance->QueryInterface(api::watcherId,&receiver)) ||
                FAILED(receiver->SetScanningMode(0)) || FAILED(receiver->Received(this,&token))) return false;
            watcher=receiver;
            return SUCCEEDED(watcher->Start());
        };
        auto stopScan = [&] {
            if (!watcher) return;
            watcher->RemoveReceived(token);
            watcher->Stop();
            watcher.Reset();
        };
        Channel channel;
        Details live;
        auto notify = [&](Detail field,int value,bool power) {
            live.update(field,value,power,GetTickCount64());
            PostMessageW(window,detailMessage,cookie,MAKELONG(MAKEWORD(field,power),SHORT(value)));
        };
        ULONGLONG retryAt=0, scanAt=0, scanRetry=0, micCheckAt=0;
        LinkState reported=passive;
        auto report = [&] {
            if (reported==channel.status()) return;
            reported=channel.status();
            micCheckAt=reported==linked ? GetTickCount64() : 0;
            notify(transport,reported,false);
        };
        auto drop = [&] {
            channel.close();
            notify(lost,0,false);
            reported=passive;
            report();
            retryAt=GetTickCount64()+10000;
        };
        while (!closing) {
            // --once 不打开控制通道。服务暂不可用时仍保留电量广播、媒体控制。
            if (cookie && !channel.event() && GetTickCount64()>=retryAt) {
                channel.open(device);
                retryAt=GetTickCount64()+(channel.status()==passive ? 60000 : 10000);
                scanAt=channel.event() ? GetTickCount64()+3000 : 0;
                report();
            }
            // 仅在托盘接管该耳机的 WPods 通道后处理残留输入。录音中或原生输入
            // 尚未就绪时复用监听器的唤醒重试。清理完成后不再轮询，也不保留管道。
            if (micCheckAt && channel.status()==linked && GetTickCount64()>=micCheckAt)
                micCheckAt=releaseUnusedMic(device,channel,closing) ? 0 : GetTickCount64()+15000;
            // 精确电量和佩戴通知齐全就不启用 BLE，也不加载媒体组件。
            if (live.direct()) {
                stopScan();
            } else if (GetTickCount64()>=scanAt && GetTickCount64()>=scanRetry) {
                int state=0;
                if (!watcher || FAILED(watcher->Status(&state)) || state!=1) {
                    stopScan();
                    bool ok=scan();
                    if (!ok) { stopScan(); scanRetry=GetTickCount64()+15000; }
                    PostMessageW(window,statusMessage,cookie,ok ? listening : unavailable);
                    if (!ok && !cookie) break;
                }
            }
            HANDLE events[]{wake,channel.event()};
            DWORD delay=reported==connecting ? 1000 : reported==passive || reported==linked ? 15000 : 10000;
            if (!live.direct() && !watcher && scanAt>GetTickCount64()) delay=1000;
            DWORD result = WaitForMultipleObjects(events[1] ? 2 : 1,events,FALSE,delay);
            if (result==WAIT_FAILED || closing) break;
            if (result==WAIT_OBJECT_0+1) {
                if (!channel.receive(notify) || channel.expired()) drop();
                else report();
                continue;
            }
            if (channel.expired()) drop();
            int action = pending.exchange(0);
            if (action==retryControl) {
                if (!channel.event()) retryAt=0;
                else if (!channel.refresh()) drop();
            } else if (action==verifyControl) {
                // 部分设置不单独应答，只重开控制通道读取实际值，音频链路保持不变。
                if (channel.status()==linked) {
                    channel.close();
                    if (!closing) Sleep(200);
                    retryAt=0;
                    reported=passive;
                }
            } else if (settingFor(action)) {
                if (!channel.change(action)) drop();
            } else if (action && (!initRuntime() || !media(action,device.container)) && action!=pauseOnly)
                PostMessageW(window,statusMessage,cookie,noPlayer);
        }
        stopScan();
        if (runtime) RoUninitialize();
    }
    static DWORD WINAPI threadProc(void* context) {
        auto self = static_cast<Monitor*>(context);
        self->run();
        self->Release();
        return 0;
    }
    Monitor(HWND w, Device d, UINT generation) : window(w),device(d),cookie(generation) {}
public:
    // 用进程堆存放唯一的监听器，不引入静态 C++ 异常分配运行库。
    static Monitor* create(HWND w, Device d, UINT generation) {
        void* memory = HeapAlloc(GetProcessHeap(),0,sizeof(Monitor));
        return memory ? new(memory) Monitor(w,d,generation) : nullptr;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG count = --refs;
        if (!count) {
            if (wake) CloseHandle(wake);
            this->~Monitor();
            HeapFree(GetProcessHeap(),0,this);
        }
        return count;
    }
    bool start() {
        if (!wake) return false;
        AddRef();
        HANDLE thread = CreateThread(nullptr,0,threadProc,this,0,nullptr);
        if (!thread) { Release(); return false; }
        CloseHandle(thread);
        return true;
    }
    bool request(int action) {
        int empty=0;
        if (!pending.compare_exchange_strong(empty,action)) return false;
        SetEvent(wake);
        return true;
    }
    void stop() { closing = true; SetEvent(wake); }
};

int readOnce(const Device& device) {
    HWND receiver=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,
                                  GetModuleHandleW(nullptr),nullptr);
    if (!receiver) return -1;
    ComPtr<Monitor> listener;
    listener.Attach(Monitor::create(receiver,device,0));
    Tracker tracker;
    if (listener && listener->start()) {
        ULONGLONG start=GetTickCount64();
        while (GetTickCount64()-start<8000 && tracker.reading.level()<0) {
            MSG msg;
            if (!PeekMessageW(&msg,receiver,0,0,PM_REMOVE)) {
                MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_POSTMESSAGE);
                continue;
            }
            if (msg.message==statusMessage && msg.lParam==unavailable) break;
            if (msg.message==sampleMessage) {
                bool ignored;
                tracker.accept(msg.wParam,DWORD(msg.lParam),GetTickCount64(),ignored);
            }
        }
        listener->stop();
    }
    DestroyWindow(receiver);
    return tracker.reading.level();
}
} // namespace pods
