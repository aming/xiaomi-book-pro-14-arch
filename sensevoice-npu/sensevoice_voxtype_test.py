"""One-shot, loopback-only VoxType test. No changes to the user's config."""
from email.parser import BytesParser
from email.policy import default
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import Thread
import io
import json
import os
import subprocess
import wave
import numpy as np
from sensevoice_speech import prepare, record, features, decode

def unpack(content_type, body):
    msg = BytesParser(policy=default).parsebytes(
        b"Content-Type: " + content_type.encode() + b"\r\n\r\n" + body)
    part = next(p for p in msg.iter_parts() if p.get_param("name",header="content-disposition")=="file")
    with wave.open(io.BytesIO(part.get_payload(decode=True))) as wav:
        if (wav.getframerate(),wav.getnchannels(),wav.getsampwidth()) != (16000,1,2):
            raise ValueError("Expected 16 kHz mono PCM16")
        samples = np.frombuffer(wav.readframes(wav.getnframes()),dtype="<i2")
    if not 0 < len(samples) <= 80800:
        raise ValueError("Expected a single five-second clip")
    return np.pad(samples,(0,80800-len(samples)))

class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        try:
            self.connection.settimeout(5)
            size = int(self.headers["Content-Length"])
            if not 0 < size < 500000:
                raise ValueError("Invalid request length")
            audio = unpack(self.headers["Content-Type"],self.rfile.read(size))
            net = self.server.net
            text = decode(net({"x":features(audio)})[net.output("logits")])
            self.server.transcript = text
            response = json.dumps({"text":text},ensure_ascii=False).encode()
            self.send_response(200)
            self.send_header("Content-Type","application/json")
            self.send_header("Content-Length",str(len(response)))
            self.end_headers()
            self.wfile.write(response)
        except Exception as exc:
            print("Bridge error",repr(exc))
            self.send_error(400)

def config(port):
    return f'''engine = "whisper"
[whisper]
mode = "remote"
remote_endpoint = "http://127.0.0.1:{port}"
remote_path = "/v1/audio/transcriptions"
remote_model = "sensevoice"
remote_api_key = "local-test"
remote_fallback = false
language = "yue"
'''

if __name__ == "__main__":
    with HTTPServer(("127.0.0.1",0),Handler) as server, TemporaryDirectory() as tmp:
        cfg = Path(tmp)/"config.toml"
        cfg.write_text(config(server.server_port))
        print("Preparing SenseVoice...",flush=True)
        server.net = prepare("NPU")
        print(server.net.get_property("EXECUTION_DEVICES"))
        clip = Path(tmp)/"test.wav"
        audio = record()
        with wave.open(str(clip),"wb") as wav:
            wav.setparams((1,2,16000,0,"NONE","NONE"))
            wav.writeframes(audio.tobytes())
        server.transcript = None
        Thread(target=server.serve_forever,daemon=True).start()
        try:
            result = subprocess.run(["voxtype","-c",str(cfg),"transcribe",str(clip)],
                env={**os.environ,"NO_PROXY":"127.0.0.1","no_proxy":"127.0.0.1"},
                stdout=subprocess.PIPE,text=True,timeout=45,check=True)
            print("VoxType returned",result.stdout.strip())
            if not server.transcript or server.transcript not in result.stdout:
                raise SystemExit("Could not verify a matching nonempty transcript")
            print("Verified VoxType → localhost → NPU → VoxType")
        finally:
            server.shutdown()
