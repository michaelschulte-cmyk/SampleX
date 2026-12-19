# CLAUDE.md – SampleX by MZO Beatz

Persistente Arbeitsregeln für jede Claude-Session, die an SampleX arbeitet.
Vor jeder Arbeit vollständig lesen. Am Ende jeder Session „Aktueller Stand“ und
„Exakter Fortsetzungspunkt“ aktualisieren.

## Produkt in einem Satz
SampleX ist ein fokussiertes Sampling-Instrument (Plugin + Standalone):
Drag. Drop. Chop. Map. Flip. Play. Kein DAW-im-DAW.

## Prioritäten (bei jedem Zielkonflikt in dieser Reihenfolge)
1. Workflow und Bedienbarkeit
2. Klangqualität und DSP-Korrektheit
3. Stabilität und Zuverlässigkeit
4. Kreative Flexibilität
5. Echtzeit-Performance
6. Musikalische Intelligenz
7. Visuelle Qualität
8. Zusatzfunktionen

## Ehrlichkeitsregeln (nicht verhandelbar)
- Nie behaupten, Hardware oder Software gemessen/analysiert zu haben, die nicht
  tatsächlich zugänglich war. Recherche aus öffentlichen Quellen immer als solche
  kennzeichnen (Quelle angeben).
- Heritage-Modelle heißen „inspiriert von“, bis Messungen an echter Hardware
  vorliegen (siehe HARDWARE_MEASUREMENTS.md).
- Keine erfundenen Benchmarks, CPU-Werte, Hörtestergebnisse oder Host-Kompatibilität.
- Kein Format gilt als unterstützt, bevor es gebaut und validiert ist.
- Keine dekorativen oder synthetischen Waveforms. Jede Waveform stammt aus echtem Audio.
- „KI“ nur dort, wo tatsächlich ein trainiertes Modell arbeitet. Regelbasierte
  Heuristiken heißen Heuristiken.
- Keine Marken, Logos, Panel-Layouts oder Assets von Akai, E-mu, NI, Serato usw.
  Gerätenamen nur beschreibend in Doku, nie als Produkt-/UI-Bezeichnung
  (UI: „Heritage 60“, nicht „MPC60“).
- Kein proprietärer Code, keine Firmware, keine geschützten Algorithmen kopieren.
- Nie APIs erfinden. JUCE-/SDK-APIs gegen die offizielle Doku der gepinnten Version prüfen.

## Echtzeit-Regeln (Audio-Thread ist heilig)
Im Audio-Callback verboten: Locks/Mutex, Datei-I/O, Decoding, Netzwerk,
unbegrenzte Allokation, GUI-Zugriffe, KI-Inferenz, Modell-Laden, unbegrenzte Analyse.
Erlaubt: vorallokierte Puffer, unveränderliche Asset-Referenzen (atomarer
Pointer-Tausch, verzögerte Freigabe außerhalb des Audio-Threads), bounded
lock-free Queues (SPSC), vorab gerechnete/gecachte Stretch-Ergebnisse.
Details: docs/REALTIME_SAFETY.md.

## Architektur-Leitplanken
- Kern-DSP unabhängig von GUI und JUCE-GUI-Modulen, einzeln testbar.
- Cue-Positionen immer in Quell-Sample-Koordinaten (int64) speichern.
- Ein Cue ist eine eigenständige Region mit stabiler ID, nie nur ein Marker
  zwischen zwei Slices. Überlappungen sind erlaubt.
- Stretch-Algorithmus und Sampler-Charakter (Heritage) sind getrennte Achsen.
- Keine monolithischen Processor-Klassen; klare Ownership, dokumentierte Thread-Grenzen.
- Alle Bearbeitungen nicht-destruktiv; Originalquelle nie verwerfen.

## Tech-Stack (Stand Phase 1, gepinnt in Phase 2)
- C++20, CMake ≥ 3.25, Ninja
- JUCE 9.0.7 (neueste Version laut CHANGE_LIST.md am 2026-12-12)
- CLAP über clap-juce-extensions (MIT), da JUCE 9.0.7 noch kein natives CLAP enthält
- Catch2 v3 für Tests, pluginval + clap-validator + Steinberg-Validator für Formate
- Python 3 (offline Analyse/Messwerkzeuge), Stem-Netz (Spleeter U-Net) nativ in source/core (keine ONNX Runtime)

## Build- und Testbefehle
Repository: github.com/michaelschulte-cmyk/samplex (privat). Details und Validierung: BUILD.md.
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```
Kern (`source/core`) hat keine JUCE-Abhängigkeit. Plugin: `source/plugin`. Tests: `tests/core`
(Catch2, ohne JUCE) und `tests/plugin` (Integration, linkt die Plugin-Bibliothek; unter Linux
mit `xvfb-run -a ctest ...`). Sanitizer-Lauf: `-DSAMPLEX_BUILD_PLUGIN=OFF -DCMAKE_CXX_FLAGS=-fsanitize=address,undefined`.

## Umgebung
- Cloud-Container: Ubuntu 24.04, x86_64, 4 Kerne, 15 GB RAM, GCC 13.3, Clang 18.1,
  CMake 3.28.3, Ninja 1.11.1, Python 3.13, Git 2.43. Geeignet für Linux-Builds,
  Tests, DSP-Messungen. Kein macOS/Windows.
- Michaels Rechner: MacBook Pro, Apple Silicon (arm64). Ziel für AU-, AAX- und
  macOS-Builds, Signierung, Notarisierung und Host-Tests (Logic, Ableton, FL usw.).
- Windows-Builds über CI (GitHub Actions) oder einen Windows-Rechner.

## Aktueller Stand
- Phase 1 abgeschlossen (2026-12-12): Recherche, Lizenzen, Design-Auswertung, Doku.
- Phase 2 (2026-12-12): CMake-Gerüst, leere Plugin-Hülle (VST3, CLAP, Standalone; AU
  nur macOS), Kern-Modul mit SourceRange + CueCollection, 12 Unit-Tests grün.
  Linux: VST3 besteht pluginval Strictness 10; CLAP: clap-validator 0.4.1 ohne echte
  Fehler (1 Absturz im Validator selbst bei 0 Parametern, 1 Warnung zu Zufalls-State).
  CI (GitHub Actions) grün auf Linux, macOS 15 arm64, Windows x64: Build, Tests,
  pluginval Strictness 10 (VST3), auval (AU). Phase 2 abgeschlossen. Noch nicht in einer DAW getestet.
- Phase 3 (2026-12-12): Drag & Drop / Load, asynchrones Decoding mit sofortiger
  Spielbarkeit, exakter Multi-Resolution-Peak-Cache, Waveform mit Zoom bis Einzelsample,
  Vorhör-Player (jede Note spielt die Datei), State mit Dateipfad. 31 Tests grün
  (25 Kern inkl. ASan/UBSan/TSan-Lauf, 6 Integration mit echten Dateien).
- Phase 4 (2026-12-12): Mehrere Quellen, Cues (anlegen/löschen/sperren, Überlappung,
  Bahnen in der Waveform), Undo/Redo, State v3 mit Migration und Fuzz-Test, Relink mit
  Fingerabdruck. 43 Tests grün. Cues spielen noch nicht einzeln.
- Phase 5 (2026-12-12): Voice-Engine (128 Stimmen, Gate/One-Shot/Toggle/Loop hold/Loop toggle,
  Ping-Pong, Reverse, Loop-Crossfade, Choke, Mono, Sustain, Panic, Sinc-Interpolation),
  InstrumentSnapshot an den Audio-Thread, Note pro Cue (ab 36), State v4 mit Migration,
  Cue-Panel in der GUI, Knob-Drags = 1 Undo-Schritt. 45 Kern- und 14 Integrationstests grün (alter Vorhör-Player entfernt),
  pluginval Strictness 10 bestanden. Noch nicht in einer DAW gehört.
- Phase 6 (2026-12-12): Instant Mapping: Methode A (Cue-Balken halten + Taste), B (Learn),
  C (Bereich/Cue auf Pad ziehen), D (Live Chop, sample-genau); Kollision Ersetzen/Layer;
  Tastatur-Modi Slice/Chromatisch/Hybrid; 4×4-Pads mit 4 Bänken, Pad-Licht, Vorhören per Klick;
  lock-freie Queues GUI↔Audio. 47 Kern- und 20 Integrationstests grün, pluginval bestanden.
- Phase 7 (2026-12-12): GUI nach Referenzbild (Heritage + Midnight), eingebettete OFL-Schriften,
  eigenes LookAndFeel, Skalierung 75–200 %, Kontrasttest, Output-Parameter + Meter, echte
  Status-Werte, Tastatur (Pfeile, Leertaste). Mac-Test-Installer (.pkg, Universal, unsigniert) wird in
  CI gebaut und als Pre-Release „test-build“ veröffentlicht. Michael fand die Screenshots „gut“.
- Michael (2026-12-12): Signieren/Notarisieren erst, wenn das Plugin fertig ist.
- Phase 8 (2026-12-12): Elastic mit Signalsmith Stretch 1.4.0 (MIT): Zeitmodi Tape/Elastic/Sync pro Cue,
  16 elastische Stimmen, Start ohne Latenz, Host-Tempo, Messtests (Länge, Tonhöhe, Samplerate),
  CPU ca. 2 %/Stimme im Container. Kein Hörtest bisher.
- Phase 9 (2026-12-12): SmartCut erste Stufe: Transienten (Spectral Flux + Zeitbereichs-Verfeinerung,
  Schnitt 0,25 ms vor dem Anschlag, nie danach), Equal slices, Beat-Grid (Host-Tempo), Vorschau im
  Waveform, „Create cues“ = 1 Undo-Schritt, lange Dateien im Hintergrund. Nur synthetisch gemessen.
- Phase 10 + Teile von 12 (2026-12-12, auf Michaels Feedback): Pads auf Computertasten (zuweisbar),
  Cues verschieben/Ränder ziehen, Heritage 60/950/1200/3000 (inspiriert; Record-Stage als Print im
  Hintergrund, Playback-Stage mit Treppen-DAC + Filter), DNA-Panel, Global Pitch/Fine, Zoom-Knöpfe +
  Pinch, Drops überall (Pfade/URLs), Master-FX (Tape/Crush/Filter/Space), Full Level, Flip-Analyse
  (Kick/Snare/Hat, Tempo, Tonart, Drumloop – Heuristik) und Flip (Auto/Drum Kit/Melodic Chop/Re-order),
  neues Layout nach Referenzbild 2 (1280×960, Start 85 %). State v5. 79 Kern- (inkl. ASan/UBSan) und
  30 Integrationstests grün, pluginval Strictness 10 bestanden. Flip/Heritage nur synthetisch gemessen.
- Upgrade 2026-12-13 (Michaels High-End-Brief + kompaktes SVG-Layout): ganzes Sample spielbar, Gate als Standard,
  Suno-Export, Heritage-Modelle messbar verschieden, Source DNA (Clean HD/Vinyl/Reel 7.5/15/30/Kassette, Offline-Print
  pro Quelle, Pegelangleich, A/B), neues Layout (Waveform ~54 %, Cue-Streifen statt Seitenpanel, MORE/FX-Overlays),
  Hold. Press. Play. (Waveform halten + Taste/Pad = Cue auf Note/Kanal), Snap Transient/Beat/Nulldurchgang mit
  Cmd/Ctrl-Bypass, Beat-/Taktraster, Pads tauschen/kopieren/Audio aufs Pad, Batch-Edit, Speed-Regler, Resample,
  Flip Studio (9 Vibes, 4 Konzepte, Preview, Lock, Teil-Apply, MIDI), Note Repeat (Host-Grid, sample-genau),
  16 Levels. 93 Kern- (auch ASan/UBSan) und 35 Integrationstests grün, pluginval Strictness 10 bestanden.
  Stem-Trennung (Michael wählte Spleeter 4 Stems, MIT): Modell als ONNX (gegen Referenz-Spleeter geprüft), ONNX Runtime
  1.32 zur Laufzeit geladen, austauschbar über core::stems::Separator/MaskNetwork, STEMS-Knopf, Stems als neue Quellen,
  Mac-Installer-Option (nur Apple Silicon). 97 Kern- und 36 Integrationstests grün. Siehe docs/STEMS.md.
- 2026-12-19: Michael: „Stems klappt nicht“, Design gefällt nicht. Ursache nicht sicher (Installer-Inhalt war korrekt;
  ONNX Runtime 1.32 braucht macOS 14 und nur arm64). Lösung: Spleeter-U-Net nativ in core (UNetMaskNetwork, Format .sxunet,
  ONNX Runtime entfernt), gegen ONNX −53…−70 dB; Stems landen auf freien Pads; Fehler als Fenster. 99 Kern- und 36
  Integrationstests grün, pluginval bestanden. Michaels macOS-Version/Host/Fehlertext erfragt.
- Michael besitzt keine Vintage-Hardware und keine Konkurrenzprodukte.
- Michael (2026-12-12): „stelle erst alles fertig, ich teste dann“ → Phasen ohne
  Zwischenfreigabe durcharbeiten, nur bei Entscheidungen/Blockern melden.

## Exakter Fortsetzungspunkt
Michael testet den neuen Installer (Stems nativ). Er bekommt 3 Designrichtungen als Entwürfe zur Auswahl;
nach seiner Wahl das GUI umbauen. Später ggf. besseres Stem-Modell (lizenziertes Demucs/eigenes) hinter
core::stems::Separator.
Offen: Heritage XL/MZO-Charaktere/Hybrid, Flip-Evaluation auf echtem Material, Mute/Solo, Source DNA pro Quelle,
Hörtests. Offene Entscheidungen: siehe ROADMAP.md, Abschnitt „Offene Entscheidungen“.
