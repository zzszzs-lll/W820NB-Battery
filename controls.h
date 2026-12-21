// SPDX-License-Identifier: Apache-2.0
#pragma once

constexpr wchar_t modes[][8] = {L"", L"标准模式", L"主动降噪", L"环境声模式"};
constexpr wchar_t effects[][6] = {L"经典",L"流行",L"古典",L"摇滚"};

// 菜单打开期间只更新同一位置的标题、勾选和可用状态，不更换菜单句柄。
struct MenuRows {
    HMENU handle;
    int pos = 0;

    void item(UINT id, const wchar_t* text, bool checked = false, bool enabled = true, HMENU child = nullptr) {
        if (!handle) return;
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_STATE | MIIM_STRING;
        info.fState = (checked ? MFS_CHECKED : 0) | (enabled ? MFS_ENABLED : MFS_DISABLED);
        info.dwTypeData = const_cast<wchar_t*>(text);
        if (pos < GetMenuItemCount(handle)) {
            SetMenuItemInfoW(handle,pos,TRUE,&info);
        } else {
            info.fMask |= MIIM_ID;
            info.wID = id;
            if (child) {
                info.fMask |= MIIM_SUBMENU;
                info.hSubMenu = child;
            }
            InsertMenuItemW(handle,pos,TRUE,&info);
        }
        ++pos;
    }

    void separator() {
        if (pos++ >= GetMenuItemCount(handle)) AppendMenuW(handle,MF_SEPARATOR,0,nullptr);
    }

    MenuRows group(const wchar_t* title, bool enabled = true) {
        HMENU sub = GetSubMenu(handle,pos);
        if (!sub) sub = CreatePopupMenu();
        item(0,title,false,enabled,sub);
        return {sub};
    }
};

const wchar_t* warningText(int issue) {
    if (issue == saveFailed) return L"无法保存配置，请检查本机设置";
    if (issue == restoreFailed) return L"部分配置未恢复，请核对设置";
    return L"上次操作未确认，请核对状态";
}

HMENU buildMenu(const State& s, int warn, HMENU existing = nullptr,
                bool writing = false, bool reading = false, bool both = false) {
    MenuRows root{existing ? existing : CreatePopupMenu()};
    if (!root.handle) return nullptr;
    bool online = s.battery >= 0;
    bool ready = online && !writing;
    wchar_t caption[100];
    if (online) StringCchPrintfW(caption,ARRAYSIZE(caption),L"W820NB   ·   %d%%\t固件 %s",
                                  s.battery,s.firmware[0] ? s.firmware : L"—");
    else StringCchCopyW(caption,ARRAYSIZE(caption),reading ? L"W820NB   ·   正在连接…" :
                        s.address ? L"W820NB   ·   暂时无法读取" : L"W820NB   ·   耳机未连接");
    root.item(0,writing ? L"W820NB   ·   正在应用设置…" :
              warn ? warningText(warn) : caption,false,false);
    root.separator();
    for (int i : {2,1,3}) root.item(modeBase+i,modes[i],s.mode==i,ready && s.mode>=0);
    if (s.ambient >= 0) {
        StringCchPrintfW(caption,ARRAYSIZE(caption),s.ambient > 6 ?
                         L"环境声音量\t+%d" : L"环境声音量\t%d",s.ambient-6);
    } else StringCchCopyW(caption,ARRAYSIZE(caption),L"环境声音量");
    auto ambient = root.group(caption,ready && s.ambient>=0);
    ambient.item(0,L"调节后使用环境声模式",false,false);
    ambient.separator();
    for (int v = 3; v >= -3; --v) {
        StringCchPrintfW(caption,ARRAYSIZE(caption),v > 0 ? L"+%d" : L"%d",v);
        ambient.item(ambientBase+v+6,caption,s.ambient==v+6);
    }
    root.separator();
    root.item(gameToggle,L"游戏模式",s.game==1,ready && s.game>=0);
    StringCchPrintfW(caption,ARRAYSIZE(caption),L"音效\t%s", s.eq>=0 ? effects[s.eq] : L"—");
    auto eq = root.group(caption,ready && s.eq>=0);
    for (int i=0;i<4;++i) eq.item(eqBase+i,effects[i],s.eq==i);
    if (s.minutes > 0) StringCchPrintfW(caption,ARRAYSIZE(caption),L"定时关机\t剩余 %d 分钟",s.minutes);
    else StringCchCopyW(caption,ARRAYSIZE(caption),s.minutes == 0 ? L"定时关机\t关" : L"定时关机");
    auto timer = root.group(caption,ready && s.minutes>=0);
    timer.item(timerBase,L"取消定时",s.minutes==0);
    timer.separator();
    for (int mins : {5,15,30,60,90,120,180}) {
        StringCchPrintfW(caption,ARRAYSIZE(caption),L"%d 分钟后",mins);
        timer.item(timerBase+mins,caption,s.minutes==mins);
    }
    root.separator();
    auto more = root.group(L"更多设置",ready);
    StringCchPrintfW(caption,ARRAYSIZE(caption),L"提示音量\t%d",s.voice);
    auto voice = more.group(s.voice >= 0 ? caption : L"提示音量",s.voice>=0);
    for (int v=15;v>=0;--v) {
        StringCchPrintfW(caption,ARRAYSIZE(caption),L"%d",v);
        voice.item(voiceBase+v,caption,s.voice==v);
    }
    auto buttons = more.group(L"耳机按键循环模式",s.buttons>=0);
    buttons.item(buttonsBase+7,L"标准、降噪、环境声", s.buttons==7);
    buttons.item(buttonsBase+6,L"降噪、环境声", s.buttons==6);
    buttons.item(buttonsBase+5,L"标准、环境声", s.buttons==5);
    buttons.item(buttonsBase+3,L"标准、降噪", s.buttons==3);
    more.separator();
    more.item(changeName,L"修改蓝牙名称…",false,s.name[0]!=0);
    root.item(toggleRestore,L"自动恢复上次配置",autoRestore);
    root.item(refreshNow,online ? L"刷新电量" : L"重新读取电量");
    auto power = root.group(L"关闭耳机",ready);
    power.item(powerOff,L"确认关闭耳机");
    root.separator();
    if (both) root.item(pods::changeHeadset,L"查看 AirPods Pro 2");
    root.item(exitProgram,L"退出程序");
    return root.handle;
}

namespace airMenu {
using namespace pods;
struct Display {
    Tracker tracker;
    Details details;
    bool autoPause = true;
    Status status = listening;
    bool saveError = false;
    bool restore = true;
    bool applying = false;

    bool advanced() const { return details.mode || details.awareness; }
    Reading values() const { return details.combine(tracker.reading,GetTickCount64()); }

    const wchar_t* headline() const {
        if (saveError) return L"设置未保存";
        if (applying) return L"正在应用设置…";
        if (status == noPlayer) return L"播放器未响应";
        if (status == notConfirmed) return L"耳机未确认更改";
        if (details.link==occupied) return L"请退出 WPods 客户端";
        if (details.link==retrying) return L"等待 WPods 服务";
        if (details.link==connecting) return L"正在同步聆听模式…";
        if (!details.hasWear() && !tracker.last) {
            if (advanced()) return L"已连接";
            if (status == unavailable) return L"无法接收蓝牙广播";
            return L"等待电量广播…";
        }
        const auto r = values();
        if (r.worn()==3) return L"双耳佩戴";
        if (r.worn()==1) return L"左耳佩戴";
        if (r.worn()==2) return L"右耳佩戴";
        if (r.left.charging && r.right.charging) return L"双耳充电中";
        return r.level()>=0 ? L"未佩戴" : L"已连接";
    }

    void labels(wchar_t (&left)[32], wchar_t (&right)[32], wchar_t (&box)[32]) const {
        auto format = [](wchar_t* out, int value, bool charging) {
            if (value<0) StringCchCopyW(out,32,L"—");
            else StringCchPrintfW(out,32,L"%d%%%s",value,charging ? L"  充电中" : L"");
        };
        const auto r = values();
        format(left,r.left.level,r.left.charging);
        format(right,r.right.level,r.right.charging);
        if (r.box>=0) format(box,r.box,r.boxCharging);
        else if (details.lastBox>=0) StringCchPrintfW(box,32,L"上次 %d%%",details.lastBox);
        else if (tracker.lastBox>=0) StringCchPrintfW(box,32,L"上次 %d%%",tracker.lastBox);
        else StringCchCopyW(box,32,L"未上报");
    }

    void tip(wchar_t* text, size_t size) const {
        wchar_t left[32],right[32],box[32];
        labels(left,right,box);
        StringCchPrintfW(text,size,L"AirPods Pro 2  ·  %s\n左耳 %s    右耳 %s\n充电盒 %s",
                         headline(),left,right,box);
        if (details.mode) {
            StringCchCatW(text,size,L"    ");
            StringCchCatW(text,size,modeNames[details.mode]);
        }
    }

    static constexpr const wchar_t* modeNames[]{L"—",L"关闭",L"主动降噪",L"通透",L"自适应"};
    void settingsMenu(MenuRows more) const {
        more.item(toggleSingle,L"单耳降噪",details.single==1,details.single>0 && !applying);
        more.item(togglePersonal,L"个性化音量",details.personal==1,details.personal>0 && !applying);
        more.separator();
        wchar_t title[48];
        auto speed=more.group(L"按压速度",details.press>=0 && !applying);
        auto duration=more.group(L"按住时长",details.hold>=0 && !applying);
        constexpr const wchar_t* speeds[]{L"默认",L"较慢",L"最慢"};
        constexpr const wchar_t* times[]{L"默认",L"较短",L"最短"};
        for (int i=0;i<=2;++i) {
            speed.item(pressBase+i,speeds[i],details.press==i);
            duration.item(holdBase+i,times[i],details.hold==i);
        }
        StringCchPrintfW(title,ARRAYSIZE(title),L"提示音量\t%d%%",details.tone);
        auto tone=more.group(details.tone>=0 ? title : L"提示音量",details.tone>=0 && !applying);
        for (int v=100;v>=0;v-=10) {
            StringCchPrintfW(title,ARRAYSIZE(title),L"%d%%",v);
            tone.item(toneBase+v,title,details.tone==v);
        }
        more.separator();
        more.item(toggleAirRestore,L"自动恢复上次配置",restore,!applying);
    }

    HMENU menu(HMENU existing, bool both) const {
        MenuRows root{existing ? existing : CreatePopupMenu()};
        if (!root.handle) return nullptr;
        wchar_t left[32],right[32],box[32],caption[80];
        labels(left,right,box);
        StringCchPrintfW(caption,ARRAYSIZE(caption),L"AirPods Pro 2   ·   %s",headline());
        root.item(0,caption,false,false);
        root.separator();
        auto row = [&](const wchar_t* label,const wchar_t* text) {
            StringCchPrintfW(caption,ARRAYSIZE(caption),L"%s\t%s",label,text);
            root.item(0,caption,false,false);
        };
        row(L"左耳",left);
        row(L"右耳",right);
        row(L"充电盒",box);
        if (advanced()) {
            root.separator();
            StringCchPrintfW(caption,ARRAYSIZE(caption),L"聆听模式\t%s",modeNames[details.mode]);
            auto mode=root.group(caption,details.mode>0 && !applying);
            mode.item(noiseBase+2,L"主动降噪",details.mode==2);
            mode.item(noiseBase+3,L"通透",details.mode==3);
            mode.item(noiseBase+4,L"自适应",details.mode==4);
            mode.item(noiseBase+1,L"关闭",details.mode==1);
            root.item(toggleConversation,L"对话感知",details.awareness==1,details.awareness>0 && !applying);
            settingsMenu(root.group(L"更多设置"));
        }
        root.separator();
        root.item(playPause,L"播放 / 暂停");
        root.item(previous,L"上一首");
        root.item(next,L"下一首");
        root.separator();
        root.item(togglePause,L"摘下耳机时暂停",autoPause);
        root.item(refreshNow,details.link==occupied || details.link==retrying ? L"重新连接控制服务" : L"刷新电量");
        root.separator();
        if (both) root.item(changeHeadset,L"查看 W820NB");
        root.item(exitProgram,L"退出程序");
        return root.handle;
    }
};
} // namespace airMenu

INT_PTR CALLBACK nameProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        auto name = reinterpret_cast<wchar_t*>(lp);
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        SendDlgItemMessageW(dlg,101,EM_SETLIMITTEXT,maxName,0);
        SetDlgItemTextW(dlg,101,name);
        SendDlgItemMessageW(dlg,101,EM_SETSEL,0,-1);
        return TRUE;
    }
    if (msg == WM_CLOSE) { EndDialog(dlg,IDCANCEL); return TRUE; }
    if (msg != WM_COMMAND) return FALSE;
    if (LOWORD(wp)==IDCANCEL) { EndDialog(dlg,IDCANCEL); return TRUE; }
    if (LOWORD(wp)==103) { SetDlgItemTextW(dlg,101,model); return TRUE; }
    if (LOWORD(wp)==101 && HIWORD(wp)==EN_CHANGE) {
        wchar_t input[maxName+1];
        GetDlgItemTextW(dlg,101,input,ARRAYSIZE(input));
        BYTE bytes[maxName];
        bool valid = nameBytes(input,bytes) > 0;
        SetDlgItemTextW(dlg,102,valid ? L"更名后，部分设备需重新连接才能显示新名称。" :
                                        L"名称不能为空，最多 30 个 UTF-8 字节。");
        EnableWindow(GetDlgItem(dlg,IDOK),valid);
        return TRUE;
    }
    if (LOWORD(wp)==IDOK) {
        auto name = reinterpret_cast<wchar_t*>(GetWindowLongPtrW(dlg,DWLP_USER));
        GetDlgItemTextW(dlg,101,name,maxName+1);
        BYTE bytes[maxName];
        if (nameBytes(name,bytes)) EndDialog(dlg,IDOK);
        return TRUE;
    }
    return FALSE;
}
