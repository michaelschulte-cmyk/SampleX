#!/usr/bin/env python3
"""Exports Deezer's pretrained Spleeter 4-stems checkpoint (MIT, https://github.com/deezer/spleeter)
into SampleX's own weight file, read by core::stems::UNetMaskNetwork (no external runtime).
Offline tool, not part of the plugin.

The U-Net follows spleeter/model/functions/unet.py (MIT); see export_spleeter_onnx.py for the
same network as ONNX (used to verify the native engine).

File layout (little endian):
  "SXUNET01"  u32 numStems  { u32 len, utf-8 name } per stem
  u32 numTensors  { u32 len, name, u32 dtype (0 = f32, 1 = f16), u32 ndims, u32 dims[], data }
Per stem n ("s<n>/"), layouts ready for the engine's matrix products:
  enc<i>/w [out][in*25] (in, ky, kx)   enc<i>/b [out]   enc<i>/bn [4][out] gamma beta mean var (i < 5)
  dec<i>/w [out*25][in] (out, ky, kx)  dec<i>/b [out]   dec<i>/bn [4][out]
  final/w [2][16] (ky, kx, dilation 2)  final/b [2]

usage: export_spleeter_sxunet.py <checkpoint prefix, e.g. 4stems/model> <out.sxunet>
"""
import struct
import sys
import numpy as np
import tensorflow as tf

ckpt, out = sys.argv[1], sys.argv[2]
reader = tf.train.load_checkpoint(ckpt)
stems = ["vocals", "drums", "bass", "other"]  # Spleeter's instrument order = build order


def var(name):
    return reader.get_tensor(name).astype(np.float32)


def suffix(base, i):
    return base if i == 0 else f"{base}_{i}"


tensors = []


def add(name, array, half):
    array = np.ascontiguousarray(array, dtype=np.float16 if half else np.float32)
    tensors.append((name, array, 1 if half else 0))


def bn(i):
    p = suffix("batch_normalization", i)
    return np.stack([var(p + "/gamma"), var(p + "/beta"), var(p + "/moving_mean"), var(p + "/moving_variance")])


for n, _ in enumerate(stems):
    c, bi, t = 7 * n, 12 * n, 6 * n
    for i in range(6):
        name = suffix("conv2d", c + i)
        k = var(name + "/kernel")                             # [kh, kw, in, out]
        add(f"s{n}/enc{i}/w", np.transpose(k, (3, 2, 0, 1)).reshape(k.shape[3], -1), True)
        add(f"s{n}/enc{i}/b", var(name + "/bias"), False)
        if i < 5:                                             # the 6th activation is unused
            add(f"s{n}/enc{i}/bn", bn(bi + i), False)
    for i in range(6):
        name = suffix("conv2d_transpose", t + i)
        k = var(name + "/kernel")                             # [kh, kw, out, in]
        add(f"s{n}/dec{i}/w", np.transpose(k, (2, 0, 1, 3)).reshape(-1, k.shape[3]), True)
        add(f"s{n}/dec{i}/b", var(name + "/bias"), False)
        add(f"s{n}/dec{i}/bn", bn(bi + 6 + i), False)
    name = suffix("conv2d", c + 6)
    k = var(name + "/kernel")                                 # [4, 4, 1, 2]
    add(f"s{n}/final/w", np.transpose(k, (3, 2, 0, 1)).reshape(k.shape[3], -1), False)
    add(f"s{n}/final/b", var(name + "/bias"), False)

with open(out, "wb") as f:
    f.write(b"SXUNET01")
    f.write(struct.pack("<I", len(stems)))
    for s in stems:
        f.write(struct.pack("<I", len(s)) + s.encode())
    f.write(struct.pack("<I", len(tensors)))
    for name, array, dtype in tensors:
        f.write(struct.pack("<I", len(name)) + name.encode())
        f.write(struct.pack("<II", dtype, array.ndim))
        f.write(struct.pack(f"<{array.ndim}I", *array.shape))
        f.write(array.astype(array.dtype.newbyteorder("<")).tobytes())
print("saved", out, sum(a.nbytes for _, a, _ in tensors), "bytes of weights")
