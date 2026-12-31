from pathlib import Path
from time import perf_counter
import numpy as np
import openvino as ov

core = ov.Core()
print(ov.__version__, core.available_devices)
model = core.read_model(str(Path.home() / ".local/share/voxtype/models/sensevoice-small-fp32/model.onnx"))
print(model.inputs)
# Fixed synthetic feature window and IDs from this export's ONNX metadata.
values = {"x_length": 84, "language": 7, "text_norm": 14}
model.reshape({p.get_any_name(): [1, 84, 560] if p.get_partial_shape().rank.get_length() == 3 else [1] for p in model.inputs})
# A fixed tensor shape alone does not fix the value used to build the mask.
from openvino.passes import Manager, ConstantFolding
for name, value in values.items():
    param = model.input(name).get_node()
    param.output(0).replace(ov.opset13.constant(np.array([value], dtype=np.int32)).output(0))
    model.remove_parameter(param)
model.validate_nodes_and_infer_types()
manager = Manager()
manager.register_pass(ConstantFolding())
manager.run_passes(model)
dynamic = [(op.get_type_name(), op.friendly_name, str(out.partial_shape))
           for op in model.get_ordered_ops() for out in op.outputs()
           if out.partial_shape.is_dynamic]
print("Dynamic outputs remaining", len(dynamic), dynamic[:4])
if dynamic:
    raise SystemExit("Stopped before NPU compilation")
inputs = {"x": np.zeros((1, 84, 560), dtype=np.float32)}
import sys
if "--cpu-test" in sys.argv:
    net = core.compile_model(model, "CPU")
else:
    print("Compiling for Intel NPU...", flush=True)
    net = core.compile_model(model, "NPU")
print("Execution devices", net.get_property("EXECUTION_DEVICES"))
for i in range(3):
    start = perf_counter()
    logits = net(inputs)[net.output("logits")]
    elapsed = perf_counter() - start
    if not np.isfinite(logits).all():
        raise ValueError("Nonfinite logits")
    print("Inference", i+1, round(elapsed*1000,1), "ms", logits.shape)
