# LICENSING.md – Lizenzlage SampleX

Stand: 2026-12-12. Quelle jeweils angegeben. Keine Rechtsberatung: vor dem
kommerziellen Release alle Punkte mit „PRÜFEN“ juristisch bestätigen lassen.

## Zusammenfassung

| Baustein | Lizenz | Kosten | Status für SampleX |
|---|---|---|---|
| JUCE 9 | Kommerzielle EULA (Starter/Indie/Pro) | Starter gratis bis 20.000 $ Umsatz/Jahr | ✅ Starter zum Start, Upgrade bei Umsatz |
| VST3 SDK 3.8 | MIT | gratis | ✅ |
| AU (Apple) | Teil von macOS SDK | Apple Developer 99 $/Jahr für Signierung/Notarisierung | ✅ |
| AAX SDK | Avid Click-Through-Vertrag + PACE-Signierung | SDK + Signier-Tools gratis, iLok nötig | ✅ machbar, Antrag nötig |
| CLAP | MIT | gratis | ✅ |
| clap-juce-extensions | MIT | gratis | ✅ (inoffiziell, nicht vom JUCE-Team) |
| VST2 | Kein neues SDK lizenzierbar | – | ❌ nicht geplant |
| Signalsmith Stretch 1.4.0 (+ Signalsmith Linear 0.6.4) | MIT | gratis | ✅ eingebunden (Phase 8), Lizenzhinweis in About/Doku nötig |
| Bungee | MPL-2.0 (Bungee Pro kommerziell) | gratis / Pro auf Anfrage | ✅ Kandidat (MPL: Änderungen an Bungee-Dateien offenlegen) |
| Rubber Band | GPL v2+ oder kommerziell | kommerzielle Lizenz kostenpflichtig | ⚠️ nur mit kommerzieller Lizenz |
| zplane élastique | Kommerziell, individuelles Angebot | auf Anfrage, 3 Wochen Evaluation | ⚠️ Angebot einholen |
| Demucs (Code) | MIT | gratis | ✅ Code |
| Demucs/HT-Demucs-Gewichte | Unklar, laut Autor nur für Forschung | – | ❌ nicht ausliefern, PRÜFEN |
| BS-RoFormer/MDX23C-Gewichte | Trainiert auf MUSDB18 (nicht kommerziell) | – | ❌ nicht ausliefern, PRÜFEN |
| ONNX Runtime 1.32.0 | MIT | gratis | nur Prüfwerkzeug (tools/stems), seit 2026-12-19 nicht mehr ausgeliefert |
| Spleeter 4 Stems (Deezer), Code und vortrainierte Gewichte | MIT | gratis | ✅ eingesetzt, Gewichte im eigenen Format, Netz in SampleX gerechnet (docs/STEMS.md) |
| Catch2 | BSL-1.0 | gratis | ✅ |
| Schriften | Barlow Semi Condensed + IBM Plex Mono, SIL OFL 1.1 | gratis | ✅ eingebettet (Phase 7), Lizenztexte in resources/fonts/, unverändert (Reserved Font Name „Plex“ nicht berührt) |

## Details

### JUCE
- JUCE 8/9 EULA, drei Stufen (Quelle: [JUCE-Forum, EULA-Änderungen JUCE 8](https://forum.juce.com/t/amendments-to-the-juce-end-user-licence-agreement-for-juce-8/61265)):
  - Starter: bis 20.000 $ Jahresumsatz, gratis, unbefristet, kein Splash-Screen mehr.
  - Indie: bis 300.000 $, 40 $/Monat oder 800 $ unbefristet.
  - Pro: unbegrenzt, 175 $/Monat (12 Monate Mindestlaufzeit) oder 3.500 $ unbefristet.
  - Bei Einzelpersonen zählt das Gesamteinkommen aus allen Quellen.
- JUCE 9 übernimmt Preise und Bedingungen von JUCE 8 unverändert ([rekkerd.org](https://rekkerd.org/juce-open-source-software-development-framework-updated-to-v9/)).
- Neueste Version: 9.0.7 vom 2026-12-07 (geprüft im offiziellen CHANGE_LIST.md).
  9.0.6 bündelt AAX SDK 2.10.
- Empfehlung: Starter-Lizenz während der Entwicklung, Indie vor Verkaufsstart
  einplanen (MZO Beatz Gesamteinkommen beachten).

### VST3
- Seit VST 3.8 (Okt. 2025) unter MIT ([Sound On Sound](https://www.soundonsound.com/news/steinberg-adopt-mit-license-vst3), [Steinberg Dev Portal](https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/VST3+License)).
- PRÜFEN: Nutzung von VST-Logo/Marke folgt eigenen Steinberg-Richtlinien.
- ASIO SDK (nur Standalone Windows relevant): GPLv3 oder proprietär. Für den
  Standalone zunächst WASAPI nutzen, ASIO später lizenzrechtlich prüfen.

### AAX
- Laut [Avid Developer](https://developer.avid.com/aax/): SDK-Zugang anfordern,
  Click-Through-Vertrag akzeptieren, dann darf verkauft werden. Keine Zertifizierung
  durch Avid nötig. PACE-Signier-Tools gratis per Formular, physischer iLok (≥ v2)
  nötig, Signierung lokal. Pro Tools Developer für Tests ungesignierter Builds.
- Aufgabe für Michael (Phase 14): Avid-Developer-Account, iLok, PACE-Antrag als Firma MZO Beatz.

### CLAP
- CLAP-Standard MIT. JUCE 9 war laut [Roadmap Q3 2025](https://juce.com/blog/juce-roadmap-update-q3-2025/)
  für CLAP-Unterstützung vorgesehen. In CHANGE_LIST.md bis 9.0.7 steht jedoch kein
  CLAP, und im Repo gibt es keinen CLAP-Client. Daher: [clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions) (MIT).
  Bei jedem JUCE-Update prüfen, ob natives CLAP nachkommt.

### Time-Stretching
- Signalsmith Stretch: MIT ([Qt-Attribution](https://doc.qt.io/QT-6/qtmultimedia-attribution-signalsmith-stretch.html)), mit Formant-Kontrolle.
- Bungee: MPL-2.0, Phase-Vocoder, Echtzeit und offline, negative Geschwindigkeiten; Bungee Pro kommerziell ([GitHub](https://github.com/kupix/bungee)).
- Rubber Band: GPL v2+ oder kommerzielle Lizenz, ohne Lizenzgebühren pro Kopie ([Breakfast Quay](https://breakfastquay.com/rubberband/license.html)). GPL ist für ein Closed-Source-Plugin nicht nutzbar.
- zplane élastique: kommerzielle SDK-Lizenz, Preis auf Anfrage, 3 Wochen Evaluation ([zplane](https://licensing.zplane.de/licensing)).
- Vorgehen: In Phase 8 alle frei verfügbaren Kandidaten mit eigener Messumgebung
  vergleichen, für Rubber Band (Evaluation unter GPL ist für interne Tests erlaubt)
  und élastique Angebote einholen. Danach entscheiden.

### Stem-Separation (StemX)
- Demucs-Code ist MIT, aber die Gewichte sind laut Autor nicht durch MIT gedeckt
  und nur für Forschung gedacht. MUSDB18 ist nur für Bildungszwecke lizenziert
  ([AudioShake-Artikel](https://audioshake.ai/post/can-demucs-be-used-commercially-musdb18-model-weights-licensing), Hinweis: Autor ist kommerzieller Wettbewerber;
  [HF-Diskussion](https://huggingface.co/adefossez/HTDemucs/discussions/1) bleibt unbeantwortet).
- Konsequenz: Keine öffentlich verfügbaren, auf MUSDB18 trainierten Gewichte im
  Produkt ausliefern, solange das nicht juristisch geklärt ist.
- Optionen (Entscheidung vor Phase 13): (a) kommerzielles Separations-SDK lizenzieren,
  (b) eigenes Modell auf sauber lizenzierten Daten trainieren, (c) StemX zunächst
  weglassen. Kernfunktionen funktionieren ohne StemX.

### Marken
- „MPC“, „Akai“, „E-mu“, „SP-1200“, „Maschine“, „Serato“ usw. sind Marken Dritter.
- SampleX und MZO Beatz sind mit diesen Herstellern nicht verbunden. In der Oberfläche
  heißen die Charaktere „Heritage 60/950/1200/3000“; Gerätenamen stehen nur beschreibend in
  Tooltips und Doku („inspiriert von …“).
  In der UI nur eigene Namen (Heritage 60, Heritage 950, Heritage 1200 …). In
  Marketing höchstens „inspiriert vom Klang klassischer Sampler der 80er/90er“;
  konkrete Gerätenennung in Werbung juristisch PRÜFEN.
- „SampleX“: Markenrecherche (DPMA/EUIPO/USPTO) vor Release PRÜFEN.
