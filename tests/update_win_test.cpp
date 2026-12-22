#include "../src/app_paths.h"
#include "../src/settings_store.h"
#include "../src/update_core.h"
#include "../src/update_win.h"
#include "../src/update_apply.h"
#include <winhttp.h>

namespace httpTest {
bool rejectTimeouts = false, rejectRedirectPolicy = false;
unsigned sends = 0;

BOOL WINAPI SetTimeouts(HINTERNET session, int resolve, int connect, int send, int receive) {
    if (rejectTimeouts) return FALSE;
    return WinHttpSetTimeouts(session, resolve, connect, send, receive);
}

BOOL WINAPI SetOption(HINTERNET request, DWORD option, LPVOID value, DWORD size) {
    if (rejectRedirectPolicy && option == WINHTTP_OPTION_REDIRECT_POLICY) return FALSE;
    return WinHttpSetOption(request, option, value, size);
}

BOOL WINAPI SendRequest(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR) {
    ++sends;
    SetLastError(ERROR_WINHTTP_CANNOT_CONNECT);
    return FALSE; // No network traffic, even if a configuration regression reaches this call.
}
}

// Like linux_hid_test.cpp, include the implementation to exercise private callbacks
// without adding test-only entry points to the distributed application.
#define WinHttpSetTimeouts httpTest::SetTimeouts
#define WinHttpSetOption httpTest::SetOption
#define WinHttpSendRequest httpTest::SendRequest
#include "../src/update_win.cpp"
#undef WinHttpSetTimeouts
#undef WinHttpSetOption
#undef WinHttpSendRequest
#include "../src/update_apply.cpp"
#include <shellapi.h>
#include <cassert>
#include <cstdio>

namespace {
void RemoveTree(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return;
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        WIN32_FIND_DATAW fd;
        HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &fd);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) RemoveTree(path + L"\\" + fd.cFileName);
            } while (FindNextFileW(find, &fd));
            FindClose(find);
        }
        RemoveDirectoryW(path.c_str());
    } else {
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(path.c_str());
    }
}

bool RunAndWait(const std::wstring& command, DWORD& exitCode) {
    wchar_t systemDir[MAX_PATH];
    assert(GetSystemDirectoryW(systemDir, ARRAYSIZE(systemDir)));
    std::wstring exe = std::wstring(systemDir) + L"\\cmd.exe";
    std::wstring args = L"cmd.exe /c " + command;
    STARTUPINFOW si{ sizeof(si) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, 30000);
    BOOL ok = GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok != FALSE;
}
}  // namespace

int main() {
    httpTest::rejectTimeouts = true;
    auto rejectedTimeouts = updates::FetchRelease();
    assert(!rejectedTimeouts.success && !rejectedTimeouts.metadataValid && httpTest::sends == 0);
    httpTest::rejectTimeouts = false;
    httpTest::rejectRedirectPolicy = true;
    auto rejectedRedirects = updates::FetchRelease();
    assert(!rejectedRedirects.success && !rejectedRedirects.metadataValid && httpTest::sends == 0);
    httpTest::rejectRedirectPolicy = false;
    auto offline = updates::FetchRelease();
    assert(!offline.success && !offline.metadataValid && httpTest::sends == 1);

    // A real Cancel/Escape after the worker finishes must still veto installation.
    updates::done = true;
    updates::cancelled = false;
    assert(updates::DownloadDialog(nullptr, TDN_BUTTON_CLICKED, IDCANCEL, 0, 0) == S_OK);
    assert(updates::cancelled);
    updates::done = false;
    updates::cancelled = false;
    assert(updates::DownloadDialog(nullptr, TDN_BUTTON_CLICKED, IDCANCEL, 0, 0) == S_FALSE);
    assert(updates::cancelled);
    updates::done = true;
    updates::cancelled = false;
    updates::DownloadDialogState dialogState;
    dialogState.automaticClose = true;
    assert(updates::DownloadDialog(nullptr, TDN_BUTTON_CLICKED, IDCANCEL, 0,
        reinterpret_cast<LONG_PTR>(&dialogState)) == S_OK);
    assert(!updates::cancelled); // Only the timer's automatic close may continue to installation.
    dialogState.automaticClose = false;
    assert(updates::DownloadDialog(nullptr, TDN_BUTTON_CLICKED, IDCANCEL, 0,
        reinterpret_cast<LONG_PTR>(&dialogState)) == S_OK);
    assert(updates::cancelled);
    updates::done = false;
    updates::cancelled = false;
    assert(!updates::Busy());
    updates::dialogOpen = true;
    assert(updates::Busy());
    updates::dialogOpen = false;
    assert(updates::DialogOwner(nullptr) == nullptr);

    // The test executable carries the generated version resource (build/app_res.o).
    const updates::Version built = { WB_VERSION_MAJOR, WB_VERSION_MINOR, WB_VERSION_PATCH };
    assert(updates::InstalledVersion(updates::ExecutablePath(), built));
    auto different = built;
    different.patch = built.patch == 65535 ? 0 : built.patch + 1;
    assert(!updates::InstalledVersion(updates::ExecutablePath(), different));
    assert(!updates::InstalledVersion(L"Z:\\does-not-exist\\BatteryHub.exe", built));

    updates::CheckSchedule p;
    const std::uint64_t now = 1000000;
    assert(p.Due(now) && p.ManualAllowed(now));
    p.Finished(now, true);
    assert(!p.Due(now + 30) && !p.Due(now + 86399));
    assert(p.Due(now + 86400));
    assert(!p.ManualAllowed(now + 59) && p.ManualAllowed(now + 60));
    updates::CheckSchedule restarted = p;
    assert(!restarted.Due(now + 100));
    p.Finished(now, false);
    assert(!p.Due(now + 3599) && p.Due(now + 3600));
    p.Finished(now, false, now + 7200);
    assert(!p.ManualAllowed(now + 7000) && p.ManualAllowed(now + 7200));
    assert(!p.Due(now + 7199) && p.Due(now + 7200));
    assert(p.Due(now - 86401) && p.ManualAllowed(now - 86401));

    wchar_t temporary[MAX_PATH], file[MAX_PATH];
    assert(GetTempPathW(ARRAYSIZE(temporary), temporary));
    assert(GetTempFileNameW(temporary, L"wbu", 0, file));
    HANDLE handle = CreateFileW(file, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(handle != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    assert(WriteFile(handle, "abc", 3, &written, nullptr) && written == 3);
    CloseHandle(handle);
    const std::string correct = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    assert(updates::VerifyFile(file, correct, 3));
    assert(!updates::VerifyFile(file, correct, 2));
    assert(!updates::VerifyFile(file, std::string(64, '0'), 3));
    assert(!updates::VerifyFile(file, "", 3));
    assert(!updates::VerifyFile(file, correct, updates::MaxDownloadBytes + 1));
    handle = CreateFileW(file, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(handle != INVALID_HANDLE_VALUE && WriteFile(handle, "xyz", 3, &written, nullptr));
    CloseHandle(handle);
    assert(!updates::VerifyFile(file, correct, 3));
    assert(DeleteFileW(file));
    assert(!updates::VerifyFile(file, correct, 3));

    for (const auto* argument : { L"", L"simple", L"C:\\Program Files\\BatteryHub\\", L"spaces and \"quotes\"",
                                  L"C:\\Unicode-\u00e7\\file.exe", L"slashes\\\\\"before quote\\" }) {
        std::wstring command = L"test.exe " + updates::QuoteArgument(argument);
        int count = 0;
        wchar_t** parsed = CommandLineToArgvW(command.c_str(), &count);
        assert(parsed && count == 2 && std::wstring(parsed[1]) == argument);
        LocalFree(parsed);
    }

    wchar_t exe[] = L"test.exe", mode[] = L"--apply-update";
    wchar_t* normal[] = { exe };
    wchar_t* invalid[] = { exe, mode };
    assert(updates::RunApplyMode(1, normal) == -1);
    assert(updates::RunApplyMode(2, invalid) == 1);
    wchar_t stage[] = L"C:\\stage", app[] = L"C:\\app";
    wchar_t* incomplete[] = { exe, mode, stage, app };
    assert(updates::RunApplyMode(4, incomplete) == 1);

    // ApplyExited reports only failures, never a clean helper exit.
    DWORD code = 0;
    assert(RunAndWait(L"exit 0", code) && code == 0);
    HANDLE clean = nullptr;
    {
        wchar_t systemDir[MAX_PATH];
        assert(GetSystemDirectoryW(systemDir, ARRAYSIZE(systemDir)));
        std::wstring cmd = std::wstring(systemDir) + L"\\cmd.exe";
        std::wstring args = L"cmd.exe /c exit 0";
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        assert(CreateProcessW(cmd.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));
        WaitForSingleObject(pi.hProcess, 30000);
        clean = pi.hProcess;
        CloseHandle(pi.hThread);
    }
    assert(updates::ApplyExited(clean, L"stage") == nullptr);
    CloseHandle(clean);
    HANDLE failed = nullptr;
    {
        wchar_t systemDir[MAX_PATH];
        assert(GetSystemDirectoryW(systemDir, ARRAYSIZE(systemDir)));
        std::wstring cmd = std::wstring(systemDir) + L"\\cmd.exe";
        std::wstring args = L"cmd.exe /c exit 1";
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        assert(CreateProcessW(cmd.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));
        WaitForSingleObject(pi.hProcess, 30000);
        failed = pi.hProcess;
        CloseHandle(pi.hThread);
    }
    assert(updates::ApplyExited(failed, L"stage") != nullptr);
    CloseHandle(failed);

    // All app state, including update downloads, lives in <exe dir>\data.
    std::wstring root = updates::DownloadRoot();
    assert(!root.empty());
    assert(root == apppaths::DataDir() + L"\\updates");
    DWORD attrs = GetFileAttributesW(root.c_str());
    assert(attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY));
    std::wstring fresh = updates::NewDownloadDirectory();
    assert(fresh.size() == root.size() + 33 && fresh.compare(0, root.size() + 1, root + L"\\") == 0);
    DWORD freshAttrs = GetFileAttributesW(fresh.c_str());
    assert(freshAttrs != INVALID_FILE_ATTRIBUTES && (freshAttrs & FILE_ATTRIBUTE_DIRECTORY));
    updates::CleanOldDownloads();
    assert(GetFileAttributesW(fresh.c_str()) != INVALID_FILE_ATTRIBUTES);  // fresh download is kept

    // Settings-based update cache round-trip (data\settings.ini, not the registry).
    settings::Init(apppaths::DataDir());
    updates::known = {};
    updates::known.version = { 9, 8, 7 };
    updates::known.tag = "batteryhub-v9.8.7";
    updates::SaveKnown();
    wchar_t cached[64]{};
    DWORD cachedSize = sizeof(cached);
    assert(settings::GetValue(updates::Cache, L"AvailableVersion", RRF_RT_REG_SZ, nullptr, cached, &cachedSize) == ERROR_SUCCESS);
    assert(std::wstring(cached) == L"batteryhub-v9.8.7");
    updates::known = {};
    settings::Init(apppaths::DataDir());
    updates::Initialize();
    if (appversion::official) {
        assert(updates::known.tag == "batteryhub-v9.8.7");
        assert(updates::known.page == std::string("https://github.com/") + updates::Repository + "/releases/tag/batteryhub-v9.8.7");
    } else {
        // Development builds never offer an update or read the cached release.
        assert(updates::known.tag.empty());
    }
    settings::DeleteKeyValue(updates::Cache, L"AvailableVersion");
    updates::known = {};
    updates::Initialize();
    assert(updates::known.tag.empty());
    settings::DeleteKeyValue(updates::Settings, L"AutoCheckUpdates");

    // Clean up test data so repeated runs start from the same state.
    RemoveTree(apppaths::DataPath(L"updates"));
    DeleteFileW((apppaths::DataDir() + L"\\settings.ini").c_str());
    RemoveDirectoryW(apppaths::DataDir().c_str());
    std::puts("Update Windows tests passed (HTTP guards, cancel race, versions, schedule, SHA-256, arguments, data folder).");
}