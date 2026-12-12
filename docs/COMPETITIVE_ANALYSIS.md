# COMPETITIVE_ANALYSIS.md – Referenzprodukte

Stand: 2026-12-12. **Grundlage: öffentliche Quellen** (Herstellerseiten, Reviews).
Keines der Produkte wurde in dieser Phase installiert oder getestet. Praktische
Vergleiche (Workflow-Zeiten, Hörtests) folgen, sobald legal lizenzierte Kopien
verfügbar sind (siehe BENCHMARKS.md).

## Serato Sample 2
Quelle: [MusicRadar-Review](https://www.musicradar.com/reviews/serato-sample-2-review)
- Find Samples / Autoset: Algorithmus wählt 32 nützliche Cue-Punkte; dazu Zufall/Gleichverteilung.
- Bis zu 32 Cues, manuell, per Taste oder Autoset; Quantisierung auf Grid.
- Key- und Tempo-Erkennung beim Laden, Key-Shift + Feinverstimmung.
- „Pitch 'n Time“-Stretching auf Host-BPM, abschaltbar für klassisches Sampling.
- Echtzeit-Stem-Separation (Vocals, Other, Bass, Drums).
- Pro Slice: Level, Filter, Attack, Release, Reverse, Stretch, Key; Hold/One-Shot, Mono/Poly.
- Slice chromatisch spielbar.
- Schwächen laut Review: kein Looping, wenig Sample-Kontrolle, keine Effekte,
  versehentliche Cues leicht gesetzt, Stem-Status während Analyse unklar.
- **Chance für SampleX**: max. 32 Cues → 128+; Looping + Loop-Modi; unabhängige,
  überlappende Cues; Hold-&-Press-Mapping; transparente Analyse-Statusanzeige;
  Heritage-Charakter, den Sample nicht hat.

## Native Instruments Maschine 3
Quellen: [Sound On Sound](https://www.soundonsound.com/news/native-instruments-maschine-3-arrives), [NI Support](https://support.native-instruments.com/hc/articles/22800279866909)
- Stem-Separation (Drums, Bass, Vocals, Other) auf iZotope-RX-Basis.
- Etablierte Pad-Workflow-Konzepte: Sound-Slots, Gruppen, Choke, Pad-Banken,
  Slicing, Resampling, Bounce in Place. Import MP3/MP4/FLAC/OGG.
- Ist eine vollständige Groovebox/DAW-Umgebung (Sequencer, Szenen, Mixer).
- **Chance**: SampleX bleibt fokussiert; Mapping ohne proprietäre Hardware,
  Hold-&-Press; feinere Cue-Bearbeitung.

## Initial Audio Slice
Quelle: [Initial Audio](https://initialaudio.com/slice/)
- Transienten-Slicing, Effekt-Rack (Reverb, Delay, Chorus, Reverse …),
  Piano-Roll/Pattern-Sequencer, MIDI-Drag in DAW, VST3/AU/AAX/Standalone.
- **Chance**: eingebauter Sequencer vs. SampleX-Fokus; SampleX übertrifft durch
  Cue-Unabhängigkeit, Stretch-Qualität, Analyse.

## Ableton Simpler / Sampler
Quelle: Ableton-Handbuch (öffentlich; Detailauswertung in Phase 5 für Voice-Engine)
- Simpler: Classic, One-Shot, Slicing; Warp-Modi (Beats, Tones, Texture, Re-Pitch,
  Complex, Complex Pro); Slicing nach Transient/Beat/Region/Manual.
- Sampler: Zonen, Velocity-/Key-Layer, umfangreiche Modulation.
- **Lehre**: Klare Modus-Trennung; Warp-Algorithmen nach Material benannt.
  SampleX übernimmt das Prinzip „Stretch-Modus nach Material“ (Percussive/Melodic/Vocal).

## XLN Audio XO / Algonaut Atlas 2
Quelle Atlas: [Sound On Sound Review](https://www.soundonsound.com/reviews/algonaut-atlas-2?amp)
- Atlas: Klassifizierung (Kick, Snare …) aus Wellenform, Ähnlichkeitskarte,
  Kit-Generator mit gesperrten Pads + Neuwürfeln, Step-Sequencer; ignoriert
  Loops/melodisches Material; kein AAX.
- XO: Ähnlichkeitskarte aller Drum-Samples, Kit-Generierung, Sequencer
  (Detailrecherche ausstehend).
- **Lehre**: „Sperren + Neu generieren“ ist ein bewährtes UX-Muster → für
  Flip AI und Smart Discovery übernehmen (Preserve Favorites, Regenerate).

## Vintage-Emulationen
- Inphonik RX1200: 12 Bit / 26,041 kHz, SSM2044, aliasierte Transposition,
  Eingangsverstärker, 4×8 Pads, 8 Ausgänge ([MusicRadar](https://musicradar.com/news/inphonik-rx1200-emu-sp1200-plugin)).
- Inphonik RX950: AD/DA-Emulation S950, 12 Bit, Bandbreite/Samplerate regelbar,
  Butterworth-Tiefpass 6. Ordnung, Input-Grit ([Plugin Boutique](https://www.pluginboutique.com/products/5631-RX950-Classic-AD-DA-Converter)).
- **Chance**: Diese sind Einzelmaschinen bzw. Effekte. SampleX integriert mehrere
  Maschinen pro Cue, plus DNA-Designer und Hybrid-Signalketten in einem Sampler.

## Positionierung SampleX (Hypothesen, zu belegen)
1. Schnellster Weg vom Drop zum gespielten Cue (Ziel: Load→Play < 5 s, Cue-Map = 1 Geste + 1 Note).
2. Unabhängige, überlappende Cues (128+) statt Slice-Ketten.
3. Stretch-Qualität mindestens auf Niveau der Referenz in Blindtests.
4. Integrierter, belegter Vintage-Charakter pro Cue.
5. Ehrliche Analyse mit sofortiger Korrektur.

Überlegenheit gilt erst als gezeigt, wenn Messungen oder dokumentierte
Nutzerpräferenzen sie belegen (siehe BENCHMARKS.md).
