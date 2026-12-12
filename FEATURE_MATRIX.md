# FEATURE_MATRIX.md – Funktionsstatus

Stand: 2026-12-12 (Phase 4). Laden, Waveform, Cues anlegen/löschen/sperren mit Undo und Projekt-Recall funktionieren. Cues spielen noch nicht einzeln (Phase 5).

Statusstufen (nur aufsteigend, jede Stufe braucht Nachweis):
Geplant → In Entwicklung → Implementiert → Gebaut → Automatisch getestet → Hörtest bestanden → Host-validiert → Release-bereit

| Bereich | Funktion | Phase | Status | Nachweis |
|---|---|---|---|---|
| Import | Drag & Drop auf Waveform (Pads/Slots folgen) | 3 | Gebaut | Code-Pfad; nicht automatisiert per echter Drag-Geste getestet |
| Import | Async Decoding WAV/AIFF/FLAC/MP3/OGG | 3 | Automatisch getestet | tests/plugin: WAV/AIFF/FLAC verlustfrei, OGG/MP3 geladen |
| Import | Disk-Streaming großer Dateien | 3+ | Geplant | aktuell RAM-Limit 2 GB |
| Import | Missing-File-Recovery | 4 | Automatisch getestet | Relink mit Fingerabdruck-Warnung; automatische Suche fehlt |
| WaveX | Multi-Resolution-Peak-Cache | 3 | Automatisch getestet | tests/core/PeakCacheTests.cpp (exakt vs. Brute Force) |
| WaveX | Zoom bis Einzelsample | 3 | Gebaut | manuell nicht in DAW geprüft |
| WaveX | Frequenzfarbige Waveform | 7 | Geplant | – |
| WaveX | Spektralansicht | 7 | Geplant | – |
| WaveX | Snap (Transient/Beat/Zero-Crossing/Cue) | 6 | Geplant | – |
| CueX | Unabhängige überlappende Cues, stabile IDs | 4 | Automatisch getestet | tests/core/CueTests.cpp, tests/plugin Recall |
| CueX | Undo/Redo, Lock (Gruppen, Batch offen) | 4 | Automatisch getestet (Undo, Lock) | tests/core/UndoHistoryTests.cpp, tests/plugin |
| CueX | 128+ Cue-Slots | 4 | Automatisch getestet | Limit 4096, Test |
| MIDI | Hold & Press Mapping (A): Cue halten + Taste | 6 | Automatisch getestet (Learn-Pfad) | tests/plugin [mapping]; Mausgeste selbst nicht automatisiert |
| MIDI | Pad halten + Klick auf Cue (B), Learn-Knopf | 6 | Automatisch getestet (gehaltene Taste, Learn) | tests/plugin [mapping] |
| MIDI | Region auf Pad ziehen (C) | 6 | Automatisch getestet (Prozessor-Pfad) | tests/plugin [mapping]; Drag-Geste nicht automatisiert |
| MIDI | Live Chop (D), sample-genau | 6 | Automatisch getestet | tests/plugin: Schnitte bei 612/1024/1324 |
| MIDI | Slice/Chromatic/Hybrid/Layer | 6 | Automatisch getestet | tests/core [keys], tests/plugin [mapping] |
| MIDI | Pad-Bänke A–D | 6 | Gebaut | Snapshot geprüft |
| MIDI | CC-Learn, Velocity-Kurven | 6 | Offen | – |
| Voice | Sample-genaues Triggern | 5 | Automatisch getestet | tests/plugin + tests/core: Blockgrößen-Invarianz |
| Voice | Gate/One-Shot/Toggle/Loop/Ping-Pong/Reverse/Mono-Retrigger | 5 | Automatisch getestet | tests/core/VoiceEngineTests.cpp |
| Voice | Legato | 5 | Verschoben | – |
| Voice | Choke Groups, Stealing klickfrei, Sustain, Panic | 5 | Automatisch getestet | tests/core/VoiceEngineTests.cpp |
| Voice | 128 Stimmen | 5 | Automatisch getestet (Grenze), CPU nicht gemessen | tests/core: 300 Anschläge |
| Voice | Multi-Out | 5 | Geplant | – |
| Elastic | Unabhängig Pitch/Speed | 8 | Geplant | – |
| Elastic | Tape / Elastic / Sync pro Cue (Signalsmith Stretch) | 8 | Automatisch gemessen (Länge, Tonhöhe, Latenz) | tests/core/ElasticTests.cpp; kein Hörtest |
| Elastic | Weitere Modi (Percussive, Granular, Auto) | 8+ | Offen | – |
| Elastic | Fit to Length, Host-Sync | 8 | Geplant | – |
| Elastic | Formant | 8 | Geplant | – |
| SmartCut | Onset/Transient + Equal/Beat-Grid, Vorschau, Cues anlegen | 9 | Automatisch getestet (synthetisch) | tests/core [smartcut], tests/plugin [smartcut] |
| SmartCut | BPM/Beat/Downbeat | 9 | Geplant | – |
| SmartCut | Tonart/Grundton | 9 | Geplant | – |
| SmartCut | Find Samples / Smart Discovery | 9 | Geplant | – |
| Heritage | Heritage 60/950/1200/3000 (inspiriert) | 10 | Gebaut, synthetisch gemessen | tests/core [heritage]; XL fehlt; kein Hörtest |
| Heritage | MZO-Charaktere | 10 | Geplant | – |
| Heritage | DNA-Designer, Hybrid | 10 | DNA-Panel gebaut, Hybrid fehlt | tests/plugin [heritage] |
| Heritage | 33/45-RPM-Workflow | 10 | Gebaut | Rec Pitch + Ausgleich |
| Resample | Resample → neues Asset | 11 | Geplant | – |
| Export | Audio-/MIDI-Export, Drag-out | 11 | Geplant | – |
| Export | Original Groove, Retrospective Capture | 11 | Geplant | – |
| Flip AI | Regelbasierte Flip-Engine mit Seeds | 12 | Erste Stufe gebaut (Auto, Drum Kit, Melodic Chop, Re-order) | tests/core [flip], tests/plugin [flip]; nur synthetisch |
| Flip AI | Analyse: Kick/Snare/Hat, Tempo, Tonart, Drumloop | 12 | Gebaut (Heuristik) | tests/core [analysis]; nur synthetisch |
| Master | Tape, Bit Crush, Filter LP/HP, Space, Output | 10 | Gebaut | Parameter automatierbar, im State |
| Performance | Global Pitch/Fine, Full Level | 10 | Gebaut | tests/plugin [global], [flip] |
| Flip AI | Natürliche Sprache → Parameter (lokal) | 12 | Geplant | – |
| StemX | Stem-Separation lokal | 13 | Geplant | – |
| Format | VST3 (leere Hülle) | 2 | Automatisch getestet | pluginval Strictness 10 bestanden auf Linux, macOS arm64, Windows x64 (CI) |
| Format | AU (leere Hülle) | 2 | Automatisch getestet | auval bestanden (CI, macOS 15 arm64) |
| Format | CLAP (leere Hülle) | 2 | Gebaut (Linux) | clap-validator 0.4.1: 30 bestanden, 0 echte Fehler, 1 Validator-Absturz, 1 Warnung |
| Format | Standalone (leere Hülle) | 2 | Gebaut | CI Linux, macOS, Windows |
| Format | AAX | 14 | Geplant | – |
| GUI | Heritage Edition | 7 | Gebaut, Snapshot geprüft | tests/plugin [gui]; nicht in einer DAW gesehen |
| GUI | Midnight Edition | 7 | Gebaut, Snapshot geprüft | tests/plugin [gui] |
| GUI | Skalierung 75–200 %, Resizable, Vektor-Rendering | 7 | Automatisch getestet (Größe), Snapshots 75/200 % | tests/plugin [gui] |
| GUI | Kontrast WCAG AA (Text) beider Editionen | 7 | Automatisch getestet | tests/plugin [design] |
| Ausgabe | Output-Parameter (automatisierbar), Pegelanzeige, echte CPU/Speicher/Stimmen-Anzeige | 7 | Gebaut | pluginval |
| Vertrieb | macOS-Installer (.pkg, Universal, unsigniert) | 7 | CI-Build | .github/workflows/ci.yml |

Wettbewerbsvergleich: siehe docs/COMPETITIVE_ANALYSIS.md.
