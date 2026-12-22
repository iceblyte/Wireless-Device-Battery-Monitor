# Releasing BatteryHub

BatteryHub is distributed in two places:

- **`iceblyte/portable-releases`** holds the release assets and the release notes (tag `batteryhub-v<version>`).
- **`iceblyte/scoop-bucket`** holds `bucket/batteryhub.json`, the Scoop manifest that installs the same zip.

The fork `iceblyte/Wireless-Device-Battery-Monitor` holds the source, builds and tests and never
creates GitHub releases itself.

## Version source

The version is always passed explicitly to the build and must match the executable:

```powershell
make VERSION=1.1.5 CHANNEL=stable          # builds BatteryHub.exe and build\version.h
make test VERSION=1.1.5 CHANNEL=stable
powershell -File scripts\verify-windows-version.ps1 -ExpectedVersion 1.1.5
```

`VERSION` must be `MAJOR.MINOR.PATCH` (each part 0..65535) and `CHANNEL=stable` is required for the
updater to be enabled. `scripts\package-portable.ps1 -Version 1.1.5` re-runs the version check and
refuses to package a different executable. Tags use the same version (`batteryhub-v1.1.5`); release
tags must follow `batteryhub-v<MAJOR>.<MINOR>.<PATCH>` because the app only looks for that prefix.

## Assets

`powershell -File scripts\package-portable.ps1 -Version 1.1.5` writes to `dist\`:

| File | Contents |
| --- | --- |
| `batteryhub-v1.1.5-windows-x64.zip` | One top-level folder `batteryhub-v1.1.5-windows-x64\` with `BatteryHub.exe`, `headsetcontrol.exe`, `LICENSE.txt`, `THIRD_PARTY_NOTICES.txt` |
| `batteryhub-v1.1.5-source.zip` | Source of the release commit (`git archive`), GPL-3.0-only |
| `headsetcontrol-4.3.0.tar.gz` | Corresponding source of the bundled HeadsetControl, pinned and checksum-verified |

The zip layout and entry names (`/` separators, no `..`) are validated by the script with the same
rules the portable updater applies when it extracts an update.

`Publish-Release.ps1` maintains `SHA256SUMS.txt` for the zip and source archive in the
`portable-releases` release. The app verifies the zip against both that file and the SHA-256 digest
reported by the GitHub API before extracting it; no signing key is needed.

## Steps

1. Make sure the working tree is clean, on `main`, and that there are no local build artifacts
   tracked (`BatteryHub.exe`, `build/`, `dist/`, `third_party/` are ignored build outputs).
2. Build, test and package as shown above. Run `powershell -File scripts\package-portable.ps1 -Version 1.1.5`
   and check the three files exist under `dist\`. To run the same build and packaging on GitHub, trigger
   the fork workflow manually: `gh workflow run build.yml --repo iceblyte/Wireless-Device-Battery-Monitor --ref main`
   (push events on this fork do not start the workflow automatically).
3. Write the release notes to a file (for example `..\notes\batteryhub-v1.1.5.md`). Mention
   portable/Scoop changes, any data migration, and the HeadsetControl source archive.
4. Publish the release in `iceblyte/portable-releases`:

   ```powershell
   cd D:\Workplace\Dev\GitHub-Scoop\portable-releases
   powershell -File scripts\Publish-Release.ps1 `
       -Tag batteryhub-v1.1.5 `
       -ZipPath ..\Wireless-Device-Battery-Monitor\dist\batteryhub-v1.1.5-windows-x64.zip `
       -SourceArchive ..\Wireless-Device-Battery-Monitor\dist\batteryhub-v1.1.5-source.zip `
       -NotesFile ..\notes\batteryhub-v1.1.5.md
   gh release upload batteryhub-v1.1.5 ..\Wireless-Device-Battery-Monitor\dist\headsetcontrol-4.3.0.tar.gz
   ```

   The release is published immediately (not left as a draft). The repository's `verify-release.yml`
   workflow runs `sha256sum -c SHA256SUMS.txt` against the published zip and source archive.

5. Update `portable-releases`: add `apps/batteryhub/PROVENANCE.md` (record the upstream commit,
   build commit, build environment, asset hashes and local verification) and add a BatteryHub row to
   the application tables in `README.md` and `README.zh-CN.md` (alphabetical order, between Arke and
   BongoCat). Commit with `docs(batteryhub): add v1.1.5 portable provenance and entry` and push.
6. Update `scoop-bucket/bucket/batteryhub.json`:
   - `version` to `1.1.5`
   - `url` to `https://github.com/iceblyte/portable-releases/releases/download/batteryhub-v1.1.5/batteryhub-v1.1.5-windows-x64.zip`
   - `hash` to the zip's SHA-256 (from `dist` / the release `SHA256SUMS.txt`)
   - keep `extract_dir: "batteryhub-v1.1.5-windows-x64"`, `persist: data`, the
     `shortcuts: [["BatteryHub.exe", "BatteryHub"]]` entry and the `pre_uninstall` line removing
     `%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\BatteryHub.lnk`
   - keep `checkver`/`autoupdate` pointing at the next `batteryhub-v<version>` release and its
     `SHA256SUMS.txt`

   Commit with `feat(batteryhub): add manifest for v1.1.5` and push.
   Keep the copy of the manifest in the fork at `bucket/batteryhub.json` in sync with the same
   change (`chore(bucket): point batteryhub manifest at portable-releases`).
7. Verify from a clean Windows account or machine:

   ```powershell
   scoop bucket add iceblyte https://github.com/iceblyte/scoop-bucket
   scoop install iceblyte/batteryhub
   Test-Path "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Scoop Apps\BatteryHub.lnk"
   Test-Path "$env:USERPROFILE\scoop\persist\batteryhub\data"
   ```

   Start BatteryHub and check that `settings.ini`, `status.json`, history and other data files are
   created under `persist\batteryhub\data`. Check the update menu says `scoop update batteryhub`.
   Uninstall and confirm the Scoop Apps shortcut and optional Startup shortcut are removed while
   persisted data stays in `persist\batteryhub\data`. Also test a portable copy from a temporary
   folder: `data\` appears next to `BatteryHub.exe`, and nothing is written to
   `HKCU\Software\WirelessBattery` or the `Run` key. Finally run the `verify-release` workflow for the
   new tag and confirm it reports success.

## If a release is wrong

Delete the release and its tag in `portable-releases` (`gh release delete batteryhub-v1.1.5 --yes`
and delete the tag), delete the fork tag if needed, keep the Scoop manifest at the last working
version, and publish a new patch version. Never re-upload different files under the same tag: clients compare the SHA-256 with the
release list they already fetched.