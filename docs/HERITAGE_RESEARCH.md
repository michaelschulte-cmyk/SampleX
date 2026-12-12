# HERITAGE_RESEARCH.md – Historische Sampler

Stand: 2026-12-12. **Alle Angaben stammen aus öffentlichen Quellen** (Handbücher,
Fachpresse, Enzyklopädien). Es wurde **keine Hardware gemessen**. Werte ohne
belastbare Quelle sind als „unbestätigt“ markiert. Messplan: HARDWARE_MEASUREMENTS.md.

Legende Belegstärke: **D** = dokumentiert (Handbuch/Hersteller), **P** = Fachpresse,
**S** = Sekundärquelle (Wiki, Händler), **?** = unbestätigt/Annahme.

## Übersicht

| Gerät | Jahr | Auflösung | Samplerate | Stimmen | Filter | Belege |
|---|---|---|---|---|---|---|
| E-mu SP-12 | 1985 | 12 Bit linear | 26,04 kHz | 8 Kanäle | wie SP-1200 | S |
| E-mu SP-1200 | 1987 | 12 Bit linear | 26,04 kHz | 8 Kanäle | Kanal 1–2 SSM2044 dynamisch, 3–6 feste Tiefpässe, 7–8 ungefiltert | S, P |
| Akai S900 | 1986 | 12 Bit | variabel 7,5–40 kHz | 8 | unbestätigt | S |
| Akai S950 | 1988 | 12 Bit | variabel bis 48 kHz | 8 | Tiefpass pro Stimme | S |
| Akai MPC60 | 1988 | 12 Bit **nichtlinear** | 40 kHz fest | 16 | keine Filter | D, P |
| Akai MPC60 II | 1991 | wie MPC60 (unbestätigt) | 40 kHz (unbestätigt) | 16 | keine | ? |
| Akai S1000 | 1988 | 16 Bit linear | 44,1 kHz stereo / 22,05 mono | 16 | unbestätigt | S |
| Akai MPC3000 | 1994 | 16 Bit linear | 44,1 kHz | 32 | dyn. resonanter Tiefpass mit Hüllkurve | D |
| Akai MPC2000 | 1997 | 16 Bit | 44,1 kHz | 32 | 2-Pol-Tiefpass (unbestätigt für Nicht-XL) | S |
| Akai MPC2000XL | 1999 | 16 Bit | 44,1 kHz | 32 | 1× 2-Pol-Tiefpass | S (Akai-Vergleichstabelle) |

## Gerätedetails

### E-mu SP-1200 / SP-12
- 12 Bit linear, 26,04 kHz. **Kein Rekonstruktionsfilter** am Wandler, Spiegelfrequenzen
  über Nyquist bleiben hörbar und machen den Klang heller ([Wikipedia](https://en.wikipedia.org/wiki/SP-1200)).
- Tonhöhenänderung per **Drop-Sample** (Samples auslassen/wiederholen), erzeugt
  charakteristisches Aliasing. Inphonik RX1200 modelliert explizit „aliased pitch tuning“,
  SSM2044 und Eingangsverstärker ([MusicRadar](https://musicradar.com/news/inphonik-rx1200-emu-sp1200-plugin)).
- 10 s Gesamt-Samplezeit, max. 2,5 s pro Sound (SP-12 Turbo: 5 s).
- Filter: drei Paare analoger Tiefpässe mit steigender Grenzfrequenz, Kanal 1/2 SSM2044
  dynamisch, 7/8 ungefiltert; separate ungefilterte Ausgänge 1–6 (nur SP-1200).
- Modellierungsfolgerungen für **Heritage 1200**: 12-Bit-Quantisierung linear,
  Resampling auf 26,04 kHz mit historischem Eingangsfilter, Drop-Sample-Transposition
  ohne Interpolation, Zero-Order-Hold-Ausgabe ohne Rekonstruktionsfilter, optional
  kanalabhängiger Ausgangsfilter (SSM2044-artiger 4-Pol-OTA-Tiefpass), Eingangs-Sättigung.
  Exakte Filterkurven: **?** bis zur Messung.

### Akai MPC60
- 12 Bit **nichtlinear** gespeichert („für geringeres Rauschen“), 40 kHz fest,
  18 kHz Frequenzgang, keine Loop- oder Filterfunktionen, 16 Stimmen,
  max. 5,2 s pro Sample, 13,1 s (erweitert 26,2 s) ([Music Technology, über muzines](https://www.muzines.co.uk/articles/akai-mpc60/1079)).
- MPC3000-Handbuch bestätigt: „von 12-Bit nichtlinear auf 16-Bit linear“ ([ManualsLib](https://www.manualslib.com/manual/207365/Akai-Mpc-3000.html?page=20)).
- Sequencer: 96 PPQN, Shuffle 50–75 %.
- Kompandierungskurve **nicht öffentlich dokumentiert** (?). Hypothesen (zu prüfen):
  segmentierte Kennlinie ähnlich µ-law/A-law oder Gleitkomma-ähnliche Exponent/Mantisse.
  Ohne Messung nur als „inspiriert“ ausliefern.
- Folgerungen für **Heritage 60**: nichtlineare Quantisierung (pegelabhängiges
  Rauschen, Klein-Signal-Körnung), 40 kHz, Swing-Raster auf 96 PPQN-Basis als
  optionales Timing-Feature.

### Akai S900 / S950
- S900: 12 Bit, Samplerate variabel von 40 kHz bis 7,5 kHz, 8 Stimmen, 8 Einzelausgänge.
- S950: 12 Bit, bis 48 kHz, 8 Stimmen, erster Akai-Sampler mit Time-Stretch
  ([Perfect Circuit](https://www.perfectcircuit.com/signal/akai-s-series-samplers)).
- Inphonik RX950 beschreibt einen steilen Butterworth-Tiefpass 6. Ordnung am Ausgang,
  regelbare Bandbreite (Ziel-Samplerate + A/D-Schaltung, subtiles Aliasing),
  „Brilliance“ und Eingangsgain-Grit ([Plugin Boutique](https://www.pluginboutique.com/products/5631-RX950-Classic-AD-DA-Converter)).
  Das sind Herstellerangaben eines Emulations-Produkts, keine Primärquelle zur Hardware.
- Folgerungen für **Heritage 950**: wählbare historische Samplerate (der klassische
  Workflow: niedrige Rate + Anti-Aliasing-Filter, das mit der Rate mitwandert),
  12-Bit linear, Ausgangsfilter, Eingangsstufe. Filterordnung/-kurve **?**.

### Akai S1000
- 16 Bit, 44,1 kHz stereo oder 22,05 kHz mono, 16 Stimmen, Time-Stretch.
- Folgerung: „sauberer“ 16-Bit-Charakter, Interesse liegt in Interpolation,
  Filter und Ausgangsstufe. Niedrige Priorität für erste Heritage-Version.

### Akai MPC3000
- 16 Bit linear, 44,1 kHz, 32 Stimmen, dynamischer resonanter Tiefpass mit Hüllkurve
  pro Stimme ([MPC3000-Handbuch](https://www.manualslib.com/manual/207365/Akai-Mpc-3000.html?page=20)).
- Wandler-/Ausgangsstufe (oft diskutierter „Punch“) **nicht** öffentlich belastbar
  dokumentiert (?). Service-Manual existiert öffentlich ([ManualsLib](https://www.manualslib.com/manual/1234610/Akai-Mpc3000.html?page=3)),
  in Phase 10 auf Schaltungsdetails (Wandler-ICs, Ausgangsfilter) auswerten.

### Akai MPC2000 / MPC2000XL
- 16 Bit, 44,1 kHz, 32 Stimmen. Laut Akai-Vergleichstabelle (2000XL-MCD):
  1× 2-Pol-Tiefpass, Stereo-Ausgang unsymmetrisch, 8 Einzelausgänge optional
  ([Akai-Vergleichstabelle](https://cf3.zzounds.com/media/MPC_Comparison_Chart-cb0012a5b7037b02d7df1f5f2df5b77c.pdf)).
- Folgerung für **Heritage XL**: 16-Bit, Fokus auf Interpolation beim Transponieren,
  Filtercharakter, Ausgangsstufe.

## Modellierungsprinzipien (abgeleitet)
1. Gleiche nominelle Bittiefe ≠ gleicher Klang. Unterschiede entstehen durch
   Kennlinie (linear/nichtlinear), Samplerate, Anti-Aliasing- und
   Rekonstruktionsfilter, Transpositionsverfahren (Drop-Sample vs. variable
   Taktfrequenz vs. Interpolation), analoge Stufen.
2. **Reihenfolge ist entscheidend**: Was passiert vor dem virtuellen Sampeln
   (Pitch hoch → sampeln → beim Abspielen runter, der „45-RPM-Trick“) klingt anders
   als dieselbe Änderung beim Abspielen. Signalfluss in DSP_ARCHITECTURE.md trennt
   „Record-Stage“ und „Playback-Stage“.
3. Aliasing ist in Heritage-Modi gewollt und wird nicht weggefiltert.
4. Transposition im Original: Bei Geräten mit variabler Abspielrate (oft
   Taktteilung) wandert das Spektrum der Spiegelfrequenzen mit der Tonhöhe.
   Welches Gerät welches Verfahren nutzt, ist pro Gerät zu belegen (?).

## Offene Recherchepunkte
- MPC60 Kompandierungskurve (Service-Manual, Wandler-IC-Datenblätter).
- S950 Filtertopologie und Ausgangsstufe (Service-Manual).
- MPC3000 und 2000XL Wandler-ICs und Rekonstruktionsfilter.
- Transpositionsverfahren pro Gerät (Drop-Sample, variable Clock, Interpolation).
- Zugang zu echter Hardware für Messungen (Michael: Besitz/Leihe/Studio?).
