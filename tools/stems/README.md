# Stem model tools

- `export_spleeter_sxunet.py`: writes `spleeter-4stems.sxunet` (SampleX's own weight file, float16,
  79 MB) from Deezer's pretrained Spleeter 4-stems checkpoint (MIT). SampleX computes the network
  itself (`core::stems::UNetMaskNetwork`).
- `make_stem_bundle.sh <dir>`: downloads the checkpoint (pinned checksum), converts it and adds the
  licence. CI uses it for the macOS installer and the Linux/macOS tests.
- `export_spleeter_onnx.py`: the same network as ONNX. Not shipped; used to verify the native engine
  with ONNX Runtime.

## Verification
2026-12-13, container: the ONNX model plus a NumPy copy of SampleX's pipeline was compared with the
reference `spleeter` Python package 2.4 (`Separator("spleeter:4stems")` and `"spleeter:4stems-16kHz"`)
on a 14 s stereo test mix: the waveform difference per stem was about 65 dB below the stem level
(float16 weights), so layer order, padding, activations (ELU), stem order and masking match. SampleX
uses F = 1536 bins (the official "16kHz" setting, same weights): content above about 16.5 kHz is muted.

2026-12-19, container: the native engine against the ONNX model in ONNX Runtime 1.32 on the same
input [1, 2, 512, 1536]: network outputs differ by -65 / -70 / -53 / -68 dB (vocals, drums, bass,
other) with the same float16 weights, and by -48 to -64 dB against float32 weights.
