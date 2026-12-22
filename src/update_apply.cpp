#include "app_paths.h"
#include "settings_store.h"
#include "update_apply.h"
#include "update_win.h"
#include "i18n.h"
#include <shellapi.h>
#include <objbase.h>
#include <vector>

namespace updates {
std::wstring QuoteArgument(const std::wstring& argument) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : argument) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'\"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    out += L'\"';
    return out;
}

namespace {
void LogLineIn(const std::wstring& dataDir, const char* text) {
    if (dataDir.empty()) return;
    CreateDirectoryW(dataDir.c_str(), nullptr);
    HANDLE log = CreateFileW((dataDir + L"\\update.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME time;
    GetSystemTime(&time);
    char line[200];
    int length = wsprintfA(line, "%04u-%02u-%02u %02u:%02u:%02u UTC %s\r\n",
        time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond, text);
    DWORD written;
    WriteFile(log, line, length, &written, nullptr);
    CloseHandle(log);
}

void LogLine(const char* text) { LogLineIn(apppaths::DataDir(), text); }

bool Launch(const std::wstring& executable, const std::wstring& arguments, HANDLE* process) {
    if (process) *process = nullptr;
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(com) && com != RPC_E_CHANGED_MODE) return false;
    SHELLEXECUTEINFOW info{ sizeof(info) };
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpVerb = L"open";
    info.lpFile = executable.c_str();
    info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
    info.nShow = SW_SHOWNORMAL;
    bool launched = ShellExecuteExW(&info) != FALSE;
    DWORD error = launched ? ERROR_SUCCESS : GetLastError();
    if (launched && process && !info.hProcess) {
        launched = false;
        error = ERROR_INVALID_HANDLE;
    }
    if (launched && process) *process = info.hProcess;
    else if (info.hProcess) CloseHandle(info.hProcess);
    if (SUCCEEDED(com)) CoUninitialize();
    SetLastError(error);
    return launched;
}

bool InstalledVersion(const std::wstring& exe, const Version& expected) {
    DWORD ignored = 0, bytes = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
    if (!bytes || bytes > 1024 * 1024) return false;
    std::vector<unsigned char> data(bytes);
    if (!GetFileVersionInfoW(exe.c_str(), 0, bytes, data.data())) return false;
    VS_FIXEDFILEINFO* info = nullptr;
    UINT size = 0;
    return VerQueryValueW(data.data(), L"\\", (void**)&info, &size) && size >= sizeof(*info) &&
        HIWORD(info->dwFileVersionMS) == expected.major && LOWORD(info->dwFileVersionMS) == expected.minor &&
        HIWORD(info->dwFileVersionLS) == expected.patch;
}

std::wstring ParentDirectory(const std::wstring& path) {
    size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

bool IsHexFolderName(const std::wstring& name) {
    if (name.size() != 32) return false;
    for (wchar_t c : name)
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'))) return false;
    return true;
}

void DeleteTree(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return;
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
            RemoveDirectoryW(path.c_str());
            return;
        }
        WIN32_FIND_DATAW fd;
        HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &fd);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) DeleteTree(path + L"\\" + fd.cFileName);
            } while (FindNextFileW(find, &fd));
            FindClose(find);
        }
        RemoveDirectoryW(path.c_str());
    } else {
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(path.c_str());
    }
}

// Removes this app's 32-hex download folders under data\updates once they are over a day old.
void CleanOldDownloadsImpl() {
    std::wstring root = DownloadRoot();
    if (root.empty()) return;
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW((root + L"\\*").c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring name(entry.cFileName);
        if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            !IsHexFolderName(name)) continue;
        ULARGE_INTEGER written;
        written.LowPart = entry.ftLastWriteTime.dwLowDateTime;
        written.HighPart = entry.ftLastWriteTime.dwHighDateTime;
        auto seconds = written.QuadPart / 10000000 - 11644473600ULL;
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        ULARGE_INTEGER current;
        current.LowPart = ft.dwLowDateTime;
        current.HighPart = ft.dwHighDateTime;
        auto nowSeconds = current.QuadPart / 10000000 - 11644473600ULL;
        if (seconds > nowSeconds || nowSeconds - seconds < 86400) continue;
        DeleteTree(root + L"\\" + name);
    } while (FindNextFileW(search, &entry));
    FindClose(search);
}
}  // namespace

void CleanOldDownloads() { CleanOldDownloadsImpl(); }

bool StartApply(HWND owner, const std::wstring& stageDir, const ReleaseInfo& release, HANDLE* process) {
    if (process) *process = nullptr;
    const std::wstring exe = ExecutablePath();
    const std::wstring appDir = ParentDirectory(exe);
    const std::wstring stagedExe = stageDir + L"\\BatteryHub.exe";
    // Scoop owns its app folder: never overwrite it from inside the app (`scoop update` handles it).
    if (ScoopInstall(exe) || appDir.empty() || !release.CanInstall() || !InstalledVersion(stagedExe, release.version)) {
        MessageBoxW(owner, T(L"The update could not be verified. Please use the release page to download it manually."),
            T(L"BatteryHub update"), MB_OK | MB_ICONINFORMATION);
        return false;
    }
    std::wstring arguments = L"--apply-update " + QuoteArgument(stageDir) + L" " + QuoteArgument(appDir) + L" " +
        std::to_wstring(GetCurrentProcessId());
    if (!Launch(stagedExe, arguments, process)) {
        MessageBoxW(owner, T(L"The update was cancelled or could not start. Your current version was kept."),
            T(L"BatteryHub update"), MB_OK | MB_ICONINFORMATION);
        return false;
    }
    LogLine("apply helper started");
    if (owner) PostMessageW(owner, WM_CLOSE, 0, 0);  // the helper waits for this process before copying files
    return true;
}

const wchar_t* ApplyExited(HANDLE process, const std::wstring& stageDir) {
    (void)stageDir;
    DWORD code = 1;
    if (!GetExitCodeProcess(process, &code)) code = 1;
    char text[96];
    wsprintfA(text, "apply helper exit=%lu while BatteryHub was still running", code);
    LogLine(text);
    if (code == 0) return nullptr;
    return L"The update did not finish. Your current version was kept. You can download the new version from the release page.";
}

int RunApplyMode(int argc, wchar_t** argv) {
    if (argc < 2 || wcscmp(argv[1], L"--apply-update") != 0) return -1;
    if (argc < 5) return 1;
    const std::wstring stageDir = argv[2];
    const std::wstring appDir = argv[3];
    const DWORD ownerPid = (DWORD)wcstoul(argv[4], nullptr, 10);
    const std::wstring dataDir = appDir + L"\\data";
    LogLineIn(dataDir, "apply helper: waiting for BatteryHub to exit");
    if (ownerPid) {
        HANDLE owner = OpenProcess(SYNCHRONIZE, FALSE, ownerPid);
        if (owner) {
            // A different process with a reused PID without SYNCHRONIZE access stays open; only wait when opened.
            WaitForSingleObject(owner, 60000);
            CloseHandle(owner);
        }
    }
    bool ok = true;
    unsigned copied = 0;
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((stageDir + L"\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) {
        LogLineIn(dataDir, "apply helper: staged folder is missing");
        ok = false;
    } else {
        do {
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            const std::wstring src = stageDir + L"\\" + fd.cFileName;
            const std::wstring dst = appDir + L"\\" + fd.cFileName;
            bool done = false;
            for (int attempt = 0; attempt < 40 && !done; ++attempt) {  // up to ~10 s for scanner / unload delays
                done = CopyFileW(src.c_str(), dst.c_str(), FALSE) != FALSE;
                if (!done) Sleep(250);
            }
            if (done) {
                ++copied;
            } else {
                ok = false;
                char text[128];
                int n = WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, nullptr, 0, nullptr, nullptr);
                std::string name(n > 0 ? (size_t)n - 1 : 0, '\0');
                if (n > 1) WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name.data(), n, nullptr, nullptr);
                wsprintfA(text, "apply helper: could not replace %s (error %lu)", name.c_str(), GetLastError());
                LogLineIn(dataDir, text);
            }
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    {
        char text[96];
        wsprintfA(text, "apply helper: %s (%u file(s) copied)", ok ? "update installed" : "update failed", copied);
        LogLineIn(dataDir, text);
    }
    // Start the app again: the new version when every file was replaced, otherwise the old one.
    const std::wstring exe = appDir + L"\\BatteryHub.exe";
    std::wstring commandLine = QuoteArgument(exe);
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, appDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        LogLineIn(dataDir, "apply helper: could not restart BatteryHub");
        return 1;
    }
    return ok ? 0 : 1;
}
}