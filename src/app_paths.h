#pragma once
#include <string>

// Locations of BatteryHub's own files. Everything mutable lives in <exe dir>\data,
// resolved at runtime from the module path (never a hard-coded absolute path):
//   - portable zip: <extracted folder>\data, removed together with the folder
//   - Scoop:        the manifest's `persist: data` junction points this folder at
//                   <scoop>\persist\batteryhub\data
namespace apppaths {

// Folder that contains the running BatteryHub.exe (no trailing backslash).
const std::wstring& ExeDir();

// <ExeDir>\data.
const std::wstring& DataDir();

// Creates DataDir when needed and checks that files can be written there.
// Returns false when the application folder is read-only (BatteryHub does not
// fall back to any location outside its own folder).
bool EnsureDataDir();

// Ensures DataDir exists and returns DataDir\<relative> (e.g. L"updates").
// Returns an empty string when DataDir cannot be created.
std::wstring DataPath(const wchar_t* relative);

// %APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup (empty if unavailable).
std::wstring StartupFolder();

// %APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\BatteryHub.lnk.
std::wstring StartupShortcut();

}  // namespace apppaths