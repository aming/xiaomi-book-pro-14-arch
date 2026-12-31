# Xiaomi Book Pro 14 (TM2424) on Omarchy

Setup notes and compatibility tracking for the 2026 Xiaomi Book Pro 14 (TM2424) on Omarchy (Arch Linux). Tested baseline: Omarchy `4.6.3-1`, kernel `7.3.11-1-omarchy`, BIOS `XMAPT4B0P0B0B`, Secure Boot disabled. Full inventory: [Hardware compatibility](docs/hardware-compatibility.md).

The guides separate tested configurations, local workarounds that must be recreated, Omarchy-supplied settings, and pending upstream fixes. Run commands from the root of this checkout.

**Here for battery or power profile support?** The [Bitland WMI driver guide](bitland-mifs-wmi/README.md) covers the hardware checks, installation and removal. The driver works independently of desktop and dictation setup.

## Documentation

- [Hardware compatibility](docs/hardware-compatibility.md) — baseline configuration, compatibility table, existing workarounds, target state and remaining tasks.
- [Graphics and PSR](docs/graphics-psr.md) — PSR1/PSR2, Panel Replay and the `xe.*` boot parameters.
- [Power management](docs/power-management.md) — platform profiles, Intel LPMD, Thermald, suspend mode and open measurements.
- [Wi-Fi resume](docs/wifi-resume.md) — Wi-Fi 7 disable, power saving, firmware recovery and resume recovery script.
- [Battery charging limit](docs/battery-charge-limit.md) — local Bitland WMI override, 80% sysfs threshold and legacy ACPI helper.
- [Secure Boot](docs/secure-boot.md) — why it is disabled and the path to re-enabling it.
- [Upstream tracking](docs/upstream-tracking.md) — pending kernel patches and their status.
- [Changelog](CHANGELOG.md)

## Component guides

- [Bitland WMI driver](bitland-mifs-wmi/README.md) — local charging-limit and platform-profile override.
- [Legacy ACPI charge limit](xiaomi-charge-limit-legacy) — preserved reference helper.
- [SenseVoice NPU dictation](sensevoice-npu/README.md) — optional local dictation with VoxType and OpenVINO.

## Quick start

### 1. Check the laptop

```bash
./scripts/system-audit.sh
```

This read-only report shows the board, kernel, driver, available profiles and battery limit. It also compares the installed driver files with the checkout. Missing local files are expected on a fresh install.

### 2. Power management

Look for a readable BAT0 end threshold and the profiles `low-power balanced performance`. If the installed kernel already provides both, try the standard controls before adding a driver override. Otherwise, follow the [TM2424 driver instructions](bitland-mifs-wmi/README.md) and run `./scripts/system-audit.sh` again.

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

If Omarchy reports `off`, run `omarchy battery limit on` and check again. If Omarchy reports `unsupported` while the sysfs threshold exists, the [driver guide](bitland-mifs-wmi/README.md#charge-limit) covers setting and verifying the limit directly. Details and restore steps are in [Power management](docs/power-management.md) and [Battery charging limit](docs/battery-charge-limit.md).

### 3. Optional dictation

The [SenseVoice guide](sensevoice-npu/README.md) covers local dictation with VoxType and OpenVINO on the Intel NPU. Its installer changes the VoxType transcription endpoint. Skip it to keep an existing backend.

## After a kernel update

Run `./scripts/system-audit.sh` after reboot. Check that the module on disk and the loaded module have matching source versions, then verify the charge limit and power profile choices again. The [legacy ACPI helper](xiaomi-charge-limit-legacy) is preserved for reference. It rejects machines that already expose a kernel charge threshold.
