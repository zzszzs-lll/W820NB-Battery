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
                bool writing = false, bool reading = false) {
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
    root.item(exitProgram,L"退出程序");
    return root.handle;
}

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
