#!/bin/sh
# MT7902WiFi - one-time Bluetooth setup for the MediaTek MT7902 (macOS 15 and 26).
# No SimpleMtkBtFw / SimpleMtkBtPatcher needed: macOS's own bluetoothd loads the
# firmware, the same way YYavicWiFi does it for the MT7922.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# MT7902WiFi.kext already does the USB ID mask (13D3:3579 -> 0489:E0D8) and the
# NVRAM values. This script does what a kext cannot:
#
#   1. installs the MT7902 Bluetooth firmware into /etc/bluetool (needs sudo).
#      bluetoothd treats the masked device as an MT7922 and asks for
#      BT_RAM_CODE_MT7922_1_1_hdr.bin, so the MT7902 firmware is installed under
#      that name (and under its own name too). Any existing file is backed up.
#   2. on macOS 26 only: makes the one-byte change in BlueToolFixup
#      (see patch-bluetoolfixup.sh).
#
#   sudo sh setup-bluetooth.sh [/path/to/BlueToolFixup.kext]
#   sudo sh setup-bluetooth.sh --uninstall      (restores the backups)
#
# BLUETOOL_DIR can point somewhere else for testing.

set -eu
SRCNAME=BT_RAM_CODE_MT7902_1_1_hdr.bin
ALIAS=BT_RAM_CODE_MT7922_1_1_hdr.bin
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/$SRCNAME"
DEST="${BLUETOOL_DIR:-/etc/bluetool}"

if [ -z "${BLUETOOL_DIR:-}" ] && [ "$(id -u)" -ne 0 ]; then
    echo "Run with sudo:  sudo sh $0" >&2; exit 1
fi

if [ "${1:-}" = "--uninstall" ]; then
    for f in $SRCNAME $ALIAS; do
        if [ -f "$DEST/$f.orig" ]; then mv -f "$DEST/$f.orig" "$DEST/$f"; echo "Restored $f"
        elif [ -f "$DEST/$f" ] && cmp -s "$SRC" "$DEST/$f"; then rm -f "$DEST/$f"; echo "Removed $f"; fi
    done
    exit 0
fi

[ -f "$SRC" ] || { echo "error: $SRCNAME not found next to this script" >&2; exit 1; }

# --- 1. firmware ---
mkdir -p "$DEST"
for f in $ALIAS $SRCNAME; do
    if [ -f "$DEST/$f" ] && cmp -s "$SRC" "$DEST/$f"; then
        echo "Already installed: $DEST/$f"; continue
    fi
    if [ -f "$DEST/$f" ] && [ ! -f "$DEST/$f.orig" ]; then
        mv "$DEST/$f" "$DEST/$f.orig"; echo "Backed up existing $f -> $f.orig"
    fi
    cp "$SRC" "$DEST/$f"; chmod 644 "$DEST/$f"
    echo "Installed: $DEST/$f"
done

# --- 2. BlueToolFixup (macOS 26 = Darwin 25 and newer) ---
if [ "$(uname -r | cut -d. -f1)" -lt 25 ]; then
    echo "macOS 15 or older: BlueToolFixup needs no change."
    echo "Cold boot (full power-off) and check: System Information -> Bluetooth."
    exit 0
fi
KEXT="${1:-${BTFIXUP_KEXT:-}}"
if [ -z "$KEXT" ]; then
    FOUND=""; N=0
    for k in /Volumes/*/EFI/OC/Kexts/BlueToolFixup.kext /Volumes/*/OC/Kexts/BlueToolFixup.kext; do
        [ -d "$k" ] && { FOUND="$k"; N=$((N + 1)); }
    done
    if [ "$N" -eq 1 ]; then KEXT="$FOUND"; echo "Found BlueToolFixup: $KEXT"
    else
        echo "macOS 26: could not find BlueToolFixup.kext on a mounted EFI partition ($N matches)." >&2
        echo "Mount your EFI and run: sudo sh $0 /Volumes/EFI/EFI/OC/Kexts/BlueToolFixup.kext" >&2
        exit 4
    fi
fi
if [ -n "${SUDO_USER:-}" ]; then HOME=$(eval echo "~$SUDO_USER"); export HOME; fi
sh "$HERE/patch-bluetoolfixup.sh" "$KEXT"
echo "Cold boot (full power-off) and check: System Information -> Bluetooth."
