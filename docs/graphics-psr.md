# Graphics and PSR

Status on the tested TM2424:

- PSR1: working.
- PSR2: disabled — permanent fix pending.
- Panel Replay: disabled; no confirmed permanent fix.
- FBC / Display C-states: automatic; actual hardware activity not yet verified.

## Xe boot parameters (PSR1 and Panel Replay) — local change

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

[`configs/kernel-parameters.conf`](../configs/kernel-parameters.conf) is a reference copy of the two parameters. Apply it with the Omarchy command above rather than copying the file directly.

## Upstream status

- **P1 — Permanent PSR2 fix**: hardware tested December 17. Corrects vertical selective-update alignment to eight pixels; tested at 60 Hz and 120 Hz. Released-kernel inclusion remains unconfirmed. [Intel Xe patch discussion](https://lore-kernel.gnuweeb.org/intel-xe/179761526046.31843.4110081524481557580%404e37c511c3a2/T/)
- **P3 — Panel Replay**: no confirmed permanent fix.

See [Upstream tracking](upstream-tracking.md) for all pending fixes.

## Remaining checks

- [ ] Verify PSR1 and FBC actual hardware activity.
- [ ] Move to PSR2 / Panel Replay once a permanent fix is confirmed in the installed kernel.
