# KNOWN_LIMITATIONS.md – Bekannte Einschränkungen

Status: Gerüst (angelegt Phase 1, ausgearbeitet in Phase 1).

- Pads aus der GUI wirken am Blockanfang (nicht sample-genau, wie jeder Mausklick). MIDI ist sample-genau.
- Pad-Noten fest (A–D = 36–99); CC-Learn für Parameter fehlt noch.
- Ziehen aus einer bestehenden Markierung heraus bedeutet „auf Pad ziehen“; neue Markierung darin mit Alt/Option-Ziehen.
- Tonhöhe ist im Zeitmodus „Tape“ gekoppelt; „Elastic“/„Sync“ trennen Zeit und Tonhöhe (Phase 8).
- SmartCut nur auf synthetischem Material gemessen; keine Tempo-/Tonart-Erkennung (Beat-Grid nutzt Host-Tempo, ohne Host 120 BPM).
- SmartCut-Hintergrundanalyse langer Dateien lässt sich nicht abbrechen (Ergebnis wird verworfen, Rechenzeit läuft zu Ende).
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
- clap-validator 0.4.1: Seit es den Output-Parameter gibt (Phase 7), läuft auch `param-conversions` durch (33 bestanden, 0 Fehler).
- clap-validator Warnung `state-invalid-random`: JUCE `setStateInformation` kann kein Fehlschlagen melden; SampleX verwirft ungültige Daten, ohne abzustürzen.
- Test-Installer für macOS ist nicht signiert/notarisiert (Michael: „erst mal unsigniert, später wenn das Plugin fertig ist“). macOS blockiert ihn beim ersten Öffnen, siehe packaging/macos/INSTALL_DE.md.
- Kein Windows-Installer (Windows-Builds gibt es als CI-Artefakt, ohne Installer).
- Panels „Heritage“ und „Flip“ aus dem Referenzbild fehlen bewusst, bis die Funktionen existieren. BPM/Key im Display fehlen, bis es eine Erkennung gibt.
- Edition und Fenstergröße sind App-weite Einstellungen (alle SampleX-Fenster gleich), gespeichert unter ~/Library/Application Support/MZO Beatz/SampleX bzw. dem OS-Äquivalent.
- GUI-Bildrate und GUI-Last in echten DAWs noch nicht gemessen.
- Elastic: höchstens 16 gleichzeitig elastische Stimmen, weitere spielen im Tape-Modus. Eingaberate auf 16 Quellframes pro Ausgabesample begrenzt.
- Elastic: noch kein Hörtest mit echtem Material; Transienten können bei starken Faktoren weich werden. Sync passt nur die Länge an, kein Einrasten auf die Taktposition des Hosts.
- Elastic: Anschlag kostet einen kurzen Rechenschub (Vorlauf für Start ohne Latenz).
