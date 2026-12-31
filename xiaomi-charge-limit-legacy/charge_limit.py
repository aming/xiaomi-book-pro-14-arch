"""Read and verify the Xiaomi Book Pro 14 TM2424 firmware charge limit."""

import argparse
import fcntl
from pathlib import Path
import struct
import sys
import time

# The installer puts the reviewed WMI script next to this file, owned by root.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import set_charging_wmi as wmi


def check_device():
    dmi = Path("/sys/class/dmi/id")
    vendor = (dmi / "sys_vendor").read_text().strip()
    board = (dmi / "board_name").read_text().strip()
    if (vendor, board) != ("XIAOMI", "TM2424"):
        raise RuntimeError("This helper is for the Xiaomi TM2424 only.")

    battery = Path("/sys/class/power_supply/BAT0")
    if not battery.exists():
        raise RuntimeError("BAT0 is missing.")
    if (battery / "charge_control_end_threshold").exists():
        raise RuntimeError("A native charge limit is available. Use Omarchy's battery control.")

    devices = Path("/sys/bus/wmi/devices")
    for device in devices.glob("B60BFB48-3E5B-49E4-A0E9-8CFFE1B3434B*"):
        if (device / "object_id").read_text().strip() != "AA":
            continue
        for parent in device.resolve().parents:
            if parent.name.startswith("PNP0C14:"):
                path = Path("/sys/bus/acpi/devices") / parent.name / "path"
                if path.read_text().strip() in (r"\_SB_.PC00.WMID", r"\_SB.PC00.WMID"):
                    return
    raise RuntimeError("Could not confirm the Xiaomi WMID.WMAA firmware interface.")


def request(payload):
    raw = wmi.call_acpi(wmi.ACPI_METHOD, 0, 1, payload)
    reply = wmi.parse_result(raw)
    if not reply or reply[:2] != b"\x00\x80":
        raise RuntimeError(f"Firmware returned an unsuccessful or invalid reply: {raw!r}")
    return reply


def read_limit():
    reply = request(wmi.build_get_buf())
    if len(reply) < 10:
        raise RuntimeError("Incomplete charging threshold reply.")
    code = struct.unpack_from("<I", reply, 6)[0]
    if code not in (0, 1):
        raise RuntimeError(f"Unexpected charge mode {code}. Check the firmware setting first.")
    return 80 if code == 1 else 100


def set_limit(target):
    current = read_limit()
    if current != target:
        request(wmi.build_set_buf(wmi.THRESHOLD_MAP[target]))
        # Allow the embedded controller to latch the new value before reading it.
        time.sleep(0.2)
        current = read_limit()
        if current != target:
            raise RuntimeError(f"Requested {target}%, but firmware reports {current}%.")
    print(f"Firmware charge limit verified at {current}%.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["check", "get", "apply", "off", "verify"])
    action = parser.parse_args().action
    check_device()
    if action == "check":
        print("Verified Xiaomi TM2424 and WMID.WMAA device path.")
        return

    # The acpi_call module shares one response buffer across callers.
    with open("/run/xiaomi-charge-limit.lock", "a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if action in ("get", "verify"):
            current = read_limit()
            if action == "verify" and current != 80:
                raise RuntimeError(f"Expected 80%, but firmware reports {current}%.")
            print(f"Firmware charge limit is {current}%.")
        else:
            set_limit(80 if action == "apply" else 100)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError) as error:
        sys.exit(str(error))
