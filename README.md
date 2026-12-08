# MT7902-WiFi-Kext (AMD Ryzen 7 Hackintosh)

Native macOS Wi-Fi 6 kernel extension and Bluetooth setup guide for the **MediaTek MT7902** wireless card on **AMD Ryzen 7** Hackintosh builds, supporting **macOS Tahoe (26)** and **macOS Sequoia (15)** via OpenCore.

> **Maintainer:** Shahin Sharkar (`jacksproject`)  
> **Repository:** [jacksproject/MT7902-WiFi-Kext](https://github.com/jacksproject/MT7902-WiFi-Kext)

---

## Project Status

| Component | Status | Notes |
| :--- | :--- | :--- |
| **Wi-Fi (MT7902)** | **Supported** | Native `IO80211` / `Skywalk` integration for macOS Tahoe (26) & Sequoia (15) on AMD Ryzen 7 |
| **Bluetooth (MT7902)** | **Supported** | Native macOS Bluetooth: kext USB-ID mask + MT7902 firmware in `/etc/bluetool` + `BlueToolFixup` (no `SimpleMtkBt*` kexts) |
| **AirDrop / AWDL** | **Not supported** | No `awdl0` interface and no AWDL transmit path exist yet (monitor-mode RX research only). See [Known issues](#known-issues--troubleshooting). |

---

## Architecture Overview

`MT7902WiFi.kext` combines two components into a single native macOS kext (no external menu-bar helper app required):

1. **Radio Driver (`MT7902MtkWlan`)**: Handles MediaTek firmware loading, DMA rings, 802.11 state machine, and Wi-Fi 6 (`802.11ax`) operations.
2. **Native Wi-Fi Layer (`MT7902AirWiFiLayer`)**: Implements `IO80211Controller`, `IO80211InfraInterface`, and the `IOSkywalkFamily` data path so macOS's native Wi-Fi stack (`airportd`, System Settings, Keychain, auto-join) drives the card directly.

*(Note: On MediaTek MT7902 combo cards, Wi-Fi operates over PCIe while Bluetooth operates over an internal USB interface and uses a separate USB firmware loader.)*

---

## Requirements & Compatibility

* **CPU Platform:** AMD Ryzen 7 (Desktop / Laptop with OpenCore AMD Vanilla patches)
* **Wireless Chipset:** MediaTek MT7902 (`14c3:7902`) — also matches `14c3:7922`, `14c3:0616`, `14c3:7961`, and `14c3:0608`
* **Supported macOS Versions:**
  * **macOS Tahoe (26)**
  * **macOS Sequoia (15)**
* **Bootloader Settings (OpenCore):**
  * `SecureBootModel`: `Disabled`
  * SIP partially disabled (`csr-active-config` = `0x00000A43`)
  * Remove or disable any conflicting wireless drivers (`SimpleMtkWlan`, `YYavicWiFi`, `itlwm`, `AirportItlwm`, etc.)

---

## Boot Arguments (`boot-args`)

Add your regulatory country code in `config.plist -> NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82 -> boot-args` (for example, `mt7902-cc=US`, `mt7902-cc=DE`, `mt7902-cc=BD`, `mt7902-cc=SA`):

| Boot-arg | Effect |
| :--- | :--- |
| `mt7902-cc=XX` | Sets your ISO 3166 two-letter country/regulatory code (unlocks full 2.4 GHz & 5 GHz channels; without it, only common channels 1–11 and 36–64 are enabled). |
| `-mt7902noverify` | Skips the strict macOS build-number check (for testing newer macOS Tahoe/Sequoia point releases; may kernel panic if `IO80211`/`Skywalk` layouts changed). |
| `mt7902-160=0` | Turns off the 160 MHz (VHT and HE) capabilities on the MT7902. They are on by default, and a per-boot fallback turns them off automatically after a failed or quickly dropped 160 MHz join. |
| `mt7902-bcnloss-log=1` | Diagnostic: logs the firmware's beacon-loss events (legacy 0x13, unified 0x0c) with their first 16 bytes, up to 64 per boot, to the kernel log. Does not change connection behaviour. Grep `log show --last boot "beacon-loss"`. |
| `mt7902-rts=BYTES` | Sets the RTS length threshold (0 to 2347). The default 2347 disables RTS for practical frame sizes. Lower values (for example 500) protect frames in dense or hidden-node environments at the cost of extra overhead. Test with and without, and compare throughput. |
| `-mt7902notxbatch` | Rings the TX DMA doorbell per packet again instead of once per batch (A/B test if TX stalls under load). |
| `mt7902-txstall=SEC` | Stability: if packets stay queued and the TX ring does not drain for SEC watchdog ticks (about 1 s each), reset the radio. `0` (default) = off, `10` is a reasonable value. Logs `TX stalled` when it fires. |
| `mt7902-160-drop=SEC` | Stability: window (0 to 120 s, default 10) after a 160 MHz join in which a link drop turns 160 MHz off for the boot. `0` disables the drop rule; the join-failure rule stays on. |
| `-mt7902nohe` | Disables Wi-Fi 6 (`802.11ax`) and connects in `802.11ac` mode. |
| `-mt7902off` | Loads the radio driver only without starting the native macOS Wi-Fi layer. |
| `-mt7902nobt` | Prevents the kext from writing Bluetooth NVRAM keys at boot. |
| `-mt7902nodrvavail` | Suppresses posting the boot-time driver-available event. |
| `mt7902-mon=CH` | Experimental (AWDL research): the radio's first enable starts in monitor mode on channel `CH` (AWDL social channels: 6, 44, 149) and logs AWDL frames. Wi-Fi is unusable while monitoring. |
| `mt7902_awdl=1` | Experimental: enables the AWDL staging code in the native layer (attaches the radio's monitor hook and publishes AWDL counters/frames to IORegistry). Does not create `awdl0` yet. |
| `mt7902-awdl-mon=CH` | With `mt7902_awdl=1`: put the radio in monitor mode on channel `CH` through the radio ABI. |
| `mt7902-awdl-passive=1` | With `mt7902_awdl=1`: sniff AWDL frames while Wi-Fi stays connected. Only the channel you are associated on is heard (no hopping). Untested. |
| `mt7902-awdl-hop=MS` | With `mt7902_awdl=1`: follow the AWDL master. The radio locks to the channel the last periodic sync frame (PSF) was heard on, re-checks once per learned PSF interval (about 110 TU), and after 4 silent periods scans 6 -> 44 -> 149 for 2 periods each. `MS` (100 or more) is only the minimum dwell. Implies monitor mode. Untested. |

> **Automatic Crash Guard:** If macOS encounters an issue while initializing the native Wi-Fi layer, the NVRAM guard (`mt7902-arm-guard`) automatically skips starting the native layer on the next boot so you can recover safely.

---

## How to Use: Wi-Fi (OpenCore Installation)

### 1. Prepare `EFI/OC/Kexts/`
1. Back up your working OpenCore EFI folder before making changes.
2. Download or compile `MT7902WiFi.kext` for your target macOS version (**macOS 26 Tahoe** or **macOS 15 Sequoia**).
3. Copy `MT7902WiFi.kext` into `EFI/OC/Kexts/`.
4. Ensure no older MediaTek Wi-Fi kexts remain in `EFI/OC/Kexts/`.

### 2. Configure `config.plist`
1. Open `EFI/OC/config.plist` in **ProperTree** or **OCAT**.
2. Add `MT7902WiFi.kext` under **`Kernel -> Add`**:
   ```xml
   <dict>
       <key>Arch</key>
       <string>x86_64</string>
       <key>BundlePath</key>
       <string>MT7902WiFi.kext</string>
       <key>Comment</key>
       <string>MT7902WiFi (MediaTek MT7902 Native Wi-Fi)</string>
       <key>Enabled</key>
       <true/>
       <key>ExecutablePath</key>
       <string>Contents/MacOS/MT7902WiFi</string>
       <key>MaxKernel</key>
       <string></string>
       <key>MinKernel</key>
       <string></string>
       <key>PlistPath</key>
       <string>Contents/Info.plist</string>
   </dict>
   ```
3. Set your country code in **`NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82 -> boot-args`**:
   ```text
   mt7902-cc=US
   ```
   *(Replace `US` with your two-letter country code; add `-mt7902noverify` only if testing on an unverified macOS Tahoe/Sequoia build).*
4. Set **`Misc -> Security -> SecureBootModel`** to `Disabled`.

### 3. Important Wi-Fi Settings on macOS
* **Keep Private Wi-Fi Address Enabled:** In **System Settings -> Wi-Fi -> Details**, leave **Private Wi-Fi Address** set to **Fixed** or **Rotating** (setting it to **Off** prevents joining networks).
* **Supported Security:** WPA2-Personal (`CCMP`) is supported. WPA3-only and 802.1X Enterprise networks are not yet supported.

### 4. Validate, Reboot & Verify
1. Validate `config.plist` using `ocvalidate`, save, and reboot.
2. Allow ~20–40 seconds after kernel boot for the native Wi-Fi layer to initialize.
3. Verify the kext is active in Terminal:
   ```bash
   kextstat | grep -i mt7902
   ```

---

## How to Enable Bluetooth (native, no SimpleMtkBt kexts)

The MT7902's Bluetooth is a separate USB device. `MT7902WiFi.kext` makes it look like `0489:E0D8` (the ID of the MT7922 that macOS's own `bluetoothd` already knows) and writes the two NVRAM values at boot. `bluetoothd` then powers the chip on and downloads the firmware itself from `/etc/bluetool/`. This is the same method as YYavicWiFi. **Do not use `SimpleMtkBtFw.kext` or `SimpleMtkBtPatcher.kext` together with it.**

> Status: this layout is the YYavicWiFi method applied to the MT7902 firmware. It has **not** been tested on MT7902 hardware by the person who assembled it. If it fails, see Troubleshooting below.

### Step 1: Kexts (`EFI/OC/Kexts` and `Kernel -> Add`, in this order)
1. `MT7902WiFi.kext` (already there for Wi-Fi)
2. `Lilu.kext`
3. `BlueToolFixup.kext` from BrcmPatchRAM (2.7.2 tested by YYavicWiFi, **unmodified**)

Remove `SimpleMtkBtFw.kext`, `SimpleMtkBtPatcher.kext`, and the `bluetoothInternalControllerInfo` / `bluetoothExternalDongleFailed` entries from `NVRAM -> Add` / `Delete` (the kext sets them; keeping them is harmless). You can also drop `-btlfxboardid -btlfxallowanyaddr` from `boot-args`.

### Step 2: Run the setup script once
Mount your EFI partition (needed on macOS 26), then from this folder:

```sh
sudo sh Bluetooth/setup-bluetooth.sh
# or: sudo sh Bluetooth/setup-bluetooth.sh /Volumes/EFI/EFI/OC/Kexts/BlueToolFixup.kext
```

It installs `BT_RAM_CODE_MT7902_1_1_hdr.bin` to `/etc/bluetool/` under **both** its own name and `BT_RAM_CODE_MT7922_1_1_hdr.bin` (the name `bluetoothd` asks for after the ID mask). Existing files are backed up as `.orig`; `--uninstall` restores them. On **macOS 26** it also makes the one-byte change in BlueToolFixup (`patch-bluetoolfixup.sh`, backup goes to your home folder). On macOS 15 that part is skipped. If you would rather not edit the kext, use the OpenCore `Kernel -> Patch` entry from the YYavicWiFi README instead.

### Step 3: USB map and cold boot
The Bluetooth USB port must be in your USB map as internal. Then **shut down completely** (cut power for ~30 s), start, and check System Information -> Bluetooth (`Transport: USB`, `State: On`).

### Troubleshooting
* Check what the kext did: `ioreg -l | grep mt7902-bt` (`=written` on first boot, then `=present`).
* Your USB ID is not `13D3:3579`? Check `ioreg -p IOUSB -l -w0 | grep -E '"(idVendor|idProduct)"'` (decimal) and add a personality like the `MT7902 Bluetooth 13D3:3579` one in `Source/MT7902MtkWlan/MT7902MtkWlan/Info.plist` (`idVendor`/`idProduct` = yours, merge values `1161`/`57560`), or use a plist-only `MtkBtIdMask.kext`.
* `bluetoothd` log shows `HCI initialization failed` / firmware errors: check `/etc/bluetool/` has the files and the USB ID is masked.
* macOS 26, log shows `HCI Transport is set to USB` without `SRS`: the BlueToolFixup byte is not changed yet (rerun the script).
* **If bluetoothd refuses the MT7902 on this native path** (it may check the chip ID itself), the fallback is the old method: `SimpleMtkBtFw` + `SimpleMtkBtPatcher` (jigyanshu-codes fork) and `-mt7902nobt`; run `sudo sh Bluetooth/setup-bluetooth.sh --uninstall` first.
* Without `SimpleMtkBtPatcher` there is no AirPods clock fix (AirPods may pause audio) - that patch only exists in the Lilu plugin.

---

## How to Compile from Source

### Prerequisites
* A Mac or Hackintosh running macOS with **full Xcode** installed (Command Line Tools alone are not sufficient).
* `MacKernelSDK` headers (included under `Source/MT7902MtkWlan/MacKernelSDK` and `Source/sdk26/MacKernelSDK`).

### Build Commands
1. Clone this repository and enter the `Source` directory:
   ```bash
   git clone https://github.com/jacksproject/MT7902-WiFi-Kext.git
   cd MT7902-WiFi-Kext/Source
   chmod +x build-mt7902.sh MT7902AirWiFiLayer/build.sh
   ```
2. **Build for macOS Tahoe (26):**
   ```bash
   DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer MT7902_MACOS=26 MT7902_VERSION=0.8.0 ./build-mt7902.sh release
   ```
3. **Build for macOS Sequoia (15):**
   ```bash
   DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer MT7902_MACOS=15 MT7902_VERSION=0.8.0 ./build-mt7902.sh release
   ```
4. The compiled kext bundle will be generated at:
   ```text
   Source/build-release/MT7902WiFi.kext
   ```

---

## AWDL research (experimental)

Radio ABI 7 adds monitor mode and a raw 802.11 RX tap (`yyRadioMonitor`, `yyRadioMonHook` in `mt7902_radio.h`). The radio counts management, action and AWDL frames (Apple OUI `00:17:F2`, type 8; PSF/MIF subtypes) and logs them; the layer can publish the counters and the last frames to IORegistry:

```
log show --last boot | grep "AWDL mon"
ioreg -l -w0 | grep -E "mt7902-awdl-(mon|frames)"
```

Status: untested monitor-mode RX only. There is no `awdl0` interface and no transmit path yet.

---

## Known issues & troubleshooting

> Source layout note: the build (`Source/build-mt7902.sh`) uses `Source/MT7902MtkWlan` and `Source/MT7902AirWiFiLayer`. `Source/YYavicMtkWlan` and `Source/YYavicAirWiFiLayer` are the unmodified upstream copy and are **not** built.

### AirDrop does not work
AirDrop needs AWDL (Apple Wireless Direct Link): an `awdl0` interface that transmits and receives vendor action frames (PSF/MIF) on the social channels with time-synchronised channel hopping. This kext has none of that yet: only passive AWDL frame counting (`mt7902_awdl=1`). The files listed in `REQUIREMENTS.md` (`AirportMtkAwdlInterface`, `AwdlNeighbors`) are not part of this repository. Until the roadmap item "AWDL: raw TX and the `awdl0` interface" is done, AirDrop (and Sidecar, Universal Control, AirPlay-to-Mac over AWDL) cannot work with this card. Use a network share, iCloud Drive, or a USB drive in the meantime.

### Bluetooth freezes
Bluetooth firmware and the HCI link are handled by `SimpleMtkBtFw` and `BlueToolFixup`, not by this kext. What this kext does touch:
* **USB ID personalities in `Info.plist`.** They rewrite the controller's USB ID to `0489:E0D8` so `bluetoothd` accepts it. If `SimpleMtkBtFw` only matches the original ID (for example `13d3:3579`), the rewrite can make it miss the device. Test by removing the `MT7902 Bluetooth ...` / `MT7922 Bluetooth ...` personalities and checking that `SimpleMtkBtFw`'s own plist lists the ID you actually have.
* **NVRAM keys.** Boot with `-mt7902nobt` to stop the kext writing `bluetoothInternalControllerInfo` / `bluetoothExternalDongleFailed`, and set them in `config.plist` instead (see above).
* **Workloop stalls (fixed in this revision).** Firmware command waits used to spin a CPU core for up to 3 s and the MCU ring-full wait had no time limit. Both are now bounded and yield the CPU after 5 ms, so a slow or stuck command no longer pins a core and the shared IO80211 workloop.
* **2.4 GHz coexistence.** There is no Wi-Fi/Bluetooth coexistence handling in this driver. Connect to a **5 GHz** network while using Bluetooth audio or a Bluetooth mouse, and avoid 40 MHz channels on 2.4 GHz.
* Always **cold boot** (full power-off, not restart) after changing Bluetooth kexts so the chip's firmware state is reset.

### Wi-Fi speed
* Set your country code (`mt7902-cc=XX`). Without it only channels 1-11 and 36-64 are enabled and DFS/upper 5 GHz channels are unavailable.
* Use a 5 GHz network with 80 MHz channels if you want the most predictable link. 160 MHz is on by default for the MT7902 and only takes effect against an access point that offers a 160 MHz channel. If a join at 160 MHz fails, or the link drops within 10 s of one, the driver turns 160 MHz off for the rest of that boot and logs `160 MHz off for this boot` (see `log show --last boot | grep "160 MHz"`). If it causes trouble, add `mt7902-160=0` to `boot-args`. The card is sold as 2x2 AX1800 (80 MHz), so 160 MHz support depends on the firmware and is not verified on this hardware.
* TX aggregation only starts after the access point accepts an ADDBA request, which can take several seconds after joining or after a failed attempt (the retry interval grows up to 30 s). Wait ~30 s before measuring upload speed.
* `-mt7902nohe` (802.11ac only) is a useful A/B test if 802.11ax throughput is unstable with your access point.
* If it is still slow, capture `log show --last boot | grep -i mwx` and `ioreg -l -w0 | grep -i mt7902` and open an issue; the radio statistics (TX ring-full, no-TXWI, MCU timeout counters) show whether the limit is in the driver or the air.

---

## Roadmap

* [x] Bring up MediaTek MT7902 Wi-Fi on AMD Ryzen 7 Hackintosh
* [x] Support macOS Tahoe (26) & macOS Sequoia (15) native Wi-Fi stack
* [x] Full `MT7902WiFi` rebrand (`MT7902WiFi.kext`, `mt7902-*` boot-args, build scripts, and GitHub Actions workflow)
* [x] Document MT7902 Bluetooth setup (`SimpleMtkBtFw` / `SimpleMtkBtPatcher` + `BlueToolFixup`)
* [x] AWDL: monitor mode + raw RX tap in the radio ABI (7), IORegistry bridge in the layer (untested)
* [ ] AWDL: raw TX (`yyRadioMonTx`) and the `awdl0` interface

---

## Credits & Acknowledgments

* **Maintainer:** **Shahin Sharkar** (`jacksproject`)
* **Base Bringup:** Special thanks to **[yusufcanyavic/YYavicWiFi](https://github.com/yusufcanyavic/YYavicWiFi)** by Yusufcan Yaviç for the base MT7922 bringup and native `IO80211` / `Skywalk` layer architecture.
* **Bluetooth Support (`SimpleMtkBt*` & `BlueToolFixup`):**
  * **[laobamac/SimpleMtkBtFw](https://github.com/laobamac/SimpleMtkBtFw)** (`SimpleMtkBtFw.kext` & `SimpleMtkBtPatcher.kext`) by `laobamac` for the MediaTek USB Bluetooth firmware loader and patcher.
  * **[jigyanshu-codes/SimpleMtkBtFw](https://github.com/jigyanshu-codes/SimpleMtkBtFw)** by `jigyanshu-codes` for patching `SimpleMtkBtFw` with MediaTek MT7902 (`0x7902`) firmware support.
  * **Acidanthera** (`BrcmPatchRAM` / `BlueToolFixup.kext` & `Lilu.kext`) for enabling third-party Bluetooth controllers on modern macOS.
* **Upstream Foundations:** Built upon `SimpleMtkWlan` (laobamac), `zxystd`'s macOS Wi-Fi framework, OpenBSD's `mwx` / `net80211`, and Acidanthera's `MacKernelSDK`.

---

## License

This project is licensed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)** — see the [LICENSE](LICENSE) file for full details.

* **Native Wi-Fi Layer (`Source/MT7902AirWiFiLayer`), Build Scripts & Rebrand Changes:** Licensed under `GPL-3.0-or-later`.
* **Radio Driver Base (`Source/MT7902MtkWlan`):** Retains its upstream `GPL-2.0-or-later` and OpenBSD `BSD` / `ISC` license notices as authoritative for their respective files.
* **Firmware Blobs (`FwBinary.cpp`):** Embedded MediaTek firmware is redistributed under MediaTek's firmware redistribution terms (not covered by GPL).
* **SDK Headers (`MacKernelSDK`):** Licensed under the **Apple Public Source License (APSL)** — see `MacKernelSDK/LICENSE.txt`.
