# MIDI_MAPPING.md – MIDI-Zuordnung

Status: Grundlage aus Phase 5; Instant Mapping (Methoden A–D) folgt in Phase 6.

## Stand Phase 5
- Jeder Cue hat eine Note (−1 = keine) und einen Kanal (0 = alle, 1–16).
- Neue Cues bekommen automatisch die nächste freie Note ab 36 (C1 bei C3 = 60).
- Mehrere Cues auf derselben Note spielen zusammen (Layer).
- Note und Kanal sind im Cue-Panel änderbar, mit Undo.
- Notennamen: C3 = 60. Hosts nutzen unterschiedliche Konventionen (C3 oder C4 = 60), deshalb
  zeigt die Oberfläche immer zusätzlich die Notennummer.

## Geplant (Phase 6)
Methode A (Cue halten + Taste drücken), B (Learn-Knopf), C (Bereich auf Pad ziehen),
D (Live Chop), Kollisionsregeln, Slice/Chromatic/Hybrid/Layer, Bänke.
