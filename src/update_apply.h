#pragma once
#include <windows.h>
#include <string>
#include "update_core.h"

namespace updates {
std::wstring QuoteArgument(const std::wstring& argument);
// stageDir: extracted portable folder of the new version (batteryhub-v<ver>-windows-x64, containing
// BatteryHub.exe). Verifies the staged exe, starts it in --apply-update mode, and asks the current
// instance to close; the helper waits for this process, copies the program files over the app folder
// (never touching data\), and starts BatteryHub again.
bool StartApply(HWND owner, const std::wstring& stageDir, const ReleaseInfo& release, HANDLE* process);
// The apply helper exited while this instance kept running (the update did not happen). Returns a
// message to show, or null when there is nothing to report.
const wchar_t* ApplyExited(HANDLE process, const std::wstring& stageDir);
// Helper mode: BatteryHub.exe --apply-update <stageDir> <appDir> <pid>.
// Returns -1 for a normal launch, otherwise the process exit code.
int RunApplyMode(int argc, wchar_t** argv);
}