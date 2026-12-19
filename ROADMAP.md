# ROADMAP.md – SampleX by MZO Beatz

Jede Phase endet mit einem **Gate**: definierte, geprüfte Ergebnisse. Erst dann
beginnt die nächste Phase. Reihenfolge folgt den Prioritäten (Workflow und
Klang vor KI). Zeitangaben werden erst nach Phase 2 geschätzt.

## Phase 1 – Professionelles Fundament ✅ (2026-12-12)
Umgebung geprüft, Referenzbild ausgewertet, öffentliche Recherche zu
Referenzprodukten und historischen Samplern, Lizenzlage, Doku-Gerüst.

## Phase 2 – Repository, Build, CI, leeres Plugin ✅ (2026-12-12)
- Git-Repo, CMake + Ninja, JUCE 9.0.7 und clap-juce-extensions gepinnt (Commit-Hash).
- Plugin-Hülle: VST3, AU, CLAP, Standalone (Instrument, MIDI-Eingang, Stereo-Out).
- Catch2, CI auf GitHub Actions (Linux, macOS arm64, Windows x64).
- pluginval, clap-validator, VST3-Validator in CI.
- **Gate**: Alle Formate bauen in CI, Validatoren grün, leeres Plugin lädt in einem Host.

## Phase 3 – Audio-Asset-System, Drag & Drop, Waveform-Engine ✅ (2026-12-12, Disk-Streaming offen)
- Asynchrones Decoding (WAV, AIFF, FLAC, MP3, OGG), Original bleibt unverändert.
- Unveränderliche Assets, Referenzzählung, Freigabe außerhalb des Audio-Threads.
- Multi-Resolution-Peak-Cache, Zoom bis Einzelsample, Mono/Stereo.
- Drop auf Waveform, Pads, Cue-Slots; Mehrfachimport.
- **Gate**: 10-Minuten-Song lädt ohne GUI-/Audio-Hänger; Abspielbar, sobald Daten da;
  Tests für Formate, Abtastraten, kaputte Dateien.

## Phase 4 – Cue-Datenmodell, Undo, State ✅ (2026-12-12; eingebettetes Audio offen)
- Cue mit stabiler ID, Quellkoordinaten int64, Überlappung, Lock, Gruppen.
- Undo/Redo, versionierte Serialisierung, Missing-File-Recovery.
- **Gate**: Projekt-Recall-Tests, Fuzz-Tests für Zustandsdaten.

## Phase 5 – Voice-Engine und Playback-Modi ✅ (Legato und Multi-Out verschoben)
- Sample-genaues MIDI-Scheduling, Voice-Allokation (128 Ziel), Stealing ohne Klicks.
- Gate, One-Shot, Toggle, Loop Hold/Toggle, Ping-Pong, Retrigger, Legato, Choke.
- Hochwertige Interpolation (transparent), Reverse, Loop-Crossfade, Panic.
- **Gate**: Automatisierte Tests für Start/End-Genauigkeit, Trigger-Timing,
  Klickfreiheit, 44,1–192 kHz, variable Blockgrößen.

## Phase 6 – Instant MIDI Mapping und Pads ✅ (CC-Learn und freie Pad-Noten offen)
- Methode A (Hold & Press), B, C (Region auf Pad ziehen), D (Live Chop).
- Kollisionsverhalten, Slice/Chromatic/Hybrid/Layer-Modus, MIDI Learn, Banken.
- **Gate**: Cue erstellen + mappen = 1 Geste + 1 Note; Usability-Messung.

## Phase 7 – GUI nach Design-System ✅ (GUI-Performance in DAW noch nicht gemessen)
- Heritage- und Midnight-Tokens, Bereiche A/B/C, Skalierung, HiDPI, 60 FPS.
- **Gate**: GUI-Performance gemessen, kein Einfluss auf Audio; Abgleich mit Referenzbild.

## Phase 8 – Elastic (Stretch/Pitch) und Host-Sync ✅ erste Stufe (Hörtests, Transienten-Modus und Phase-Lock offen)
- Messumgebung: Dauer-, Pitch-, Transienten-, Phasigkeits-Metriken.
- Kandidaten: Signalsmith Stretch, Bungee, Rubber Band (kommerziell), élastique (Angebot), eigene Ansätze.
- Fit to Length, BPM-Sync, Half/Double-Time, per-Cue-Override.
- **Gate**: Algorithmuswahl mit Messdaten + Hörtest belegt.

## Phase 9 – SmartCut-Analyse ✅ erste Stufe (Onsets, Raster, Beat-Grid; Tempo-/Tonart-Erkennung und Evaluation auf echtem Material offen)
- Onsets, Tempo/Beats, Downbeats, Tonart/Grundton, Phrasen; Find Samples.
- Offline-Thread, ehrliche Unsicherheit, sofortige Korrektur.
- **Gate**: Evaluation auf legal beschafftem, annotiertem Material.

## Phase 10 – Heritage und DNA ✅ erste Stufe (60/950/1200/3000 inspiriert, DNA-Panel, Record-/Playback-Stage, 33/45; XL, MZO-Charaktere, Hybrid offen)
- Heritage 60/950/1200/3000/XL (inspiriert), MZO-Charaktere, DNA-Designer, Hybrid.
- Trennung Record-Stage/Playback-Stage, 33/45-RPM-Workflow.
- **Gate**: Jede Maschine eigene DSP-Architektur, dokumentiert vs. geschätzt markiert.

## Phase 11 – Resampling und Export
- Resample-Button, neue Assets, Audio-/MIDI-Export, Drag-out, Original Groove,
  Retrospective MIDI Capture.

## Phase 12 – Flip AI (regelbasiert zuerst) ✅ erste Stufe vorgezogen (Analyse + Auto/Drum Kit/Melodic Chop/Re-order, siehe docs/FLIP_ENGINE.md)
- Techniken + Stilprofile als nachvollziehbare Regeln, Seeds, Kandidaten-Bewertung.
- Sperren, Neu generieren, Kombinieren, alles editierbar.

## Upgrade 2026-12-13 ✅
Source DNA (Clean HD/Vinyl/Reel/Kassette), kompaktes Layout nach SVG, Hold. Press. Play., Snap (Transient/Beat/
Nulldurchgang), Pads tauschen/kopieren/Audio aufs Pad, Batch-Edit, Speed-Regler, Resample, Flip Studio (9 Vibes,
4 Konzepte, Preview, Lock, Teil-Apply, MIDI), Note Repeat, 16 Levels.

## Phase 13 – StemX ✅ erste Stufe (Spleeter 4 Stems, Netz in SampleX gerechnet, austauschbar; docs/STEMS.md)
- Nur nach Lizenzentscheidung (siehe LICENSING.md). Asynchron, abbrechbar, gecacht.

## Phase 14 – AAX, Signierung, Host-Validierung, Beta
- AAX + PACE, macOS-Notarisierung, Windows-Signierung.
- Host-Matrix (FL, Live, Logic, Cubase, Studio One, REAPER, Bitwig, Pro Tools).
- Hör- und Usability-Tests, Release-Kandidat.

## Offene Entscheidungen (Michael)
1. ~~GitHub-Repository~~ Geklärt: privates Repo michaelschulte-cmyk/samplex.
2. ~~Hardware-Zugang~~ Geklärt 2026-12-12: Michael besitzt keine Vintage-Sampler. Heritage bleibt „inspiriert von“; Grundlage sind Handbücher, Service-Manuals, Datenblätter. Messungen nur, falls später Hardware geliehen/gemietet wird.
3. ~~Referenzprodukte~~ Geklärt 2026-12-12: Michael besitzt keine Konkurrenzprodukte. Hauptreferenz für ihn sind Akai-Sampler (MPC). Praktische Vergleiche nur über offizielle Testversionen/Demos, sofern verfügbar und lizenzkonform.
4. ~~StemX-Weg~~ Geklärt 2026-12-13: Spleeter 4 Stems (MIT) jetzt, Modell austauschbar für später.
5. **Stretch-Budget** (vor Phase 8): Angebote Rubber Band / élastique einholen?
