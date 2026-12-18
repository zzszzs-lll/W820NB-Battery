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
        if(id<=0 || id==refreshNow || id==exitProgram)continue;
        Request req;
        assert(makeRequest(id,s,L"test",req));
        ++count;
    }
    return count;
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

int main() {
    State state;
    state.battery=90; state.mode=2; state.ambient=6; state.game=0; state.eq=0;
    state.voice=10; state.minutes=0; state.buttons=6;
    StringCchCopyW(state.name,ARRAYSIZE(state.name),model);
    validatePackets(state);
    validateReplies();
    validateTrayArt();
    auto root=buildMenu(state,false);
    assert(inspectMenu(root,state)==45);
    assert(GetMenuState(root,modeBase+2,MF_BYCOMMAND)&MF_CHECKED);
    assert(!(GetMenuState(root,gameToggle,MF_BYCOMMAND)&MF_CHECKED));
    // 蓝牙响应可能晚于右键，更新勾选时保留打开的菜单及子菜单。
    int rows=GetMenuItemCount(root);
    auto effectsMenu=GetSubMenu(root,8);
    assert(effectsMenu);
    assert(buildMenu(State{},false,root,false,true)==root);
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
        HICON test=makeIcon(i%102-1,16+i%3*4);
        assert(test && DestroyIcon(test));
    }
    GdiFlush();
    assert(gdi==GetGuiResources(self,GR_GDIOBJECTS));
    assert(users==GetGuiResources(self,GR_USEROBJECTS));
    puts("PASS: protocol, validation, 45 settings, disconnected menu, 500 menu/icon cycles");
}
