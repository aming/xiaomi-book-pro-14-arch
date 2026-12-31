#!/bin/sh
# Install the TM2424 override and keep it built across Omarchy kernel updates.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
kernel=$(uname -r)

if [ "$(cat /sys/class/dmi/id/sys_vendor)" != XIAOMI ] ||
   [ "$(cat /sys/class/dmi/id/board_name)" != TM2424 ]; then
    echo "This installer targets the Xiaomi Book Pro 14 (TM2424)." >&2
    exit 1
fi

if [ ! -f "/usr/lib/modules/$kernel/build/Makefile" ]; then
    echo "Missing headers for $kernel. Install matching headers and boot that kernel first." >&2
    exit 1
fi

# sig_enforce reflects both CONFIG_MODULE_SIG_FORCE and module.sig_enforce=1.
signature_enforced=0
sig_enforce=/sys/module/module/parameters/sig_enforce
if [ -r "$sig_enforce" ]; then
    case "$(cat "$sig_enforce")" in
        Y|y|1) signature_enforced=1 ;;
    esac
else
    for config in "/usr/lib/modules/$kernel/build/.config" "/boot/config-$kernel"; do
        [ -r "$config" ] || continue
        if grep -Fqx 'CONFIG_MODULE_SIG_FORCE=y' "$config"; then
            signature_enforced=1
            break
        fi
    done
fi

if [ "$signature_enforced" -eq 1 ]; then
    echo "This kernel enforces module signature verification for unsigned modules" >&2
    echo "(module.sig_enforce is enabled, from CONFIG_MODULE_SIG_FORCE or the" >&2
    echo "module.sig_enforce=1 kernel parameter). The bitland-mifs-wmi override is" >&2
    echo "unsigned and would be rejected. Nothing was installed or unloaded." >&2
    exit 1
fi

backup_dir=$(mktemp -d)
trap 'rm -rf "$backup_dir"' 0

kernels=
for builddir in /usr/lib/modules/*/build; do
    [ -d "$builddir" ] || continue
    kver=${builddir#/usr/lib/modules/}
    kver=${kver%/build}
    case "$kver" in
        ""|backup) continue ;;
    esac
    [ -f "$builddir/Makefile" ] || continue
    kernels="$kernels $kver"
done

for kver in $kernels; do
    module=/usr/lib/modules/$kver/updates/bitland-mifs-wmi.ko
    if [ -f "$module" ]; then
        cp -- "$module" "$backup_dir/$kver.ko"
    fi
done

sudo install -D -m 0644 "$here/bitland-mifs-wmi.c" /usr/src/bitland-mifs-wmi/bitland-mifs-wmi.c
sudo install -D -m 0644 "$here/Makefile" /usr/src/bitland-mifs-wmi/Makefile
sudo install -D -m 0755 "$here/rebuild-for-kernels.sh" /usr/local/bin/rebuild-bitland-mifs-wmi
sudo /usr/local/bin/rebuild-bitland-mifs-wmi
sudo install -D -m 0644 "$here/95-bitland-mifs-wmi.hook" /etc/pacman.d/hooks/95-bitland-mifs-wmi.hook

if [ -d /sys/module/bitland_mifs_wmi ] && ! sudo modprobe -r bitland_mifs_wmi; then
    echo "The module is still in use. Reboot to load the installed override." >&2
    exit 1
fi

if ! sudo modprobe bitland_mifs_wmi; then
    echo "Failed to load the new bitland_mifs_wmi override. Rolling back." >&2
    rollback_failed=0
    for kver in $kernels; do
        module=/usr/lib/modules/$kver/updates/bitland-mifs-wmi.ko
        backup="$backup_dir/$kver.ko"
        if [ -f "$backup" ]; then
            if ! sudo install -D -m 0644 "$backup" "$module"; then
                rollback_failed=1
            fi
        else
            if ! sudo rm -f "$module"; then
                rollback_failed=1
            fi
        fi
        if ! sudo depmod -a "$kver"; then
            rollback_failed=1
        fi
    done

    if [ -d /sys/module/bitland_mifs_wmi ]; then
        if ! sudo modprobe -r bitland_mifs_wmi; then
            rollback_failed=1
        fi
    fi
    if sudo modprobe bitland_mifs_wmi && [ -d /sys/module/bitland_mifs_wmi ]; then
        if [ "$rollback_failed" -eq 0 ]; then
            echo "The previous bitland_mifs_wmi driver was restored." >&2
        else
            echo "The previous bitland_mifs_wmi driver was restored, but some on-disk rollback steps failed." >&2
        fi
    else
        echo "The previous bitland_mifs_wmi driver could not be restored. Reboot to load the packaged driver." >&2
    fi
    exit 1
fi
