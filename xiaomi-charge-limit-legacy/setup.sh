#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
config_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../configs" && pwd)

helper_dir=/usr/local/lib/xiaomi-charge-limit
package_manifest=$helper_dir/installed-packages
unit=xiaomi-charge-limit.service
rule=90-xiaomi-charge-limit.rules
unit_path=/etc/systemd/system/$unit
rule_path=/etc/udev/rules.d/$rule
lock_path=/run/xiaomi-charge-limit.lock
module_path=/sys/module/acpi_call
helper=(sudo /usr/bin/python3 -IB "$helper_dir/charge_limit.py")
action=${1:-install}

usage() {
  echo "Usage: bash setup.sh [check|install|get|off|uninstall [--legacy]]" >&2
  exit 2
}

remove_automation() {
  if [[ -f "$unit_path" ]]; then
    sudo systemctl disable --now "$unit"
  fi
  if [[ -f "$rule_path" ]]; then
    sudo rm -f -- "$rule_path"
    sudo udevadm control --reload-rules
  fi
  if [[ -f "$unit_path" ]]; then
    sudo rm -f -- "$unit_path"
    sudo systemctl daemon-reload
  fi
}

install_packages() {
  local planned package status=0
  local -a packages=(linux-omarchy-headers acpi_call-dkms)
  local -a missing=()
  planned=$(pacman -Sp --needed --print-format '%n' -- "${packages[@]}")
  while IFS= read -r package; do
    if [[ -n "$package" ]] && ! pacman -Q -- "$package" >/dev/null 2>&1; then
      missing+=("$package")
    fi
  done <<< "$planned"
  sudo install -d -m 0755 "$helper_dir"
  sudo touch -- "$package_manifest"
  omarchy pkg add "${packages[@]}" || status=$?
  for package in "${missing[@]}"; do
    if pacman -Q -- "$package" >/dev/null 2>&1; then
      printf '%s\n' "$package" | sudo tee -a "$package_manifest" >/dev/null
    fi
  done
  return "$status"
}

uninstall() {
  local package
  local -a owned=() installed=()
  if [[ -f "$package_manifest" ]]; then
    mapfile -t owned < <(sort -u -- "$package_manifest")
  elif [[ ${1:-} != --legacy && -d "$helper_dir" ]]; then
    echo "This installation has no package record. Package cleanup requires uninstall --legacy if setup installed acpi_call-dkms and dkms." >&2
  fi
  if [[ ${1:-} == --legacy ]]; then
    # Use only for the original installation that added these two packages.
    mapfile -t owned < <(printf '%s\n' "${owned[@]}" acpi_call-dkms dkms | sort -u)
  fi

  for package in "${owned[@]}"; do
    if pacman -Q -- "$package" >/dev/null 2>&1; then
      installed+=("$package")
    fi
  done

  remove_automation
  if [[ -f "$helper_dir/charge_limit.py" ]] &&
     [[ ! -e /sys/class/power_supply/BAT0/charge_control_end_threshold ]]; then
    if ! sudo modprobe acpi_call || ! "${helper[@]}" off; then
      echo "Could not verify that the firmware limit returned to 100%. Continuing software removal." >&2
    fi
  fi

  if (( ${#installed[@]} )); then
    # Let pacman preserve packages that are required by other installed software.
    sudo pacman -R -- "${installed[@]}"
    for package in "${installed[@]}"; do
      if [[ "$package" == acpi_call-dkms && -d "$module_path" ]]; then
        sudo rmmod acpi_call || echo "acpi_call is still loaded and will clear at reboot." >&2
      fi
    done
  fi
  if [[ -d "$helper_dir" ]]; then
    sudo rm -f -- "$helper_dir/charge_limit.py" "$helper_dir/set_charging_wmi.py" "$package_manifest"
    sudo rmdir -- "$helper_dir"
  fi
  if [[ -f "$lock_path" ]]; then
    sudo rm -f -- "$lock_path"
  fi
  echo "Xiaomi charge limit software removed."
}

case "$action" in
  uninstall)
    [[ $# == 1 || ( $# == 2 && $2 == --legacy ) ]] || usage
    uninstall "${2:-}"
    exit
    ;;
  check|install|get|off) [[ $# -le 1 ]] || usage ;;
  *) usage ;;
esac

# Xecuss/mibookpro14-powerlimit, commit f1b3cf0, MIT.
sha256sum --check --status <<< '2287e826fac0cbd514a66e2e3eaef22466218afdaf14ae0795ac431dc856a15f  set_charging_wmi.py' || {
  echo "The bundled Xiaomi ACPI script differs from the reviewed version." >&2
  exit 1
}
python3 -IB charge_limit.py check

if ! grep -Fq '[none]' /sys/kernel/security/lockdown; then
  echo "Kernel lockdown is active. The local acpi_call module cannot load." >&2
  exit 1
fi
if [[ "$action" == check ]]; then
  echo "Kernel lockdown is off. The firmware charge setting has not been queried."
  exit 0
fi

if [[ "$action" == install ]]; then
  systemd-analyze verify --recursive-errors=no --man=no "$config_dir/$unit"
  udevadm verify "$config_dir/$rule"
  install_packages
  if ! modinfo acpi_call >/dev/null 2>&1; then
    echo "acpi_call is missing for $(uname -r). Check dkms status and boot the installed Omarchy kernel." >&2
    exit 1
  fi
  sudo install -m 0644 charge_limit.py set_charging_wmi.py "$helper_dir/"
fi

sudo modprobe acpi_call
case "$action" in
  install)
    # Verify that firmware accepts the limit before enabling automatic writes.
    "${helper[@]}" apply
    sudo install -m 0644 "$config_dir/$unit" /etc/systemd/system/
    sudo install -m 0644 "$config_dir/$rule" /etc/udev/rules.d/
    sudo systemctl daemon-reload
    sudo udevadm control --reload-rules
    sudo systemctl enable "$unit"
    if ! sudo systemctl start "$unit" || ! "${helper[@]}" verify; then
      sudo systemctl disable --now "$unit"
      echo "Restore test failed. Automatic restore disabled. Check the limit with bash setup.sh get." >&2
      exit 1
    fi
    echo "Automatic restore enabled for boot, wake and AC reconnection."
    ;;
  get)
    "${helper[@]}" get
    ;;
  off)
    remove_automation
    "${helper[@]}" off
    ;;
esac
