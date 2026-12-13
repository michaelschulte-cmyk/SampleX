#!/usr/bin/env bash
# Builds an (unsigned) macOS installer package from the Release build artefacts.
# Usage: packaging/macos/build_pkg.sh <artefacts dir> <version> <output.pkg> [stem bundle dir]
# Signing and notarisation are added later (needs an Apple Developer ID; see docs/LICENSING.md).
set -euo pipefail

ARTEFACTS="$1"
VERSION="$2"
OUT="$3"
STEMS="${4:-}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

component() {
    local name="$1" src="$2" dest="$3" id="$4"
    mkdir -p "$WORK/root-$name"
    cp -R "$src" "$WORK/root-$name/"
    # Bundles must not be relocated by the installer to a copy found elsewhere on disk.
    pkgbuild --analyze --root "$WORK/root-$name" "$WORK/$name.plist"
    local count i
    count=$(/usr/libexec/PlistBuddy -c "Print" "$WORK/$name.plist" | grep -c "RootRelativeBundlePath" || true)
    for ((i = 0; i < count; i++)); do
        /usr/libexec/PlistBuddy -c "Delete :$i:BundleIsRelocatable" "$WORK/$name.plist" 2>/dev/null || true
        /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$WORK/$name.plist"
    done
    pkgbuild --root "$WORK/root-$name" --component-plist "$WORK/$name.plist" \
             --identifier "$id" --version "$VERSION" --install-location "$dest" "$WORK/$name.pkg"
}

component au         "$ARTEFACTS/AU/SampleX.component"     "/Library/Audio/Plug-Ins/Components" com.mzobeatz.samplex.au
component vst3       "$ARTEFACTS/VST3/SampleX.vst3"        "/Library/Audio/Plug-Ins/VST3"       com.mzobeatz.samplex.vst3
component clap       "$ARTEFACTS/CLAP/SampleX.clap"        "/Library/Audio/Plug-Ins/CLAP"       com.mzobeatz.samplex.clap
component standalone "$ARTEFACTS/Standalone/SampleX.app"   "/Applications"                      com.mzobeatz.samplex.app

# Optional: stem separation model + ONNX Runtime, shared by all formats (not a bundle).
STEM_LINE="" STEM_CHOICE="" STEM_REF=""
if [ -n "$STEMS" ] && [ -f "$STEMS/spleeter-4stems.onnx" ]; then
    mkdir -p "$WORK/root-stems/MZO Beatz/SampleX/Stems"
    cp "$STEMS"/* "$WORK/root-stems/MZO Beatz/SampleX/Stems/"
    pkgbuild --root "$WORK/root-stems" --identifier com.mzobeatz.samplex.stems --version "$VERSION" \
             --install-location "/Library/Application Support" "$WORK/stems.pkg"
    STEM_LINE='<line choice="stems"/>'
    STEM_CHOICE='<choice id="stems" title="Stem separation (Spleeter model, about 110 MB, Apple Silicon)"><pkg-ref id="com.mzobeatz.samplex.stems"/></choice>'
    STEM_REF="<pkg-ref id=\"com.mzobeatz.samplex.stems\" version=\"${VERSION}\">stems.pkg</pkg-ref>"
fi

cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>SampleX ${VERSION} (Test Build)</title>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <volume-check><allowed-os-versions><os-version min="11.0"/></allowed-os-versions></volume-check>
    <choices-outline>
        <line choice="au"/><line choice="vst3"/><line choice="clap"/><line choice="standalone"/>${STEM_LINE}
    </choices-outline>
    <choice id="au" title="Audio Unit (Logic, GarageBand, ...)"><pkg-ref id="com.mzobeatz.samplex.au"/></choice>
    <choice id="vst3" title="VST3 (Ableton, Cubase, FL Studio, ...)"><pkg-ref id="com.mzobeatz.samplex.vst3"/></choice>
    <choice id="clap" title="CLAP (Bitwig, Reaper, ...)"><pkg-ref id="com.mzobeatz.samplex.clap"/></choice>
    <choice id="standalone" title="Standalone app"><pkg-ref id="com.mzobeatz.samplex.app"/></choice>
    ${STEM_CHOICE}
    <pkg-ref id="com.mzobeatz.samplex.au" version="${VERSION}">au.pkg</pkg-ref>
    <pkg-ref id="com.mzobeatz.samplex.vst3" version="${VERSION}">vst3.pkg</pkg-ref>
    <pkg-ref id="com.mzobeatz.samplex.clap" version="${VERSION}">clap.pkg</pkg-ref>
    <pkg-ref id="com.mzobeatz.samplex.app" version="${VERSION}">standalone.pkg</pkg-ref>
    ${STEM_REF}
</installer-gui-script>
XML

productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" "$OUT"
echo "Built $OUT"
