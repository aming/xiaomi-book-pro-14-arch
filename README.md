# Xiaomi Book Pro 14 on Omarchy

Setup notes for the 2026 Xiaomi Book Pro 14 (TM2424) on Omarchy. Run the commands below from the root of this checkout.

**Here for battery or power profile support?** The [Bitland WMI driver guide](bitland-mifs-wmi/README.md) covers the hardware checks, installation and removal. The driver works independently of desktop and dictation setup.

## Compatibility status

Baseline: 2026-12-30, based on verified findings from 2026-12-28.

### Current configuration

| Component | Configuration |
| --- | --- |
| Laptop | Xiaomi Book Pro 14 (TM2424) |
| CPU | Intel Core Ultra X7 358H |
| GPU | Intel Arc B390 |
| BIOS | `XMAPT4B0P0B0B` |
| Omarchy | `4.6.3-1` |
| Kernel | `7.3.11-1-omarchy` |
| Bootloader | systemd-boot |
| Secure Boot | Disabled |
| Intel LPMD | `0.1.1.r0.gb35a559-2` |
| Intel firmware | `20261124-1` |

### Hardware compatibility

| Feature | Status |
| --- | --- |
| PSR1 | Working |
| PSR2 | Disabled — permanent fix pending |
| Panel Replay | Disabled |
| FBC / Display C-states | Automatic |
| Intel LPMD | `Mode=-1`, configured |
| Thermald | Active |
| Keyboard | Native support |
| Touchpad | Native support |
| Fingerprint authentication | Working |
| Bluetooth | Working |
| Lid detection | Working |
| Suspend / resume | Working with WMI error `-42` |
| Wi-Fi resume | Latest test passed; intermittent issue |
| Fn+K | Not working |
| Keyboard backlight WMI | Error `-95` |
| Firmware power profiles | WMI errors |
| 80% battery charging limit | Local Bitland WMI module override (sysfs threshold) |
| Secure Boot | Disabled due to local out-of-tree driver override |

The legacy ACPI helper is kept in this repository for reference; this machine uses the local Bitland WMI driver override described in the [driver guide](bitland-mifs-wmi/README.md).

### Existing workarounds

| Workaround | Configuration | Source |
| --- | --- | --- |
| PSR1 only | `xe.enable_psr=1` | Local change (must recreate) |
| Disable Panel Replay | `xe.enable_panel_replay=0` | Local change (must recreate) |
| Disable Wi-Fi 7 | `iwlwifi disable_11be=Y` | Local change (must recreate) |
| Wi-Fi power saving | Disabled | Supplied by Omarchy |
| Wi-Fi firmware recovery | `fw_restart=Y` | Kernel/module default |
| Wi-Fi resume recovery | Manual recovery script | Local change (must recreate) |
| Battery charging limit | Bitland WMI module override (80% threshold) | Local change (must recreate) |
| Suspend mode | `s2idle` | Kernel/module default |
| Intel LPMD | `Mode=-1` | Supplied by Omarchy |

No additional workarounds are currently recommended. The steps below reapply local changes and verify the Omarchy-supplied and default settings.

### Restore and verify workarounds

#### Xe boot parameters (PSR1 and Panel Replay) — local change

This machine boots with `xe.enable_psr=1 xe.enable_panel_replay=0` (`cat /proc/cmdline`). Omarchy's systemd-boot setup assembles the command line from `/etc/kernel/cmdline`, its packaged defaults, and `/etc/cmdline.d/*.conf`. The two `xe.*` tokens currently sit at the end of `/etc/kernel/cmdline`.

On a fresh install, add them with Omarchy's named-group tool, then rebuild the boot entry. On this machine, first remove the two tokens from `/etc/kernel/cmdline` so the assembled command line does not list them twice; repeating the same values is harmless.

```bash
sudo omarchy-boot-cmdline set xe-display xe.enable_psr=1 xe.enable_panel_replay=0
sudo omarchy-boot-cmdline get xe-display
sudo omarchy-boot-rebuild
sudo reboot
```

After reboot verify both parameters are present:

```bash
grep -o 'xe\.[^ ]*' /proc/cmdline
```

Expect `xe.enable_psr=1` and `xe.enable_panel_replay=0`.

#### Disable Wi-Fi 7 (EHT) — local change

`/etc/modprobe.d/iwlwifi-disable-eht.conf` is not owned by a package. Omarchy 4.6.3-1 ships `/usr/share/omarchy/install/hardware/intel/fix-wifi7-eht.sh`, and its PCI check (`8086:e440`, `8086:272b`) matches this laptop's controller `8086:e440`. However, that script only runs during hardware provisioning (`omarchy apply hardware`), and Omarchy does not install it as package-managed configuration or reapply the generated file on updates. Recreate it if missing:

```bash
sudo tee /etc/modprobe.d/iwlwifi-disable-eht.conf >/dev/null <<'EOF'
# Disable Wi-Fi 7 (EHT) — broken RX rate adaptation
options iwlwifi disable_11be=Y
EOF
sudo reboot
```

After reboot verify the loaded option:

```bash
cat /sys/module/iwlwifi/parameters/disable_11be
```

Expect `Y`. To apply without rebooting, reload the module with `sudo modprobe -r iwlmvm iwlwifi && sudo modprobe iwlmvm` (this disconnects Wi-Fi).

#### Wi-Fi power saving — supplied by Omarchy

`/etc/NetworkManager/conf.d/omarchy-wifi-powersave.conf`, `/etc/udev/rules.d/99-omarchy-wifi-powersave.rules` and the dispatcher `/etc/NetworkManager/dispatcher.d/90-omarchy-wifi-powersave` are owned by `omarchy-settings 4.6.3-1`; `/usr/bin/omarchy-network-wifi-powersave` is owned by `omarchy 4.6.3-1`. No local file is needed; restore with `sudo pacman -S omarchy-settings` if these files are removed. Verify:

```bash
pacman -Qo /etc/NetworkManager/conf.d/omarchy-wifi-powersave.conf /etc/udev/rules.d/99-omarchy-wifi-powersave.rules
iw dev wlp0s20f3 get power_save
```

Expect both files to report a package owner and `Power save: off`. On battery, the Omarchy script only enables power save for allowlisted radios; this laptop's `8086:e440` is not allowlisted, so it stays off.

#### Wi-Fi firmware recovery (`fw_restart=Y`) — kernel/module default

`fw_restart` is the `iwlwifi` default (`modinfo -p iwlwifi` reports `default true`). No file under `/etc/modprobe.d` and no boot parameter sets it; no restore action is needed. Verify:

```bash
modinfo -p iwlwifi | grep '^fw_restart'
cat /sys/module/iwlwifi/parameters/fw_restart
```

Expect `default true` and `Y`.

#### Wi-Fi resume recovery — local change

`iwlwifi-reload.sh` is the local manual recovery script, copied into this checkout from `/home/aming/bin/iwlwifi-reload.sh`; Omarchy does not install it. The script accepts `recover` (default), `pre`, and `post`. Install it after a fresh install:

```bash
sudo install -m 755 iwlwifi-reload.sh /usr/local/bin/iwlwifi-reload.sh
```

Run it manually when Wi-Fi is down; it is a no-op when Wi-Fi is already connected:

```bash
sudo iwlwifi-reload.sh
```

or explicitly:

```bash
sudo iwlwifi-reload.sh recover
```

For optional automatic unload before suspend and reload/reconnect after resume, install the systemd-sleep hook:

```bash
sudo ln -sf /usr/local/bin/iwlwifi-reload.sh /etc/systemd/system-sleep/iwlwifi-reload.sh
```

The hook calls the script as `pre` and `post`: `pre` unloads `iwlmvm`/`iwlwifi`; `post` reloads the driver and waits for NetworkManager to reconnect.

#### Battery charging limit — local change

The Bitland WMI override and 80% threshold are local, out-of-tree configuration; Omarchy does not supply them for TM2424. Reapply with the [driver guide](bitland-mifs-wmi/README.md):

```bash
./bitland-mifs-wmi/build-and-install.sh
./check.sh
echo 80 | sudo tee /sys/class/power_supply/BAT0/charge_control_end_threshold
```

Verify the threshold and profile choices:

```bash
cat /sys/class/power_supply/BAT0/charge_control_end_threshold
cat /sys/firmware/acpi/platform_profile_choices
```

Expect `80` and `low-power balanced performance`. To return to the packaged driver, follow [Return to the packaged driver](bitland-mifs-wmi/README.md#return-to-the-packaged-driver).

#### Suspend mode (`s2idle`) — kernel/module default

No `mem_sleep_default` boot parameter and no local `/etc/systemd/sleep.conf.d` override are present; `s2idle` is the kernel default. No restore action is needed. Verify:

```bash
cat /sys/power/mem_sleep
```

Expect `[s2idle] deep`.

#### Intel LPMD (`Mode=-1`) — supplied by Omarchy

Omarchy's hardware setup installs `intel-lpmd 0.1.1.r0.gb35a559-2` and enables `intel_lpmd.service`. The package owns `/etc/intel_lpmd/intel_lpmd_config_F6_M204.xml`, which ships `<Mode>-1</Mode>`. No local change is needed; reinstall with `sudo pacman -S intel-lpmd` and `sudo systemctl enable --now intel_lpmd.service` if the file or service is missing. Verify:

```bash
pacman -Qo /etc/intel_lpmd/intel_lpmd_config_F6_M204.xml
grep -m1 '<Mode>' /etc/intel_lpmd/intel_lpmd_config_F6_M204.xml
systemctl is-active intel_lpmd.service
```

Expect the package owner, `<Mode>-1</Mode>`, and `active`.

### Upstream fixes to monitor

- **P1 — Native charging limit and Secure Boot**: v3 reviewed December 28. Native battery charging support for TM2424 could eliminate the out-of-tree driver/ACPI dependency and allow Secure Boot. [Kernel patch series](https://lore-kernel.gnuweeb.org/all/20261228-b4-bitland-mifs-tm2424-v3-0-84f407de38f5%40gmail.com/T/)
- **P1 — Permanent PSR2 fix**: Hardware tested December 17. Corrects vertical selective-update alignment to eight pixels; tested at 60 Hz and 120 Hz. Released-kernel inclusion remains unconfirmed. [Intel Xe patch discussion](https://lore-kernel.gnuweeb.org/intel-xe/179761526046.31843.4110081524481557580%404e37c511c3a2/T/)
- **P2 — Xiaomi WMI and Fn+K**: Maintainer review November 12. All four patches were applied to the maintainer's local review branch, addressing firmware profile mapping, AC/battery profiles, suspend/resume and Fn+K; they were not in a released kernel at that time. Released-kernel inclusion remains a separate milestone and still needs monitoring. [Maintainer confirmation](https://lists.openwall.net/linux-kernel/2026/11/12/2448)
- **P2 — Keyboard backlight error**: Addressed by the December 28 MIFS v3 patch series, which removes unsupported legacy firmware interfaces.
- **P3 — Wi-Fi resume stability**: Latest manual suspend test passed. Permanent resolution remains unconfirmed.
- **P3 — Panel Replay**: No confirmed permanent fix.

### Target configuration

| Feature | Now | Target |
| --- | --- | --- |
| Display power saving | PSR1 | PSR2 / Panel Replay |
| Secure Boot | Disabled | Enabled |
| Battery charge limit | Local WMI module override | Native kernel driver |
| Out-of-tree/DKMS dependency | Required | Removed |
| Fn+K | Not working | Native support |
| WMI resume | Error `-42` | Error-free |
| Keyboard backlight WMI | Error `-95` | Error-free |
| Wi-Fi resume | Recovery script available | Reliable native resume |

### Remaining tasks

- [ ] Verify 80% charging limit after reboot and resume
- [ ] Measure idle battery consumption
- [ ] Measure overnight suspend battery drain
- [ ] Verify PSR1 and FBC actual hardware activity
- [ ] Test long-duration Wi-Fi suspend/resume
- [ ] Migrate to native charging driver when released
- [ ] Re-enable Secure Boot after removing the out-of-tree dependency

The two most important outstanding developments are native Xiaomi battery charging support, to restore Secure Boot without sacrificing the 80% charging limit, and permanent PSR2 support. Both have promising upstream patches; neither has been confirmed in the installed kernel. Continue normal Omarchy updates and retain the existing workarounds; no additional system modifications are required at present.

This status consolidates previous findings and hardware tests. It does not include a fresh upstream search for December 29–30, and actual battery runtime remains unmeasured.

## 1. Check the laptop

```bash
./check.sh
```

This read-only report shows the board, kernel, driver, available profiles and battery limit. It also compares the installed driver files with the checkout. Missing local files are expected on a fresh install.

## 2. Power management

Look for a readable BAT0 end threshold and the profiles `low-power balanced performance`. If the installed kernel already provides both, try the standard controls before adding a driver override. Otherwise, follow the [TM2424 driver instructions](bitland-mifs-wmi/README.md) and run `./check.sh` again.

Choose the power profile for each power source. Omarchy stores the AC and battery choices separately:

```bash
omarchy powerprofiles list --active-state
omarchy powerprofiles set ac power-saver
omarchy powerprofiles set battery power-saver
```

Check the charge limit through both interfaces:

```bash
omarchy battery limit status
cat /sys/class/power_supply/BAT0/charge_control_end_threshold
```

If Omarchy reports `off`, run `omarchy battery limit on` and check again. If Omarchy reports `unsupported` while the sysfs threshold exists, the [driver guide](bitland-mifs-wmi/README.md#charge-limit) covers setting and verifying the limit directly.

## 3. Optional dictation

The [SenseVoice guide](sensevoice-npu/README.md) covers local  dictation with VoxType and OpenVINO on the Intel NPU. Its installer changes the VoxType transcription endpoint. Skip it to keep an existing backend.

## After a kernel update

Run `./check.sh` after reboot. Check that the module on disk and the loaded module have matching source versions, then verify the charge limit and power profile choices again. The [legacy ACPI helper](xiaomi-charge-limit-legacy) is preserved for reference. It rejects machines that already expose a kernel charge threshold.
