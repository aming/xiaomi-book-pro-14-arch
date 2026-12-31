# Power management

Run commands from the repository root unless a section says otherwise.

## Platform profiles

This machine uses the local `bitland-mifs-wmi` override, which maps the TM2424 firmware's power modes to Linux platform profiles. The driver maps performance to full speed on AC and turbo on battery. If the installed kernel already provides readable charge control and all three profiles, the override can be skipped; otherwise follow the [Bitland WMI driver guide](../bitland-mifs-wmi/README.md).

Check the current profile choices:

```bash
./scripts/system-audit.sh
```

Expect `low-power balanced performance`. Reapply the local driver override with:

```bash
./bitland-mifs-wmi/build-and-install.sh
./scripts/system-audit.sh
```

Choose the power profile for each power source. Omarchy stores the AC and battery choices separately:

```bash
omarchy powerprofiles list --active-state
omarchy powerprofiles set ac power-saver
omarchy powerprofiles set battery power-saver
```

## Intel LPMD — supplied by Omarchy

Omarchy's hardware setup installs `intel-lpmd 0.1.1.r0.gb35a559-2` and enables `intel_lpmd.service`. The package owns `/etc/intel_lpmd/intel_lpmd_config_F6_M204.xml`, which ships `<Mode>-1</Mode>`. No local change is needed; reinstall with `sudo pacman -S intel-lpmd` and `sudo systemctl enable --now intel_lpmd.service` if the file or service is missing. Verify:

```bash
pacman -Qo /etc/intel_lpmd/intel_lpmd_config_F6_M204.xml
grep -m1 '<Mode>' /etc/intel_lpmd/intel_lpmd_config_F6_M204.xml
systemctl is-active intel_lpmd.service
```

Expect the package owner, `<Mode>-1</Mode>`, and `active`.

## Thermald

Thermald is active on the tested configuration.

## Suspend mode — kernel/module default

No `mem_sleep_default` boot parameter and no local `/etc/systemd/sleep.conf.d` override are present; `s2idle` is the kernel default. No restore action is needed. Verify:

```bash
cat /sys/power/mem_sleep
```

Expect `[s2idle] deep`.

Suspend and resume work with WMI error `-42`; the error is tracked in [Upstream tracking](upstream-tracking.md).

## Battery charging limit

The 80% limit uses a local Bitland WMI module override and sysfs threshold. Omarchy does not supply it for TM2424. Installation, verification and removal are in [Battery charging limit](battery-charge-limit.md).

## Remaining measurements

- [ ] Measure idle battery consumption.
- [ ] Measure overnight suspend battery drain.
