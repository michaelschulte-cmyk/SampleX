# KNOWN_LIMITATIONS.md – Bekannte Einschränkungen

Status: Gerüst (angelegt Phase 1, ausgearbeitet in Phase 1).

- Pads aus der GUI wirken am Blockanfang (nicht sample-genau, wie jeder Mausklick). MIDI ist sample-genau.
- Pad-Noten fest (A–D = 36–99); CC-Learn für Parameter fehlt noch.
- Ziehen aus einer bestehenden Markierung heraus bedeutet „auf Pad ziehen“; neue Markierung darin mit Alt/Option-Ziehen.
- Tonhöhe ist gekoppelt (schneller = höher); getrennte Zeit/Tonhöhe erst mit Elastic (Phase 8).
- Legato und Multi-Out fehlen noch. Keine CPU-Messung der Voice-Engine auf echter Hardware.
- Cue-Änderungen gelten ab dem nächsten Anschlag, nicht für schon klingende Stimmen.
- Loop-Start/-Ende sind im Datenmodell und Projektformat vorhanden, aber noch nicht in der GUI einstellbar (Standard: ganzer Cue).
- Während eine Datei lädt, wird der Snapshot bei jedem Peak-Fortschritt neu gebaut (nur Message-Thread, kein Einfluss aufs Audio).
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
