# Hardware compatibility

Baseline: 2026-12-30, based on verified findings from 2026-12-28. This consolidates previous findings and hardware tests. It does not include a fresh upstream search for December 29–30, and actual battery runtime remains unmeasured.

## Current configuration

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

## Hardware compatibility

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

The 80% charging limit is the local Bitland WMI override described in [Battery charging limit](battery-charge-limit.md). Secure Boot is disabled because of that override; see [Secure Boot](secure-boot.md). WMI errors and pending patches are tracked in [Upstream tracking](upstream-tracking.md).

The legacy ACPI helper is kept in `xiaomi-charge-limit-legacy/` for reference; this machine uses the local Bitland WMI driver override described in the [driver guide](../bitland-mifs-wmi/README.md).

## Existing workarounds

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

No additional workarounds are currently recommended. The topic guides reapply local changes and verify the Omarchy-supplied and default settings:

- [Graphics and PSR](graphics-psr.md)
- [Power management](power-management.md)
- [Wi-Fi resume](wifi-resume.md)
- [Battery charging limit](battery-charge-limit.md)
- [Secure Boot](secure-boot.md)

## Check the laptop

Run from the repository root:

```bash
./scripts/system-audit.sh
```

This read-only report shows the board, kernel, driver, available profiles and battery limit. It also compares the installed driver files with the checkout. Missing local files are expected on a fresh install.

## After a kernel update

Run `./scripts/system-audit.sh` after reboot. Check that the module on disk and the loaded module have matching source versions, then verify the charge limit and power profile choices again. The [legacy ACPI helper](../xiaomi-charge-limit-legacy) is preserved for reference. It rejects machines that already expose a kernel charge threshold.

## Target configuration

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

## Remaining tasks

- [ ] Verify 80% charging limit after reboot and resume
- [ ] Measure idle battery consumption
- [ ] Measure overnight suspend battery drain
- [ ] Verify PSR1 and FBC actual hardware activity
- [ ] Test long-duration Wi-Fi suspend/resume
- [ ] Migrate to native charging driver when released
- [ ] Re-enable Secure Boot after removing the out-of-tree dependency

See [Upstream tracking](upstream-tracking.md) for the pending fixes behind these tasks.
