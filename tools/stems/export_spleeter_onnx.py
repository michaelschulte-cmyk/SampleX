#!/usr/bin/env python3
"""Builds an ONNX model from Deezer's pretrained Spleeter 4-stems checkpoint (MIT, see
https://github.com/deezer/spleeter). Offline tool, not part of the plugin.

The U-Net follows spleeter/model/functions/unet.py (MIT): six 5x5 stride-2 convolutions with
batch norm and ELU, six 5x5 stride-2 transposed convolutions with ELU, batch norm and skip
connections to the raw convolution outputs, then a 4x4 dilated convolution with sigmoid.
The model outputs mask * input (the estimated magnitude) per instrument, like Spleeter.

Layout: input "mix" [batch, 2 (stereo), T frames, F bins], outputs vocals/drums/bass/other with
the same shape. Weights are stored as float16 (halves the size) and cast to float32 in the graph.

usage: export_spleeter_onnx.py <checkpoint prefix, e.g. 4stems/model> <out.onnx> [--fp32]
"""
import sys
import numpy as np
import onnx
from onnx import helper, TensorProto, numpy_helper
import tensorflow as tf

ckpt, out = sys.argv[1], sys.argv[2]
fp16 = "--fp32" not in sys.argv
reader = tf.train.load_checkpoint(ckpt)

def var(name):
    return reader.get_tensor(name).astype(np.float32)

def suffix(base, i):
    return base if i == 0 else f"{base}_{i}"

nodes, inits = [], []
counter = [0]

def fresh(prefix):
    counter[0] += 1
    return f"{prefix}_{counter[0]}"

def const(name, array):
    array = np.ascontiguousarray(array, dtype=np.float32)
    if fp16 and array.size > 64:
        inits.append(numpy_helper.from_array(array.astype(np.float16), name + "_h"))
        nodes.append(helper.make_node("Cast", [name + "_h"], [name], to=TensorProto.FLOAT))
    else:
        inits.append(numpy_helper.from_array(array, name))
    return name

def conv(x, k, b, stride, pads, dilation=1):
    w = const(fresh("W"), np.transpose(k, (3, 2, 0, 1)))  # [kh,kw,in,out] -> [out,in,kh,kw]
    bb = const(fresh("B"), b)
    y = fresh("conv")
    nodes.append(helper.make_node("Conv", [x, w, bb], [y], strides=[stride, stride], pads=pads,
                                  dilations=[dilation, dilation]))
    return y

def deconv(x, k, b):
    # TF conv2d_transpose SAME, stride 2, kernel 5: crop 1 before, 2 after -> output 2x input.
    w = const(fresh("WT"), np.transpose(k, (3, 2, 0, 1)))  # [kh,kw,out,in] -> [in,out,kh,kw]
    bb = const(fresh("BT"), b)
    y = fresh("deconv")
    nodes.append(helper.make_node("ConvTranspose", [x, w, bb], [y], strides=[2, 2], pads=[1, 1, 2, 2]))
    return y

def bn(x, i):
    p = suffix("batch_normalization", i)
    names = [const(fresh("g"), var(p + "/gamma")), const(fresh("be"), var(p + "/beta")),
             const(fresh("m"), var(p + "/moving_mean")), const(fresh("v"), var(p + "/moving_variance"))]
    y = fresh("bn")
    nodes.append(helper.make_node("BatchNormalization", [x] + names, [y], epsilon=1e-3))  # Keras default
    return y

def elu(x):
    y = fresh("elu")
    nodes.append(helper.make_node("Elu", [x], [y], alpha=1.0))
    return y

def concat(a, b):
    y = fresh("cat")
    nodes.append(helper.make_node("Concat", [a, b], [y], axis=1))
    return y

SAME_5 = [1, 1, 2, 2]  # TF SAME for k=5, s=2 on even sizes: 1 before, 2 after

def unet(x, n, output):
    c, bi, t = 7 * n, 12 * n, 6 * n
    convs, h = [], x
    for layer in range(6):
        name = suffix("conv2d", c + layer)
        y = conv(h, var(name + "/kernel"), var(name + "/bias"), 2, SAME_5)
        convs.append(y)
        h = elu(bn(y, bi + layer))  # the 6th activation is unused, as in Spleeter
    h = convs[5]
    for layer in range(6):
        name = suffix("conv2d_transpose", t + layer)
        h = bn(elu(deconv(h, var(name + "/kernel"), var(name + "/bias"))), bi + 6 + layer)
        if layer < 5:
            h = concat(convs[4 - layer], h)  # dropout is inactive at inference
    name = suffix("conv2d", c + 6)
    mask = conv(h, var(name + "/kernel"), var(name + "/bias"), 1, [3, 3, 3, 3], dilation=2)
    sig = fresh("sig")
    nodes.append(helper.make_node("Sigmoid", [mask], [sig]))
    nodes.append(helper.make_node("Mul", [sig, x], [output]))

stems = ["vocals", "drums", "bass", "other"]  # Spleeter's instrument order = build order
for n, s in enumerate(stems):
    unet("mix", n, s)

shape = ["batch", 2, "frames", "bins"]
graph = helper.make_graph(nodes, "spleeter_4stems",
                          [helper.make_tensor_value_info("mix", TensorProto.FLOAT, shape)],
                          [helper.make_tensor_value_info(s, TensorProto.FLOAT, shape) for s in stems],
                          inits)
model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 17)], producer_name="SampleX")
model.ir_version = 8
model.doc_string = "Spleeter 4 stems (Deezer, MIT). Converted for SampleX."
onnx.checker.check_model(model)
onnx.save(model, out)
print("saved", out)
