#!/usr/bin/env bash
# Read-only inventory. Run before installing anything and after kernel updates.
set -eu
cd -- "$(dirname -- "$0")/.."

show_file() {
    local value
    if ! value=$(cat "$2" 2>/dev/null); then
        value="unavailable"
    fi
    printf '%-23s %s\n' "$1" "$value"
}

compare_file() {
    local status
    if [[ ! -e $2 ]]; then
        status="missing"
    elif cmp -s "$1" "$2"; then
        status="matches checkout"
    else
        status="different or unreadable"
    fi
    printf '  %s  %s\n' "$2" "$status"
}

show_file "Laptop" /sys/class/dmi/id/product_name
show_file "Board" /sys/class/dmi/id/board_name
show_file "BIOS" /sys/class/dmi/id/bios_version
kernel=$(uname -r)
printf '%-23s %s\n' "Kernel" "$kernel"
if command -v omarchy >/dev/null; then
    printf '%-23s %s\n' "Omarchy" "$(omarchy version)"
fi
if [[ -f /usr/lib/modules/$kernel/build/Makefile ]]; then
    echo "Kernel headers          present"
else
    echo "Kernel headers          missing for $kernel"
fi

module=$(modinfo -n bitland_mifs_wmi 2>/dev/null || echo unavailable)
printf '%-23s %s\n' "Module on disk" "$module"
if [[ -f $module ]]; then
    printf '%-23s %s\n' "On-disk source version" "$(modinfo -F srcversion "$module")"
fi
show_file "Loaded source version" /sys/module/bitland_mifs_wmi/srcversion
show_file "Profile choices" /sys/firmware/acpi/platform_profile_choices
show_file "Current profile" /sys/firmware/acpi/platform_profile
show_file "BAT0 charge limit (%)" /sys/class/power_supply/BAT0/charge_control_end_threshold

echo "Local driver installation"
cd bitland-mifs-wmi
compare_file bitland-mifs-wmi.c /usr/src/bitland-mifs-wmi/bitland-mifs-wmi.c
compare_file Makefile /usr/src/bitland-mifs-wmi/Makefile
compare_file rebuild-for-kernels.sh /usr/local/bin/rebuild-bitland-mifs-wmi
compare_file 95-bitland-mifs-wmi.hook /etc/pacman.d/hooks/95-bitland-mifs-wmi.hook
