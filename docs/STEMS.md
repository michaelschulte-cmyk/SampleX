# STEMS.md – Stem-Trennung

Stand 2026-12-13. Entscheidung Michael: Spleeter 4 Stems (MIT).

## Was passiert
STEMS (Aktionsleiste) trennt die aktive Quelle in Gesang, Drums, Bass und Rest. Das läuft lokal in
einem Hintergrund-Thread, nie im Audio-Thread. Die Stems werden als 24-bit-WAV im Export-Ordner
„Stems“ gespeichert und als neue Quellen geladen. Das Original bleibt aktiv und unverändert. Ein
zweiter Klick bricht ab. Hier arbeitet ein trainiertes neuronales Netz (Spleeter U-Net), es ist also
echte KI im Sinne der Ehrlichkeitsregeln. Die Oberfläche sagt trotzdem nur „STEMS“.

## Austauschbares Modell
- `core::stems::Separator`: Audio rein, benannte Stems raus. Jede Modellfamilie passt dahinter,
  z. B. ein lizenziertes Demucs oder ein eigenes Modell.
- `core::stems::MaskNetwork`: das Netz eines Spektralmasken-Trenners, der Spleeter-Weg.
  `SpectralMaskSeparator` übernimmt STFT, Segmente, Masken und iSTFT.
- Plugin: `StemEngine` lädt ONNX Runtime zur Laufzeit und öffnet `spleeter-4stems.onnx`. Ein
  anderes ONNX-Modell mit gleicher Ein- und Ausgabe ersetzt es ohne Code-Änderung. Ein anderes
  Verfahren braucht einen neuen `Separator`.

## Installation
macOS-Installer, Option „Stem separation“: `/Library/Application Support/MZO Beatz/SampleX/Stems`
(Modell 79 MB, ONNX Runtime 1.32.0 arm64 35 MB). Weitere Suchorte: `$SAMPLEX_STEMS_DIR` und der
Benutzer-Datenordner. Erzeugt wird alles reproduzierbar mit `tools/stems/make_stem_bundle.sh`
(gleiche Prüfsumme bei zwei Läufen).

## Lizenzen (geprüft 2026-12-13, öffentliche Quellen)
- Spleeter: Code und Gewichte stammen aus dem MIT-Repository von Deezer. Laut README nutzen
  Acon Digital und Algoriddim sie kommerziell. https://github.com/deezer/spleeter
- ONNX Runtime: MIT (Microsoft). Lizenz und ThirdPartyNotices liegen im Stems-Ordner.
- Nicht verwendet: Demucs-Gewichte (laut Autor nur für Forschung,
  https://huggingface.co/adefossez/HTDemucs/discussions/1) und Open-Unmix umxl (CC BY-NC-SA 4.0,
  https://github.com/sigsep/open-unmix-pytorch).

## Messungen
- Gegen das Referenz-Spleeter (Python 2.4) verglichen: etwa 65 dB Abstand pro Stem (tools/stems/README.md).
- Integrationstest: Drum-Loop von 5 s im Container in etwa 1 s getrennt; die Energie landet in
  „drums“; die Summe der Stems weicht −16 dB vom Mix ab, weil der Inhalt über 16,5 kHz stumm ist.

## Grenzen
- Klanglich schwächer als Demucs oder RoFormer-Modelle; Artefakte sind bei dichten Mixen hörbar.
- Inhalt über etwa 16,5 kHz fehlt in den Stems (Spleeter-Einstellung F = 1536).
- macOS nur Apple Silicon, weil ONNX Runtime 1.32 kein Intel- oder Universal-Paket mehr liefert.
  Windows und Linux haben noch keinen Installer.
- Segmente zu je 11,9 s werden ohne Überlappung getrennt, genau wie Spleeter selbst.
- Bisher kein Hörtest mit echtem Material.
