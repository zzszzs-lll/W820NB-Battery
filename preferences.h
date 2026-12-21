// SPDX-License-Identifier: Apache-2.0
#pragma once

std::atomic_bool autoRestore{true};

bool restoreEnabled(const wchar_t* key = settingsKey) {
    DWORD value = 0, size = sizeof(value);
    LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,key,L"AutoRestore",RRF_RT_REG_DWORD,
                                  nullptr,&value,&size);
    return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND ||
           (status == ERROR_SUCCESS && value == 1);
}

bool setRestoreEnabled(bool enable, const wchar_t* key = settingsKey) {
    DWORD value = enable;
    return RegSetKeyValueW(HKEY_CURRENT_USER,key,L"AutoRestore",REG_DWORD,
                           &value,sizeof(value)) == ERROR_SUCCESS;
}

bool validButtons(int value) {
    return value == 3 || value == 5 || value == 6 || value == 7;
}

bool validPreferences(const Preferences& p) {
    auto valid = [](int v, int lo, int hi) { return v == -1 || (v >= lo && v <= hi); };
    return valid(p.mode,1,3) && valid(p.ambient,3,9) && valid(p.game,0,1) &&
           valid(p.eq,0,3) && valid(p.voice,0,15) && (p.buttons == -1 || validButtons(p.buttons));
}

// 只写入已读到且确实不同的偏好。调用方复用刚读取状态的蓝牙连接。
template<class Apply>
bool restorePreferences(const State& s, const Preferences& p, Apply apply) {
    if (!s.address || s.battery < 0 || !validPreferences(p)) return false;
    bool ok = true;
    auto restore = [&](int actual, int wanted, int choice) {
        if (wanted < 0 || actual == wanted) return;
        if (actual < 0 || !apply(choice)) ok = false;
    };
    // 调环境声音量会同时开启环境声。标准/降噪模式下推迟到用户切换时再调。
    if (p.mode == 3 && p.ambient >= 0 && s.mode >= 0 && s.ambient >= 0) {
        if ((s.mode != 3 || s.ambient != p.ambient) && !apply(ambientBase+p.ambient)) ok = false;
    } else {
        restore(s.mode,p.mode,modeBase+p.mode);
        if (p.mode == 3 && p.ambient >= 0 && s.ambient < 0) ok = false;
    }
    restore(s.eq,p.eq,eqBase+p.eq);
    restore(s.voice,p.voice,voiceBase+p.voice);
    restore(s.buttons,p.buttons,buttonsBase+p.buttons);
    restore(s.game,p.game,gameToggle);
    return ok;
}

// 仅由串行蓝牙工作线程访问。按设备隔离，地址只用于本机当前用户的注册表值名。
struct Profile {
    BTH_ADDR address = 0;
    Preferences saved, seen;
    wchar_t value[40]{};
    bool dirty = false;

    bool load(BTH_ADDR device, const wchar_t* key = settingsKey) {
        *this = {};
        if (!device) return false;
        StringCchPrintfW(value,ARRAYSIZE(value),L"Profile1-%012llX",device);
        Preferences data;
        DWORD bytes = sizeof(data);
        LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,key,value,RRF_RT_REG_BINARY,
                                      nullptr,&data,&bytes);
        // 格式损坏时从耳机重新建立基准，绝不把不合法的值发给设备。
        if (status == ERROR_SUCCESS) {
            if (bytes == sizeof(data) && validPreferences(data)) saved = data;
        } else if (status != ERROR_FILE_NOT_FOUND && status != ERROR_PATH_NOT_FOUND &&
                   status != ERROR_MORE_DATA && status != ERROR_UNSUPPORTED_TYPE)
            return false;
        address = device;
        return true;
    }

    bool remember(const State& s, int choice = 0, const wchar_t* key = settingsKey) {
        if (!address || s.address != address || s.battery < 0) return false;
        // 未知项不覆盖有效值。恢复失败时保留目标，直到读到变化或用户主动重选。
        auto observe = [&](int& target, int& last, int actual, bool selected) {
            if (actual < 0) return;
            if (target != actual && (target < 0 || selected || !autoRestore ||
                                     (last >= 0 && last != actual))) {
                target = actual;
                dirty = true;
            }
            last = actual;
        };
        bool ambient = choice >= ambientBase+3 && choice <= ambientBase+9;
        observe(saved.mode,seen.mode,s.mode,choice == modeBase+s.mode || ambient);
        if (s.mode == 3 || saved.ambient < 0 || !autoRestore)
            observe(saved.ambient,seen.ambient,s.ambient,ambient);
        observe(saved.game,seen.game,s.game,choice == gameToggle);
        observe(saved.eq,seen.eq,s.eq,choice == eqBase+s.eq);
        observe(saved.voice,seen.voice,s.voice,choice == voiceBase+s.voice);
        if (validButtons(s.buttons))
            observe(saved.buttons,seen.buttons,s.buttons,choice == buttonsBase+s.buttons);
        if (dirty) {
            if (!validPreferences(saved) ||
                RegSetKeyValueW(HKEY_CURRENT_USER,key,value,REG_BINARY,
                                &saved,sizeof(saved)) != ERROR_SUCCESS) return false;
            dirty = false;
        }
        return true;
    }

    template<class Apply>
    int synchronize(const State& s, Apply apply, const wchar_t* key = settingsKey) {
        if (s.address != address) *this = {};
        // 暂时读不到电量并不表示发生了断线重连。
        if (!s.address || s.battery < 0) return 0;
        bool first = !address;
        if (first && !load(s.address,key)) return saveFailed;
        bool ok = !first || !autoRestore || restorePreferences(s,saved,apply);
        if (!remember(s,0,key)) return saveFailed;
        return ok ? 0 : restoreFailed;
    }

    int menuChoice(const State& s, int choice) const {
        if (autoRestore && choice == modeBase+3 && address == s.address &&
            s.ambient >= 0 && saved.ambient >= 0 && s.ambient != saved.ambient)
            return ambientBase+saved.ambient;
        return choice;
    }
};

// AirPods 仅保存已确认的控制项，不记电量、佩戴状态和播放操作。
struct AirProfile {
    struct Data {
        pods::Settings wanted;
        DWORD enabled=1;
    } data;
    pods::Settings seen;
    wchar_t name[48]{};
    unsigned queued=0;
    bool dirty=false;

    void load(BTH_ADDR addr, const wchar_t* key=settingsKey) {
        *this={};
        if (!addr) return;
        StringCchPrintfW(name,ARRAYSIZE(name),L"AirPods1-%012llX",addr);
        Data stored;
        DWORD size=sizeof(stored);
        if (RegGetValueW(HKEY_CURRENT_USER,key,name,RRF_RT_REG_BINARY,nullptr,&stored,&size)!=ERROR_SUCCESS ||
            size!=sizeof(stored) || stored.enabled>1) return;
        for (const auto& s:pods::settings) {
            int value=stored.wanted.*s.member;
            if (!s.valid(value) && value!=data.wanted.*s.member) return;
        }
        data=stored;
    }
    bool flush(const wchar_t* key=settingsKey) {
        if (!dirty) return true;
        if (!name[0] || RegSetKeyValueW(HKEY_CURRENT_USER,key,name,REG_BINARY,
                                        &data,sizeof(data))!=ERROR_SUCCESS) return false;
        dirty=false;
        return true;
    }
    void observe(const pods::Setting& s,int value,bool confirmed) {
        if (!name[0] || !s.valid(value)) return;
        int& last=seen.*s.member;
        int& target=data.wanted.*s.member;
        unsigned bit=1u<<s.field;
        if (!confirmed && data.enabled && !s.valid(last) && s.valid(target) && target!=value) {
            queued|=bit;
        } else if (confirmed || !data.enabled || last!=value) {
            queued&=~bit;
            if (target!=value) { target=value; dirty=true; }
        }
        last=value;
    }
    void toggle() {
        data.enabled=!data.enabled;
        queued=0;
        dirty=true;
        // 关闭恢复时保留当前连接实际读到的设置。
        if (!data.enabled) for (const auto& s:pods::settings)
            if (s.valid(seen.*s.member)) data.wanted.*s.member=seen.*s.member;
    }
    int next(const pods::Settings& live) {
        if (!data.enabled) return 0;
        for (const auto& s:pods::settings) {
            unsigned bit=1u<<s.field;
            if (!(queued&bit)) continue;
            queued&=~bit;
            int value=data.wanted.*s.member;
            if (s.valid(value) && s.valid(live.*s.member) && value!=live.*s.member)
                return s.base+value;
        }
        return 0;
    }
};
