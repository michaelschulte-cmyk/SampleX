# STEMS.md – Stem-Trennung

Stand 2026-12-19. Entscheidung Michael: Spleeter 4 Stems (MIT). Seit 2026-12-19 rechnet SampleX das Netz
selbst (keine ONNX Runtime mehr), weil Michael meldete, dass STEMS mit test.17 nicht lief.

## Was passiert
STEMS (Aktionsleiste) trennt die aktive Quelle in Gesang, Drums, Bass und Rest. Das läuft lokal in
einem Hintergrund-Thread, nie im Audio-Thread. Die Stems werden als 24-bit-WAV im Export-Ordner
„Stems“ gespeichert, als neue Quellen geladen und jeweils ganz auf den nächsten freien Pad gelegt
(Meldung nennt die Pads). Das Original bleibt aktiv und unverändert. Ein zweiter Klick bricht ab.
Fehler (Modell fehlt, Datei kaputt) erscheinen als Fenster mit dem genauen Grund und den Suchorten. Hier arbeitet ein trainiertes neuronales Netz (Spleeter U-Net), es ist also
echte KI im Sinne der Ehrlichkeitsregeln. Die Oberfläche sagt trotzdem nur „STEMS“.

## Austauschbares Modell
- `core::stems::Separator`: Audio rein, benannte Stems raus. Jede Modellfamilie passt dahinter,
  z. B. ein lizenziertes Demucs oder ein eigenes Modell.
- `core::stems::MaskNetwork`: das Netz eines Spektralmasken-Trenners, der Spleeter-Weg.
  `SpectralMaskSeparator` übernimmt STFT, Segmente, Masken und iSTFT.
- `core::stems::UNetMaskNetwork`: das Spleeter-U-Net, direkt in SampleX gerechnet (gepackte
  Matrixprodukte, alle Kerne bis auf einen). Liest `spleeter-4stems.sxunet` (eigenes Format, float16,
  erzeugt von `tools/stems/export_spleeter_sxunet.py`). Keine fremde Laufzeit, also jede CPU
  (Apple Silicon, Intel, Rosetta) und jedes von SampleX unterstützte macOS.
- Plugin: `StemEngine` findet die Datei und baut den Separator. Ein anderes Verfahren (lizenziertes
  oder eigenes Modell) braucht einen neuen `Separator` oder ein anderes `MaskNetwork`.

## Installation
macOS-Installer, Option „Stem separation“: `/Library/Application Support/MZO Beatz/SampleX/Stems`
(Modell 79 MB). Weitere Suchorte: `$SAMPLEX_STEMS_DIR` und der
Benutzer-Datenordner. Erzeugt wird alles reproduzierbar mit `tools/stems/make_stem_bundle.sh`
(gleiche Prüfsumme bei zwei Läufen).

## Lizenzen (geprüft 2026-12-13, öffentliche Quellen)
- Spleeter: Code und Gewichte stammen aus dem MIT-Repository von Deezer. Laut README nutzen
  Acon Digital und Algoriddim sie kommerziell. https://github.com/deezer/spleeter
- Nicht verwendet: Demucs-Gewichte (laut Autor nur für Forschung,
  https://huggingface.co/adefossez/HTDemucs/discussions/1) und Open-Unmix umxl (CC BY-NC-SA 4.0,
  https://github.com/sigsep/open-unmix-pytorch).

## Messungen
- Gegen das Referenz-Spleeter (Python 2.4) verglichen: etwa 65 dB Abstand pro Stem (tools/stems/README.md).
- Eigene Engine gegen das ONNX-Modell (ONNX Runtime 1.32, gleiche float16-Gewichte), Eingabe
  [2, 512, 1536]: Abweichung der Netz-Ausgaben −53 bis −70 dB je Stem. Gegen float32-Gewichte −48 bis
  −64 dB (Rundung der float16-Gewichte). Unit-Test gegen eine direkte Rechnung: unter −80 dB.
- Integrationstest: Drum-Loop von 5 s im Container (4 Kerne) in etwa 3 s inkl. Laden des Modells
  getrennt (mit ONNX Runtime vorher etwa 1 s); die Energie landet in „drums“, identische Werte wie
  mit ONNX Runtime; die Summe der Stems weicht −16 dB vom Mix ab, weil der Inhalt über 16,5 kHz stumm ist.
  Ein Segment (11,9 s Audio) braucht im Container etwa 1,6 s. Auf dem Mac nicht gemessen.

## Grenzen
- Klanglich schwächer als Demucs oder RoFormer-Modelle; Artefakte sind bei dichten Mixen hörbar.
- Inhalt über etwa 16,5 kHz fehlt in den Stems (Spleeter-Einstellung F = 1536).
- Windows und Linux haben noch keinen Installer (die Engine selbst läuft dort, siehe Tests).
- Segmente zu je 11,9 s werden ohne Überlappung getrennt, genau wie Spleeter selbst.
- Bisher kein Hörtest mit echtem Material.
