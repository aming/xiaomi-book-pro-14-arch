# Wi-Fi resume

Status: the latest manual suspend test passed, but the issue is intermittent. A permanent resolution is unconfirmed.

The tested controller is `8086:e440`. Run commands from the repository root.

## Disable Wi-Fi 7 (EHT) — local change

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

## Wi-Fi power saving — supplied by Omarchy

`/etc/NetworkManager/conf.d/omarchy-wifi-powersave.conf`, `/etc/udev/rules.d/99-omarchy-wifi-powersave.rules` and the dispatcher `/etc/NetworkManager/dispatcher.d/90-omarchy-wifi-powersave` are owned by `omarchy-settings 4.6.3-1`; `/usr/bin/omarchy-network-wifi-powersave` is owned by `omarchy 4.6.3-1`. No local file is needed; restore with `sudo pacman -S omarchy-settings` if these files are removed. Verify:

```bash
pacman -Qo /etc/NetworkManager/conf.d/omarchy-wifi-powersave.conf /etc/udev/rules.d/99-omarchy-wifi-powersave.rules
iw dev wlp0s20f3 get power_save
```

Expect both files to report a package owner and `Power save: off`. On battery, the Omarchy script only enables power save for allowlisted radios; this laptop's `8086:e440` is not allowlisted, so it stays off.

## Wi-Fi firmware recovery (`fw_restart=Y`) — kernel/module default

`fw_restart` is the `iwlwifi` default (`modinfo -p iwlwifi` reports `default true`). No file under `/etc/modprobe.d` and no boot parameter sets it; no restore action is needed. Verify:

```bash
modinfo -p iwlwifi | grep '^fw_restart'
cat /sys/module/iwlwifi/parameters/fw_restart
```

Expect `default true` and `Y`.

## Wi-Fi resume recovery — local change

`scripts/wifi-recovery.sh` is the repository copy of the local manual recovery script originally from `/home/aming/bin/iwlwifi-reload.sh`; Omarchy does not install it. The script accepts `recover` (default), `pre`, and `post`:

- `recover` is a no-op when Wi-Fi is already connected. Otherwise it reloads the driver and keeps asking NetworkManager to reconnect, with a NetworkManager restart and PCI reset as fallbacks. After a firmware crash (`TOP Fatal error` / `Microcode SW error`) the device restarts its own firmware for one to two minutes; the script waits that out instead of repeatedly reloading the module.
- `pre` unloads `iwlmvm`/`iwlwifi` before suspend.
- `post` reloads the driver and waits for NetworkManager to reconnect after resume.

Install it after a fresh install:

```bash
sudo install -m 755 scripts/wifi-recovery.sh /usr/local/bin/wifi-recovery.sh
```

Run it manually when Wi-Fi is down:

```bash
sudo wifi-recovery.sh
```

or explicitly:

```bash
sudo wifi-recovery.sh recover
```

For optional automatic unload before suspend and reload/reconnect after resume, install the systemd-sleep hook:

```bash
sudo ln -sf /usr/local/bin/wifi-recovery.sh /etc/systemd/system-sleep/wifi-recovery.sh
```

## Upstream status and remaining checks

- **P3 — Wi-Fi resume stability**: latest manual suspend test passed. Permanent resolution remains unconfirmed. See [Upstream tracking](upstream-tracking.md).
- [ ] Test long-duration Wi-Fi suspend/resume.
- [ ] Move to reliable native resume once a fix is confirmed.
