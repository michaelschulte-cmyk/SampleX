# FLIP_ENGINE.md – Flip-Engine

Status: Gerüst (angelegt Phase 1, ausgearbeitet in Phase 12).

Regelbasierte Grundlage zuerst; Bewertungskriterien sind Heuristiken, keine objektiven Qualitätsurteile; reproduzierbar per Seed.

## Erste Stufe (2026-12-12) – umgesetzt

Alles regelbasierte Signalanalyse, **kein trainiertes Modell**. In der Oberfläche heißt die
Box deshalb „Sample Flip“ mit dem Zusatz „rule-based analysis“, nie „AI“.

### Analyse (`core/Analysis.h`), immer über das ganze Sample
- **Treffer**: SmartCut-Onsets (Spectral Flux) plus ein eigener Tiefband-Durchlauf
  (< 150 Hz, Energie 20 ms vor/nach jeder Position, Vollband muss mitsteigen), weil
  Breitband-Flux Kicks unter Hi-Hats oder Snare-Ausklang übersieht. Schnitte liegen nie
  nach dem Anschlag (frühere Position gewinnt, 0,25 ms Vorlauf, Nullstelle nur rückwärts).
- **Klassen** (Heuristik): Kick = neue Tiefband-Energie, Anstieg < 30 ms, tiefer Schwerpunkt;
  Hi-Hat = Schwerpunkt > 6 kHz (über 150 Hz gemessen, damit der Ausklang einer Kick nicht
  mitzählt) und kurz; Snare/Clap = rauschhaft (Spectral Flatness) mit Schwerpunkt 0,9–7 kHz;
  Ton = tonal mit langsamem Anstieg oder langem Ausklang; sonst Perc.
- **Tempo**: Autokorrelation der Novelty, Kamm über 4 Vielfache, log-Gauß-Prior um 120 BPM
  (wie D. Ellis, „Beat Tracking by Dynamic Programming“, 2007), Loop-Prior (ganze Zahl von
  Beats ±3 %). Konfidenz = normierte Autokorrelation; unter 0,2 gilt „kein fester Takt“
  (kein Raster statt eines falschen). Halbes/doppeltes Tempo ist möglich (Oktavfehler):
  Knöpfe ×2 und /2.
- **Tonart**: Chroma (65–2100 Hz, erste 2 Minuten) gegen Krumhansl-Kessler-Profile.
- **Drumloop**: mindestens 60 % der Treffer Kick/Snare/Hat und wenig Tonales.

### Flip (`core/Flip.h`), reproduzierbar per Seed (eigener xorshift32, plattformgleich)
- **Auto**: Drumloop → Drum Kit, sonst Melodic Chop.
- **Drum Kit**: Pads 1–4 Kicks, 5–8 Snares/Claps, 9–12 Hi-Hats (Choke-Gruppe 1), 13–16 Perc;
  die stärksten verschiedenen Treffer (fast gleiche werden übersprungen), One-Shot, Namen
  „KICK 1“ usw.
- **Melodic Chop**: Phrasen von 1/2/4 Beats auf dem Raster (am nächsten Treffer
  ausgerichtet), bewertet nach Pegel und Start auf einem Treffer, wenig Überlappung, in
  Zeitreihenfolge auf die Pads; Variation fügt Tonhöhe (±5, ±7, ±12 …) und Reverse hinzu.
  Ohne Takt: Phrasen von Treffer zu Treffer.
- **Chop & Re-order**: das ganze Sample in gleiche Beat-Teile, per Seed gemischt.
- **Density** 4–16 Pads, **Variation** 0–100 %. Generate legt den Flip auf die aktuelle Bank:
  ungesperrte Cues dieser Noten werden ersetzt, gesperrte verlieren nur die Note. Ein
  Undo-Schritt „Flip“. Jeder Klick ist ein neuer Seed.

### Messung (nur synthetisch, `tests/core/AnalysisTests.cpp`)
- Synthetische Loops 84/96/128/160 BPM: alle 16 Treffer gefunden und richtig klassifiziert
  (6 Kick, 4 Snare, 6 Hat); Tempo exakt, 160 BPM als 80 (Oktavfehler, zugelassen).
- Gehaltene Akkorde (Am–F–C–Em): kein Drumloop, kein Takt, Tonart Am.
- Echte Aufnahmen (Hall, Mischungen, Swing) sind schwerer und **nicht gemessen**. Gate bleibt:
  Evaluation auf legal beschafftem, annotiertem Material.
