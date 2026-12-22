#pragma once
#include <string>

// "Start with Windows" without touching the registry: a shortcut named
// BatteryHub.lnk in %APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup
// (the same folder Task Manager shows under "Startup apps").
namespace autostart {

// True when the Startup shortcut exists and points at this installation.
bool Enabled();

// Creates the Startup shortcut pointing at this installation, or removes it.
// Returns true when the requested state was reached.
bool SetEnabled(bool on);

// Path the shortcut launches: the running exe, except for Scoop installs where
// it is the stable <scoop>\apps\batteryhub\current\BatteryHub.exe so the
// shortcut keeps working across `scoop update`.
std::wstring TargetPath();

}  // namespace autostart