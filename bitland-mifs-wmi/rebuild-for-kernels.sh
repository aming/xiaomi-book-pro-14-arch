#!/bin/sh
# Build the patched bitland-mifs-wmi module for every installed kernel that has headers.
set -eu

hook=0
case "${1:-}" in
    --hook) hook=1 ;;
    "") ;;
    *)
        echo "usage: $0 [--hook]" >&2
        exit 2
        ;;
esac

srcdir=/usr/src/bitland-mifs-wmi
[ -f "$srcdir/Makefile" ] || {
    echo "bitland-mifs-wmi: missing $srcdir/Makefile" >&2
    exit 1
}

built=0
for builddir in /usr/lib/modules/*/build; do
    [ -d "$builddir" ] || continue
    kver=${builddir#/usr/lib/modules/}
    kver=${kver%/build}
    case "$kver" in
        ""|backup) continue ;;
    esac
    [ -f "$builddir/Makefile" ] || continue

    echo "bitland-mifs-wmi: building for kernel $kver"
    make -C "$builddir" M="$srcdir" modules
    install -D -m 0644 "$srcdir/bitland-mifs-wmi.ko" \
        "/usr/lib/modules/$kver/updates/bitland-mifs-wmi.ko"
    depmod -a "$kver"
    make -C "$builddir" M="$srcdir" clean >/dev/null
    built=1
done

if [ "$built" -ne 1 ]; then
    if [ "$hook" -eq 1 ]; then
        echo "bitland-mifs-wmi: no matching kernel headers installed, skipping rebuild"
        exit 0
    fi
    echo "bitland-mifs-wmi: no kernel headers found" >&2
    exit 1
fi
