# CUBOT KINGKONG Dura — Mainline Linux & postmarketOS Port

Mainline **Linux 7.1-rc1** + **postmarketOS (edge, Phosh 0.59.0, Alpine `aarch64 musl`)** port for **CUBOT KINGKONG Dura** (Unisoc `UMS9230S` / `SC2730` / 8 GB RAM / 128 GB UFS).

> This repository intentionally tracks **only** our clean device trees, custom mainline drivers, surgical kernel patches, config fragments, image packing tools, `pmaports` skeleton, and sanitized userspace templates — **no** factory partition backups, **no** proprietary vendor `.ko`/`.bin` firmware blobs, and **no** credentials.

## Hardware Status (Stages 1–12 Verified Live)

| Subsystem | Hardware | Status | Notes |
|---|---|---|---|
| Boot / Storage | UFS `20200000.ufs` (`sda74` = 104.3 GiB) | Working | Slot `_b` (`boot_b` / `vendor_boot_b` / `init_boot_b`), `misc` `BCAB` `successful_boot=1` |
| Display | `GC7272H` 720×1640 MIPI DSI + `OCP2131` bias (`i2c5 0x3e`) | Working | `panel-galaxycore-gc7272h.c`, native SPRD DRM/DPU/DSI |
| GPU | ARM Mali-G57 MC1 (`Panfrost`) | Working | EGL 1.5, hardware-accelerated Phosh 0.59 |
| Touchscreen | `GC7272` SPI (`spi3`, IRQ `ap_gpio 144`, RST `ap_gpio 145`) | Working | `galaxycore-gc7272-spi.c` (trigger hostdownload + silent ESD heartbeat) |
| Wi-Fi 5 | `SC2355` (`2.4/5 GHz`, `802.11ac`) | Working | Fixed 5 GHz scan `skb_over_panic` & double unlock; managed by `NetworkManager` |
| Bluetooth 5.0 | `SC2355` (`hci0`, BlueZ 5.88) | Working | Fixed `sprd_sipc_sbuf` race, `btsprdsipc` drvdata race, and opcode `0x080f` |
| PMIC Watchdog | `SC2730` WDT (`0x40`, 300s) | Working | `sc27xx_wdt.c` disarms bootloader-armed 300s WDT & exposes `/dev/watchdog` |
| Charger & Fuel Gauge | `SCV89602D` (`i2c5 0x6b`) + `SC2730` FGU | Working | `scv89602d_charger.c`, BC1.2 detect (SDP 500 mA / DCP 1.5 A ≈ 7.5 W) |
| Camping Light | `HXY LN2403` (`pwm 1 @ 40000ns`, `ap_gpio 114`) | Working | `leds-ln2403.c`, registered as `white:torch` (Phosh Quick Settings toggle + slider) |
| Physical Buttons | Power (`pmic_eic 1`), Vol+ (`pmic_eic 4`), Vol- (`124`), Custom (`125`) | Working | All 4 IRQs verified live |
| USB Gadget | `musb` (`usb0` ECM + `ttyGS0` ACM) | Working | Pinned MAC in `00-usb-gadget.start` (`usb@64900000` is USB 2.0 only; no DP Alt Mode) |
| Remote & Agents | `Tailscale`, `wayvnc :5900`, `tmux`, `ripgrep`, `codex`, `opencode`, `Chromium` | Working | Wireless OTA flashing supported over Tailscale |
| OSK & Chinese Pinyin | `stevia 0.59.0` + `uim` + `librime 1.17` (`luna_pinyin_simp`) + `font-noto-cjk` | Working | `('xkb', 'us')` ↔ `('ibus', 'uim:cn')` via persistent `rime-uim-daemon` socket (`英`/`中` toggle, zero trailing space) |
| Audio | `AGDSP` + `VBC v4` + `SC2730` Codec + `AW87565` (`i2c4 0x5b`) | Working | `aw87xxx-pa.c` (`aw87xxx_acf.bin`), `&agcp_dma` `GIC_SPI 181` fix, ALSA UCM2 + PulseAudio `Speaker`/`Mic` verified (`1.00x` 48 kHz + 1 kHz loopback) |
| Rear Flash Torch | `AW3641` torch pin (`ap_gpio 63`) | Working | `gpio-leds` `rear:flash-torch` (`default-state = "off"`; omits high-current strobe `ap_gpio 138`) |
| Type-C Controller | `SC2150` (`i2c4 0x4e`, TCPCI 2.0) | Probed | `tcpci` bound (`/sys/class/typec/port0`, PD 3.0, `sink`/`device`-only, no `usb-role-switch`); `gpio-121` IRQ count stayed `0` — unplug/plug & role-switch pending |
| Type-C Audio Switch | `HL5280` (`i2c4 0x42`, FSA4480-compatible) | Probed | `fsa4480` bound cleanly, initialized in safe USB mode |
| GNSS / Sensor Hub (`pmsys`) | `sprd,ums9230-pmsys`, `sprd,shub`, `sprd,gnss-sipc` | Pending | Drivers built-in (`stage13.config`, incl. `CONFIG_IIO_KFIFO_BUF=y` workaround for upstream Kconfig typo); keep `pm_bootcode.bin`/`pm_sys.bin` absent so `pmsys` stays `offline` — starting it with extracted `sp_ddr_bootcode` hung the system. `02-wcn-start.start` updated to resolve `btwf` by `name` (not hardcoded `remoteproc0`). |
| Other Extras | `sy65153` wireless charge, `slmnfc@28`, cameras, FP, LTE modem | Pending | `i2c-1/2/3` clean (no discrete sensors; `slmnfc` needs `ven` `ap_gpio 170`); `aon_i2c0` (`i2c-7`) needs `clk_hw_i2c` clock; `SPRD_MODEM_REMOTEPROC` disabled |

## Repository Layout

- `kernel/BASE_COMMIT.txt` — upstream base repo and commit (`4a5b97b82`)
- `kernel/files/` — 8 new mainline drivers & device trees (drop-in overlay)
- `kernel/patches/0001-kingkong-dura-mainline-fixes.patch` — minimal 20-file patch
- `kernel/configs/` — incremental config fragments (`stage1.config` .. `stage13.config`)
- `tools/` — Android Boot Image v4 packers (`pack_bootimg_v4.py`, `pack_slot_b_v4.py`)
- `pmaports/` — postmarketOS device & U-Boot packaging skeleton
- `rootfs-overlay/` — sanitized OpenRC, NetworkManager, udev, `wayvnc`, and `tmux` templates

## Reproducing the Kernel Build

1. Clone the base kernel at the commit in `kernel/BASE_COMMIT.txt`:
   ```sh
   git clone --depth 1 --branch ums9230 https://github.com/external-mirrors/ums9230-mainline-linux.git linux
   ```
2. Apply our patch and drop-in files:
   ```sh
   cd linux
   git apply /path/to/repo/kernel/patches/0001-kingkong-dura-mainline-fixes.patch
   cp -r /path/to/repo/kernel/files/* .
   ```
3. Merge config fragments (in order `stage1` → `stage13`) and build:
   ```sh
   cat defconfig /path/to/repo/kernel/configs/stage*.config > out/.config
   make O=out ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
   make O=out ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j$(nproc) Image sprd/ums9230-cubot-kingkong-dura-drm.dtb
   ```
4. Pack Slot B images with `tools/pack_slot_b_v4.py` (preserving existing `vendor_boot_b` `vrd`, `vrt`, and `bootconfig`).

> **Proprietary firmware required on device rootfs** (extract read-only from your own stock `vendor_dlkm_a` / firmware partitions — do **not** commit them):
> - `/lib/firmware/gcore_tp_fw.bin`
> - `/lib/firmware/sprd/wcnmodem.bin`
> - `/lib/firmware/sprd/wifi_board_config.bin`
> - `/lib/firmware/sprd/bt_config_pskey.bin`
> - `/lib/firmware/sprd/bt_config_rf.bin`
> - `/lib/firmware/aw87xxx_acf.bin` (extract from read-only `odm_a/firmware/`)

## Recommended Roadmap

1. **Repository hygiene** (done): keep every future stage as clean patches/commits here.
2. **Agent Web UI** (done): `04-opencode.start` binds `opencode serve` dynamically to Tailscale IP `:4096` (`opencode pair --url http://<ts-ip>:4096`).
3. **Touchscreen Chinese Pinyin** (done): `rime-uim-daemon` (`librime 1.17` + `luna_pinyin_simp`) + `rime-py.scm` overrides `uim`'s `py` IM over a Unix socket, giving `stevia 0.59` native `英`/`中` toggle, 20 Simplified Chinese phrase candidates, and zero trailing space.
   - Required packages: `stevia`, `font-noto-cjk`, `uim`, `uim-anthy` (needed by `stevia`'s `uim` init check), `librime`, `rime-plum-data`, `python3`.
   - Enable in GNOME input sources: `gsettings set org.gnome.desktop.input-sources sources "[('xkb', 'us'), ('ibus', 'uim:cn')]"`.
4. **Audio** (done): `AGDSP` / `VBC v4` / `SC2730` codec + `aw87xxx-pa.c` (`AW87565` @ `i2c4 0x5b`, lazy-loads `aw87xxx_acf.bin`) + ALSA UCM2 (`Speaker` + `Mic`) for PulseAudio.
   - Hardware quirk: `agcp_dma` (`56580000`) actually asserts **`GIC_SPI 181` (`hwirq 213`)**, not `180` (`212`) as declared in both upstream `ums9230.dtsi` and stock `dtb_a`. Overridden in `ums9230-cubot-kingkong-dura-drm.dts`.
   - Optional audio polish: `Earpiece` UCM2 device and routing `HL5280` (`i2c4 0x42`, now probed by `fsa4480`) to a full Type-C connector graph.
5. **Stage 12 peripherals** (done, live on `#17`): `rear:flash-torch`, `SC2150` TCPCI (`sink`/`device`-only), `HL5280` (`fsa4480`), `CONFIG_GNSS_SPRD=y`, and `i2c-1/2/3` bus discovery.
   - Note: never run `i2cdump -f` on live `4-004e` (`tcpci`) or probe `i2c-7` (`aon_i2c0`) while `clk_hw_i2c` is missing in `ums9230.dtsi` — doing so coincided with a userspace stall requiring a forced reboot.
6. **Stage 13 (`pmsys` / `sprd,shub` / GNSS)**: drivers compiled in (`stage13.config`, note `CONFIG_IIO_KFIFO_BUF=y` works around upstream `IIO_KFIFO_BUFFER` typo). Always match `remoteproc` devices by `name` (`02-wcn-start.start` fixed for `btwf`), because `pmsys` claims `remoteproc0`. Live-starting `pmsys` with the 124-byte `sp_ddr_bootcode` extracted from `uboot_a` + `pm_sys_a` hung the device — keep firmware files out of `/lib/firmware/sprd/` until bootcode/PM state is further analyzed.
7. **Userspace desktop polish & Ubuntu 24.04 ARM64 `distrobox` (`ubuntu-apps`)**:
   - **Wayland OSK & Keyring**: pass `--ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3 --password-store=basic` to Chromium, `opencode.desktop`, and Electron apps so `phosh-osk-stevia` (`text-input-v3`) works natively without stale GNOME Keyring prompts.
   - **Rootless `podman` + `distrobox`**: configure `/etc/subuid` + `/etc/subgid`, `rc-update add cgroups default`, `chmod 4755 /usr/bin/newuidmap /usr/bin/newgidmap`, and `rootfs-overlay/etc/local.d/06-podman-shared.start` (`mount --make-rshared /`). Native kernel `overlay` + `cgroups v2` work with no kernel changes.
   - **Container → Host browser bridge**: `rootfs-overlay/usr/local/bin/host-open-daemon` (auto-started by `07-host-open.start`, `0600` Unix socket `/run/user/1000/host-open.sock`, strict allowlist for `http://`, `https://`, `codex://`, `antigravity://`) paired with container `rootfs-overlay/usr/local/share/ubuntu-apps/xdg-open` (symlinked at `/usr/bin/xdg-open` inside `ubuntu-apps`). Used because `host-spawn` returns `127` without `xdg-desktop-portal` on Alpine/pmOS.
   - **Official ARM64 `.deb` apps**: install user-supplied `chatgpt_arm64.deb` (includes embedded `codex`) and `Antigravity.deb` (`antigravity-app`) inside `ubuntu-apps`, export with `distrobox-export --app`, and register `x-scheme-handler/codex` / `x-scheme-handler/antigravity` in `~/.config/mimeapps.list`.
   - **Phoc `scale-to-fit`**: enable per-app scaling for wide Electron windows so both portrait and landscape fit cleanly:
     ```sh
     for id in antigravity-app antigravity Antigravity ubuntu-apps-antigravity-app \
               chatgpt ChatGPT codex Codex ubuntu-apps-chatgpt; do
       gsettings set sm.puri.phoc.application:/sm/puri/phoc/application/$id/ scale-to-fit true
     done
     ```
   - **Stock Android 16 recovery**: Slot `_a` and `super` remain untouched; restoring stock only requires `fastboot set_active a` plus wiping/resetting `userdata`.
