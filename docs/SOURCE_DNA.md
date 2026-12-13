# SOURCE_DNA.md – Aufnahmemedium (Clean HD, Vinyl, Bandmaschine, Kassette)

Stand 2026-12-13. Kern: `source/core/include/samplex/core/SourceDna.h`, `source/core/src/SourceDna.cpp`.
Plugin: `MediaPrinter` (Hintergrund-Render pro Quelle), `SourceDnaPanel` (SAMPLE INPUT).

## Signalkette
Original → **Source DNA** (Medium) → Sampling (Heritage-Record-Stage) → Heritage-Playback → Cue → Output-FX.
Source DNA ist ein nicht-destruktiver Offline-Print pro Quelle: gleiche Länge, gleiche Rate, daher bleiben
alle Cue-Positionen gültig. Bis der Print fertig ist, spielt das Original. A/B spielt das Original
(nicht gespeichert). Pegelangleich (Standard an) misst RMS vor/nach und gleicht aus.
Wird ein Medium gerendert, passiert das nie im Audio-Thread.

## Modelle (Lehrbuch-Signalwege, Parameterwerte geschätzt)
Alle Werte sind Schätzungen aus öffentlichen Quellen, keine Messung an echten Geräten.

- **Band (Reel 7.5/15/30 ips, Kassette):** Pre-Emphasis (NAB 50 µs bei 7.5/15 ips, AES 17.5 µs bei 30 ips,
  Kassette 120 µs; Anhebung auf +12 dB begrenzt) → tanh-Sättigung → De-Emphasis; dadurch werden Höhen zuerst
  komprimiert. Head Bump (Reel 35/55/100 Hz, Kassette 45 Hz) + Hochpass. Spacing Loss (Wallace, 54.6·d/λ dB)
  und Gap Loss sinc(πg/λ) als linearphasiges 127-Tap-FIR. Elektronik-Tiefpass 4. Ordnung. Wow & Flutter als
  modulierte Leseposition (kubische Hermite). Azimut-Versatz rechts. Kassette: Dropouts (Poisson). Rauschen
  durch De-Emphasis und Verluste geformt.
- **Vinyl:** Mono-Bass (Seiten-Hochpass 60–170 Hz), Tracing-Verzerrung (vorwiegend 2. Harmonische),
  MM-Tonabnehmer-Resonanz (11–13.5 kHz, +1..4 dB), Tiefpass, Low-Shelf 150 Hz, Exzentrizitäts-Wow 0.556 Hz
  (33⅓ U/min), Rumpeln (gegenphasig, Tonarm-Band 10 Hz), Oberflächenrauschen, Knistern (Poisson) und
  Knackser, die alle 1.8 s wiederkehren.
- **Clean HD:** unverändert.

## Messungen (synthetisch, `tests/core/SourceDnaTests.cpp`)
| Medium | 45 Hz vs 1 kHz | 12 kHz vs 1 kHz |
|---|---|---|
| Reel 7.5 ips | +1.6 dB | −1.0 dB |
| Reel 15 ips | +1.6 dB | −0.3 dB |
| Reel 30 ips | −0.9 dB | −0.2 dB |
| Kassette | +1.2 dB | −5.2 dB |
| Vinyl | +0.9 dB | +2.6 dB |

Kompression bei −6 dBFS (ohne Pegelangleich): Kassette 500 Hz −1.6 dB / 8 kHz −7.7 dB; Reel −0.5 / −2.4 dB.
Gleichlauf (Spitze): Reel 0.14 %, Kassette 0.80 %, Vinyl 0.21 %. Rauschen bei Noise = 0: kein Rauschen.
Vinyl-Seitensignal bei 40 Hz −19 dB. Pegelangleich: Abweichung 0.0 dB (Test-Toleranz ±1 dB).
Im Plugin gemessen: Drum-Loop clean −15.17 dB, Kassette −15.34 dB RMS.

## Quellen (öffentlich)
- Sound On Sound, Analogue Tape Machines: https://www.soundonsound.com/techniques/analogue-tape-machines
- Wikipedia, Wow and flutter measurement (Profi-Maschinen ca. 0.02 %, gute Kassette ca. 0.08 %).
- Stereophile, Messungen von Plattenspielern/Tonabnehmern (Resonanz, Rumpeln).
- ChowTape-Handbuch (GPL): nur Reihenfolge der Stufen als Orientierung, kein Code übernommen.

## Grenzen
- Kein Hörtest mit echtem Material; Parameter sind Schätzungen.
- Ein Medium gilt für alle Quellen (pro Quelle noch nicht wählbar). Nicht im Undo (wie Master-FX).
- Lange Dateien brauchen einige Sekunden Render; in der Zeit spielt das Original.
