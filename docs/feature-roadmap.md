# Feature roadmap

## Taskbar widget

| Feature | What it does | Notes for us |
|---|---|---|
| **Join two connections of one device** | Device menu → *Join with another connection*: e.g. a keyboard's Bluetooth and 2.4 GHz entries become one. One reading wins (never averaged), and they share history, settings and stats. *Separate the connections again* undoes it, and a connection that is off right now can be joined too. When two live entries have the same name, it offers the join once per pair (`SameNameJoinPrompt`, `SameNameAsked`). | Biggest UX gap: dual-mode keyboards and mice show twice for us. |
| **Custom icon per device** | ICO / PNG / BMP / GIF / JPEG, scaled and cached for the strip, card, ring centre and dashboard; *Use the built-in icon* resets it. | Stored per device key (`IconFile`). |
| **Icon colour per device** | The taskbar's colour, the brand's, six presets or your own. | We only have brand colours on/off globally. |
| **Glowing icon per device** | A soft glow in the icon's colour. | We already have the glow code (`src/widget.cpp:711`) for brand colours, so this only needs a per-device toggle. |
| **Charging animation** | A green light passes over each charging device. In ring style the top arc opens and a bolt moves into the gap over 1 s, played backwards on unplug. | |
| **Level animations** | Changing levels slide, rings grow and shrink, and the ring and compact layouts pop in when switched. | |
| **Connection icons** | A small grey glyph after the percentage: LIGHTSPEED (Wi-Fi + bolt), 2.4 GHz / Wi-Fi, Bluetooth, USB, HID. Fades in and out when toggled. | Needs a connection type on `DeviceStatus` (most drivers know it). |
| **Keep a device on the taskbar when it disconnects** | Per device: stays dimmed with its last level. | We have a global *Show disconnected devices* that shows `×`, not the last level. |
| **Red-warning level per device** | 50/40/30/20/15/10/5 % for the red colour (separate from notifications), plus *Red icon at the warning level*. | Our red colour is a global 15 %. |
| **Card on click** | A separate per-device option to pin the card with a left click, while hover still works. | |
| **Card details** | 12 h of history with now in the middle and a dashed **forecast of the next 12 h**. Each hour's level and its change are shown when moving along the chart. | We show 24 h of history only. |
| **Earbuds: per-bud chart** | One chart line per bud on the card and in the dashboard. | |
| **Lock device positions** | Stops dragging and *Move left/right*. | |
| **Mirror other widgets = off** | Each monitor's widget has its own place, height, order, style, background, connection icons and shown devices, and is drawn at that monitor's DPI. | Ours mirrors one layout. |
| **More widget positions** | *Next to the icons* (after the last task button), *Before the icons* (centred icons), *Left*, and *Change position* (follows the mouse, click to drop). | |
| **Height on the taskbar** | ±5/10/15 px presets plus 10 px steps up to 40 px. | |
| **Sits beside other taskbar widgets** | Detects third-party widgets (network or CPU meters, iCUE) and sits left of them instead of on top. | |
| **No-room fallback chain** | Not enough room → switches to ring style → hides on that taskbar → tray icons when no taskbar has room, then comes back. | |
| **Widget inside the notification area** | Opt-in setting in `data\settings.ini` (stored in the app's portable data folder, not the registry). | |
| **Windows 11 style context menu** | An owner-drawn menu like Windows 11's, with dark/light and icons on every item. | |

## New widgets

| Feature | What it does |
|---|---|
| **CPU, GPU and RAM widget** | Off by default. Its own widget beside the devices, ring style too. The card shows 5 minutes of history, memory used/available/total, and CPU temperature from the Windows thermal zone. GPU load comes from NVML, falling back to Windows counters. No kernel driver. |

## Device management and data

| Feature | What it does |
|---|---|
| **Battery only mode** (per device) | No history, stats or forecast. Asks first and deletes the existing history. |
| **Reset measurements** | Deletes one device's history and stats (from the device menu or dashboard). |
| **Delete device** | Dashboard, for disconnected devices: forgets history, stats and settings. |
| **Auto-forget after 7 days** | A device not seen for 7 days loses its history, place, name and settings. |
| **Dashboard device bar** | A bar of all devices at the top to switch between them, plus 24 h / 3-day / 7-day charts and the charge and discharge sessions. | We have a dashboard, so compare the details. |
| **UTC history** | Stored in UTC and shown in local time, so travel and DST don't shift it. | Check `battery_history.tsv`. |
| **XInput vibration alert** | Per device, with a *Test* button. |

## Updates and setup

| Feature | What it does |
|---|---|
| **Install another version...** | A Help-menu list of every release (downgrade or upgrade). The setup also has *Other versions...*, verified by SHA-256. |
| **Setup window with one fitting action** | Detects what is installed and offers Install / Update to / Reinstall / Go back to / Uninstall, with *Show details* log and a `/purge` uninstall that also removes settings and history. |
| **Latest five releases in the Help menu** | Each opens its release notes. |

## Languages

Missing: **Čeština, Bahasa Indonesia, Nederlands, Română** (and `it`).
Also: a per-language decimal separator (`@decimal`) used for rates.

## Footprint

Target: about 0.1–0.2 MB idle RAM (Task Manager "Memory") against our ~2 MB, and about 0.1 s of CPU per minute.
The difference comes mostly from aggressive working-set trimming (`EmptyWorkingSet` after ticks and reads), not from the language.
That is cheap to copy.

## Bluetooth extras

- **Moto Buds** (Buds / Buds+ / Bass): L/R/case over a vendor RFCOMM service (`HEAD`…CRC-32 `TAIL` frames, opcode 0x0005), with a GATT fallback.
- **Baseus Eli 10i Fit**: L/R/case over a vendor LE service (`BA 02`, `BA 27`).
- **Portable speakers with no battery level** (JBL Go 3 and any name containing "speaker"): shown with "?" instead of being dropped.

## Devices

All ported drivers are **untested on hardware here**.

**Ported (uncommitted on `main`):**

| Device | IDs | Where |
|---|---|---|
| Logitech G PRO X 2 / G522 / ASTRO A20 X (Centurion) | 046D:0AF7 / 0B18 / 0B35 | `src/drivers/logitech_centurion.cpp` |
| Logitech G321 LIGHTSPEED | 046D:0B39 | `logitech_centurion.cpp` |
| Sony PULSE 3D, Gold / Platinum wireless (listen-only thread) | 054C:0D5E, 12BA:0035 / 0050 | `sony_pulse3d.cpp` |
| Razer Kraken V3 Pro (serial port) | 1532:052C | `razer_kraken_v3pro.cpp` |
| Razer BlackShark V2 Pro (Xbox), Nari | 1532:0A49, 051C | `razer_headset.cpp` |
| MCHOSE X9 / V9 Turbo+, ATK N9 V2 Ultimate / PRO / Ultra | 3837:6045 / 600A, 373B:1262 / 12D4 / 12D6 | `hub_5565_headsets.cpp` |
| HECATE G5 Max, MOJHON gamepads | 35BB:A00B / A211, E2B7:122C | `hecate_mojhon.cpp` |
| AJAZZ AJ200 / AJ200P, SONiX FEFC keyboards, VGN Dragonfly Turbo (9 mice) | 363C:ED0A…, 0C45:FEFC, 391D:1A20… | `ajazz_aula_receivers.cpp` |
| FNATIC BOLT, EWEADN X23 Pro | 2F0E:0203 / 0204, 04F3:026F | `fnatic_eweadn_x23.cpp` |
| QCY H3 Pro (Windows HID battery class) | 3654:4A55 | `hid_battery_class.cpp` |
| Moto Buds (RFCOMM path only) | Bluetooth | `moto_buds.cpp` |
| Arctis Nova Pro Omni, Nova Pro Wireless 12E5, GameBuds X | 1038:2290 / 2270 / 12E5 / 2317 | `steelseries_elite.cpp`, `steelseries.cpp` |
| HyperX Cloud Stinger 3, Pulsefire Saga Pro, Cloud II Core (2nd id), Stinger Core PS | 03F0:03C6 / 06BF / 0795 / 0B93 | `hyperx.cpp` |
| ROG Pelta cable, TUF M4 / TX / TUF Mini Miku mice | 0B05:1B82, 19F4 / 1A8D / 1AF5 / 1AF3 / 1C57 / 1C56 | `rog.cpp` |
| ROCCAT Kone Pro Air | 1E7D:2C8E / 2C92 | `roccat.cpp` |
| BEITONG KP70 (plain-text frame) | 20BC:5130 | `beitong.cpp` |
| Rapoo VT9 PRO, VT9 Air, VT3SE | 24AE:185A / 1200 / 189F | `rapoo.cpp` |
| GameSir G7 Pro 8K | 3537:10C5 / 10C6 | `gamesir.cpp` |
| JBL Quantum 800 | 0ECB:203E | `jbl.cpp` |
| MCHOSE A5 Ultra; report-11 fallback for all MCHOSE mice | 0BDA:4762 | `mchose.cpp` |
| Flydigi Apex 6 / 6 Pro | 37D7:2502 | `flydigi.cpp` |
| MACHENIKE L9 X1 | 372E:101F / 1020 / 104F | `eweadn.cpp` |
| Darmoshark M3 PRO | 1915:0725 / 0734 / 072D | `darmoshark.cpp` |
| HATOR Quasar 3 PRO / Ultra / Ultima | 379A:3328 / 0CEC / 3319 | `kysona.cpp` |
| Keychron M5 on its cable | 3434:D048 | `keychron.cpp` |
| Corsair Scimitar SE cable, Slipstream receivers | 1B1C:2B22 / 1BDC / 1BA6 | `corsair.cpp` |
| IO Nova SE on its cable | 1D57:2015 | `misc_mice.cpp` |
| WLMOUSE Beast X Mini cable, Redragon FA4A | 36A7:A886, 25A7:FA4A | `wlmouse.cpp`, `areson.cpp` |

**Already covered by our vendor-wide probes (no change needed):**
- Extra CompX IDs (3554 / 373B / 3710 report 08, via `kysona.cpp`).
- Jabra Link 390 (every 0B0E product with the GNP collection).
- AJAZZ AJ159P on 249A:5C2F.
- Rongyuan 3151:5031.

**Not ported (follow-ups):**
- **Baseus Eli 10i Fit.** Vendor GATT service; needs WinRT GATT plumbing.
- **Moto Buds GATT fallback.**
- **"Portable speaker shown with ?"** is a fallback UI change, not a driver.
- **README supported-devices table.** Not updated, because README.md has another session's uncommitted edits.
