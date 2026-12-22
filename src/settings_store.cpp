#include "settings_store.h"

#include <cstring>
#include <map>
#include <mutex>
#include <vector>

namespace settings {
namespace {

struct Value {
    DWORD type = REG_NONE;
    std::vector<BYTE> data;
};

using KeyMap = std::map<std::wstring, std::map<std::wstring, Value>>;

std::mutex g_mutex;
KeyMap g_values;
std::wstring g_file;

int TypeBit(DWORD type) {
    switch (type) {
        case REG_SZ: return RRF_RT_REG_SZ;
        case REG_BINARY: return RRF_RT_REG_BINARY;
        case REG_DWORD: return RRF_RT_REG_DWORD;
        case REG_QWORD: return RRF_RT_REG_QWORD;
        case REG_MULTI_SZ: return RRF_RT_REG_MULTI_SZ;
        default: return 0;
    }
}

bool TypeAllowed(DWORD type, DWORD flags) {
    if (flags == 0 || (flags & RRF_RT_ANY) == RRF_RT_ANY) return true;
    int bit = TypeBit(type);
    return bit != 0 && (flags & (DWORD)bit) != 0;
}

const char* TypeTag(DWORD type) {
    switch (type) {
        case REG_SZ: return "sz";
        case REG_BINARY: return "binary";
        case REG_DWORD: return "dword";
        case REG_QWORD: return "qword";
        case REG_MULTI_SZ: return "multi";
        default: return nullptr;
    }
}

bool TagType(const std::string& tag, DWORD& type) {
    if (tag == "sz") type = REG_SZ;
    else if (tag == "binary") type = REG_BINARY;
    else if (tag == "dword") type = REG_DWORD;
    else if (tag == "qword") type = REG_QWORD;
    else if (tag == "multi") type = REG_MULTI_SZ;
    else return false;
    return true;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

std::string ToHex(const std::vector<BYTE>& bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (BYTE b : bytes) {
        out.push_back(digits[b >> 4]);
        out.push_back(digits[b & 0x0F]);
    }
    return out;
}

int HexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool FromHex(const std::string& hex, std::vector<BYTE>& out) {
    if (hex.size() % 2 != 0) return false;
    out.clear();
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = HexDigit(hex[i]);
        int lo = HexDigit(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back((BYTE)((hi << 4) | lo));
    }
    return true;
}

bool SizeValidForType(DWORD type, size_t size) {
    switch (type) {
        case REG_DWORD: return size == sizeof(DWORD);
        case REG_QWORD: return size == sizeof(ULONGLONG);
        case REG_SZ:
        case REG_MULTI_SZ: return size % sizeof(wchar_t) == 0;
        case REG_BINARY: return true;
        default: return false;
    }
}

std::string Serialize() {
    std::string out = "; BatteryHub settings. Keep this data folder with BatteryHub.exe (portable) or in Scoop persist.\n";
    for (const auto& entry : g_values) {
        if (entry.second.empty()) continue;
        out += '[';
        out += WideToUtf8(entry.first);
        out += "]\n";
        for (const auto& item : entry.second) {
            const Value& v = item.second;
            const char* tag = TypeTag(v.type);
            if (!tag) continue;
            out += WideToUtf8(item.first);
            out += '=';
            out += tag;
            out += ':';
            out += ToHex(v.data);
            out += '\n';
        }
        out += '\n';
    }
    return out;
}

void LoadFileLocked(const std::wstring& file) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size = {};
    std::string text;
    if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart <= 64 * 1024 * 1024) {
        text.resize((size_t)size.QuadPart);
        size_t offset = 0;
        while (offset < text.size()) {
            DWORD chunk = 0;
            if (!ReadFile(h, text.data() + offset, (DWORD)(text.size() - offset), &chunk, nullptr) || chunk == 0) break;
            offset += chunk;
        }
        text.resize(offset);
    }
    CloseHandle(h);

    std::wstring section;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[') {
            size_t close = line.find(']');
            section = close == std::string::npos ? std::wstring() : Utf8ToWide(line.substr(1, close - 1));
            if (close == std::string::npos || section.empty()) section.clear();
            continue;
        }
        if (section.empty()) continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        size_t colon = line.find(':', eq + 1);
        if (colon == std::string::npos) continue;
        DWORD type = REG_NONE;
        if (!TagType(line.substr(eq + 1, colon - eq - 1), type)) continue;
        std::vector<BYTE> data;
        if (!FromHex(line.substr(colon + 1), data)) continue;
        if (!SizeValidForType(type, data.size())) continue;
        std::wstring name = Utf8ToWide(line.substr(0, eq));
        if (name.empty()) continue;
        g_values[section][name] = Value{ type, std::move(data) };
    }
}

bool SaveLocked() {
    if (g_file.empty()) return false;
    std::string bytes = Serialize();
    std::wstring tmp = g_file + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(h, bytes.data(), (DWORD)bytes.size(), &written, nullptr) && written == (DWORD)bytes.size();
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), g_file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

}  // namespace

void Init(const std::wstring& dataDir) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_values.clear();
    g_file = dataDir.empty() ? std::wstring() : dataDir + L"\\settings.ini";
    if (!g_file.empty()) LoadFileLocked(g_file);
}

LSTATUS GetValue(const wchar_t* key, const wchar_t* name, DWORD flags, LPVOID, LPVOID data, LPDWORD size) {
    if (!key || !name || !size) return ERROR_INVALID_PARAMETER;
    std::lock_guard<std::mutex> lock(g_mutex);
    auto kit = g_values.find(key);
    if (kit == g_values.end()) return ERROR_FILE_NOT_FOUND;
    auto vit = kit->second.find(name);
    if (vit == kit->second.end()) return ERROR_FILE_NOT_FOUND;
    const Value& v = vit->second;
    if (!TypeAllowed(v.type, flags)) return ERROR_UNSUPPORTED_TYPE;
    const bool isString = v.type == REG_SZ || v.type == REG_MULTI_SZ;
    DWORD need = (DWORD)v.data.size();
    if (isString && ((need & 1) != 0 || need < sizeof(wchar_t) || v.data[need - 1] != 0 || v.data[need - 2] != 0)) {
        need += (DWORD)sizeof(wchar_t);
    }
    if (!data) {
        *size = need;
        return ERROR_SUCCESS;
    }
    if (*size < need) {
        *size = need;
        return ERROR_MORE_DATA;
    }
    if (!v.data.empty()) std::memcpy(data, v.data.data(), v.data.size());
    if (isString && need > v.data.size()) {
        const wchar_t terminator = 0;
        std::memcpy((BYTE*)data + v.data.size(), &terminator, sizeof(terminator));
    }
    *size = need;
    return ERROR_SUCCESS;
}

LSTATUS SetKeyValue(const wchar_t* key, const wchar_t* name, DWORD type, const void* data, DWORD size) {
    if (!key || !name || (size && !data)) return ERROR_INVALID_PARAMETER;
    if (!TypeBit(type)) return ERROR_INVALID_PARAMETER;
    std::lock_guard<std::mutex> lock(g_mutex);
    Value v;
    v.type = type;
    if (size) v.data.assign((const BYTE*)data, (const BYTE*)data + size);
    g_values[key][name] = std::move(v);
    return SaveLocked() ? ERROR_SUCCESS : ERROR_WRITE_FAULT;
}

LSTATUS DeleteKeyValue(const wchar_t* key, const wchar_t* name) {
    if (!key || !name) return ERROR_INVALID_PARAMETER;
    std::lock_guard<std::mutex> lock(g_mutex);
    auto kit = g_values.find(key);
    if (kit == g_values.end()) return ERROR_FILE_NOT_FOUND;
    auto vit = kit->second.find(name);
    if (vit == kit->second.end()) return ERROR_FILE_NOT_FOUND;
    kit->second.erase(vit);
    if (kit->second.empty()) g_values.erase(kit);
    SaveLocked();
    return ERROR_SUCCESS;
}

}  // namespace settings