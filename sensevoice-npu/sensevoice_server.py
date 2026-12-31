"""Local SenseVoice service for VoxType PCM16 WAV requests."""
from pathlib import Path
import secrets
import io, json, os, socket, wave
from email.parser import BytesParser
from email.policy import default
from http.server import BaseHTTPRequestHandler, HTTPServer
from time import perf_counter
import numpy as np
from sensevoice_speech import features, prepare, decode

WINDOW = 80800

def chunks(samples):
    # Prefer quiet 20 ms boundaries in the last second of each window.
    while len(samples) > WINDOW:
        # Leave at least half a second for the final window.
        end = min(80640, (len(samples)-8000)//320*320)
        region = samples[64000:end].astype(float).reshape(-1,320)
        cut = 64000 + 320 * np.argmin(np.mean(region**2,axis=1)) + 160
        yield samples[:cut]
        samples = samples[cut:]
    yield samples

def transcribe(nets, samples):
    parts = []
    for chunk in chunks(samples):
        if len(chunk) < 1600 or np.ptp(chunk.astype(float)) < 200:
            continue
        steps = 34 if 34 in nets and len(chunk) <= 32800 else 84
        net = nets[steps]
        padded = np.pad(chunk,(0,steps*960+160-len(chunk)))
        logits = net({"x":features(padded, steps)})[net.output("logits")]
        parts.append(decode(logits))
    return ''.join(parts)

def unpack(mime,body):
    msg = BytesParser(policy=default).parsebytes(b"Content-Type: "+mime.encode()+b"\r\n\r\n"+body)
    part = next(p for p in msg.iter_parts() if p.get_param("name",header="content-disposition")=="file")
    with wave.open(io.BytesIO(part.get_payload(decode=True))) as wav:
        if (wav.getframerate(),wav.getnchannels(),wav.getsampwidth()) != (16000,1,2):
            raise ValueError("Expected 16 kHz mono PCM16")
        return np.frombuffer(wav.readframes(wav.getnframes()),dtype="<i2")

class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass  # Never log request data.

    def do_GET(self):
        if self.path != "/health":
            return self.send_error(404)
        self.send_response(200)
        self.end_headers()
        self.wfile.write(f"sensevoice-npu-ready {self.server.completed}".encode())

    def do_POST(self):
        header = self.headers.get("Authorization", "").encode()
        if not secrets.compare_digest(header, self.server.auth):
            return self.send_error(401)
        if self.path != "/v1/audio/transcriptions":
            return self.send_error(404)
        try:
            size = int(self.headers["Content-Length"])
            if not 0 < size <= 2100000:
                return self.send_error(413)
            samples = unpack(self.headers["Content-Type"],self.rfile.read(size))
        except Exception:
            return self.send_error(400)
        start = perf_counter()
        try:
            text = transcribe(self.server.nets,samples)
        except Exception as exc:
            print("Inference failed",type(exc).__name__)
            return self.send_error(500)
        self.server.completed += 1
        print("NPU: %.2fs audio in %.0f ms"%(len(samples)/16000,1000*(perf_counter()-start)))
        data = json.dumps({"text":text},ensure_ascii=False).encode()
        self.send_response(200)
        self.send_header("Content-Type","application/json")
        self.send_header("Content-Length",str(len(data)))
        self.end_headers()
        self.wfile.write(data)

class LocalServer(HTTPServer):
    def get_request(self):
        client,addr = super().get_request()
        client.settimeout(5)
        return client,addr

if __name__ == "__main__":
    with LocalServer(("127.0.0.1",18765),Handler) as server:
        key = Path(__file__).with_name("token").read_bytes().strip()
        if len(key) < 32:
            raise SystemExit("Invalid token")
        server.completed = 0
        server.auth = b"Bearer " + key
        cache = Path.home()/".cache/sensevoice-npu"
        cache.mkdir(mode=0o700, parents=True, exist_ok=True)
        server.nets = {84: prepare("NPU",84,cache)}
        try:
            server.nets[34] = prepare("NPU",34,cache)
        except RuntimeError:
            print("Short window unavailable. Using the five-second model.")
        print("Ready",server.nets[84].get_property("EXECUTION_DEVICES"),list(server.nets))
        if "NOTIFY_SOCKET" in os.environ:
            with socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM) as s:
                s.sendto(b"READY=1",os.environ["NOTIFY_SOCKET"].replace("@","\0",1))
        server.serve_forever()
