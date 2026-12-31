"""Compare the same five-second Cantonese clip on OpenVINO CPU and NPU."""
import re
import subprocess
import sys
from pathlib import Path
from time import perf_counter
import numpy as np
import openvino as ov
from openvino.passes import Manager, ConstantFolding

folder = Path.home()/".local/share/voxtype/models/sensevoice-small-fp32"
path = folder/"model.onnx"
with path.open("rb") as f:
    f.seek(-32768, 2)
    metadata = f.read()

def stats(key):
    data = re.search(key + rb'\x12..([-0-9.,eE+]+)', metadata, re.S)[1]
    return np.fromstring(data.decode(), sep=",", dtype=np.float32).reshape(560)

def features(audio, steps=84):
    frames = np.lib.stride_tricks.sliding_window_view(audio, 400)[::160].astype(float)
    frames -= frames.mean(axis=1, keepdims=True)
    frames -= .97 * np.pad(frames, ((0,0),(1,0)), mode="edge")[:, :-1]
    power = abs(np.fft.rfft(frames*np.hamming(400), 512))**2
    mel = np.log1p(np.fft.rfftfreq(512, 1/16000)/700)
    edges = np.linspace(np.log1p(20/700), mel[-1], 82)
    weights = np.maximum(0, 1-abs(mel[:,None]-edges[1:-1])/(edges[1]-edges[0]))
    bank = np.log(np.maximum(power @ weights, np.finfo(np.float32).eps))
    idx = np.arange(steps)[:,None]*6 + np.arange(-3,4)
    stacked = bank[idx.clip(0,len(bank)-1)].reshape(1,steps,560)
    return ((stacked + stats(b'neg_mean'))*stats(b'inv_stddev')).astype(np.float32)

tokens = {}
for line in (folder/"tokens.txt").read_text().splitlines():
    token, number = line.rsplit(" ",1)
    tokens[int(number)] = token

def decode(logits):
    if not np.isfinite(logits).all():
        raise ValueError("Nonfinite output")
    ids = logits[0,4:].argmax(-1)
    chars = [tokens[int(v)] for i,v in enumerate(ids) if v and (not i or v != ids[i-1])]
    return re.sub(r'<\|.*?\|>', '', ''.join(chars)).replace('▁',' ').strip()

def record():
    print("Speak now for 5 seconds — 今日天氣好好，我想去飲茶。", flush=True)
    with subprocess.Popen(["pw-record","--raw","--rate=16000","--channels=1","--format=s16","-"],
                          stdout=subprocess.PIPE) as proc:
        try:
            raw = proc.stdout.read(80800*2)
        finally:
            if proc.poll() is None:
                proc.terminate()
    if len(raw) != 161600:
        raise SystemExit("Incomplete microphone recording")
    audio = np.frombuffer(raw, dtype="<i2")
    if np.max(abs(audio.astype(float))) < 100:
        raise SystemExit("Microphone nearly silent. Check input volume.")
    return audio

def prepare(device, steps=84, cache=None):
    core = ov.Core()
    if cache:
        core.set_property({"CACHE_DIR": str(cache)})
    model = core.read_model(str(path))
    model.reshape({"x":[1,steps,560],"x_length":[1],"language":[1],"text_norm":[1]})
    for name,value in dict(x_length=steps,language=7,text_norm=14).items():
        param = model.input(name).get_node()
        param.output(0).replace(ov.opset13.constant(np.array([value],np.int32)).output(0))
        model.remove_parameter(param)
    model.validate_nodes_and_infer_types()
    manager = Manager()
    manager.register_pass(ConstantFolding())
    manager.run_passes(model)
    net = core.compile_model(model,device)
    net({"x":np.zeros((1,steps,560),np.float32)})
    return net

if __name__ == "__main__":
    test = "--self-test" in sys.argv
    nets = {}
    
    for device in (["CPU"] if test else ["NPU","CPU"]):
        print("Preparing",device,flush=True)
        net = prepare(device)
        nets[device] = net
    audio = np.zeros(80800,np.int16) if test else record()
    x = features(audio)
    results = {}
    for device,net in nets.items():
        start = perf_counter()
        logits = net({"x":x})[net.output("logits")]
        ms = (perf_counter()-start)*1000
        results[device] = decode(logits)
        print(net.get_property("EXECUTION_DEVICES"),round(ms,1),"ms",results[device] or "(empty)")
    if not test:
        print("Same nonempty transcript:",bool(results["CPU"]) and results["CPU"]==results["NPU"])
