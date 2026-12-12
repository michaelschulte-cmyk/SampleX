# WAVEFORM_ENGINE.md – WaveX

Status: Grundfunktion implementiert in Phase 3 (2026-12-12). Code: `source/core/PeakCache.*`,
`source/plugin/WaveformView.*`.

## Peak-Cache
- Stufe 0: Min/Max je 64 Frames; jede weitere Stufe fasst 4 Blöcke zusammen.
- Abfrage pro Pixel: feinste Stufe, deren Blockgröße ≤ Frames pro Pixel; Ränder werden
  aus Rohdaten ergänzt. **Ergebnis ist pro Pixel exakt** (Test vergleicht mit Brute Force
  bei vier Zoomstufen).
- Wird während des Ladens inkrementell erweitert; noch nicht geladene Bereiche bleiben leer
  (es wird nichts erfunden).
- Positionen in Quell-Sample-Koordinaten (int64).

## Ansicht
- Mono und Stereo (eine Spur je Kanal), Übersichtsleiste mit sichtbarem Ausschnitt.
- Mausrad: Zoom um die Mausposition. Shift + Rad / horizontales Rad: Scrollen.
  Ziehen: Scrollen. Doppelklick: ganze Datei. Übersicht anklicken/ziehen: springen.
- Maximaler Zoom: einzelne Samples als Punkte mit Verbindungslinie.
- Wiedergabe-Cursor für jede klingende Stimme.

## Offen (spätere Phasen)
Vertikaler Zoom, frequenzfarbige Darstellung, Spektralansicht, Beat-/Transienten-Marker,
Cue-Overlays und Griffe (Phase 4/6), Snapping, Zeitachsen-Beschriftung, Vollfenster-Modus,
Peak-Cache-Aufbau auf einem Hintergrund-Thread statt im Message-Thread-Timer.
