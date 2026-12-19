# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# /// script
# requires-python = "==3.12.*"
# dependencies = ["numpy==2.5.5", "onnx==1.23.2", "torch==2.15.0"]
# ///
"""Compile the fixed Kindred audio networks into the native, little-endian tensor order.

Usage: uv run export_model.py path/to/research-root Kindred.kdm
Input pins cover the architecture, layer order and values. Never import external models here.
"""

import argparse
import hashlib
import io
import json
import struct
from pathlib import Path

import numpy as np  # ty: ignore[import-not-found]
import onnx  # ty: ignore[import-not-found]
import torch  # ty: ignore[import-not-found]
from torch.nn.utils.fusion import fuse_linear_bn_weights  # ty: ignore[import-not-found]

PINS = {
    "workshop": "7f8ded795d2ff1351fcd4631f3cafbacd78e64ded04e526d366d804010ee10b6",
    "timbre": "35f9e739abc4c8ed210b9430d31461d8d8806e80a87a7aaaa9c1de29ab36838c",
    "pitched/pitched": "30be5ccc2d85f53b488d7ebee5c4262d93df1f3603f3c45bd0c357f33b736927",
}


HEADS = {
    "readout": ("cde5e2d802ec30b965df6980a089c3e58a3cec225510c23a4b0e9b60a1286b3f", (1,), 5, 17),
    "sourceimage": ("1a7f1d1731c85e6718c589faafcdfcbdcbdf1cd0b7299890a8b7b46f8b0507b9", (0, 4), 8, 7),
    "duomotion949129": ("d94adc2d42f066495e5c8d88a308b008502b06f7e9867089f177857e5a8561e2", (0,), 4, 1),
}


def checked(path, digest):
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != digest:
        raise ValueError(f"Unexpected network for {path.name}")
    return raw


def classifiers(runs):
    """Fold the normalization into each affine transform and calibration into the last layer."""
    for name, (pin, hidden, final, outputs) in HEADS.items():
        info = json.loads(checked(runs / (name + ".json"), pin))
        data = checked(runs / (name + ".pt"), info["weights"])
        net = torch.load(io.BytesIO(data), map_location="cpu", weights_only=True)
        weights = net["net" if name == "readout" else "state"]
        yield net["mu"].numpy()
        yield net["sd"].numpy()
        for index in hidden:
            bn = f"{index + 1}."
            weight, bias = fuse_linear_bn_weights(
                weights[f"{index}.weight"],
                None,
                weights[bn + "running_mean"],
                weights[bn + "running_var"],
                1e-5,
                weights[bn + "weight"],
                weights[bn + "bias"],
            )
            yield weight.detach().numpy()
            yield bias.detach().numpy()
        # The pair model supplies only its first contrast, log odds of tom over kick.
        for key in ("weight", "bias"):
            yield (weights[f"{final}.{key}"][:outputs] / info["temperature"]).numpy()


def preference(directory):
    def read(name, digest):
        return json.loads(checked(directory.parent / "runs" / (name + ".json"), digest))

    policy = read("preference", "c81f8f2be0abe9afaa3bbe241e66cb1d6a0315a7b755ca89fea8cc0ad630e634")
    model = read("variety", policy["model"])["candidates"][policy["architecture"]]
    if model["columns"] != [0, 1, *range(5, 17)] or len(model["mean"]) != 26 or len(policy["prior"]) != 32:
        raise ValueError("Unknown comparison features")
    tensors = [policy["prior"], model["mean"], model["std"]]
    for i in (0, 2, 4):
        tensors.extend(model["net"][f"{i}.{key}"] for key in ("weight", "bias"))
    return [np.asarray(t) for t in tensors]


CONTACT = "6b78ebafc3f93229ce94e4dec645b8f244b7f4d49de84bcc92825e2ee3643619"
VOICE = "4b523a1c0c82074e2ce871069783518920138cb6222670ab2485d04b2a8a01bd"
ROLES = {
    16001: "f1f8779ecbd33b1b14fa7dc8b6ff572de4ab91d61af1eab0db2d1938215fadb2",
    16002: "f190ca66ad2061a8906b6be865a20c93ba857f53ae2ef9028b43987f25199cee",
    16003: "537df331d7fc399c735aedad92b015fd60d0696b5f1587757fac790c63a8fccd",
}
PACKED = "8a21c8b7e09faf8a724fc6e3d2a520910f222306b4d08b12a4ba3f9322a30273"


def drum_roles(runs):
    norm = None
    for seed, pin in ROLES.items():
        name = f"final-roles-627-1.0-{seed}"
        info = json.loads(checked(runs / (name + ".json"), pin))
        raw = checked(runs / (name + ".pt"), info["weights"])
        state = torch.load(io.BytesIO(raw), map_location="cpu", weights_only=True)
        if norm is None:
            norm = state["mu"], state["sd"]
            for tensor in norm:
                yield tensor.numpy()
        elif not torch.equal(norm[0], state["mu"]) or not torch.equal(norm[1], state["sd"]):
            raise ValueError("Incompatible drum role normalization")
        net = state["net"]
        scale = net["1.weight"] / torch.sqrt(net["1.running_var"] + 1e-5)
        yield (net["0.weight"] * scale[:, None]).numpy()
        yield (net["1.bias"] - net["1.running_mean"] * scale).numpy()
        for key in ("weight", "bias"):
            yield (net["4." + key] / info["div"] / len(ROLES)).numpy()


def compile_networks(root):
    directory = root / "v13/models"
    parts = []
    for tag, digest in PINS.items():
        raw = checked(directory / (tag + ".onnx"), digest)
        graph = onnx.load_model_from_string(raw).graph
        values = {t.name: onnx.numpy_helper.to_array(t) for t in graph.initializer}
        for op in graph.node:
            if op.op_type == "Conv":
                # NCHW to kernel height, width, input, output, for row-major patches.
                parts.extend((values[op.input[1]].transpose(2, 3, 1, 0), values[op.input[2]]))
            if op.op_type == "Gemm":
                name = op.input[1]
                if tag == "timbre" and not name.startswith("project."):
                    continue
                parts.extend((values[name], values[op.input[2]]))
        if tag == "pitched/pitched":
            parts.extend(values["pairs.0." + k] for k in ("mean", "scale", "weight", "intercept"))
    parts.extend(preference(directory))
    parts.extend(classifiers(directory.parent / "runs"))
    for name, pin in (("contact", CONTACT), ("voice", VOICE)):
        parts.append(np.frombuffer(checked(root / "v15/native" / (name + ".f32"), pin), dtype="<f4"))
    parts.extend(drum_roles(root / "v16/runs"))
    if any(not np.isfinite(t).all() for t in parts):
        raise ValueError("Nonfinite weight")
    body = b"".join(t.astype("<f4").tobytes() for t in parts)
    packed = struct.pack("<4sI", b"KDM6", len(body) // 4) + body
    if hashlib.sha256(packed).hexdigest() != PACKED:
        raise ValueError("Export differs from the frozen KDM6 weights")
    return packed


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = compile_networks(args.source)
    print(hashlib.sha256(data).hexdigest(), len(data))
    args.output.write_bytes(data)
