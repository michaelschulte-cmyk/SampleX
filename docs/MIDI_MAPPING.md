# MIDI_MAPPING.md – MIDI-Zuordnung

Status: Phase 6 umgesetzt (2026-12-12). Code: `PluginProcessor` (assignNote, armLearn,
startLiveChop/stopLiveChop, padPressed), `PadGrid`, `WaveformView`, `CuePanel`.
Tests: `tests/plugin/PluginIntegrationTests.cpp` (Tag `[mapping]`).

## Grundlagen
- Jeder Cue hat eine Note (−1 = keine) und einen Kanal (0 = alle, 1–16).
- Neue Cues bekommen automatisch die nächste freie Note ab 36 (C1 bei C3 = 60).
- Notennamen: C3 = 60. Hosts nutzen verschiedene Konventionen, darum steht die Nummer dabei.

## Die vier Wege, einen Cue auf eine Taste zu legen
| Methode | Geste | Ergebnis |
|---|---|---|
| A – Halten + Taste | Maus auf einem Cue-Balken gedrückt halten, MIDI-Taste oder Pad drücken | Taste gehört dem Cue, wird dabei nicht abgespielt |
| B – Pad halten + Klick | Taste am Controller (oder Pad) halten und auf einen Cue-Balken klicken; alternativ „Learn“ im Cue-Panel, dann Taste | Taste gehört dem Cue |
| C – Auf Pad ziehen | Markierten Bereich (aus der Markierung heraus ziehen) oder Cue-Balken auf ein Pad ziehen | Bereich wird ein neuer Cue auf der Pad-Note, bzw. der Cue bekommt die Pad-Note |
| D – Live Chop | „Live Chop“ drücken, die Datei läuft ab Anfang; jede gedrückte Taste oder jedes Pad setzt einen Schnitt | Bei Stop (oder Dateiende) wird jeder Schnitt ein Cue bis zum nächsten Schnitt, auf der gedrückten Taste |

Methode C erfüllt das Ziel „Cue erstellen und mappen mit einer Geste“. Live Chop arbeitet
sample-genau: Der Audio-Thread liest die Abspielposition genau beim MIDI-Ereignis
(getestet: Schnitte bei Sample 612, 1024 und 1324 bei 512er Blöcken). Pads aus der GUI
wirken am Blockanfang (Genauigkeit eine Blocklänge, wie bei jedem Mausklick).

Jede Zuordnung ist ein Undo-Schritt, ein ganzer Live Chop ebenfalls.

## Kollision
Einstellung „Layer same note“ (im Projekt gespeichert):
- Aus (Standard): Wer eine schon belegte Taste bekommt, nimmt sie den anderen Cues weg.
  Gesperrte Cues behalten ihre Taste.
- An: Alle Cues auf der Taste spielen zusammen (Layer). Das Pad zeigt „Cue n +k“.

## Tastatur-Modi
- Slice: Jede Taste spielt ihre Cues.
- Chromatisch: Alle Tasten spielen den „Chromatic“-Cue, transponiert um (Taste − Grundton);
  Grundton ist die Note des Cues (ohne Note: 60).
- Hybrid: Gemappte Tasten spielen ihre Cues, alle anderen den chromatischen Cue.
Bis Elastic (Phase 8) ist Transponieren gekoppelt (höher = kürzer).

## Pads
4×4 Pads, 4 Bänke: A = 36–51, B = 52–67, C = 68–83, D = 84–99. Pad 1 unten links
(MPC-typische Anordnung). Klick spielt die Note (Velocity aus der Klickhöhe: oben laut)
und wählt den Cue. Pads leuchten bei eingehenden Noten.

## Noch offen
MIDI-Learn für Parameter (CC), frei belegbare Pad-Noten, mehr als 4 Bänke, Auswahl der
Notennamen-Konvention, Mehrfach-Dateien auf Pads verteilen.
