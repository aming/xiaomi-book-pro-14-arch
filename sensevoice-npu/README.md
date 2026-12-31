# SenseVoice NPU for Omarchy

Local Cantonese dictation using VoxType, SenseVoice Small FP32 and Intel AI Boost. Keep using your regular Omarchy dictation shortcut. VoxType records audio and types the result. A local Python service prepares the audio, runs the neural network on the NPU through OpenVINO, and decodes the text.

## Check the running service

For a fresh setup, start with [installation](#install-on-a-compatible-machine). The installer copies the service files into your home directory, so the running service does not depend on this checkout. Keep the checkout for `check`, `undo` and diagnostics.

Run from the repository root:

```bash
cd sensevoice-npu
bash sensevoice-npu.sh status
journalctl --user -u sensevoice-npu -f
```

Expect two `active` lines and `sensevoice-npu-ready` followed by a request count. Dictate a sentence while watching the journal. Press Ctrl+C to stop following the log.

```text
Ready ['NPU.0'] [84, 34]
NPU: 4.14s audio in 39 ms
```

`NPU.0` identifies the OpenVINO execution device. The numbers in brackets are the loaded window sizes in feature frames. The example above took 60 ms including the VoxType request. Timings vary. A 0 ms entry can mean quiet audio was skipped. The request count includes silence and resets on service restart.

## How it works

```text
Omarchy shortcut → VoxType → http://127.0.0.1:18765/v1/audio/transcriptions
                                      ↓
                       SenseVoice on Intel NPU → text
```

VoxType may label this route **Cloud** or **Remote** because it uses the Whisper-compatible HTTP interface. The VoxType configuration points to loopback and disables remote fallback; **Local** in VoxType still selects the CPU SenseVoice model. The model is SenseVoice, with Cantonese (`yue`) and inverse text normalization enabled. Output may use simplified Chinese characters.

The server accepts mono 16 kHz PCM16 WAV uploads. It uses a roughly two-second window for short clips when available and a five-second window otherwise. Longer recordings split near quiet points. The current VoxType limit is 60 seconds. Padding and cuts can affect short phrases or words across boundaries. The service skips very quiet clips and fragments shorter than 100 ms.

The transcription endpoint requires a random bearer token. The local health endpoint returns readiness and a count without authentication. The bridge processes audio in memory and logs timings without transcript text. VoxType's own history and logging settings are separate.

## Install on a compatible machine

Tested on Omarchy with an Intel Core Ultra X7 358H, VoxType 1.4.0, Python 3.12 and OpenVINO 2026.5.1. The installer targets the default VoxType configuration and home-directory paths.

1. Install and start VoxType through Omarchy. Select SenseVoice Small FP32. Confirm that `~/.local/share/voxtype/models/sensevoice-small-fp32/` contains `model.onnx` and `tokens.txt`.
2. Ensure the Intel NPU driver, compiler and Level Zero loader are installed. The tested Arch packages were `intel-npu-driver`, `intel-npu-compiler` and `level-zero-loader`. You also need Bash, Python 3.11 or later for configuration checks, uv, curl and user systemd. Microphone tests use PipeWire's `pw-record`.
3. Verify that OpenVINO lists `NPU` and validate the routing configuration.

Run from the repository root:

```bash
cd sensevoice-npu
uv run --python 3.12 --with openvino==2026.5.1 python -c 'import openvino as ov; print(ov.Core().available_devices)'
bash sensevoice-npu.sh check
```
The check validates routing on a temporary copy and changes nothing. It expects a top-level `engine = "sensevoice"` and, under `[dictation]`, `local_engine = "sensevoice"` and `cloud_engine = "voxtype-cloud"` (a config already consolidated onto the local server is also accepted). `[whisper] language` is replaced with `"yue"`.

4. Install as your regular desktop user. The first run downloads dependencies and compiles the model. It restarts VoxType, so finish any active recording first.

```bash
bash sensevoice-npu.sh install
bash sensevoice-npu.sh status
```

The installer backs up the original configuration, writes the routing into `config.toml`, starts the bridge and sends a silent WAV through VoxType to check authenticated routing. It then adds a minimal systemd drop-in (dependency ordering and proxy bypass) and restarts VoxType. Failed startup checks trigger rollback, restoring the original configuration. The silent test verifies transport only. Use a real sentence to check recognition.

## Configuration and maintenance

The source directory and installed services both use the name `sensevoice-npu`.

| Location | Purpose |
| --- | --- |
| `~/.config/voxtype/config.toml` | VoxType settings, routing Cloud to the local bridge; Local remains the CPU SenseVoice model |
| `~/.local/share/sensevoice-npu/` | Installed scripts, virtual environment, private token and `original.toml` undo backup |
| `~/.config/systemd/user/sensevoice-npu.service` | NPU server |
| `~/.config/systemd/user/voxtype.service.d/sensevoice-npu.conf` | Starts the bridge with VoxType and keeps localhost out of proxies |
| `~/.cache/sensevoice-npu/` | Compiled OpenVINO models |
| `~/.local/state/sensevoice-npu/backups/` | Timestamped configuration backups |

Keep the token, `original.toml` and backups private. The installer updates `config.toml` once and saves the previous settings in `original.toml`; edits to `config.toml` now apply to the running service after a restart. Use Local in VoxType to switch back to CPU SenseVoice, or Cloud for the NPU bridge. Restarting VoxType also restarts the NPU service.

```bash
systemctl --user restart voxtype.service
journalctl --user -u sensevoice-npu -u voxtype -n 60 --no-pager
```

If startup fails, check the journal for an unavailable NPU, a busy port 18765 or a configuration mismatch. If the UI reports Cloud, verify the actual endpoint with the following command.

```bash
voxtype setup remote --status
```

### Return to normal VoxType

Run from the repository root:

```bash
cd sensevoice-npu
bash sensevoice-npu.sh undo
```

This removes the drop-in, service unit and token, restores `config.toml` from `original.toml`, and restarts VoxType with its original settings. Installed scripts, the virtual environment, cache and backups remain. Run `undo` before removing VoxType or reinstalling updated source files.

## Standalone diagnostics

Run these from the project directory. The microphone tests record about five seconds. Try saying **今日天氣好好，我想去飲茶。**

```bash
# Synthetic inference benchmark. Add --cpu-test for CPU only.
uv run --python 3.12 --with openvino==2026.5.1 sensevoice_probe.py

# Compare CPU and NPU transcripts from the same microphone recording.
uv run --python 3.12 --with openvino==2026.5.1 sensevoice_speech.py

# Test VoxType using a temporary server, config and WAV file.
uv run --python 3.12 --with openvino==2026.5.1 sensevoice_voxtype_test.py
```

The last test uses its own temporary port. Use the running service's journal to verify your regular shortcut. [sensevoice-npu.sh](sensevoice-npu.sh) manages deployment, [sensevoice_server.py](sensevoice_server.py) handles HTTP and chunking, and [sensevoice_speech.py](sensevoice_speech.py) handles audio features, model compilation and decoding.
