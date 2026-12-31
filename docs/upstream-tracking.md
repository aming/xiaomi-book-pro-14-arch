# Upstream tracking

Status consolidated 2026-12-30 from findings through 2026-12-28. This does not include a fresh upstream search for December 29–30. Recheck the linked threads and update statuses after kernel releases or after testing a new kernel.

- **P1 — Native charging limit and Secure Boot**: v3 reviewed December 28. Native battery charging support for TM2424 could eliminate the out-of-tree driver/ACPI dependency and allow Secure Boot. [Kernel patch series](https://lore-kernel.gnuweeb.org/all/20261228-b4-bitland-mifs-tm2424-v3-0-84f407de38f5%40gmail.com/T/)
- **P1 — Permanent PSR2 fix**: hardware tested December 17. Corrects vertical selective-update alignment to eight pixels; tested at 60 Hz and 120 Hz. Released-kernel inclusion remains unconfirmed. [Intel Xe patch discussion](https://lore-kernel.gnuweeb.org/intel-xe/179761526046.31843.4110081524481557580%404e37c511c3a2/T/)
- **P2 — Xiaomi WMI and Fn+K**: maintainer review November 12. All four patches were applied to the maintainer's local review branch, addressing firmware profile mapping, AC/battery profiles, suspend/resume and Fn+K; they were not in a released kernel at that time. Released-kernel inclusion remains a separate milestone and still needs monitoring. [Maintainer confirmation](https://lists.openwall.net/linux-kernel/2026/11/12/2448)
- **P2 — Keyboard backlight error**: addressed by the December 28 MIFS v3 patch series, which removes unsupported legacy firmware interfaces.
- **P3 — Wi-Fi resume stability**: latest manual suspend test passed. Permanent resolution remains unconfirmed.
- **P3 — Panel Replay**: no confirmed permanent fix.

The two most important outstanding developments are native Xiaomi battery charging support, to restore Secure Boot without sacrificing the 80% charging limit, and permanent PSR2 support. Both have promising upstream patches; neither has been confirmed in the installed kernel. Continue normal Omarchy updates and retain the existing workarounds; no additional system modifications are required at present.

## Related guides

- [Hardware compatibility](hardware-compatibility.md)
- [Graphics and PSR](graphics-psr.md)
- [Power management](power-management.md)
- [Wi-Fi resume](wifi-resume.md)
- [Battery charging limit](battery-charge-limit.md)
- [Secure Boot](secure-boot.md)
