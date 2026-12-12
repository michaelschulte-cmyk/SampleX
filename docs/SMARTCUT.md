# SMARTCUT.md – SmartCut (Phase 9, erste Stufe)

Status: erste Umsetzung 2026-12-12. Code: `source/core/src/SmartCut.cpp`,
`source/plugin/SmartCutPanel.cpp`, Tests: `tests/core/SmartCutTests.cpp`, `tests/plugin` [smartcut].

## Was es kann
- **Transients**: ein Schnitt vor jedem erkannten Anschlag. Regler „Sensitivity“ (0–100 %).
- **Equal slices**: Bereich in 2–64 gleiche Teile, sample-genau.
- **Beat grid**: ein Schnitt je Notenwert (1/16 bis 4 Takte) beim Host-Tempo; ohne Host 120 BPM
  (wird im Panel angezeigt).
- Arbeitet auf der Waveform-Markierung, sonst auf der ganzen Datei.
- Vorschau als gestrichelte Linien im Waveform; erst „Create cues“ (oder Enter) legt Cues an,
  als **ein** Undo-Schritt, auf den nächsten freien Noten ab C1 (36). Esc schließt.
- Im Transienten-Modus wird stille Einleitung vor dem ersten Anschlag (nie über −60 dBFS)
  nicht zum Cue.

## Verfahren (Transients)
1. Mono-Mix, STFT 1024 Punkte, Hann-Fenster, Hop 256.
2. Spectral Flux auf log-Magnitude (`log1p(100·|X|)`), nur positive Änderungen, normiert.
3. Adaptive Schwelle: lokaler Median (±8 Hops) + Offset 0,35 … 0,05 (je nach Sensitivity),
   Peak-Picking, Mindestabstand 60 ms.
4. Verfeinerung im Zeitbereich: Stelle mit größtem Energieverhältnis (nächste 64 / vorige 512
   Samples), dann erstes Sample über 4× Grundrauschen, dann 0,25 ms Vorlauf, dann optional
   zum nächsten Nulldurchgang **nur rückwärts** (max. 1 ms), damit nie in den Anschlag
   geschnitten wird.

## Messungen (synthetisch, im Test gemessen)
Signal: abklingende Rausch-/Ton-Anschläge über −60-dB-Rauschteppich, bekannte Positionen.

| Samplerate | Treffer | frühester Schnitt | spätester Schnitt |
|---|---|---|---|
| 44,1 kHz | 8/8 | −11 Samples (0,25 ms) | 0 |
| 48 kHz | 8/8 | −12 Samples (0,25 ms) | 0 |
| 96 kHz | 8/8 | −24 Samples (0,25 ms) | 0 |

- Gleichmäßiger Sinus: keine Schnitte im eingeschwungenen Teil (nur der Tonbeginn selbst).
- Leise Anschläge (−28 dB) nur bei hoher Sensitivity (Test).
- Laufzeit: 180 s Mono bei 48 kHz in ca. 1,3 s (Release, Container, 719/719 Treffer).
  Bereiche über 20 s werden deshalb im Hintergrund analysiert.

## Ehrliche Grenzen
- Nur auf synthetischem Material gemessen. Kein Test mit echten Aufnahmen (Hall, sich
  überlagernde Noten, weiche Einsätze wie Streicher). Das Gate aus der ROADMAP
  (Evaluation auf annotiertem, legal beschafftem Material) ist **offen**.
- Keine Tempo-/Beat-/Downbeat-Erkennung, keine Tonart, kein „Find Samples“: das Raster nutzt
  das Host-Tempo, nicht ein erkanntes.
- Keine KI: rein klassische Signalverarbeitung.
