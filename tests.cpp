// SPDX-License-Identifier: Apache-2.0
// Offline tests. No Bluetooth connection or changes to a paired headset.
#include "W820NB.cpp"
#include <cassert>
#include <cstdio>

void verifyPacket(const State& state, int choice, const char* expected, const wchar_t* name=nullptr) {
    Request req;
    assert(makeRequest(choice,state,name,req));
    BYTE data[maxPayload+5];
    int n = frame(data,req.write,req.bytes,req.length);
    assert(n*2 == int(strlen(expected)));
    constexpr char hex[] = "0123456789ABCDEF";
    for (int i=0; i<n; ++i) {
        assert(hex[data[i]>>4] == expected[i*2]);
        assert(hex[data[i]&15] == expected[i*2+1]);
    }
}

void validatePackets(State& s) {
    verifyPacket(s,modeBase+1,"AA02C1012187");
    verifyPacket(s,modeBase+2,"AA02C1022188");
    verifyPacket(s,modeBase+3,"AA02C1032189");
    verifyPacket(s,ambientBase+3,"AA03C10303218D");
    verifyPacket(s,ambientBase+9,"AA03C103092193");
    verifyPacket(s,eqBase+3,"AA02C403218C");
    verifyPacket(s,voiceBase+15,"AA02060F20DA");
    verifyPacket(s,buttonsBase+6,"AA03F10A0621C7");
    verifyPacket(s,gameToggle,"AA02090120CF");
    s.game=1;
    verifyPacket(s,gameToggle,"AA02090020CE");
    s.game=0;
    verifyPacket(s,timerBase,"AA01D22196");
    verifyPacket(s,timerBase+5,"AA03D10005219C");
    verifyPacket(s,timerBase+180,"AA03D100B4224B");
    verifyPacket(s,powerOff,"AA01CE2192");
    verifyPacket(s,changeName,"AA04CA61626322B7",L"abc");
    verifyPacket(s,changeName,"AA0DCAE4B8ADE69687E6B58BE8AF952A38",L"中文测试");
    Request req;
    assert(!makeRequest(buttonsBase+4,s,nullptr,req));
    assert(!makeRequest(voiceBase+16,s,nullptr,req));
    assert(!makeRequest(timerBase+181,s,nullptr,req));
    assert(!makeRequest(powerOff,State{},nullptr,req));
    assert(!makeRequest(changeName,s,L"  ",req));
    assert(!makeRequest(changeName,s,L"一二三四五六七八九十零",req));
    assert(makeRequest(changeName,s,L"一二三四五六七八九十",req) && req.length==30);
}

void validateReplies() {
    BYTE data[]{0xbb,2,0xd0,92,0x22,2,0xbb,2,0xd0,77,0x21,0xf3};
    Reply reply;
    assert(!parseReply(data,5,0xd0,false,reply));
    assert(parseReply(data,6,0xd0,false,reply) && oneByte(reply,100)==92);
    data[5]=0; assert(!parseReply(data,6,0xd0,false,reply));
    assert(parseReply(data,12,0xd0,false,reply) && oneByte(reply,100)==77);
    for (int i=0;i<=255;++i) {
        data[3]=BYTE(i);
        data[4]=BYTE((0x21a6+i)>>8);
        data[5]=BYTE(0x21a6+i);
        assert(parseReply(data,6,0xd0,false,reply));
        assert(oneByte(reply,100)==(i<=100?i:-1));
    }
    const BYTE ack[]{0xcc,2,0xd1,1,0x21,0xb9};
    assert(!parseReply(ack,6,0xd1,false,reply));
    assert(parseReply(ack,6,0xd1,true,reply));
    assert(!parseReply(ack,6,0xc1,true,reply));
    State s;
    assert(decode(s,0xd3,{2,{0,5}}) && s.minutes==5);
    assert(decode(s,0xd3,{1,{0}}) && s.minutes==0);
    assert(!decode(s,0xd5,{1,{4}}));
    assert(!decode(s,0xf0,{2,{0,2}}));
    assert(!decode(s,0xcc,{1,{2}}));
    assert(matches({0xc1,0xcc,{3,6},2},{2,{3,6}}));
    assert(!matches({0xc1,0xcc,{3,6},2},{2,{2,6}}));
    assert(matches({0xd1,0xd3,{0,30},2},{2,{0,30}}));
    assert(!matches({0xd1,0xd3,{0,30},2},{1,{0}}));
}

int inspectMenu(HMENU h,const State& s) {
    assert(h);
    int count=0;
    for(int i=0;i<GetMenuItemCount(h);++i) {
        if(auto sub=GetSubMenu(h,i)){count+=inspectMenu(sub,s);continue;}
        int id=int(GetMenuItemID(h,i));
        if(id<=0 || id==refreshNow || id==exitProgram || id==toggleRestore)continue;
        Request req;
        assert(makeRequest(id,s,L"test",req));
        ++count;
    }
    return count;
}

void validateAirProfile(const wchar_t* key) {
    const auto* mode=pods::settingFor(pods::noiseBase+2);
    const auto* tone=pods::settingFor(pods::toneBase+80);
    assert(mode && tone);
    AirProfile profile;
    profile.load(101,key);
    profile.observe(*mode,2,false);
    profile.observe(*tone,80,false);
    assert(!profile.queued && profile.flush(key));
    profile.load(102,key);
    assert(!profile.data.wanted.mode && profile.data.wanted.tone==-1);
    profile.load(101,key);
    pods::Settings actual;
    actual.mode=3;
    actual.tone=70;
    profile.observe(*mode,3,false);
    profile.observe(*mode,3,false);
    profile.observe(*tone,70,false);
    assert(profile.next(actual)==pods::noiseBase+2);
    assert(profile.next(actual)==pods::toneBase+80);
    assert(profile.next(actual)==0);
    profile.observe(*mode,2,true);
    profile.observe(*mode,4,false);
    profile.observe(*tone,-1,false);
    assert(profile.flush(key));
    profile.load(101,key);
    assert(profile.data.wanted.mode==4 && profile.data.wanted.tone==80);
    profile.observe(*mode,3,false);
    assert(profile.queued);
    profile.toggle();
    assert(profile.next(actual)==0 && profile.flush(key));
    profile.load(101,key);
    profile.observe(*mode,2,false);
    assert(!profile.data.enabled && !profile.queued && profile.data.wanted.mode==2);
    puts("PASS: AirPods per-device preferences, physical changes, disabled restore and missing reports");
}

void validateMic(const wchar_t* key) {
    constexpr BTH_ADDR address=0x123456789abcULL;
    auto same=[&] { return pods::matchingMic(address,HKEY_CURRENT_USER,key); };
    assert(!same());
    assert(RegSetKeyValueW(HKEY_CURRENT_USER,key,L"MicAddress",REG_QWORD,&address,sizeof(address))==ERROR_SUCCESS);
    assert(same() && !pods::matchingMic(address+1,HKEY_CURRENT_USER,key));
    DWORD hd=1;
    assert(RegSetKeyValueW(HKEY_CURRENT_USER,key,L"MicHd",REG_DWORD,&hd,sizeof(hd))==ERROR_SUCCESS);
    assert(!same());
    assert(RegDeleteKeyValueW(HKEY_CURRENT_USER,key,L"MicHd")==ERROR_SUCCESS);
    assert(!pods::hasNativeMic(GUID_NULL));
    pods::Channel idle;
    assert(idle.openMicPipe()==INVALID_HANDLE_VALUE);
    wchar_t path[100];
    StringCchPrintfW(path,ARRAYSIZE(path),L"\\\\.\\pipe\\W820NB.Test.Mic.%lu.%llu",
                     GetCurrentProcessId(),GetTickCount64());
    for (int scenario=0;scenario<7;++scenario) {
        HANDLE server=CreateNamedPipeW(path,PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,128,128,1000,nullptr);
        assert(server!=INVALID_HANDLE_VALUE);
        HANDLE client=pods::openPipe(path,GetCurrentProcessId());
        assert(client!=INVALID_HANDLE_VALUE && pods::openPipe(path,GetCurrentProcessId())==INVALID_HANDLE_VALUE);
        // 正常、录音中、未知消息、短消息、状态改变、配对改变、超时。
        BYTE reply[]{0x12,0};
        if (scenario==1) reply[1]=1;
        if (scenario==2) reply[0]=0x20;
        DWORD sent=0;
        if (scenario!=6) assert(WriteFile(server,reply,scenario==3 ? 1 : 2,&sent,nullptr));
        if (scenario==4) {
            reply[1]=1;
            assert(WriteFile(server,reply,2,&sent,nullptr));
        }
        assert(pods::clearIdleMic(client,[&]{ return scenario!=5 && same(); })==(scenario==0));
        DWORD size=0;
        assert(PeekNamedPipe(server,nullptr,0,nullptr,&size,nullptr));
        assert(size==(scenario==0 ? 10u : 0u));
        if (!scenario) {
            BYTE command[10]{}, expected[10]{0x10};
            assert(ReadFile(server,command,sizeof(command),&size,nullptr) && size==10);
            assert(!memcmp(command,expected,sizeof(command)));
        }
        assert(CloseHandle(client) && CloseHandle(server));
    }
    puts("PASS: virtual mic cleanup, other pairs, HD voice, busy client, capture, changed state, malformed replies and timeout");
}

void validateProfiles(State s) {
    // 用独立的临时键跨对象读写，测试不接触用户真实配置。
    wchar_t key[96];
    StringCchPrintfW(key,ARRAYSIZE(key),L"Software\\W820NB-Test-%lu-%llu",
                     GetCurrentProcessId(),GetTickCount64());
    assert(restoreEnabled(key));
    HKEY temp{};
    DWORD created = 0;
    assert(RegCreateKeyExW(HKEY_CURRENT_USER,key,0,nullptr,REG_OPTION_VOLATILE,
                           KEY_READ|KEY_WRITE,nullptr,&temp,&created)==ERROR_SUCCESS);
    assert(created==REG_CREATED_NEW_KEY);
    RegCloseKey(temp);
    validateMic(key);
    validateAirProfile(key);
    auto noWrite = [](int) { assert(false); return false; };
    s.address = 0x01123456789aULL;
    s.minutes = 30;
    Profile first;
    assert(first.synchronize(s,noWrite,key)==0);
    assert(!wcscmp(first.value,L"Profile1-01123456789A"));
    s.mode=3; s.ambient=8; s.game=1; s.voice=7; s.eq=3; s.buttons=5;
    assert(first.remember(s,ambientBase+8,key));
    assert(first.synchronize(s,noWrite,key)==0);

    // 重启时只回写不同的项，合并模式与环境声音量，禁止计时、关机或改名。
    Profile restarted;
    State live=s;
    live.minutes=0; live.mode=2; live.ambient=6; live.game=0; live.voice=10;
    live.eq=0; live.buttons=6;
    int changes=0;
    auto apply = [&](int choice) {
        Request req;
        assert(makeRequest(choice,live,nullptr,req));
        assert(choice==ambientBase+8 || choice==gameToggle || choice==voiceBase+7 ||
               choice==eqBase+3 || choice==buttonsBase+5);
        Reply r;
        r.count=req.length;
        CopyMemory(r.data,req.bytes,req.length);
        ++changes;
        return matches(req,r) && decode(live,req.read,r);
    };
    assert(restarted.synchronize(live,apply,key)==0);
    assert(changes==5 && live.mode==3 && live.ambient==8 && live.game==1);
    assert(live.eq==3 && live.voice==7 && live.buttons==5 && live.minutes==0);
    assert(restarted.synchronize(live,noWrite,key)==0);
    // 暂时读失败、正常刷新以及实体按键改模式都不应触发重放。
    State partial=live;
    partial.battery=-1;
    assert(restarted.synchronize(partial,noWrite,key)==0);
    live.mode=2;
    assert(restarted.synchronize(live,noWrite,key)==0);
    assert(restarted.saved.mode==2);
    assert(restarted.synchronize(State{},noWrite,key)==0);
    live.ambient=3; live.mode=1; live.game=0;
    assert(restarted.synchronize(live,[&](int choice) {
        if (choice==modeBase+2) { live.mode=2; return true; }
        return apply(choice);
    },key)==0);
    assert(live.mode==2 && live.ambient==3 && live.game==1 && changes==6);
    assert(restarted.menuChoice(live,modeBase+3)==ambientBase+8);

    // 失败或不完整的回读不能把原有配置改成设备默认值。
    Profile failure;
    live.voice=-1; live.game=0;
    int attempts=0;
    assert(failure.synchronize(live,[&](int choice) {
        ++attempts;
        assert(choice==gameToggle);
        return false;
    },key)==restoreFailed && attempts==1);
    assert(failure.synchronize(live,noWrite,key)==0);
    Profile check;
    assert(check.load(live.address,key) && check.saved.game==1 && check.saved.voice==7);
    live.voice=7;
    live.address=0x02123456789aULL;
    assert(!check.remember(live,gameToggle,key));
    assert(check.synchronize(live,noWrite,key)==0 && check.saved.game==0);
    assert(check.load(s.address,key) && check.saved.game==1);

    assert(setRestoreEnabled(false,key));
    autoRestore=restoreEnabled(key);
    assert(!autoRestore);
    Profile disabled;
    s.mode=1; s.game=0;
    assert(disabled.synchronize(s,noWrite,key)==0);
    assert(disabled.saved.mode==1 && disabled.saved.game==0);
    assert(disabled.menuChoice(live,modeBase+3)==modeBase+3);
    assert(setRestoreEnabled(true,key));
    autoRestore=restoreEnabled(key);
    assert(autoRestore);
    Preferences bad=disabled.saved;
    bad.eq=timerBase;
    assert(!restorePreferences(s,bad,noWrite));
    assert(RegSetKeyValueW(HKEY_CURRENT_USER,key,disabled.value,REG_BINARY,&bad,sizeof(bad))==ERROR_SUCCESS);
    Profile corrupt;
    assert(corrupt.synchronize(s,noWrite,key)==0);
    assert(check.load(s.address,key) && check.saved.eq==s.eq);
    assert(RegDeleteKeyW(HKEY_CURRENT_USER,key)==ERROR_SUCCESS);
    puts("PASS: per-device profiles, restart, reconnect, changes, failed reads, toggle and invalid settings");
}

void validateTrayArt() {
    const BYTE* bits = trayMasks();
    assert(bits);
    for (int size : {16,20,24,32,48,64}) {
        // 比较实际尺寸下各图标的像素覆盖率，避免不同读数显示成同一张图。
        unsigned hashes[102]{};
        for (int value=-1; value<=100; ++value) {
            unsigned hash = 2166136261u;
            for (int y=0; y<size; ++y) for (int x=0; x<size; ++x) {
                int alpha = 0;
                for (int j=0;j<8;++j) for (int i=0;i<8;++i)
                    alpha += trayPoint(bits,value,(x*8+i+.5f)/(size*8),(y*8+j+.5f)/(size*8),size);
                hash = (hash ^ alpha)*16777619u;
            }
            for (int i=0;i<value+1;++i) assert(hashes[i]!=hash);
            hashes[value+1] = hash;
        }
    }
    puts("PASS: 0-100 and offline are distinct at 16/20/24/32/48/64 px");
}

void validateAirPods() {
    BYTE payload[27]{7,25,1,0x24,0x20,0x2b,0xa9,0x8f};
    DWORD bits=0;
    assert(pods::packet(payload,sizeof(payload),0x2024,bits));
    auto r=pods::decode(bits);
    assert(r.left.level==90 && r.right.level==100 && r.level()==90 && r.worn()==3 && r.box==-1);
    assert(!pods::packet(payload,7,0x2024,bits));
    assert(!pods::packet(payload,27,0x2014,bits));
    payload[2]=0;
    assert(!pods::packet(payload,27,0x2024,bits));
    payload[2]=1;
    payload[6]=0xb9;
    assert(!pods::packet(payload,27,0x2024,bits));
    // 右侧发报，左右耳电量、充电、佩戴标志同步交换。
    r=pods::decode(0x56980b);
    assert(r.left.level==90 && r.right.level==80 && r.left.worn && !r.right.worn);
    assert(r.right.charging && !r.left.charging && r.box==60 && r.boxCharging);
    assert(pods::decode(0x8ff02b).level()==0);
    assert(pods::decode(0x8faF2b).level()==100);
    assert(pods::decode(0x8fff2b).level()==-1);
    assert(pods::decode(0x8f992f).worn()==0);

    airMenu::Display view;
    auto& t=view.tracker;
    bool pause=false;
    constexpr DWORD both=0x8fa92b, left=0x8fa923, empty=0x8fa921;
    assert(!t.accept(1,both,1000,pause) && !t.last && !pause);
    assert(t.accept(1,both,1400,pause) && !pause);
    t.accept(1,both,1900,pause); assert(!pause && t.confirmed==3);
    t.accept(2,empty,2400,pause); assert(!pause && t.reading.worn()==3);
    t.accept(1,left,2700,pause); assert(!pause);
    t.accept(1,both,3200,pause); assert(!pause);
    t.accept(1,0x8ff923,3600,pause); assert(!pause);
    t.accept(1,0x8ff923,4000,pause); assert(!pause);
    t.accept(1,left,4400,pause); assert(!pause);
    t.accept(1,left,4800,pause); assert(pause && t.confirmed==1);
    t.accept(1,left,5200,pause); assert(!pause);
    t.accept(1,empty,5800,pause); assert(!pause);
    t.accept(1,empty,6500,pause); assert(pause);
    t.accept(1,both,7000,pause); assert(!pause);
    t.accept(1,both,7500,pause); assert(!pause);
    t.accept(2,empty,30000,pause); assert(!pause && !t.last);
    t.accept(2,empty,30400,pause); assert(!pause && t.source==2);
    t.accept(2,0x86992b,31000,pause);
    t.accept(2,both,31400,pause);
    assert(t.lastBox==60 && t.reading.box==-1);
    wchar_t tip[128];
    view.tip(tip,ARRAYSIZE(tip));
    assert(wcsstr(tip,L"90%") && wcsstr(tip,L"100%") && wcsstr(tip,L"上次 60%"));
    HMENU h=view.menu(nullptr,false);
    assert(h && GetMenuState(h,gameToggle,MF_BYCOMMAND)==UINT(-1));
    assert(GetMenuState(h,pods::togglePause,MF_BYCOMMAND)&MF_CHECKED);
    assert(GetMenuState(h,pods::changeHeadset,MF_BYCOMMAND)==UINT(-1));
    view.autoPause=false;
    assert(view.menu(h,false)==h && !(GetMenuState(h,pods::togglePause,MF_BYCOMMAND)&MF_CHECKED));
    assert(DestroyMenu(h));
    h=view.menu(nullptr,true);
    assert(GetMenuState(h,pods::changeHeadset,MF_BYCOMMAND)!=UINT(-1));
    assert(DestroyMenu(h));
    h=buildMenu(State{},0,nullptr,false,false,true);
    assert(GetMenuState(h,pods::changeHeadset,MF_BYCOMMAND)!=UINT(-1));
    assert(DestroyMenu(h));
    puts("PASS: AirPods Pro 2 BLE, side swap, charging, wear debounce, stale data and device menus");
}

void validateAAP() {
    BYTE data[11]{};
    assert(!pods::controlFrame(powerOff,data));
    assert(!pods::controlFrame(pods::noiseBase+5,data));
    for (const auto& item:pods::settings) {
        assert(!pods::controlFrame(item.base+item.low-1,data));
        assert(!pods::controlFrame(item.base+item.high+1,data));
        for (int value=item.low;value<=item.high;++value) {
            assert(pods::controlFrame(item.base+value,data));
            assert(data[6]==item.code && data[7]==value);
            assert(data[8]==(item.field==pods::toneVolume ? 0x50 : 0));
            int replies=0;
            pods::parseAAP(data,sizeof(data),[&](pods::Detail field,int result,bool){
                assert(field==item.field && result==value);
                ++replies;
            });
            assert(replies==1);
        }
    }
    airMenu::Display view;
    auto receive=[&](pods::Detail field, int value, bool power) {
        view.details.update(field,value,power,1000);
    };
    for(int i=1;i<=4;++i) {
        assert(pods::controlFrame(pods::noiseBase+i,data));
        assert(data[6]==0x0d && data[7]==i);
        pods::parseAAP(data,sizeof(data),receive);
        assert(view.details.mode==i);
    }
    assert(pods::controlFrame(pods::conversationBase+1,data) && data[6]==0x28);
    pods::parseAAP(data,7,receive);
    assert(!view.details.awareness);
    pods::parseAAP(data,sizeof(data),receive);
    assert(view.details.awareness==1);
    const BYTE packet[]{4,0,4,0,4,0,3, 2,1,95,2,1, 4,1,91,2,1, 8,1,17,1,1};
    pods::parseAAP(packet,sizeof(packet)-1,receive);
    assert(view.details.precise[0]==-1);
    pods::parseAAP(packet,sizeof(packet),receive);
    auto v=view.details.combine(pods::decode(0x8fa92b),2000);
    assert(v.left.level==91 && v.right.level==95 && v.box==17 && v.boxCharging);
    assert(view.details.combine(pods::decode(0x8fa92b),130000).level()==90);
    assert(view.details.primarySide==2 && !view.details.direct());
    const BYTE role[]{4,0,4,0,8,0,1,0,1,0};
    const BYTE wear[]{4,0,4,0,6,0,0,1};
    const BYTE moving[]{4,0,4,0,6,0,4,1};
    pods::parseAAP(role,sizeof(role),receive);
    pods::parseAAP(wear,sizeof(wear),receive);
    pods::parseAAP(moving,sizeof(moving),receive);
    pods::parseAAP(packet,sizeof(packet),receive);
    receive(pods::transport,pods::linked,false);
    assert(view.details.direct() && view.details.wornCount()==1);
    assert(view.details.primarySide==1 && view.values().worn()==1);
    assert(view.values().level()==91 && view.values().right.level==95);
    receive(pods::caseBattery,-1,false);
    assert(view.values().box==-1 && view.details.lastBox==17);
    receive(pods::singleANC,1,false);
    receive(pods::personalVolume,2,false);
    receive(pods::pressSpeed,0,false);
    receive(pods::holdTime,1,false);
    receive(pods::toneVolume,80,false);
    auto menu=view.menu(nullptr,false);
    assert(menu && (GetMenuState(menu,pods::toggleConversation,MF_BYCOMMAND)&MF_CHECKED));
    auto more=GetSubMenu(menu,8);
    assert(more && (GetMenuState(more,pods::toggleSingle,MF_BYCOMMAND)&MF_CHECKED));
    assert(!(GetMenuState(more,pods::togglePersonal,MF_BYCOMMAND)&MF_CHECKED));
    assert(GetMenuState(GetSubMenu(more,3),pods::pressBase,MF_BYCOMMAND)&MF_CHECKED);
    assert(GetMenuState(GetSubMenu(more,4),pods::holdBase+1,MF_BYCOMMAND)&MF_CHECKED);
    assert(GetMenuState(GetSubMenu(more,5),pods::toneBase+80,MF_BYCOMMAND)&MF_CHECKED);
    view.applying=true;
    assert(view.menu(menu,false)==menu && (GetMenuState(menu,pods::toggleConversation,MF_BYCOMMAND)&MF_DISABLED));
    view.applying=false;
    view.details.awareness=2;
    assert(view.menu(menu,false)==menu && !(GetMenuState(menu,pods::toggleConversation,MF_BYCOMMAND)&MF_CHECKED));
    assert(DestroyMenu(menu));
    receive(pods::lost,0,false);
    assert(!view.advanced() && !view.details.direct() && view.details.lastBox==-1);
    puts("PASS: optional AAP noise modes, conversation awareness, precise battery and fallback");
}

// 用独立的本地管道模拟 WPods 服务，不连接真实服务或向耳机发送命令。
void validateWPods() {
    wchar_t path[100];
    StringCchPrintfW(path,ARRAYSIZE(path),L"\\\\.\\pipe\\W820NB.Test.%lu.%llu",
                     GetCurrentProcessId(),GetTickCount64());
    constexpr BTH_ADDR address = 0x123456789abcULL;
    for (int scenario : {0,1,2,3,4}) {
        HANDLE server=CreateNamedPipeW(path,PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
                          PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,
                          1,4096,4096,1000,nullptr);
        assert(server!=INVALID_HANDLE_VALUE);
        if (!scenario) {
            assert(pods::openPipe(path,GetCurrentProcessId()+1)==INVALID_HANDLE_VALUE);
            assert(CloseHandle(server));
            continue;
        }
        auto client=pods::openPipe(path,GetCurrentProcessId());
        assert(client!=INVALID_HANDLE_VALUE);
        pods::Channel channel;
        assert(channel.attachPipe(client,address) && channel.status()==pods::connecting);
        airMenu::Display d;
        auto notify=[&](pods::Detail field,int v,bool power) {
            d.details.update(field,v,power,GetTickCount64());
        };
        auto expect=[&](std::initializer_list<BYTE> wanted) {
            DWORD n=0;
            BYTE bytes[64]{};
            assert(PeekNamedPipe(server,nullptr,0,nullptr,&n,nullptr) && n>=wanted.size());
            assert(ReadFile(server,bytes,sizeof(bytes),&n,nullptr) && n==wanted.size());
            assert(!memcmp(bytes,wanted.begin(),n));
        };
        auto deliver=[&](std::initializer_list<BYTE> frame) {
            DWORD sent=0;
            assert(WriteFile(server,frame.begin(),DWORD(frame.size()),&sent,nullptr) && sent==frame.size());
            assert(WaitForSingleObject(channel.event(),1200)==WAIT_OBJECT_0);
            return channel.receive(notify);
        };
        expect({'A','P',0xbc,0x9a,0x78,0x56,0x34,0x12,0,0});
        if (scenario==1) {
            assert(!deliver({2,170,0,0,0}) && channel.status()==pods::occupied);
        } else if (scenario==2) {
            assert(!deliver({2,0,0,0}));
        } else {
            assert(deliver({2,0,0,0,0}));
            expect({0,0,4,0,1,0,2,0,0,0,0,0,0,0,0,0});
            assert(deliver({3,0}) && channel.status()==pods::connecting);
            assert(deliver({0,0,0,4,0,1,0,2,0}));
            expect({4,0,4,0,0x4d,0,0xff,0,0,0,0,0,0,0});
            expect({4,0,4,0,15,0,255,255,255,255});
            assert(deliver({0,4,0,4,0,9,0,13,3,0,0,0}));
            assert(channel.status()==pods::linked && d.advanced() && d.details.mode==3);
            assert(deliver({0,4,0,4,0,4,0,2,4,1,82,2,1,2,1,85,5,1}));
            assert(d.values().left.level==82 && d.values().right.level==85 && d.values().right.charging);
            assert(!channel.change(powerOff));
            for (BYTE value : {2,4,1,3}) {
                assert(channel.change(pods::noiseBase+value));
                expect({4,0,4,0,9,0,13,value,0,0,0});
                assert(d.details.mode!=value);
                assert(deliver({0,4,0,4,0,9,0,13,value,0,0,0}) && d.details.mode==value);
            }
            assert(channel.change(pods::conversationBase+1));
            expect({4,0,4,0,9,0,0x28,1,0,0,0});
            assert(deliver({0,4,0,4,0,9,0,0x28,1,0,0,0}) && d.details.awareness==1);
            if (scenario==3) assert(!deliver({1,0,0,0,0}));
        }
        channel.close();
        assert(!channel.event());
        assert(CloseHandle(server));
    }
    puts("PASS: WPods client, verified peer, busy, handshake, media events, ANC, adaptive, battery and reconnect");
}

int main() {
    State state;
    state.battery=90; state.mode=2; state.ambient=6; state.game=0; state.eq=0;
    state.voice=10; state.minutes=0; state.buttons=6;
    StringCchCopyW(state.name,ARRAYSIZE(state.name),model);
    validatePackets(state);
    validateReplies();
    validateProfiles(state);
    validateAirPods();
    validateAAP();
    validateWPods();
    validateTrayArt();
    auto root=buildMenu(state,false);
    assert(inspectMenu(root,state)==45);
    assert(GetMenuState(root,toggleRestore,MF_BYCOMMAND)&MF_CHECKED);
    assert(GetMenuState(root,modeBase+2,MF_BYCOMMAND)&MF_CHECKED);
    assert(!(GetMenuState(root,gameToggle,MF_BYCOMMAND)&MF_CHECKED));
    // 蓝牙响应可能晚于右键，更新勾选时保留打开的菜单及子菜单。
    int rows=GetMenuItemCount(root);
    auto effectsMenu=GetSubMenu(root,8);
    assert(effectsMenu);
    autoRestore=false;
    assert(buildMenu(State{},false,root,false,true)==root);
    assert(!(GetMenuState(root,toggleRestore,MF_BYCOMMAND)&(MF_CHECKED|MF_DISABLED)));
    autoRestore=true;
    assert(GetMenuItemCount(root)==rows);
    assert(GetMenuState(root,gameToggle,MF_BYCOMMAND)&MF_DISABLED);
    assert(!(GetMenuState(root,refreshNow,MF_BYCOMMAND)&MF_DISABLED));
    assert(!(GetMenuState(root,exitProgram,MF_BYCOMMAND)&MF_DISABLED));
    assert(buildMenu(state,false,root,true)==root);
    assert(GetMenuState(root,modeBase+2,MF_BYCOMMAND)&MF_DISABLED);
    state.game=1; state.mode=3; state.eq=2;
    assert(buildMenu(state,false,root)==root);
    assert(GetSubMenu(root,8)==effectsMenu && GetMenuItemCount(root)==rows);
    assert(GetMenuState(effectsMenu,eqBase+2,MF_BYCOMMAND)&MF_CHECKED);
    assert(!(GetMenuState(root,modeBase+2,MF_BYCOMMAND)&MF_CHECKED));
    assert(GetMenuState(root,modeBase+3,MF_BYCOMMAND)&MF_CHECKED);
    assert(GetMenuState(root,gameToggle,MF_BYCOMMAND)&MF_CHECKED);
    assert(!(GetMenuState(root,gameToggle,MF_BYCOMMAND)&MF_DISABLED));
    DestroyMenu(root);
    auto self=GetCurrentProcess();
    HICON icon=makeIcon(90,16);
    DestroyIcon(icon);
    GdiFlush();
    DWORD gdi=GetGuiResources(self,GR_GDIOBJECTS), users=GetGuiResources(self,GR_USEROBJECTS);
    for(int i=0;i<500;++i) {
        auto popup=buildMenu(state,i%2);
        buildMenu(state,false,popup,true);
        buildMenu(state,false,popup);
        assert(popup && DestroyMenu(popup));
        airMenu::Display view;
        if (i%3) { view.details.mode=2; view.details.awareness=1; view.details.tone=80; }
        auto podMenu=view.menu(nullptr,i%2);
        assert(podMenu && view.menu(podMenu,i%2)==podMenu && DestroyMenu(podMenu));
        HICON test=makeIcon(i%102-1,16+i%3*4);
        assert(test && DestroyIcon(test));
    }
    GdiFlush();
    assert(gdi==GetGuiResources(self,GR_GDIOBJECTS));
    assert(users==GetGuiResources(self,GR_USEROBJECTS));
    puts("PASS: protocol, validation, 45 settings, disconnected menu, 500 menu/icon cycles");
}
