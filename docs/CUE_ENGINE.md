# CUE_ENGINE.md – CueX

Status: Datenmodell, Undo/Redo und Projekt-Recall implementiert in Phase 4 (2026-12-12).
Code: `source/core/Cue.*`, `source/core/UndoHistory.h`, `source/plugin/StateSerializer.*`.

## Modell
- Cue = eigenständige Region: stabile ID (uint64, nie wiederverwendet innerhalb des
  Verlaufs), Quell-Slot-ID, Bereich [start, end) in Quell-Samples (int64), Name, Farbe, Lock.
- Überlappungen, gleiche Startpunkte und identische Bereiche sind erlaubt.
- Bearbeiten eines Cues verändert nie andere Cues (Test).
- Gesperrte Cues lassen sich weder verschieben, umbenennen noch löschen.
- Limit 4096 Cues pro Instrument (Ressourcenschutz; Ziel aus der Spezifikation: ≥ 128).

## Quellen
- Jede geladene Datei ist ein eigener Quell-Slot mit stabiler ID. Ein neuer Drop fügt eine
  Quelle hinzu und lässt bestehende Quellen und Cues unangetastet.
- Fingerabdruck pro Quelle: Länge, Samplerate, Kanäle, Dateigröße. Beim Neu-Verknüpfen
  wird gewarnt, wenn Länge/Samplerate/Kanäle abweichen.

## Undo/Redo
- Snapshot-basiert über die gesamte Cue-Sammlung, max. 200 Schritte.
- Jede Cue-Änderung über den Processor ist rückgängig machbar (Hinzufügen, Löschen, Lock).
- Quellen hinzufügen/neu verknüpfen ist (noch) nicht Teil des Undo-Verlaufs.

## Serialisierung (State-Version 3)
```
SampleXState version=3 activeSource=<id>
  Sources/Source id path frames sampleRate channels fileSize
  Cues/Cue id source start end name colour locked
```
- Lesen validiert alles: ungültige IDs, doppelte IDs, unbekannte Quellen, kaputte Werte
  werden verworfen oder geklemmt; Namen max. 256 Zeichen; Daten > 64 MB werden abgelehnt.
- Migration von Version 2 (nur Dateipfad). Unbekannte/neuere Versionen → leerer Zustand,
  nichts wird geraten.
- Fuzz-Test: 200 Zufalls-Binärblöcke + 300 strukturell gültige Bäume mit feindlichen Werten.
- getStateInformation liefert einen im Message-Thread gepflegten Cache (thread-sicher);
  setStateInformation aus fremden Threads wird vom Timer im Message-Thread übernommen.

## Bedienung (Phase 4, vorläufig bis Phase 6/7)
Ziehen = Bereich wählen, „Add Cue“ / C / Enter = Cue anlegen, Klick auf Cue-Balken =
auswählen, Delete/Backspace = löschen, L = sperren, Cmd/Ctrl+Z = Undo,
Shift+Cmd/Ctrl+Z oder Cmd/Ctrl+Y = Redo. Überlappende Cues liegen auf getrennten Bahnen;
jeder Cue zeigt seine Nummer (nicht nur Farbe).

## Offen
Start/End-Griffe ziehen, numerische Eingabe, Gruppen, Mehrfachauswahl, Batch-Edit,
Copy/Paste, Duplizieren (Phase 6), Cue-Wiedergabe (Phase 5), eingebettetes Audio.
