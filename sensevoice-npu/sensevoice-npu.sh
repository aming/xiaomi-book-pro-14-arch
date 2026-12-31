#!/bin/bash
set -euo pipefail
umask 077
cd "$(dirname "$0")"
app=$HOME/.local/share/sensevoice-npu
units=$HOME/.config/systemd/user
unit=$units/sensevoice-npu.service
drop=$units/voxtype.service.d/sensevoice-npu.conf
cfg=$HOME/.config/voxtype/config.toml
state=$HOME/.local/state/sensevoice-npu
ctl() { systemctl --user "$@"; }
health() { curl --noproxy '*' -fsS --max-time 5 http://127.0.0.1:18765/health; }
restore_config() {
    [[ -f $app/original.toml ]] || return 0
    install -m 600 "$app/original.toml" "$cfg"
    rm -f "$app/original.toml"
}
remove_bridge() {
    rm -f "$drop"
    ctl daemon-reload
    restore_config
    ctl restart voxtype.service || true
    ctl stop sensevoice-npu.service || true
    rm -f "$unit" "$app/token" "$app/installed"
    ctl daemon-reload
}
render_config() {
    python - "$1" "$2" "$app/token" <<'PY'
import re
import sys
import tomllib

src, dst, key_file = sys.argv[1:4]
with open(src, "rb") as f:
    cfg = tomllib.load(f)
if cfg.get("engine") not in ("sensevoice", "whisper"):
    sys.exit('Expected top-level engine = "sensevoice" (or a consolidated config).')
whisper = cfg.get("whisper", {})
if whisper.get("remote_api_key") or whisper.get("remote_provider"):
    sys.exit("Conflicting remote credentials or preset. Original config unchanged.")

lines = open(src, encoding="utf-8").read().splitlines()


def bounds(name):
    start = next((i for i, l in enumerate(lines) if l.strip() == f"[{name}]"), None)
    if start is None:
        if lines and lines[-1] != "":
            lines.append("")
        lines.append(f"[{name}]")
        return len(lines) - 1, len(lines)
    end = next(
        (i for i in range(start + 1, len(lines)) if re.match(r"^\s*\[[^\]]+\]", lines[i])),
        len(lines),
    )
    return start, end


def set_key(section, key, value):
    start, end = bounds(section)
    for i in range(start + 1, end):
        if re.match(rf"^\s*{re.escape(key)}\s*=", lines[i]):
            lines[i] = f"{key} = {value}"
            return
    lines.insert(start + 1, f"{key} = {value}")


for i, line in enumerate(lines):
    if re.match(r"^\s*engine\s*=", line):
        lines[i] = 'engine = "whisper"'
        break
else:
    sys.exit("Missing top-level engine setting.")

set_key("whisper", "mode", '"remote"')
set_key("whisper", "remote_endpoint", '"http://127.0.0.1:18765"')
set_key("whisper", "remote_path", '"/v1/audio/transcriptions"')
set_key("whisper", "remote_model", '"sensevoice"')
set_key("whisper", "remote_fallback", "false")
set_key("whisper", "remote_api_key_file", f'"{key_file}"')
set_key("whisper", "language", '"yue"')
set_key("dictation", "source", '"cloud"')
set_key("dictation", "cloud_engine", '"remote"')
start, end = bounds("dictation")
if not any(re.match(r"^\s*local_engine\s*=", l) for l in lines[start + 1:end]):
    set_key("dictation", "local_engine", '"sensevoice"')

with open(dst, "w", encoding="utf-8") as f:
    f.write("\n".join(lines).rstrip("\n") + "\n")
PY
}
validate_rendered() {
    local file=$1 actual
    for pair in engine=whisper dictation.source=cloud dictation.cloud_engine=remote \
                dictation.local_engine=sensevoice whisper.mode=remote \
                whisper.remote_endpoint=http://127.0.0.1:18765 whisper.language=yue; do
        actual=$(voxtype -c "$file" config get "${pair%%=*}")
        if [[ $actual != "${pair#*=}" ]]; then
            echo "Unexpected setting $pair got $actual"
            return 1
        fi
    done
}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
case ${1:-check} in
check)
    render_config "$cfg" "$tmp/config"
    validate_rendered "$tmp/config"
    echo "Validated VoxType routing to 127.0.0.1:18765. No installation changes."
    exit ;;
status)
    ctl is-active sensevoice-npu.service
    ctl is-active voxtype.service
    health; echo; exit ;;
undo)
    [[ -f $app/installed ]] || { echo 'No managed installation found'; exit 1; }
    remove_bridge
    echo "VoxType is back on your normal configuration. Cache and venv retained."
    exit ;;
install) ;;
*) echo "Options: check | install | status | undo"; exit 2 ;;
esac
[[ ! -e $unit && ! -e $drop && ! -e $app/installed && ! -e $app/token ]] || { echo 'Existing installation detected'; exit 1; }
ctl is-active --quiet voxtype.service || { echo 'Start your usual VoxType service first.'; exit 1; }
render_config "$cfg" "$tmp/config"
validate_rendered "$tmp/config"
mkdir -p "$app" "$units/voxtype.service.d" "$state/backups"
install -m 600 "$cfg" "$state/backups/config-$(date +%Y%m%d-%H%M%S).toml"
install -m 600 "$cfg" "$app/original.toml"
cp sensevoice_{speech,server}.py "$app/"
uv venv --python 3.12 --allow-existing "$app/venv"
uv pip install --python "$app/venv/bin/python" 'openvino==2026.5.1'
rollback() {
    trap - ERR INT TERM
    echo 'Startup failed. Removing bridge and returning to normal VoxType.'
    remove_bridge
    exit 1
}
trap rollback ERR INT TERM
install -m 600 "$tmp/config" "$cfg"
touch "$app/installed"
python -c 'import secrets;print(secrets.token_hex(32))' > "$app/token"
cat > "$unit" <<'UNIT'
[Unit]
Description=SenseVoice Cantonese on Intel NPU
PartOf=voxtype.service graphical-session.target
[Service]
Type=notify
TimeoutStartSec=300
ExecStart=%h/.local/share/sensevoice-npu/venv/bin/python -u %h/.local/share/sensevoice-npu/sensevoice_server.py
Restart=on-failure
RestartSec=5
UMask=0077
UNIT
ctl daemon-reload
ctl start sensevoice-npu.service
before=$(health)
python - "$tmp/test.wav" <<'PY'
import sys, wave
with wave.open(sys.argv[1], 'wb') as w:
    w.setparams((1, 2, 16000, 0, 'NONE', 'NONE'))
    w.writeframes(bytes(32000))
PY
# Some versions report an empty transcript as an error. Verify the request itself.
env -u VOXTYPE_WHISPER_API_KEY NO_PROXY=127.0.0.1 no_proxy=127.0.0.1 \
    voxtype transcribe "$tmp/test.wav" || true
after=$(health)
[[ $after == 'sensevoice-npu-ready '* && $before != "$after" ]] || rollback
cat > "$drop" <<'UNIT'
[Unit]
Wants=sensevoice-npu.service
After=sensevoice-npu.service
[Service]
UnsetEnvironment=VOXTYPE_WHISPER_API_KEY
Environment=NO_PROXY=localhost,127.0.0.1
Environment=no_proxy=localhost,127.0.0.1
UNIT
ctl daemon-reload
ctl restart voxtype.service
sleep 3
ctl is-active --quiet sensevoice-npu.service
ctl is-active --quiet voxtype.service
health; echo
trap - ERR INT TERM
echo "Ready. Try your regular dictation shortcut."
