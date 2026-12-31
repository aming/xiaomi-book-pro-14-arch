#!/bin/sh
# iwlwifi-reload.sh - recover or cycle the Intel Wi-Fi driver.
#
# Usage:
#   sudo iwlwifi-reload.sh            # recover: no-op if Wi-Fi is up;
#                                     #          else reset driver + reconnect
#   sudo iwlwifi-reload.sh recover    # same as above
#   sudo iwlwifi-reload.sh pre        # systemd-sleep pre-suspend action
#   sudo iwlwifi-reload.sh post       # systemd-sleep post-resume action
#
# After a firmware crash ("TOP Fatal error" / "Microcode SW error") the
# device restarts its own firmware for one to two minutes. Reloading the
# module during that loop just feeds the loop, and nmcli's radio state alone
# never triggers activation. So: reload once, then keep asking
# NetworkManager to activate a connection while the firmware settles.
# A NetworkManager restart and a PCI remove/rescan are fallbacks only.
#
# pre/post are for /etc/systemd/system-sleep/ hooks; they run as root.

set -u

if [ "$(id -u)" -ne 0 ]; then
    echo "$0: must run as root (try: sudo $(readlink -f "$0"))" >&2
    exit 1
fi

now() { date +%s; }

wifi_dev() {
    nmcli -t -f DEVICE,TYPE device 2>/dev/null | awk -F: '$2=="wifi"{print $1; exit}'
}

wifi_state() {
    nmcli -t -f DEVICE,STATE device 2>/dev/null |
        awk -F: -v d="${1:-}" '$1==d{print $2; exit}'
}

is_connected() {
    [ -n "${1:-}" ] && [ "$(wifi_state "$1")" = connected ]
}

module_loaded() {
    lsmod 2>/dev/null | awk -v m="$1" '$1==m{f=1} END{exit !f}'
}

# Wait up to N seconds for a Wi-Fi interface to appear.
wait_dev() {
    deadline=$(( $(now) + ${1:-10} ))
    while [ "$(now)" -lt "$deadline" ]; do
        [ -n "$(wifi_dev)" ] && return 0
        sleep 1
    done
    return 1
}

# Activate the device's best known connection once.
connect_once() {
    dev=$(wifi_dev)
    [ -n "$dev" ] || return 1
    nmcli --wait 15 device connect "$dev" >/dev/null 2>&1
}

# Keep asking NM to connect until the device activates or time runs out.
connect_wait() {
    deadline=$(( $(now) + ${1:-60} ))
    while [ "$(now)" -lt "$deadline" ]; do
        dev=$(wifi_dev)
        is_connected "$dev" && return 0
        [ -n "$dev" ] && connect_once
        sleep 5
    done
    is_connected "$(wifi_dev)"
}

unload_driver() {
    i=0
    while [ "$i" -lt 8 ]; do
        modprobe -r iwlmvm iwlwifi 2>/dev/null
        if ! module_loaded iwlmvm && ! module_loaded iwlwifi; then
            return 0
        fi
        i=$((i + 1))
        sleep 2
    done
    return 1
}

load_driver() {
    modprobe iwlmvm 2>/dev/null || modprobe iwlwifi
}

saved_profiles() {
    nmcli -t -f NAME,TYPE connection show 2>/dev/null |
        awk -F: '$2=="802-11-wireless"{print $1}'
}

# Force a PCI re-probe: the reset that still works when iwlmvm will not unbind.
pci_reset() {
    found=
    for d in /sys/bus/pci/drivers/iwlwifi/0000:*; do
        [ -e "$d" ] || continue
        found=1
        timeout 10 sh -c "echo 1 > '$d/remove'" 2>/dev/null || true
    done
    if [ -z "$found" ]; then
        modprobe -r iwlmvm iwlwifi 2>/dev/null || true
        sleep 2
    fi
    echo 1 > /sys/bus/pci/rescan 2>/dev/null || true
    load_driver
    wait_dev 20
}

recover() {
    dev=$(wifi_dev)
    if is_connected "$dev"; then
        echo "Wi-Fi is up ($dev); nothing to do."
        return 0
    fi

    systemctl is-active --quiet NetworkManager || systemctl start NetworkManager
    nmcli radio wifi on >/dev/null 2>&1 || true
    echo "Wi-Fi is down; attempting recovery."

    # Cheap attempt first: radio was off or NM lost its retry budget without
    # the driver being wedged. Do not reload the module for that.
    if connect_wait 20; then
        echo "Wi-Fi recovered ($(wifi_dev))."
        return 0
    fi

    echo "reloading iwlwifi."
    if unload_driver; then
        load_driver || echo "  modprobe iwlmvm failed" >&2
        wait_dev 20 || echo "  Wi-Fi interface did not appear" >&2
    else
        echo "  driver will not unbind; forcing a PCI reset" >&2
        pci_reset
    fi

    # The firmware restarts itself for a minute or two after a crash. A
    # second reload only restarts that loop, so wait it out and ask NM to
    # connect; the link comes up once the firmware stabilizes.
    if connect_wait 150; then
        echo "Wi-Fi recovered ($(wifi_dev))."
        return 0
    fi

    echo "restarting NetworkManager."
    systemctl restart NetworkManager
    if connect_wait 45; then
        echo "Wi-Fi recovered ($(wifi_dev))."
        return 0
    fi

    echo "forcing a PCI reset."
    pci_reset || true
    if connect_wait 90; then
        echo "Wi-Fi recovered ($(wifi_dev))."
        return 0
    fi

    if [ -z "$(saved_profiles)" ]; then
        echo "error: Wi-Fi did not recover; no saved Wi-Fi network to activate" >&2
    else
        echo "error: Wi-Fi did not recover" >&2
    fi
    return 1
}

pre() {
    if ! unload_driver; then
        echo "$0: failed to unload iwlmvm/iwlwifi" >&2
        return 1
    fi
}

post() {
    load_driver || { echo "$0: failed to load iwlmvm" >&2; return 1; }
    wait_dev 20 || echo "$0: Wi-Fi interface did not appear" >&2
    connect_wait 120 || { echo "$0: Wi-Fi did not reconnect" >&2; return 1; }
}

case "${1:-recover}" in
    recover)
        recover
        ;;
    pre)
        pre
        ;;
    post)
        post
        ;;
    *)
        echo "usage: $0 [recover|pre|post]" >&2
        exit 2
        ;;
esac
