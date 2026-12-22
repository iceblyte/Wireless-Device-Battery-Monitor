#include "autostart.h"

#include "app_paths.h"
#include "update_core.h"

#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>

#include <vector>

namespace autostart {
namespace {

std::wstring ExePath() {
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buffer.data(), (DWORD)buffer.size());
        if (n == 0) return {};
        if (n < buffer.size() - 1) return std::wstring(buffer.data(), n);
        if (buffer.size() >= 32768) return {};
        buffer.resize(buffer.size() * 2);
    }
}

// Scoop's `current` junction stays valid across updates, so prefer it over the
// versioned folder the process happens to run from.
std::wstring StableTarget(const std::wstring& exe) {
    if (exe.empty() || !updates::ScoopInstall(exe)) return exe;
    size_t slash = exe.find_last_of(L'\\');
    if (slash == std::wstring::npos) return exe;
    std::wstring versionDir = exe.substr(0, slash);  // ...\apps\batteryhub\<version or current>
    size_t slash2 = versionDir.find_last_of(L'\\');
    if (slash2 == std::wstring::npos) return exe;
    std::wstring appDir = versionDir.substr(0, slash2);  // ...\apps\batteryhub
    return appDir + L"\\current\\" + exe.substr(slash + 1);
}

std::wstring TrimQuotes(std::wstring text) {
    while (text.size() >= 2 && text.front() == L'"' && text.back() == L'"') text = text.substr(1, text.size() - 2);
    return text;
}

std::wstring ShortcutTarget(const std::wstring& link) {
    IShellLinkW* shellLink = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void**>(&shellLink)))) {
        return {};
    }
    std::wstring result;
    IPersistFile* file = nullptr;
    if (SUCCEEDED(shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file)))) {
        if (SUCCEEDED(file->Load(link.c_str(), STGM_READ))) {
            wchar_t path[MAX_PATH * 2] = {};
            if (SUCCEEDED(shellLink->GetPath(path, ARRAYSIZE(path), nullptr, SLGP_RAWPATH))) result = TrimQuotes(path);
        }
        file->Release();
    }
    shellLink->Release();
    return result;
}

bool WriteShortcut(const std::wstring& link, const std::wstring& target) {
    IShellLinkW* shellLink = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void**>(&shellLink)))) {
        return false;
    }
    bool ok = false;
    shellLink->SetPath(target.c_str());
    size_t slash = target.find_last_of(L'\\');
    if (slash != std::wstring::npos) shellLink->SetWorkingDirectory(target.substr(0, slash).c_str());
    shellLink->SetDescription(L"BatteryHub");
    shellLink->SetIconLocation(target.c_str(), 0);
    IPersistFile* file = nullptr;
    if (SUCCEEDED(shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file)))) {
        ok = SUCCEEDED(file->Save(link.c_str(), TRUE));
        file->Release();
    }
    shellLink->Release();
    return ok;
}

}  // namespace

std::wstring TargetPath() { return StableTarget(ExePath()); }

bool Enabled() {
    std::wstring link = apppaths::StartupShortcut();
    if (link.empty() || GetFileAttributesW(link.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const std::wstring target = ShortcutTarget(link);
    if (SUCCEEDED(init)) CoUninitialize();
    if (target.empty()) return false;
    // Either path of the Scoop layout launches this installation.
    return _wcsicmp(target.c_str(), ExePath().c_str()) == 0 || _wcsicmp(target.c_str(), TargetPath().c_str()) == 0;
}

bool SetEnabled(bool on) {
    std::wstring link = apppaths::StartupShortcut();
    if (link.empty()) return false;
    if (!on) {
        if (DeleteFileW(link.c_str())) return true;
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    const std::wstring target = TargetPath();
    if (target.empty()) return false;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool ok = WriteShortcut(link, target);
    if (SUCCEEDED(init)) CoUninitialize();
    return ok;
}

}  // namespace autostart