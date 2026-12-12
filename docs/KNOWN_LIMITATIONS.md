# KNOWN_LIMITATIONS.md – Bekannte Einschränkungen

Status: Gerüst (angelegt Phase 1, ausgearbeitet in Phase 1).

- Plugin ist eine leere Hülle (Stille, kein Sample-Laden), Stand Phase 2.
- Heritage-Recherche nur aus öffentlichen Quellen, keine Hardware-Messung.
- Keine praktische Prüfung der Referenzprodukte.
- JUCE 9.0.7 ohne natives CLAP → inoffizielle Erweiterung.
- Stem-Gewichte lizenzrechtlich ungeklärt.
- Container ist nur Linux x64; macOS/AU/AAX auf Michaels Mac oder CI.
- Kein Zugriff auf Vintage-Hardware und keine Lizenzen von Konkurrenzprodukten (Stand 2026-12-12).
- clap-validator 0.4.1: Test `param-conversions` stürzt im Validator selbst ab (Division durch null bei 0 Parametern, meldet sich selbst als Validator-Bug). Erneut prüfen, sobald Parameter existieren.
- clap-validator Warnung `state-invalid-random`: JUCE `setStateInformation` kann kein Fehlschlagen melden; SampleX verwirft ungültige Daten, ohne abzustürzen.
