# Stem model tools

- `export_spleeter_onnx.py`: builds `spleeter-4stems.onnx` from Deezer's pretrained Spleeter 4-stems
  checkpoint (MIT). Float16 weights, 79 MB.
- `make_stem_bundle.sh <linux-x64|osx-arm64|win-x64> <dir>`: downloads (pinned checksums), converts,
  and adds ONNX Runtime 1.32.0 (MIT) plus licences. CI uses it for the macOS installer and the Linux test.

## Verification (2026-12-13, container)
The ONNX model plus a NumPy copy of SampleX's pipeline was compared with the reference `spleeter`
Python package 2.4 (`Separator("spleeter:4stems")` and `"spleeter:4stems-16kHz"`) on a 14 s stereo test
mix: the waveform difference per stem was about 65 dB below the stem level (float16 weights), so layer
order, padding, activations (ELU), stem order and masking match. SampleX uses F = 1536 bins (the official
"16kHz" setting, same weights): content above about 16.5 kHz is muted in the stems.
