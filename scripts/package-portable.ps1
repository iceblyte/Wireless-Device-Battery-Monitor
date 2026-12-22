# Builds the portable distribution assets for BatteryHub:
#   dist\batteryhub-v<version>-windows-x64.zip      portable folder (single top-level folder)
#   dist\batteryhub-v<version>-source.zip           corresponding source (GPL-3.0-only)
#   dist\headsetcontrol-4.3.0.tar.gz                corresponding source of the bundled HeadsetControl (GPL-3.0)
# Needs BatteryHub.exe already built (make / build.bat) with the same version.
# The package is published to iceblyte/portable-releases with scripts\Publish-Release.ps1 (see docs\releasing.md).
param(
    [Parameter(Mandatory = $true)][string]$Version,
    [string]$OutputDirectory = "dist"
)
$ErrorActionPreference = "Stop"
if ($Version -notmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$') {
    throw "Version must be MAJOR.MINOR.PATCH, got: $Version"
}
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
& (Join-Path $root 'scripts\verify-windows-version.ps1') -ExpectedVersion $Version

$appId = 'batteryhub'
$tag = "$appId-v$Version"
$folderName = "$tag-windows-x64"
$zipName = "$folderName.zip"
$sourceName = "$tag-source.zip"
$dist = Join-Path $root $OutputDirectory
New-Item -ItemType Directory -Force $dist | Out-Null

# Bundled HeadsetControl: pinned release, verified against the SHA-256 GitHub publishes for it.
$hscVersion = "4.3.0"
$hscExeSha256 = "e371da043710ddb8fc70af77f2ccad1cd03f8c6f49ba423e08764ad7a94a3c40"
$hscSourceSha256 = "918dcacf8aef347744b36b2d259d76880fa64b3869f0f8ef26b6576b873d28a7"
$hscDir = Join-Path $root "third_party\headsetcontrol"
$hscExe = Join-Path $hscDir "headsetcontrol.exe"
New-Item -ItemType Directory -Force $hscDir | Out-Null
if (-not (Test-Path -LiteralPath $hscExe) -or (Get-FileHash -LiteralPath $hscExe -Algorithm SHA256).Hash -ne $hscExeSha256) {
    Write-Host "Downloading HeadsetControl $hscVersion..."
    Invoke-WebRequest "https://github.com/Sapd/HeadsetControl/releases/download/$hscVersion/headsetcontrol-windows-x86_64.exe" -OutFile $hscExe
}
if ((Get-FileHash -LiteralPath $hscExe -Algorithm SHA256).Hash -ne $hscExeSha256) {
    Remove-Item -LiteralPath $hscExe -ErrorAction SilentlyContinue
    throw "HeadsetControl checksum mismatch - refusing to bundle it."
}
$hscSource = Join-Path $dist "headsetcontrol-$hscVersion.tar.gz"
if (-not (Test-Path -LiteralPath $hscSource) -or (Get-FileHash -LiteralPath $hscSource -Algorithm SHA256).Hash -ne $hscSourceSha256) {
    Write-Host "Downloading HeadsetControl $hscVersion source archive..."
    Invoke-WebRequest "https://github.com/Sapd/HeadsetControl/releases/download/$hscVersion/headsetcontrol-$hscVersion.tar.gz" -OutFile $hscSource
}
if ((Get-FileHash -LiteralPath $hscSource -Algorithm SHA256).Hash -ne $hscSourceSha256) {
    Remove-Item -LiteralPath $hscSource -ErrorAction SilentlyContinue
    throw "HeadsetControl source checksum mismatch."
}

if (-not (Test-Path -LiteralPath (Join-Path $root "BatteryHub.exe"))) { throw "Build BatteryHub.exe first (make or build.bat)." }
if (-not (Test-Path -LiteralPath (Join-Path $root "LICENSE"))) { throw "LICENSE is missing." }
if (-not (Test-Path -LiteralPath (Join-Path $root "THIRD_PARTY_NOTICES.txt"))) { throw "THIRD_PARTY_NOTICES.txt is missing." }

# Single top-level folder named after the release tag, matched by the Scoop manifest's extract_dir.
$portableRoot = Join-Path $root "build\portable"
$stageParent = Join-Path $portableRoot $folderName
Remove-Item -LiteralPath $stageParent -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $stageParent | Out-Null
Copy-Item -LiteralPath (Join-Path $root "BatteryHub.exe") -Destination $stageParent
Copy-Item -LiteralPath $hscExe -Destination $stageParent
Copy-Item -LiteralPath (Join-Path $root "LICENSE") -Destination (Join-Path $stageParent "LICENSE.txt")
Copy-Item -LiteralPath (Join-Path $root "THIRD_PARTY_NOTICES.txt") -Destination $stageParent

$zipPath = Join-Path $dist $zipName
Remove-Item -LiteralPath $zipPath -Force -ErrorAction SilentlyContinue
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
if (Test-Path -LiteralPath $tar) {
    & $tar -a -cf $zipPath -C $portableRoot $folderName
    if ($LASTEXITCODE -ne 0) { throw "tar.exe failed to create $zipName." }
} else {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::CreateFromDirectory($stageParent, $zipPath, [IO.Compression.CompressionLevel]::Optimal, $true)
}

# Validate the archive layout with the same rules the portable updater uses:
# one top-level folder named <tag>, forward-slash entry names, BatteryHub.exe and headsetcontrol.exe present.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::OpenRead($zipPath)
try {
    $topLevel = @{}
    $names = @()
    foreach ($entry in $archive.Entries) {
        $full = $entry.FullName
        if ($full.Contains('\')) { throw "Archive entry uses a backslash: $full" }
        $names += $full
        $slash = $full.IndexOf('/')
        if ($slash -le 0) { throw "Archive entry is outside the top-level folder: $full" }
        $top = $full.Substring(0, $slash)
        $topLevel[$top] = $true
    }
    if ($topLevel.Count -ne 1 -or -not $topLevel.ContainsKey($folderName)) {
        throw "Archive must contain exactly one top-level folder named $folderName."
    }
    foreach ($required in @("$folderName/BatteryHub.exe", "$folderName/headsetcontrol.exe", "$folderName/LICENSE.txt", "$folderName/THIRD_PARTY_NOTICES.txt")) {
        if ($names -notcontains $required) { throw "Archive is missing $required." }
    }
} finally {
    $archive.Dispose()
}

$sourcePath = Join-Path $dist $sourceName
Remove-Item -LiteralPath $sourcePath -Force -ErrorAction SilentlyContinue
& git -C $root archive --format=zip --prefix="$tag/" -o $sourcePath HEAD
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $sourcePath)) { throw "git archive failed to create $sourceName." }

Write-Host "Done:"
Write-Host "  $zipPath"
Write-Host "  $sourcePath"
Write-Host "  $hscSource"