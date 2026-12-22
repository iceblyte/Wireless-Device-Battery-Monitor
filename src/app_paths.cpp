#include "app_paths.h"

#include <windows.h>

#include <vector>

namespace apppaths {
namespace {

std::wstring ModuleDir() {
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buffer.data(), (DWORD)buffer.size());
        if (n == 0) return {};
        if (n < buffer.size() - 1) break;
        if (buffer.size() >= 32768) return {};
        buffer.resize(buffer.size() * 2);
    }
    std::wstring path(buffer.data());
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

bool IsDirectory(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

}  // namespace

const std::wstring& ExeDir() {
    static const std::wstring dir = ModuleDir();
    return dir;
}

const std::wstring& DataDir() {
    static const std::wstring dir = ExeDir().empty() ? std::wstring() : ExeDir() + L"\\data";
    return dir;
}

bool EnsureDataDir() {
    if (DataDir().empty()) return false;
    if (!IsDirectory(DataDir())) {
        if (!CreateDirectoryW(DataDir().c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
        if (!IsDirectory(DataDir())) return false;
    }
    // A folder can exist yet be read-only (for example when extracted under Program Files).
    // Probe it with a real write so the caller can tell the user instead of failing silently later.
    std::wstring probe = DataDir() + L"\\.write-test-" + std::to_wstring(GetCurrentProcessId());
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    DeleteFileW(probe.c_str());
    return true;
}

std::wstring DataPath(const wchar_t* relative) {
    if (DataDir().empty()) return {};
    if (!IsDirectory(DataDir()) && !CreateDirectoryW(DataDir().c_str(), nullptr) &&
        GetLastError() != ERROR_ALREADY_EXISTS) {
        return {};
    }
    std::wstring path = DataDir();
    if (relative && *relative) {
        path += L"\\";
        path += relative;
    }
    return path;
}

std::wstring StartupFolder() {
    wchar_t appdata[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    return std::wstring(appdata) + L"\\Microsoft\\Windows\\Start Menu\\Programs\\Startup";
}

std::wstring StartupShortcut() {
    std::wstring folder = StartupFolder();
    if (folder.empty()) return {};
    return folder + L"\\BatteryHub.lnk";
}

}  // namespace apppaths