#include "../src/settings_store.h"
#include <windows.h>
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

namespace {
std::wstring TempDir() {
    wchar_t base[MAX_PATH];
    assert(GetTempPathW(ARRAYSIZE(base), base));
    std::wstring dir = std::wstring(base) + L"batteryhub-settings-test-" + std::to_wstring(GetCurrentProcessId());
    RemoveDirectoryW(dir.c_str());
    assert(CreateDirectoryW(dir.c_str(), nullptr));
    return dir;
}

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
}  // namespace

int main() {
    const std::wstring dir = TempDir();
    const wchar_t* key = L"Software\\WirelessBattery";
    const wchar_t* other = L"Software\\WirelessBattery\\Updates";
    settings::Init(dir);

    // Missing values behave like the registry API.
    DWORD size = 0;
    assert(settings::GetValue(key, L"Missing", RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_FILE_NOT_FOUND);
    assert(settings::DeleteKeyValue(key, L"Missing") == ERROR_FILE_NOT_FOUND);

    // REG_SZ round-trip, including characters an INI file could not escape.
    const std::wstring text = L"C:\\Users\\\u4e2d\u6587\\data\nname=value;[section]";
    assert(settings::SetKeyValue(key, L"Language", REG_SZ, text.c_str(),
                                 (DWORD)((text.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
    wchar_t buffer[256]{};
    size = sizeof(buffer);
    assert(settings::GetValue(key, L"Language", RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_SUCCESS);
    assert(std::wstring(buffer) == text);
    // Wrong type flag.
    size = sizeof(buffer);
    assert(settings::GetValue(key, L"Language", RRF_RT_REG_DWORD, nullptr, buffer, &size) == ERROR_UNSUPPORTED_TYPE);
    // Size probe and too-small buffer.
    size = 0;
    assert(settings::GetValue(key, L"Language", RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS);
    assert(size == (text.size() + 1) * sizeof(wchar_t));
    size = 2;
    assert(settings::GetValue(key, L"Language", RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_MORE_DATA);
    assert(size == (text.size() + 1) * sizeof(wchar_t));

    DWORD dword = 123456789;
    assert(settings::SetKeyValue(other, L"LastAttempt", REG_DWORD, &dword, sizeof(dword)) == ERROR_SUCCESS);
    DWORD readDword = 0;
    size = sizeof(readDword);
    assert(settings::GetValue(other, L"LastAttempt", RRF_RT_REG_DWORD, nullptr, &readDword, &size) == ERROR_SUCCESS);
    assert(readDword == dword);
    ULONGLONG qword = 0x1122334455667788ULL;
    assert(settings::SetKeyValue(other, L"NextAutomatic", REG_QWORD, &qword, sizeof(qword)) == ERROR_SUCCESS);
    ULONGLONG readQword = 0;
    size = sizeof(readQword);
    assert(settings::GetValue(other, L"NextAutomatic", RRF_RT_REG_QWORD, nullptr, &readQword, &size) == ERROR_SUCCESS);
    assert(readQword == qword);

    // REG_MULTI_SZ.
    const wchar_t multi[] = L"Device One\0Device Two\0\0";
    assert(settings::SetKeyValue(key, L"HiddenDevices", REG_MULTI_SZ, multi, sizeof(multi)) == ERROR_SUCCESS);
    wchar_t multiOut[128]{};
    size = sizeof(multiOut);
    assert(settings::GetValue(key, L"HiddenDevices", RRF_RT_REG_MULTI_SZ, nullptr, multiOut, &size) == ERROR_SUCCESS);
    assert(memcmp(multiOut, multi, sizeof(multi)) == 0);

    // REG_BINARY.
    const unsigned char binary[] = {0x00, 0xff, 0x10, 0x20};
    assert(settings::SetKeyValue(key, L"Blob", REG_BINARY, binary, sizeof(binary)) == ERROR_SUCCESS);
    unsigned char binaryOut[8]{};
    size = sizeof(binaryOut);
    assert(settings::GetValue(key, L"Blob", RRF_RT_REG_BINARY, nullptr, binaryOut, &size) == ERROR_SUCCESS);
    assert(size == sizeof(binary) && memcmp(binaryOut, binary, sizeof(binary)) == 0);

    // The store is a plain file inside the data folder, not the registry.
    const std::wstring file = dir + L"\\settings.ini";
    assert(GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES);
    HKEY registryKey = nullptr;
    assert(RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_READ, &registryKey) != ERROR_SUCCESS);

    // Reload from disk into a fresh process-like state.
    settings::Init(dir);
    buffer[0] = 0;
    size = sizeof(buffer);
    assert(settings::GetValue(key, L"Language", RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_SUCCESS);
    assert(std::wstring(buffer) == text);
    size = sizeof(readQword);
    assert(settings::GetValue(other, L"NextAutomatic", RRF_RT_REG_QWORD, nullptr, &readQword, &size) == ERROR_SUCCESS);
    assert(readQword == qword);
    multiOut[0] = 0;
    size = sizeof(multiOut);
    assert(settings::GetValue(key, L"HiddenDevices", RRF_RT_REG_MULTI_SZ, nullptr, multiOut, &size) == ERROR_SUCCESS);
    assert(memcmp(multiOut, multi, sizeof(multi)) == 0);

    // Delete and persist the deletion.
    assert(settings::DeleteKeyValue(key, L"Blob") == ERROR_SUCCESS);
    size = sizeof(binaryOut);
    assert(settings::GetValue(key, L"Blob", RRF_RT_REG_BINARY, nullptr, binaryOut, &size) == ERROR_FILE_NOT_FOUND);
    settings::Init(dir);
    size = sizeof(binaryOut);
    assert(settings::GetValue(key, L"Blob", RRF_RT_REG_BINARY, nullptr, binaryOut, &size) == ERROR_FILE_NOT_FOUND);

    // A corrupt file does not break startup: valid lines still load, broken ones are skipped.
    const char corrupt[] = "; comment\r\n[Software\\WirelessBattery]\r\nGood=sz:41004200\r\nBad=wat:00\r\nNope\r\n";
    HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(h != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    assert(WriteFile(h, corrupt, (DWORD)(sizeof(corrupt) - 1), &written, nullptr));
    CloseHandle(h);
    settings::Init(dir);
    wchar_t good[8]{};
    size = sizeof(good);
    assert(settings::GetValue(key, L"Good", RRF_RT_REG_SZ, nullptr, good, &size) == ERROR_SUCCESS);
    assert(std::wstring(good) == L"AB");

    settings::Init(L"");  // detach so nothing is written during cleanup
    RemoveTree(dir);
    std::puts("Settings store tests passed (data\\settings.ini round-trip for REG_SZ/MULTI_SZ/DWORD/QWORD/BINARY).");
}