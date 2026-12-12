# AUDIO_ASSET_SYSTEM.md – Audio-Asset-System

Status: Implementiert in Phase 3 (2026-12-12). Code: `source/core/AudioAsset.*`,
`source/core/RealtimeExchange.h`, `source/plugin/AssetLoader.*`.

## Ablauf
1. Datei per Drag & Drop oder Load-Button → `SampleXProcessor::loadFile` (Message-Thread).
2. `AssetLoader` startet einen Decode-Job auf einem eigenen Thread (juce::ThreadPool, 1 Thread).
3. Der Job öffnet die Datei (JUCE AudioFormatManager: WAV, AIFF, FLAC, Ogg Vorbis, MP3 u. a.),
   prüft Metadaten und Limits und legt das `AudioAsset` **in voller Länge** an.
4. Das Asset wird sofort übergeben (vor dem Decoding). Der Job dekodiert in Blöcken von
   65.536 Frames und veröffentlicht den Fortschritt atomar (`publishFrames`, release/acquire).
5. Ein Timer (30 Hz, Message-Thread) übernimmt das Asset in den `RealtimeExchange`,
   baut den Peak-Cache inkrementell und gibt alte Assets frei.
6. Der Audio-Thread liest nur Frames unterhalb `framesAvailable()`. **Die Datei ist spielbar,
   sobald die ersten Daten dekodiert sind.**

## Garantien
- Originaldatei wird nur gelesen. Interne Darstellung: 32-Bit-Float, nicht interleaved,
  originale Samplerate (keine destruktive Konvertierung).
- Puffer wird nie realloziert → Leser dürfen Zeiger halten.
- Audio-Thread: keine Locks, keine Allokation, keine Freigabe. Freigabe nur auf dem
  Message-Thread, wenn der Audio-Thread das Objekt nachweislich nicht mehr nutzt
  (Begründung im Header von RealtimeExchange; Stresstest unter ThreadSanitizer grün).
- Ein neuer Ladevorgang bricht den alten ab; Ergebnisse alter Jobs werden über eine
  Generationsnummer verworfen.

## Limits für nicht vertrauenswürdige Dateien
- Samplerate 1–768 kHz, Länge > 0, Kanäle > 0, sonst Fehler.
- Maximal 2 Kanäle (weitere werden ignoriert, dokumentiert).
- Maximal 2 GB Float-Daten im Speicher (~3 h Stereo bei 44,1 kHz). Größer → klare
  Fehlermeldung. Disk-Streaming ist geplant.
- Speichermangel beim Anlegen → Fehlermeldung statt Absturz.

## State
- Gespeichert wird der absolute Dateipfad (`sourcePath`, State-Version 2).
- Fehlt die Datei beim Projektladen, erscheint eine Meldung; der Pfad bleibt erhalten,
  damit erneutes Speichern die Referenz nicht verliert.

## Offen
- Eingebettete Audiodaten im Projekt, Missing-File-Suche (Phase 4).
- Disk-Streaming für sehr große Dateien.
- Mehrere Assets (Banken/Pads), Mehrfach-Drop (Phase 6).
- Offline-Render direkt nach Projektladen kann starten, bevor das Decoding fertig ist (Phase 4/5).
