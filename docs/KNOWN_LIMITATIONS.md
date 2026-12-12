# KNOWN_LIMITATIONS.md – Bekannte Einschränkungen

Status: Gerüst (angelegt Phase 1, ausgearbeitet in Phase 1).

- Phase 3: Es gibt genau eine Quelle; jede MIDI-Note spielt die ganze Datei ab dem Anfang in Originaltonhöhe (Vorhör-Player). Cues, Pads und Mapping folgen in Phase 4–6.
- Vorhör-Player nutzt lineare Interpolation bei abweichender Samplerate und hartes Voice-Stealing ab 16 Stimmen (kann knacken). Wird durch die Voice-Engine (Phase 5) ersetzt.
- Mehr als 2 Kanäle: nur die ersten beiden werden geladen.
- Dateien über 2 GB Float-Daten werden abgelehnt (kein Disk-Streaming).
- Peak-Cache wird im Message-Thread-Timer erweitert; bei sehr langen Dateien kann die GUI während des Ladens kurz ruckeln (Audio ist nicht betroffen).
- Nach Projektladen startet das Decoding asynchron; ein sofortiger Offline-Render kann den Anfang verpassen.
- Heritage-Recherche nur aus öffentlichen Quellen, keine Hardware-Messung.
- Keine praktische Prüfung der Referenzprodukte.
- JUCE 9.0.7 ohne natives CLAP → inoffizielle Erweiterung.
- Stem-Gewichte lizenzrechtlich ungeklärt.
- Container ist nur Linux x64; macOS/AU/AAX auf Michaels Mac oder CI.
- Kein Zugriff auf Vintage-Hardware und keine Lizenzen von Konkurrenzprodukten (Stand 2026-12-12).
- clap-validator 0.4.1: Test `param-conversions` stürzt im Validator selbst ab (Division durch null bei 0 Parametern, meldet sich selbst als Validator-Bug). Erneut prüfen, sobald Parameter existieren.
- clap-validator Warnung `state-invalid-random`: JUCE `setStateInformation` kann kein Fehlschlagen melden; SampleX verwirft ungültige Daten, ohne abzustürzen.
