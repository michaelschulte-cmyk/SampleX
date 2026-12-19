# SampleX Test-Build für macOS – Installation

**Test-Build, nicht signiert.** Für den Test auf deinem eigenen Mac. Signieren und notarisieren
kommt, sobald das Plugin fertig ist (braucht ein Apple-Developer-Konto).

## Installieren
1. `SampleX-…-macOS.pkg` herunterladen.
2. Doppelklick. macOS meldet, dass der Entwickler nicht verifiziert ist, und bricht ab. Das ist bei
   unsignierten Test-Builds normal.
3. **Systemeinstellungen → Datenschutz & Sicherheit** öffnen, ganz nach unten scrollen und bei
   „SampleX… wurde blockiert“ auf **Trotzdem öffnen** klicken, mit Passwort oder Touch ID bestätigen.
   (Ab macOS 15 geht das nur noch so; der frühere Weg mit Rechtsklick → Öffnen wurde von Apple entfernt.)
4. Im Installer wählen, was installiert wird (Standard: alles):
   - Audio Unit → `/Library/Audio/Plug-Ins/Components` (Logic, GarageBand)
   - VST3 → `/Library/Audio/Plug-Ins/VST3` (Ableton, Cubase, FL Studio, Studio One)
   - CLAP → `/Library/Audio/Plug-Ins/CLAP` (Bitwig, Reaper)
   - Standalone-App → `/Programme`
5. DAW neu starten und Plugins neu scannen. In Logic: Einstellungen → Plug-in-Manager →
   „Zurücksetzen & neu scannen“, falls SampleX nicht auftaucht.

## Erster Test (5 Minuten)
1. SampleX als Instrument auf eine Spur legen.
2. Eine Audiodatei auf die Waveform ziehen (oder LOAD). Jede Taste spielt jetzt die ganze Datei.
3. In der Waveform einen Bereich ziehen, dann **C** oder ADD CUE: Der Cue liegt auf Pad 1 (Note 36).
4. Oder schneller: den Bereich direkt auf ein Pad ziehen.
5. **LIVE CHOP**: Die Datei läuft, jede Taste oder jedes Pad setzt einen neuen Cue. Nochmal drücken = Stop.
6. Cue auswählen, unten Pitch, Modus (Gate, One-Shot, Loop …), Reverse, Choke usw. ausprobieren.
7. Projekt speichern, DAW schließen, wieder öffnen: Alles muss wieder da sein.

## Bekannte Grenzen dieses Builds
Siehe `docs/KNOWN_LIMITATIONS.md`. Noch nicht enthalten: Time-Stretch/Sync, SmartCut, Heritage-Engine,
Resampling/Export, Flip, Stems. Bitte notiere, was dir auffällt (DAW, macOS-Version, was du getan hast).

## Deinstallieren
Die vier Dateien oben löschen: `SampleX.component`, `SampleX.vst3`, `SampleX.clap` und `SampleX.app`.
Die Einstellungen liegen unter `~/Library/Application Support/MZO Beatz/SampleX`.

## Stem-Trennung
Die Installer-Option „Stem separation“ legt das Spleeter-Modell (Deezer, MIT) nach
`/Library/Application Support/MZO Beatz/SampleX/Stems` (etwa 80 MB). SampleX rechnet es selbst, auf jedem Mac.
In SampleX: Sample laden, dann STEMS klicken. Die vier Stems landen auf freien Pads und erscheinen als neue
Samples, das Original bleibt. Dateien einer älteren Version (`spleeter-4stems.onnx`, `libonnxruntime.dylib`)
im selben Ordner werden nicht mehr gebraucht und dürfen gelöscht werden.
