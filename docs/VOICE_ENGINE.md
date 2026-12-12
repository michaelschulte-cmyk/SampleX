# VOICE_ENGINE.md – Abspiel-Engine

Status: Phase 5 umgesetzt (2026-12-12). Code: `source/core/include/samplex/core/VoiceEngine.h`,
`source/core/src/VoiceEngine.cpp`, `SincInterpolator.h`. Tests: `tests/core/VoiceEngineTests.cpp`,
`tests/core/SincInterpolatorTests.cpp`, `tests/plugin/PluginIntegrationTests.cpp`.

## Datenfluss
1. Message-Thread: Bei jeder Änderung, die man hören kann (Cue anlegen, ändern oder löschen, Undo,
   Quelle fertig geladen, Relink, Projekt laden), baut `SampleXProcessor::rebuildInstrument()`
   einen unveränderlichen `InstrumentSnapshot`. Er enthält Kopien der Cues mit ihren
   Wiedergabe-Einstellungen, eine Note→Cue-Tabelle (Layer erlaubt) und `shared_ptr` auf die Assets.
2. Übergabe über `RealtimeExchange<InstrumentSnapshot>` (lock-frei, Freigabe nur im Message-Thread).
3. Audio-Thread: `processBlock` teilt den Block an jedem MIDI-Ereignis (sample-genau) und ruft
   `VoiceEngine::render`. Keine Allokation, keine Locks.

## Stimmen
- 128 klingende Stimmen plus 32 Slots für ausklingende Stimmen. Beim Überschreiten der Polyphonie
  wird die älteste Stimme in 3 ms ausgeblendet (klickfreies Stealing).
- Eine Stimme kopiert beim Note-On alle Einstellungen. Ändert man den Cue, hört man das ab dem
  nächsten Anschlag; laufende Stimmen springen nie.
- Das Asset wird in jedem Block über die Quell-ID im aktuellen Snapshot gesucht. Wird die Quelle
  entfernt, endet die Stimme.
- Noch nicht dekodierte Bereiche: Die Stimme wartet (Position bleibt stehen), statt Stille
  oder Müll zu lesen.

## Modi
| Modus | Note-On | Note-Off |
|---|---|---|
| Gate | Start | Release |
| One-Shot | Start | ignoriert, spielt bis zum Cue-Ende |
| Toggle | Start, bzw. Stop wenn der Cue klingt | ignoriert |
| Loop (hold) | Start, loopt den Loop-Bereich | Release |
| Loop (toggle) | Start bzw. Stop | ignoriert |

Loop-Richtung vorwärts oder Ping-Pong. Reverse spielt vom Cue-Ende rückwärts (auch im Loop).
Loop-Bereich innerhalb des Cues (Standard: ganzer Cue). Loop-Crossfade linear (gleiche Amplitude),
weil beide Seiten aus derselben Aufnahme stammen und korreliert sind; eine Equal-Power-Blende
würde dort bis +3 dB anheben (im Test gemessen: +0,8 dB Buckel bei Gleichspannung). Ping-Pong
braucht keinen Crossfade.

## Klickschutz
- Attack mindestens 0,5 ms (Standard 1 ms), Release mindestens 1 ms (Standard 15 ms).
- Kurze Blende vor dem Cue-Ende (Standard 1 ms, 0–50 ms einstellbar).
- Choke, Mono-Retrigger, Stealing und Panic: 3 ms Ausblendung.

## Weitere Funktionen
- Choke-Gruppen 1–16 (eine Gruppe würgt auch sich selbst ab, wie eine Hi-Hat).
- Mono pro Cue: neuer Anschlag blendet die vorherige Stimme desselben Cues aus.
- Sustain-Pedal (CC64) pro Kanal; All Sound Off (CC120) und Reset All Controllers (CC121)
  = Panic; All Notes Off (CC123) = normales Release.
- MIDI-Kanal-Filter pro Cue (0 = alle).
- Velocity-Empfindlichkeit 0–100 %, Gain −60…+12 dB, Pan: Mono-Quellen Constant-Power
  (Mitte = Einheitsverstärkung), Stereo-Quellen Balance.
- Tonhöhe ±48 Halbtöne plus ±100 Cent, gekoppelt (Tonband-Prinzip: schneller = höher).
  Getrennte Zeit/Tonhöhe kommt mit Elastic (Phase 8).
- Samplerate-Wandlung: Geschwindigkeit = Quellrate / Ausgaberate × 2^(Halbtöne/12).

## Interpolation
Windowed-Sinc (Kaiser β 8,6, 8 Stützstellen je Seite, Tabelle mit 512 Schritten). Beim
Herunterpitchen bzw. Hochtransponieren über 1,0 wird der Kernel gestreckt (Grenzfrequenz 1/Ratio,
maximal 32 Stützstellen je Seite), damit keine Spiegelfrequenzen entstehen. Gemessen in den
Tests: exakte Wiedergabe bei Ratio 1, Interpolationsfehler < 1e-4 bei Sinus, Aliasing bei
Ratio 2 für 18 kHz unter −60 dB, 1 kHz im Durchlassbereich innerhalb 0,1 dB.

## Fallback
Solange die aktive Quelle keine Cues hat, spielt jede Note die ganze Datei in Originaltonhöhe
(schnelles Vorhören nach dem Laden). Sobald es Cues gibt, spielen nur gemappte Noten.

## Neue Cues
Neue Cues bekommen die nächste freie Note ab C1 (36), Konvention C3 = 60. Projekte aus
Version 3 werden beim Laden in Reihenfolge ab 36 gemappt. Das vollständige Mapping
(Methoden A–D, Bänke, Pads) folgt in Phase 6.

## Geprüft (automatische Tests)
Sample-genaue Start- und Endpunkte vorwärts und rückwärts, alle Modi, Loop-Grenzen bei
Ping-Pong, Loop-Crossfade ohne Sprung, Choke, Mono, Sustain, Polyphonie-Grenze bei 300
Anschlägen, Tonhöhe und Ausgaberaten 44,1/88,2/96/192 kHz, identische Ausgabe bei zufälligen
Blockgrößen (1–700 Samples), Warten auf Dekodierung, Entfernen einer Quelle, Velocity/Gain/Pan.

## Noch offen
Legato, Multi-Out, Glide, Filter/Hüllkurven-Modulation (später), CPU-Messung auf echter
Hardware (siehe BENCHMARKS.md; bisher keine Zahlen).
