#pragma once
#include <windows.h>

#include <string>

// Settings store for BatteryHub's own state (previously HKCU\Software\WirelessBattery*).
// Values are kept in memory and persisted to <dataDir>\settings.ini as
//   [Software\WirelessBattery]
//   Name=<type>:<hex bytes>
// so that REG_SZ, REG_MULTI_SZ, REG_DWORD, REG_QWORD and REG_BINARY values
// round-trip exactly, including characters that INI escaping would lose.
// The accessors mirror RegGetValueW / RegSetKeyValueW / RegDeleteKeyValueW so the
// call sites keep their registry semantics without touching the registry.
namespace settings {

// Binds the store to dataDir\settings.ini and loads existing values.
// A missing or partially corrupt file simply starts from the values it can parse.
void Init(const std::wstring& dataDir);

LSTATUS GetValue(const wchar_t* key, const wchar_t* name, DWORD flags, LPVOID reserved,
                 LPVOID data, LPDWORD size);
LSTATUS SetKeyValue(const wchar_t* key, const wchar_t* name, DWORD type, const void* data, DWORD size);
LSTATUS DeleteKeyValue(const wchar_t* key, const wchar_t* name);

}  // namespace settings