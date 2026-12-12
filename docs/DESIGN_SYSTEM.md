# DESIGN_SYSTEM.md – SampleX Heritage Edition

Grundlage: Michaels Referenzbild `design/reference_heritage_v1.jpeg` (4672×3504).
Das Bild ist die verbindliche **ästhetische** Vorgabe. Wo es mit Funktion,
Ergonomie oder den Produktregeln kollidiert, gewinnt die Funktion; Abweichungen
sind unten begründet.

## 1. Was das Referenzbild zeigt

Aufbau von oben nach unten:
1. **Kopfzeile**: Logo „SAMPLE X / BY MZO BEATZ“ mit kupferfarbenem geometrischem X,
   Tagline-Kasten, dunkles LCD-Statusfeld (Preset mit Vor/Zurück, Save/Load,
   CPU, RAM, BPM, Key, Voices), 6 Modus-Tabs (Sampler, AI Flip, Waveform, Slices,
   FX/Tape, Settings).
2. **Waveform-Bereich** (dunkel, volle Breite): Toolbar (Zoom, AI Auto-Chop,
   Stem Split, Reverse, Loop, Normalize, Crossfade), 16 farbige Slices S01–S16
   in Familien (Orange, Gelb, Salbei, Petrol, Rot), Start/End-Griffe, Scrollbar.
3. **Parameterleiste**: Start/End numerisch, Pitch (Halbtöne), Fine Tune (Cent),
   Time Stretch (%), Mode-Dropdown, Sensitivity, Crossfade, Attack, Release.
4. **Mittlere Panels**: „Vintage Character Engine“ (Drehschalter + Liste,
   Drive/Saturation, Bit Crush) und „AI Sample Flip & Modulation“ (Auto-Chop,
   Rearrange, Variation/Chaos, Groove/Swing, Stem-Mix-Fader, Filter, ADSR-Fader).
5. **Performance-Zone** (Elfenbein-Chassis): Bank A–H mit LEDs, Pad Mute/Solo,
   16 Level, Full Level, MIDI Map, Note Repeat; 4×4 Pads mit Name, Slice-Tag und
   Farbbalken; Master Volume, Vintage Swing, Pegelmeter, Limiter, Tape Saturation, Output.

## 2. Farbpalette (aus dem Bild gemessen, Pixel-Mittelwerte)

| Token | Hex | Verwendung |
|---|---|---|
| `chassis.ivory` | #DBD8CE | Hauptgehäuse oben |
| `chassis.ivoryShade` | #D1CDC1 | Gehäuse, Flächen unten |
| `chassis.warm` | #C7C5B9 | Rahmen, Übergänge |
| `pad.ivory` | #DCD4C2 | Pad-Oberfläche |
| `panel.graphite` | #2E3336 | dunkle Funktionspanels |
| `panel.well` | #323639 | Pad-Mulde |
| `display.lcd` | #222A2D | LCD/Status, Waveform-Grund |
| `brand.copper` | #B77F58 | X-Logo, Akzent |
| `led.amber` | #F6E1A9 | aktive LED (Kern), Glow deutlich dunkler |
| `led.sage` | #CCF2C0 | Bank-LED aktiv |
| `cue.orange` | #D78148 | Cue-Familie 1 |
| `cue.sage` | #8CA878 | Cue-Familie 2 |
| `cue.teal` | #6D9D9F | Cue-Familie 3 |
| `cue.rust` | #C2775D | Cue-Familie 4 |
| `meter.green` | #7DA978 | Meter |
| `meter.amber` | #F6BB77 | Meter-Spitze |

Diese Werte sind JPEG-gemessen und werden in Phase 7 als Design-Tokens finalisiert,
inkl. Kontrastprüfung (WCAG AA für Text) und Prüfung der Cue-Farben auf
Unterscheidbarkeit bei Farbsehschwächen (Cue zusätzlich per Nummer/Muster kennzeichnen).

## 3. Typografie
- Bild: kondensierte Grotesk, Versalien, halbfett, für Labels; größere
  tabellarische Ziffern für Werte (-12.00, +18, 100.0%).
- Vorschlag (lizenzfrei, SIL OFL): **Barlow Semi Condensed** für Labels,
  **IBM Plex Mono** oder **Inter** mit tabellarischen Ziffern für Werte.
  Finale Wahl in Phase 7 nach Lesbarkeitstest bei 100 % und 200 % Skalierung.

## 4. Abweichungen vom Bild (begründet)

| # | Im Bild | Problem | Lösung |
|---|---|---|---|
| 1 | Slices lückenlos aneinander | Produkt verlangt unabhängige, überlappende Cues | Cue-Bahnen (Lanes) unter/über der Waveform bei Überlappung; ohne Überlappung sieht es wie im Bild aus |
| 2 | „MODE“-Dropdown mischt Stretch-Modus und Maschinen (MPC60 12-BIT, SP1200 …) | Zwei verschiedene Achsen vermischt | Stretch-Modus (Pure HD, Percussive …) und Heritage-Maschine getrennt |
| 3 | Maschinennamen „MPC60“, „SP1200“, „S950“, „MPC3000“ | Fremde Marken | „Heritage 60/1200/950/3000/XL“ |
| 4 | „AI NEURAL (PRECISE)“ als Charakter | Unklarer KI-Begriff | „Pure HD“ (transparent); KI-Label nur bei echtem Modell |
| 5 | ~45 Bedienelemente gleichzeitig sichtbar | Regel: nur Kontext-Controls | Bereich C zeigt standardmäßig Pitch, Speed, Mode, Gain, Reverse, Sync, Character; Rest per „Advanced“ |
| 6 | Stem-Mix-Fader, Master-Meter, Limiter | Kein Mixer, keine Deko-Meter | Stems als kompakte Toggle/Solo-Leiste; ein schmales echtes Output-Meter; Limiter nur falls DSP-begründet |
| 7 | CPU/RAM/BPM/Key im LCD | Nur echte Werte | Echte Messwerte; BPM/Key mit Unsicherheitsanzeige und Klick-Korrektur |
| 8 | Waveform wirkt synthetisch | Nur echte Daten | Rendering ausschließlich aus Peak-Cache des geladenen Audios |
| 9 | Note Repeat, 16 Level | MPC-Funktionsbegriffe, generisch | Funktionen erlaubt; Layout und Beschriftung eigenständig gestalten |
| 10 | Feste Fenstergröße | Resizable/HiDPI gefordert | Vektor-Rendering, Skalierung 75–200 %, Vollfenster-Waveform-Modus |

## 5. Layout-Zuordnung zu den drei Bereichen der Spezifikation
- **Bereich A – Waveform**: Bildzonen 2 + 3 (Parameterleiste wird kontextuell).
- **Bereich B – Pads**: Bildzone 5 Mitte (4×4), einklappbar / umschaltbar auf Keyboard.
- **Bereich C – Kontext**: ersetzt die starren Panels aus Zone 4; Heritage
  (Machine, Intensity, Drive) und Flip erscheinen bei Bedarf in derselben Zone.
- Hauptaktionen (Load, Auto Chop, Set Cue, Live Chop, AI Flip, Stems, Heritage,
  Resample) in der Toolbar über der Waveform statt in 6 Tabs.

## 6. Midnight Edition
Identische Funktion, Tokens: Obsidian, dunkles Graphit, Kupfer-Akzent,
gedämpftes Amber. Wird in Phase 7 als zweites Token-Set definiert.

## 7. Vermeiden
Übertriebener Skeuomorphismus, Abnutzungstexturen, starkes Glühen,
Gaming-Ästhetik, übergroße Regler, dekorative Meter, Fake-Waveforms, DAW-Clutter.

## 8. Umsetzung Phase 7 (2026-12-12)
- Code: `source/plugin/Theme.*` (Tokens, Editionen, Kontrastfunktion), `LookAndFeel.*`, `PluginEditor.*`,
  `CuePanel.*`, `PadGrid.*`, `WaveformView.*`.
- Schriften eingebettet: Barlow Semi Condensed (Medium, SemiBold, Bold) für Labels und Wortmarke,
  IBM Plex Mono Medium für Zahlenwerte. Beide SIL OFL 1.1.
- Feste Design-Größe 1280 × 820, als Ganzes skaliert (75–200 %, festes Seitenverhältnis). Alles Vektor.
- Zusätzliche Text-Tokens für Kontrast (WCAG AA ≥ 4,5:1, im Test geprüft, beide Editionen):
  `textMuted` #545A5E auf Elfenbein, `textOnDarkMuted` #A9AAA5 auf Graphit, `padText` #2B2F31 auf Pad-Elfenbein.
  Cue-Tags: dunkle Schrift (#222A2D) auf Cue-Farbe.
- Waveform: Cue-Bereiche färben Hintergrund und Wellenform in der Cue-Farbe (wie die Slices im Bild),
  der gewählte Cue liegt oben. Zusätzlich Nummern-Tags, damit Cues nicht nur über Farbe unterscheidbar sind.
- Wortmarke: „SAMPLE“ in Barlow Bold plus ein selbst gezeichnetes Doppellinien-X in Kupfer.
- Status-Display zeigt nur gemessene Werte: CPU-Anteil am Echtzeit-Budget, Speicher der dekodierten
  Samples, klingende Stimmen, Samplerate.
- Bewusst weggelassen bis die Funktionen existieren: Vintage-Character- und Flip-Panels, Stem-Mixer,
  Note Repeat, Pad Mute/Solo, Limiter, BPM/Key.
- Abweichung: Bänke A–D (statt A–H), weil 4 × 16 Pads die Noten 36–99 abdecken; mehr Bänke später.
