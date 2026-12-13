#!/usr/bin/env bash
# Builds the "Stems" folder SampleX loads at run time: the Spleeter 4-stems model as ONNX and
# ONNX Runtime for one platform, with their licences.
#   tools/stems/make_stem_bundle.sh <linux-x64|osx-arm64|win-x64> <output folder>
# Downloads (checksums pinned): Spleeter 1.4.0 pretrained 4stems (Deezer, MIT) and ONNX Runtime
# 1.32.0 (Microsoft, MIT), both from GitHub releases. Needs Python 3.10-3.13.
set -euo pipefail

PLATFORM="$1"
OUT="$2"
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

ORT_VERSION=1.32.0
SPLEETER_URL=https://github.com/deezer/spleeter/releases/download/v1.4.0/4stems.tar.gz
SPLEETER_SHA=3adb4a50ad4eb18c7c4d65fcf4cf2367a07d48408a5eb7d03cd20067429dfaa8
case "$PLATFORM" in
    linux-x64) ORT_FILE=onnxruntime-linux-x64-$ORT_VERSION.tgz; ORT_SHA=bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503 ;;
    osx-arm64) ORT_FILE=onnxruntime-osx-arm64-$ORT_VERSION.tgz; ORT_SHA=8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043 ;;
    win-x64)   ORT_FILE=onnxruntime-win-x64-$ORT_VERSION.zip;   ORT_SHA=aaa1d04fcf86bd31e84b90bc0cbde80e632bd0720dcc5d8ba05c4fe45c09d127 ;;
    *) echo "unknown platform $PLATFORM" >&2; exit 1 ;;
esac

sha() { if command -v sha256sum > /dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
fetch() { curl -sSfL --retry 4 -o "$2" "$1"; [ "$(sha "$2")" = "$3" ] || { echo "checksum mismatch: $1" >&2; exit 1; }; }

mkdir -p "$OUT"

# 1. Model: Spleeter checkpoint -> ONNX (float16 weights).
if [ ! -f "$OUT/spleeter-4stems.onnx" ]; then
    fetch "$SPLEETER_URL" "$WORK/4stems.tar.gz" "$SPLEETER_SHA"
    mkdir -p "$WORK/4stems" && tar xzf "$WORK/4stems.tar.gz" -C "$WORK/4stems"
    python3 -m venv "$WORK/venv"
    "$WORK/venv/bin/pip" install -q "tensorflow==2.22.*" "onnx==1.23.*" numpy
    "$WORK/venv/bin/python" "$HERE/export_spleeter_onnx.py" "$WORK/4stems/model" "$OUT/spleeter-4stems.onnx"
fi

# 2. ONNX Runtime (one shared library).
fetch "https://github.com/microsoft/onnxruntime/releases/download/v$ORT_VERSION/$ORT_FILE" "$WORK/$ORT_FILE" "$ORT_SHA"
case "$ORT_FILE" in
    *.zip) (cd "$WORK" && unzip -q "$ORT_FILE") ;;
    *)     tar xzf "$WORK/$ORT_FILE" -C "$WORK" ;;
esac
ORT_DIR="$WORK/${ORT_FILE%.*}"
ORT_DIR="${ORT_DIR%.tar}"
case "$PLATFORM" in
    linux-x64) cp "$ORT_DIR/lib/libonnxruntime.so.$ORT_VERSION" "$OUT/libonnxruntime.so" ;;
    osx-arm64) cp "$ORT_DIR/lib/libonnxruntime.$ORT_VERSION.dylib" "$OUT/libonnxruntime.dylib" ;;
    win-x64)   cp "$ORT_DIR/lib/onnxruntime.dll" "$OUT/onnxruntime.dll" ;;
esac
cp "$ORT_DIR/LICENSE" "$OUT/LICENSE-onnxruntime.txt"
cp "$ORT_DIR/ThirdPartyNotices.txt" "$OUT/ThirdPartyNotices-onnxruntime.txt"
cat > "$OUT/README.txt" <<TXT
SampleX stem separation
- spleeter-4stems.onnx: Spleeter 4 stems by Deezer (MIT, https://github.com/deezer/spleeter),
  pretrained weights v1.4.0 converted to ONNX by SampleX (tools/stems/export_spleeter_onnx.py).
- ONNX Runtime $ORT_VERSION by Microsoft (MIT, https://github.com/microsoft/onnxruntime).
Spleeter licence: MIT License, Copyright (c) 2019-present, Deezer SA.
TXT
ls -la "$OUT"
