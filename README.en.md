# Zf-Fenestra-plugins

[中文版](README.md) ｜ [Installation Guide](#installation-guide)

Card-loaded plugin collection for **Nikon Zf (C3.01)** on [Fenestra v1.0](https://github.com/ZacharyHu0/Fenestra/tree/v1.0.0-zf-c301) (tag `v1.0.0-zf-c301`, commit `be60ed0c`).

The repository is organized into three parts. Each plugin has a folder of the same name in all three, ready to use for its purpose:

- **dist/** — ready-to-use plugins: copy straight to the card (`dxfx.wlm`, etc.)
- **doc/** — feature and usage documentation, porting reports, images, etc.
- **source/** — source code, build/verification scripts, evidence

This repository contains only plugin binaries, source code, documentation, build/verification scripts and evidence; it does **not** contain Nikon firmware, keys, or any protected archive. All plugins are card-loaded `.wlm` modules and do not flash firmware (see the [Installation Guide](#installation-guide) for installing the framework).

> **Card format note**: the card must be **exFAT** — QEMU has only been validated on the exFAT path; many plugin names exceed Fenestra v1.0's FAT32 ≤8-character short-name rule (e.g. `zf-mf-conf.wlm`, `zf-batt-num.wlm`; under FAT32, long names are rewritten to `~` SFNs and skipped).

## Plugin List

| Plugin | Version | Features | Docs (doc) | Status |
| --- | --- | --- | --- | --- |
| [`zf-demo`](dist/zf-demo/zf-demo.wlm) | v1.0 upstream (10.5 KB) | Character-rain / `wonderlantern` animation demo (WonderLantern demo page) | [README](doc/zf-demo/README.md) | **Device-confirmed** (user report, 2026-12-30) |
| [`zf-batt-num`](dist/zf-batt-num/zf-batt-num.wlm) | v2 (2027-01-01; native v4; 11.2 KB) | Battery percentage digits beside the battery icon; settings page `zf battery percent num` (Display toggle, five Refresh intervals, persisted) | [README](doc/zf-batt-num/README.md) · [RUNBOOK](doc/zf-batt-num/RUNBOOK.md) · [Report](doc/zf-batt-num/01-port-report.md) | **User device-confirmed (2026-12-31)** |
| [`zf-dx-fx`](dist/zf-dx-fx/dxfx.wlm) | v3 (2027-01-02; 10.7 KB) | FX Area with DX Lens: allows FX image area with DX lenses (card file `dxfx.wlm`; v2 adds effective-area 0x1f24 override, v3 fixes Status/Diagnostics display) | [README](doc/zf-dx-fx/README.md) · [RUNBOOK](doc/zf-dx-fx/RUNBOOK.md) · [Report](doc/zf-dx-fx/01-port-report.md) | **v2 device-confirmed working (2027-01-02); v3 display fix only, not separately device-tested**; known open issue: selecting 1:1 still previews FX 2:3 |
| [`zf-mf-conf`](dist/zf-mf-conf/zf-mf-conf.wlm) | v1 (2027-01-01, lite; 13.8 KB) | MF confirm for non-CPU lens: manual-focus confirmation for non-CPU lenses; works with the stock MF subject detection (all/large/small/off) and its focus-box color and bottom-left focus indicator to focus quickly | [README](doc/zf-mf-conf/README.md) · [RUNBOOK](doc/zf-mf-conf/RUNBOOK.md) · [Report](doc/zf-mf-conf/01-port-report.md) | **Device-confirmed** (user confirmation, 2027-01-01; AF lens Pass-through, MF lens Active) |
| [`zf-filmsim-hdf`](dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm) | v12 (2027-01-01; native v4; 181.9 KB) | FilmSim HDF / Nikon Zf film grain: 3-style optical HDF (Weak/Medium/Strong) × Standard/Black Mist/White Mist; Grain 1–6 × Small/Medium/Large × Zf Exact/Sharp; processes the main image and three embedded previews | [README](doc/zf-filmsim-hdf/README.md) · [RUNBOOK](doc/zf-filmsim-hdf/RUNBOOK.md) · [Report](doc/zf-filmsim-hdf/01-port-report.md) · [v12 report](doc/zf-filmsim-hdf/06-v12-preview-at-main-gate.md) | **Device-confirmed** (2027-01-01); known limits: gallery cannot be opened during post-shoot processing, fast bursts may skip some frames |
| [`zf-ai-af`](dist/zf-ai-af/zf-ai-af.wlm) | v13 (2027-01-01; native v4; 115.7 KB) | AI AF Strategy v1: SubjectPolicy commit + Hook B1; persistent `Sync AI AF to AF Box` toggle (default Off, survives reboot) | [README](doc/zf-ai-af/README.md) · [RUNBOOK](doc/zf-ai-af/RUNBOOK.md) · [Report](doc/zf-ai-af/01-port-report.md) | **User device-confirmed v13 (2027-01-01)** |
| [`zf-shutter-count`](dist/zf-shutter-count/zf-shutter-count.wlm) | v3 (2027-01-01; native v4; 3.3 KB) | Live in-camera shutter count (page `zf shutter count`): Total / Mechanical / Electronic = Total − Mechanical; data shares the same source as photo EXIF | [README](doc/zf-shutter-count/README.md) · [RUNBOOK](doc/zf-shutter-count/RUNBOOK.md) · [Report](doc/zf-shutter-count/01-port-report.md) | **Device-confirmed working** (user report, 2027-01-01) |
| [`zf-focal-length`](dist/zf-focal-length/zf-focal-length.wlm) | v3 (2027-01-02; native v4; 9.5 KB) | Live focal length: real-time focal length display + hide on prime lenses (`Hide on prime lens` default On); two switches on the `focal length display` page, stored on card; non-CPU lenses show the registered focal length | [README](doc/zf-focal-length/README.md) · [RUNBOOK](doc/zf-focal-length/RUNBOOK.md) · [Report](doc/zf-focal-length/01-port-report.md) · [Design/verification](doc/zf-focal-length/02-design-and-verification.md) | **Device-confirmed working** (user report, 2027-01-02 "实现了，成功": primes hidden by default, zooms shown, remembered across reboot; v1 base display confirmed 2027-01-01) |

> Links in the **Plugin** column open the built `.wlm` under `dist/` (the card file name equals the link target; do not rename; the card file for `zf-dx-fx` is `dxfx.wlm`). The `xx.x KB` value at the end of the parentheses in the Version column is the built file size (1 KB = 1024 B); full byte counts and SHA-256 are in each `dist/<plugin>/VERSION.txt` and `SHA256SUMS.txt`. See the [Installation Guide](#installation-guide) for installing, enabling/disabling, and removing plugins.

## Installation Guide

This repository only ships plugin `.wlm` files. For first-time use, install the **Fenestra v1.0** framework on the Nikon Zf: flash the body loader (firmware hook) once with ZFlashKit, then place the `FENESTRA` runtime directory (Core and Port files) on the SD card. Once the framework is installed, adding, swapping, or removing plugins only requires SD-card file operations.

### Prerequisites

- **Camera**: Nikon **Zf** running official firmware **C 3.01** (check `MENU → Setup Menu (wrench) → Firmware version`); other versions are not supported.
- **SD card**: a full-size SD card (main slot, not microSD); the card used for daily boot must be **exFAT** (recommended) or FAT32 (only for plugins with ≤8-character short names). Back up photos and settings first.
- **Other items**: a fully charged battery, a card reader, a USB data cable, and a computer.
- **Fenestra v1.0 Zf package**: download and extract the [Fenestra v1.0 Zf C3.01 release ZIP](https://github.com/ZacharyHu0/Fenestra/releases/download/v1.0.0-zf-c301/Fenestra-v1.0-Zf-C3.01-SD.zip). Files in the package relevant to this guide:
  - `zf-fenestra-c301-loader.zplugin`: body loader (firmware hook), flashed once;
  - `FENESTRA/BOOT.BIN`: Fenestra Core, placed at the root of `FENESTRA/`;
  - `FENESTRA/PORTS/P_6891ED.BIN`: Port file for Zf C3.01;
  - `FENESTRA/zf-demo.wlm`: official demo plugin (optional).
- **ZFlashKit**: download from [github.com/AnyZcam/ZFlashKit](https://github.com/AnyZcam/ZFlashKit) (tool for installing/uninstalling the body loader; supports Windows 11 / macOS 12+).

### 1. Flash the firmware hook with ZFlashKit (~1 second)

1. Open ZFlashKit, select **Zf**, and follow the wizard to prepare a ZFlashCore service card (written to a full-size SD card through a card reader; an existing Zf ZFlashCore service card can be used directly).
2. With the camera off, insert the card and a fully charged battery. Hold **i + Delete (trash) + OK** while switching the power to ON to enter service mode; after confirming the indicator blinks green three times repeatedly and then pauses, connect the camera to the computer with a USB data cable.
3. In ZFlashKit choose **Install → Choose File…**, select `zf-fenestra-c301-loader.zplugin` from the extracted folder, verify the camera model, firmware and check result, click **Start Install**, and wait for **Plugin Installed**. Flashing is very fast, taking about **1 second**.
4. Wait until the tool confirms installation and verification before disconnecting USB; switch the power to OFF and remove the battery and SD card.

### 2. Put the Core and Port files on the SD card

With the camera off, remove the card and connect it to the computer through a card reader. Copy the **entire `FENESTRA` folder** from the extracted package to the root of the main SD card (full-size SD, slot 0); if a folder of the same name already exists, merge and keep existing settings and virtual NVM. Do not rename files or change the directory layout; the card must contain at least:

```text
<SD card root>/
└── FENESTRA/
    ├── BOOT.BIN              # Core file (FENESTRA root)
    ├── PORTS/
    │   └── P_6891ED.BIN      # Port file for Zf C3.01
    └── zf-demo.wlm           # official demo plugin (optional)
```

Eject the card safely, insert it into the Zf **full-size SD slot** (main slot), install the battery, and switch to ON to boot normally (**do not** hold the service-mode key combination). Press `MENU` and open the Setup Menu (wrench icon); seeing both **Fenestra** and **WonderLantern** entries means the framework loaded successfully. If an entry is missing, first check whether the `FENESTRA` folder is nested one level too deep.

### 3. Download and add plugins

1. Find the required `.wlm` under [`dist/<plugin>/`](dist/) in this repository, or click the link in the **Plugin** column of the [Plugin List](#plugin-list) above. Each plugin has feature documentation under `doc/<plugin>/`, and most also include a RUNBOOK and report.
2. With the camera off, remove the card and copy `<id>.wlm` into **`A:\FENESTRA\`** on the card (next to `BOOT.BIN`). **Do not rename the file** — the module ID is derived from the file name.
3. Keep only one version of each plugin (for example, do not leave old `zf-shutter.wlm` or `mf-conf.wlm` alongside the new version); otherwise two modules may load at the same time.
4. Plugins whose file names exceed 8 characters must be on an exFAT card (FAT32 rewrites long names to `~` short names and skips the module).

### 4. Enable, disable and delete plugins

- **Framework master switch**: `MENU → Setup Menu → Fenestra → Enable`, set to **On** (may show `Next On`), wait for saving to finish, then power off and on normally.
- **Enable / disable a plugin**: in `Fenestra → Modules`, find the plugin and enable or disable it, wait for saving to finish, then power off and on normally. Most plugins take effect after a reboot (e.g. resident modules `zf-batt-num`, `zf-shutter-count`); exceptions follow each plugin's documentation. Plugin settings pages are under `Setup → WonderLantern → <plugin>`.
- **Delete a plugin**: power off → remove the card → delete `A:\FENESTRA\<id>.wlm` (and any companion `.CFG` or preference files, if applicable) → reinsert the card and power on.
- See `doc/<plugin>/README.md` and `RUNBOOK.md` for plugin-specific steps and pass criteria.

### 5. Disabling the framework

- **Temporarily (keeping the flashed body loader)**:
  - Set `Fenestra → Enable` to **Off** (or `Next Off`) and reboot: the framework menu is still present, but no plugins are loaded at boot.
  - Or remove/rename the `FENESTRA` folder on the card (or use a card without a `FENESTRA` folder) and boot: the body loader finds no runtime files on the card and boots directly as official stock firmware, behaving like an unmodified camera. Use two cards — one with `FENESTRA`, one clean — to physically switch the framework and plugins on/off and avoid interruptions during important shoots.
- **Completely remove**: enter service mode and uninstall the body loader with ZFlashKit (next section).

### 6. Restoring official firmware

- **Recommended: ZFlashKit uninstall / Revert (~1 second)**: use the ZFlashCore service card to enter service mode (steps 1–2 of section 1) and connect ZFlashKit, then click the uninstall / Revert button to restore official firmware (ZFlashCore records the original bytes of every modified sector before flashing, so it can restore stock with one click). Disconnect USB and power off when done; removing or deleting the `FENESTRA` folder on the SD card is also recommended.
- **Alternative: in-camera firmware update**: use Nikon's built-in "Firmware version → Update" method to install the official Zf C 3.01 firmware and return to stock. It does not require service mode, but is slower than ZFlashKit.

## Directory Structure

```text
Zf-Fenestra-plugins/
├─ dist/                      # Built plugins: copy straight to the card
│  └─ <plugin>/
│     ├─ <id>.wlm            # Copy to card A:\FENESTRA\<id>.wlm
│     ├─ VERSION.txt         # Version / target / SHA-256
│     └─ SHA256SUMS.txt
├─ doc/                       # Docs: features, usage, reports, images
│  └─ <plugin>/
│     ├─ README.md           # Feature and usage guide
│     ├─ RUNBOOK.md          # On-camera steps, pass criteria, report-back items
│     ├─ 01-port-report.md   # Port/design report (evidence chain, risks)
│     └─ images/             # Screenshots, diagrams, etc. (if any)
└─ source/                    # Source: build, tests, evidence
   └─ <plugin>/
      ├─ README.md
      ├─ PROGRESS.md
      ├─ src/                # Module source
      ├─ tools/              # Build / host test / validation scripts
      └─ evidence/           # Build receipts, package validation, static evidence
```

## FAQ

**1. What happens if I remove the SD card while the camera is running?**

Answer: The framework keeps running, but plugins may encounter unexpected issues when reading files from the card. Removing the card during operation is not recommended.

**2. What happens if the SD card does not contain these files (e.g. I formatted the SD card on a computer)?**

Answer: The camera works normally and behaves just like unmodified official firmware. In fact, this lets you prepare two cards — one with the files and one without — and quickly switch the framework and plugins on/off physically by swapping cards, avoiding interruptions to important shoots caused by the framework.

**3. Something went wrong! What should I do?**

Answer: Try the following steps in order:

1. Power off, wait 10 seconds, then power on again (warm restart).
2. If the power switch does not respond, pull out the battery, wait 5 seconds, reinsert the battery and power on (cold restart).
3. If problems persist and you recently changed plugin files or SD-card files, click **Clear virtual NVM** in the Fenestra menu, then try a cold restart again.
4. If problems still persist, check again that all files are present and complete, and re-download and reinstall the relevant files.

If the problem is reproducible, please [open an issue](https://github.com/ZacharyHu0/Zf-Fenestra-plugins/issues) with the camera and lens used, the plugins involved, bug trigger conditions, and observed symptoms. If text is hard to describe, attach images or a video.

## Upstream & Provenance

- `zf-focal-length` functionality references `docs/features/focal-length.md` (`29-focal-length`, main commit `1539d147…`) of [QHXWL/zf-mods](https://github.com/QHXWL/zf-mods); the Zf module is an independent implementation in this repository (this repository contains no upstream firmware patch data).
- The `Hide on prime lens` switch and direct lens-class reading in `zf-focal-length` v2 are local extensions; the semantics of lens-class fields 0x1fb/0x1fc come from static disassembly of the stock Zf C3.01 EG (stock lens-name formatting function); this repository contains no firmware data.
- Fenestra v1.0 Zf baseline: tag `v1.0.0-zf-c301`.
- `zf-dx-fx` functionality references `modules/dx-fx` (main commit `6cd9846e…`, GPL-3.0-only) of [YCX81/z8-extended](https://github.com/YCX81/z8-extended).
- `zf-filmsim-hdf` functionality core references `modules/filmsim-hdf` (main commit `6cd9846e…`, GPL-3.0-only) of [YCX81/z8-extended](https://github.com/YCX81/z8-extended).
- `zf-ai-af` functionality core references `modules/ai-af` (main commit `6cd9846e854aca7760653dfca06279d20bd9af1d`, GPL-3.0-only) of [YCX81/z8-extended](https://github.com/YCX81/z8-extended).
- `zf-shutter-count` functionality references *On-Camera Real Shutter Count (fwver)* (GPL-3.0) of [BCLWC/Z502-Patch](https://github.com/BCLWC/Z502-Patch) (functionality and approach only; the Zf module is an independent implementation in this repository).

## License

Plugin source code is GPL-3.0-only by default (license/notice files are included in each plugin's source directory; see the root `LICENSE`).
