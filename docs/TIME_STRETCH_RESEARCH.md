# TIME_STRETCH_RESEARCH.md – Elastic (Tonhöhe und Länge getrennt)

Status: Phase 8, erste Umsetzung (2026-12-12). Code: `source/core/src/VoiceEngine.cpp`
(ElasticPool, startElastic, renderElastic, readElasticInput). Tests: `tests/core/ElasticTests.cpp`.

## Entscheidung (offene Entscheidung 5, vorläufig)
Standard-Engine: **Signalsmith Stretch 1.4.0** (MIT, gepinnt auf a670068d), mit Signalsmith Linear
0.6.4 (MIT). Gründe: kommerziell frei nutzbar, Header-only, mehrere Oktaven Pitch-Shift, kein
Lizenzrisiko. Rubber Band (GPL/kommerziell) und élastique (kommerziell) bleiben Optionen, wenn
Hörtests mit echtem Material das nötig machen. Bungee (MPL-2.0) ist der zweite freie Kandidat für
einen späteren Vergleich. **Es wurde noch kein Hörvergleich gemacht.**

Laut Hersteller klingt Signalsmith Stretch bei moderaten Stretch-Faktoren (0,75–1,5) am besten;
extreme Faktoren funktionieren, klingen aber deutlich „verwaschener“.

## Modi pro Cue
| Modus | Verhalten |
|---|---|
| Tape | Klassischer Sampler: schneller = höher (Sinc-Interpolation, keine Latenz, wenig CPU) |
| Elastic | Tonhöhe (Pitch/Fine/chromatische Taste) und Länge (LENGTH 0,25–4 x) unabhängig |
| Sync | Länge = n Beats beim Host-Tempo (0,25–64 Beats); folgt Tempoänderungen laufend. Ohne Tempo vom Host gilt LENGTH |

## Umsetzung
- 16 vorab angelegte Stretcher (Stereo, `presetDefault`: Block 120 ms, Intervall 30 ms bei der
  Ausgaberate). Mehr gleichzeitig elastische Stimmen spielen im Tape-Modus (dokumentierte Grenze).
- Start ohne Latenz: `outputSeek()` rechnet beim Anschlag den Vorlauf, damit das erste Ausgabesample
  dem Cue-Anfang entspricht (gemessen: Klang hörbar < 5 ms nach Note-On). Kosten: ein Rechenschub
  beim Anschlag.
- Samplerate: Quelle wird 1:1 eingespeist; Ausgleich über Transpositionsfaktor (Quellrate/Ausgaberate)
  und Eingaberate (Quellframes pro Ausgabesample = Quellrate/Ausgaberate/LENGTH).
- Reverse, Loops (vorwärts mit Crossfade, Ping-Pong) und Kantenblende passieren beim Einlesen der Quelle.
- Ende: nach dem Cue-Ende noch Ein-/Ausgangslatenz als Ausklang, dann ist die Stimme frei.
- Speicher und Puffer werden in `prepare()` angelegt und einmal „vorgewärmt“; im Audio-Thread keine
  Allokation (die Bibliothek nutzt intern `vector::resize` innerhalb der vorab reservierten Kapazität).

## Messungen (automatische Tests, synthetische Sinus-Signale)
| Messung | Ergebnis | Toleranz im Test |
|---|---|---|
| Länge bei LENGTH 0,5 / 1 / 1,5 / 2 | innerhalb −3 % … +(Ausklang + 20 ms) | bestanden |
| Tonhöhe 1 kHz bei allen vier Faktoren | ±1 % | bestanden |
| +12 Halbtöne, Länge 1 s | 2 kHz ±1 %, Länge ≥ 0,97 s | bestanden |
| Quelle 44,1 kHz an 48/96 kHz | 1 kHz ±1 %, Länge ≥ 0,97 s | bestanden |
| Sync 4 Beats bei 120 BPM (Cue 1 s) | ca. 2 s, Tonhöhe ±1 % | bestanden |
| Start-Latenz | < 5 ms bis hörbar | bestanden |
| CPU, 8 elastische Stimmen (Container x64, Release) | ca. 16 % Echtzeit, ca. 2 % pro Stimme | nur berichtet |

Nicht gemessen: Transienten-Verschmierung, Phasigkeit/Stereobild, Klang mit echten Drums, Vocals,
Akkorden. Das braucht Hörtests (Michael) und ein Messset mit echten Aufnahmen.

## Offen
- Transientenbewusster Modus (z. B. Transienten im Tape-Modus durchreichen), Formant-Erhalt
  (Bibliothek kann `setFormantFactor`), Auswahl Qualität/CPU.
- Hörvergleich gegen Bungee und ggf. kommerzielle Engines.
- Host-Sync für Loops an Taktanfang (Phase-Lock zur Host-Position) fehlt noch: Sync passt nur die Länge an.
