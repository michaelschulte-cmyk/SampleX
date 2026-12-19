#!/usr/bin/env bash
# Builds the "Stems" folder SampleX reads at run time: the Spleeter 4-stems weights in SampleX's
# own format (the network runs inside SampleX, no external runtime), with the licence.
#   tools/stems/make_stem_bundle.sh <output folder>
# Downloads (checksum pinned): Spleeter 1.4.0 pretrained 4stems (Deezer, MIT) from GitHub
# releases. Needs Python 3.10-3.13 (TensorFlow only to read the checkpoint).
set -euo pipefail

OUT="$1"
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

SPLEETER_URL=https://github.com/deezer/spleeter/releases/download/v1.4.0/4stems.tar.gz
SPLEETER_SHA=3adb4a50ad4eb18c7c4d65fcf4cf2367a07d48408a5eb7d03cd20067429dfaa8

sha() { if command -v sha256sum > /dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
fetch() { curl -sSfL --retry 4 -o "$2" "$1"; [ "$(sha "$2")" = "$3" ] || { echo "checksum mismatch: $1" >&2; exit 1; }; }

mkdir -p "$OUT"
rm -f "$OUT"/spleeter-4stems.onnx "$OUT"/*onnxruntime* "$OUT"/ThirdPartyNotices-onnxruntime.txt

if [ ! -f "$OUT/spleeter-4stems.sxunet" ]; then
    fetch "$SPLEETER_URL" "$WORK/4stems.tar.gz" "$SPLEETER_SHA"
    mkdir -p "$WORK/4stems" && tar xzf "$WORK/4stems.tar.gz" -C "$WORK/4stems"
    python3 -m venv "$WORK/venv"
    "$WORK/venv/bin/pip" install -q "tensorflow==2.22.*" numpy
    "$WORK/venv/bin/python" "$HERE/export_spleeter_sxunet.py" "$WORK/4stems/model" "$OUT/spleeter-4stems.sxunet"
fi

cat > "$OUT/README.txt" <<TXT
SampleX stem separation
- spleeter-4stems.sxunet: Spleeter 4 stems by Deezer (MIT, https://github.com/deezer/spleeter),
  pretrained weights v1.4.0 exported for SampleX (tools/stems/export_spleeter_sxunet.py).
  SampleX computes the network itself; no other software is needed.

Spleeter licence:
MIT License, Copyright (c) 2019-present, Deezer SA.
Permission is hereby granted, free of charge, to any person obtaining a copy of this software
and associated documentation files (the "Software"), to deal in the Software without
restriction, including without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
TXT
ls -la "$OUT"
