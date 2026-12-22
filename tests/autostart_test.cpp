#include "../src/autostart.h"
#include "../src/app_paths.h"
#include <windows.h>
#include <shobjidl.h>
#include <cassert>
#include <cstdio>
#include <string>

namespace {
void RemoveTree(const std::wstring& path) {
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) {
                std::wstring child = path + L"\\" + fd.cFileName;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(child);
                else DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    RemoveDirectoryW(path.c_str());
}

std::wstring ReadLinkTarget(const std::wstring& link) {
    IShellLinkW* shellLink = nullptr;
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    assert(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                      reinterpret_cast<void**>(&shellLink))));
    IPersistFile* file = nullptr;
    assert(SUCCEEDED(shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file))));
    assert(SUCCEEDED(file->Load(link.c_str(), STGM_READ)));
    wchar_t target[MAX_PATH * 2]{};
    assert(SUCCEEDED(shellLink->GetPath(target, ARRAYSIZE(target), nullptr, 0)));
    file->Release();
    shellLink->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    return target;
}
}  // namespace

int main() {
    wchar_t previous[MAX_PATH]{};
    DWORD prevLen = GetEnvironmentVariableW(L"APPDATA", previous, ARRAYSIZE(previous));
    wchar_t temp[MAX_PATH]{};
    assert(GetTempPathW(ARRAYSIZE(temp), temp));
    std::wstring sandbox = std::wstring(temp) + L"batteryhub-autostart-test-" + std::to_wstring(GetCurrentProcessId());
    std::wstring startup = sandbox + L"\\Microsoft\\Windows\\Start Menu\\Programs\\Startup";
    std::wstring parent = sandbox + L"\\Microsoft\\Windows\\Start Menu\\Programs";
    std::wstring ms = sandbox + L"\\Microsoft";
    std::wstring windows = sandbox + L"\\Microsoft\\Windows";
    std::wstring startMenu = sandbox + L"\\Microsoft\\Windows\\Start Menu";
    assert(CreateDirectoryW(sandbox.c_str(), nullptr));
    assert(CreateDirectoryW(ms.c_str(), nullptr));
    assert(CreateDirectoryW(windows.c_str(), nullptr));
    assert(CreateDirectoryW(startMenu.c_str(), nullptr));
    assert(CreateDirectoryW(parent.c_str(), nullptr));
    assert(CreateDirectoryW(startup.c_str(), nullptr));
    SetEnvironmentVariableW(L"APPDATA", sandbox.c_str());

    const std::wstring link = apppaths::StartupShortcut();
    assert(link == startup + L"\\BatteryHub.lnk");
    // Nothing exists yet; toggling off is a no-op success.
    assert(!autostart::Enabled());
    assert(autostart::SetEnabled(false));

    // Turn on: a .lnk in the Startup folder (not a Run registry value).
    assert(autostart::SetEnabled(true));
    assert(GetFileAttributesW(link.c_str()) != INVALID_FILE_ATTRIBUTES);
    assert(autostart::Enabled());
    wchar_t exe[MAX_PATH]{};
    assert(GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe)));
    std::wstring expected = exe;
    const std::wstring scoopMarker = L"\\scoop\\apps\\batteryhub\\";
    std::wstring exeText = exe;
    if (exeText.find(scoopMarker) != std::wstring::npos) {
        // Scoop layout: the shortcut targets the stable `current` junction, not the versioned folder.
        size_t slash = exeText.find_last_of(L'\\');
        std::wstring versionDir = exeText.substr(0, slash);
        size_t slash2 = versionDir.find_last_of(L'\\');
        expected = versionDir.substr(0, slash2) + L"\\current\\" + exeText.substr(slash + 1);
    }
    assert(ReadLinkTarget(link) == expected);
    assert(autostart::TargetPath() == expected);

    // Turn off: the shortcut is removed.
    assert(autostart::SetEnabled(false));
    assert(GetFileAttributesW(link.c_str()) == INVALID_FILE_ATTRIBUTES);
    assert(!autostart::Enabled());

    if (prevLen) SetEnvironmentVariableW(L"APPDATA", previous);
    else SetEnvironmentVariableW(L"APPDATA", nullptr);
    RemoveTree(sandbox);
    std::puts("Autostart tests passed (Startup folder shortcut create/query/remove, no Run key).");
}