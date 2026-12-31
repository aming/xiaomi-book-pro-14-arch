# Secure Boot

Status: disabled because this machine uses the local out-of-tree `bitland-mifs-wmi` module override.

## Why it is disabled

The driver installer checks whether the running kernel enforces module signature verification for unsigned modules (`module.sig_enforce`, including the `CONFIG_MODULE_SIG_FORCE` default). If enforcement is active, it exits before changing files or unloading the driver because the override is unsigned. See the [Bitland WMI driver guide](../bitland-mifs-wmi/README.md).

No module-signing workflow for the override is documented or tested here. The target path is native kernel support rather than signing the local module.

## Target path

Native battery charging support for TM2424 could eliminate the out-of-tree driver/ACPI dependency and allow Secure Boot. The P1 MIFS v3 patch series was reviewed on December 28; released-kernel inclusion remains unconfirmed. [Kernel patch series](https://lore-kernel.gnuweeb.org/all/20261228-b4-bitland-mifs-tm2424-v3-0-84f407de38f5%40gmail.com/T/). See [Upstream tracking](upstream-tracking.md).

## Re-enable checklist (not yet tested)

- [ ] Migrate to the native charging driver when released.
- [ ] Remove the local out-of-tree module, pacman hook and rebuild helper using [Return to the packaged driver](../bitland-mifs-wmi/README.md#return-to-the-packaged-driver).
- [ ] Re-enable Secure Boot in firmware.
- [ ] Verify the charge threshold, platform profile choices, suspend/resume and keyboard backlight.

## Legacy helper and kernel lockdown

The legacy ACPI helper in `xiaomi-charge-limit-legacy/` refuses to run when kernel lockdown is active because the local `acpi_call` module cannot load. This machine uses the Bitland WMI driver override instead; see [Battery charging limit](battery-charge-limit.md).
