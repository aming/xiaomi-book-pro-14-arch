# Battery charging limit

Status: the 80% charging limit uses a local, out-of-tree Bitland WMI module override and its sysfs threshold. Omarchy does not supply either for TM2424.

The driver exposes `/sys/class/power_supply/BAT0/charge_control_end_threshold` and supports 40 through 100 in steps of 10. Other values round to the nearest step and clamp to 40–100 (for example, `85` becomes `90` and `20` becomes `40`). The file reads the configured cutoff, independent of the battery's current charge.

Run commands from the repository root.

## Install, update or reapply

The Bitland WMI override and 80% threshold are local configuration. Reapply them with the [Bitland WMI driver guide](../bitland-mifs-wmi/README.md):

```bash
./bitland-mifs-wmi/build-and-install.sh
./scripts/system-audit.sh
echo 80 | sudo tee /sys/class/power_supply/BAT0/charge_control_end_threshold
```

The installer handles the driver build and load; see the [driver guide](../bitland-mifs-wmi/README.md) for prerequisites, signature enforcement, rollback and kernel-update behavior. If the installed kernel already exposes working charge control and all three profiles, skip the override.

## Set and verify the limit

Read the current configured cutoff first:

```bash
cat /sys/class/power_supply/BAT0/charge_control_end_threshold
```

If Omarchy reports `unsupported` and this file exists, set the limit directly. Record the previous value first:

```bash
echo 80 | sudo tee /sys/class/power_supply/BAT0/charge_control_end_threshold
cat /sys/class/power_supply/BAT0/charge_control_end_threshold
```

The second command reads the value back from firmware. Check again after unplugging, waking and rebooting to verify persistence on your firmware. To restore the previous value, repeat the write with that number. Use `100` to allow full charging.

Verify the threshold and profile choices:

```bash
cat /sys/class/power_supply/BAT0/charge_control_end_threshold
cat /sys/firmware/acpi/platform_profile_choices
```

Expect `80` and `low-power balanced performance`.

Check the limit through both interfaces:

```bash
omarchy battery limit status
cat /sys/class/power_supply/BAT0/charge_control_end_threshold
```

If Omarchy reports `off`, run `omarchy battery limit on` and check again. If Omarchy reports `unsupported` while the sysfs threshold exists, set and verify the limit directly as above.

## Return to the packaged driver

Follow [Return to the packaged driver](../bitland-mifs-wmi/README.md#return-to-the-packaged-driver). Restore your desired charge threshold while the interface is still available. After reboot, run `./scripts/system-audit.sh`.

## Legacy ACPI helper

The legacy ACPI helper in `xiaomi-charge-limit-legacy/` is preserved for reference. It rejects machines that already expose a kernel charge threshold. It uses `acpi_call` and the reviewed firmware helper script; `setup.sh` installs its service and udev rule from [`configs/xiaomi-charge-limit.service`](../configs/xiaomi-charge-limit.service) and [`configs/90-xiaomi-charge-limit.rules`](../configs/90-xiaomi-charge-limit.rules). This machine uses the Bitland WMI driver override instead.

## Secure Boot and upstream status

- Secure Boot is disabled because of the out-of-tree override. See [Secure Boot](secure-boot.md).
- **P1 — Native charging limit and Secure Boot**: v3 reviewed December 28. Native battery charging support for TM2424 could eliminate the out-of-tree driver/ACPI dependency and allow Secure Boot. [Kernel patch series](https://lore-kernel.gnuweeb.org/all/20261228-b4-bitland-mifs-tm2424-v3-0-84f407de38f5%40gmail.com/T/)
- [ ] Verify the 80% charging limit after reboot and resume.
- [ ] Migrate to the native charging driver when released.
