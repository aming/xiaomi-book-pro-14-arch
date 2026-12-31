# Battery and power profiles on the Xiaomi TM2424

This local build of `bitland-mifs-wmi` maps the TM2424 firmware's power modes to Linux platform profiles and exposes a battery end threshold. The kernel loads it from the `updates/` directory. The packaged module stays in the kernel tree.

Run these commands from the repository root. Check the board even if the laptop has the same retail name.

```bash
./scripts/system-audit.sh
```

The installer checks for vendor `XIAOMI`, board `TM2424` and headers for the running kernel. It also checks whether the running kernel enforces module signature verification for unsigned modules (`module.sig_enforce`, including the `CONFIG_MODULE_SIG_FORCE` default); if so, it exits before changing any files or unloading the driver because the override is unsigned. If a stock kernel already exposes working charge control and all three profiles, you can skip the override.

## Install or update

On Omarchy with the `linux-omarchy` kernel, install the build tools and matching headers. If the running kernel and headers are out of sync, update with `omarchy update` and reboot first.

```bash
omarchy pkg add base-devel linux-omarchy-headers
./bitland-mifs-wmi/build-and-install.sh
./scripts/system-audit.sh
```

The installer uses sudo to copy the source and Makefile into `/usr/src/bitland-mifs-wmi/`, install the rebuild helper, compile for installed kernels with headers, and install the pacman hook. It then reloads the driver. If the module is busy, reboot and check again. If loading the new override fails, the installer restores the previous on-disk module selection (removing the override on a first install), runs `depmod`, and reloads the previous driver; it exits nonzero and reports whether that driver was restored. If the previous driver cannot be reloaded, reboot to load the packaged module.

Check for a module path ending in `updates/bitland-mifs-wmi.ko`, matching source versions, and `low-power balanced performance`. The driver maps performance to full speed on AC and turbo on battery.

The [pacman hook](95-bitland-mifs-wmi.hook) runs when `linux-omarchy` or `linux-omarchy-headers` is installed or upgraded. It builds only for kernels whose headers are installed, so a kernel upgrade without headers is picked up once the matching headers arrive. When no matching headers are installed, the hook reports a skip and completes successfully; a manual rebuild without headers still fails. After a failed build, fix the reported error and retry with `sudo /usr/local/bin/rebuild-bitland-mifs-wmi`. That command uses the installed source. To pick up changes in this checkout, rerun the installer.

## Charge limit

```bash
cat /sys/class/power_supply/BAT0/charge_control_end_threshold
```

This reads the configured cutoff, independent of the battery's current charge. The driver supports 40 through 100 in steps of 10. Other values round to the nearest step and clamp to 40–100 (for example, `85` becomes `90` and `20` becomes `40`). If Omarchy reports `unsupported` and this file exists, you can set the limit directly. Record the previous value first.

```bash
echo 80 | sudo tee /sys/class/power_supply/BAT0/charge_control_end_threshold
cat /sys/class/power_supply/BAT0/charge_control_end_threshold
```

The second command reads the value back from firmware. Check again after unplugging, waking and rebooting to verify persistence on your firmware. To restore the previous value, repeat the write with that number. Use `100` to allow full charging.

## Return to the packaged driver

Restore your desired charge threshold while the interface is available. The following commands remove this installation's hook, helper, source files and compiled overrides for all installed kernels. Check the paths first if you maintain other builds under the same name.

```bash
sudo rm -f /etc/pacman.d/hooks/95-bitland-mifs-wmi.hook /usr/local/bin/rebuild-bitland-mifs-wmi
sudo rm -f /usr/src/bitland-mifs-wmi/{Makefile,bitland-mifs-wmi.c}
sudo rmdir /usr/src/bitland-mifs-wmi
for module in /usr/lib/modules/*/updates/bitland-mifs-wmi.ko; do
    [[ -f $module ]] || continue
    kernel_dir=${module%/updates/*}
    sudo rm -- "$module" && sudo depmod -a "${kernel_dir##*/}"
done
```

Reboot and run `./scripts/system-audit.sh`. On the reference kernel, the packaged module lives under `kernel/drivers/platform/x86/`.

To rebuild the remaining local workarounds after a reinstall, see the [battery charging limit guide](../docs/battery-charge-limit.md).
