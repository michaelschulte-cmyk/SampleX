# BUILD.md – Bauen von SampleX

Status: Phase 2 (2026-12-12). Linux-Build im Container verifiziert; macOS und Windows über CI (noch nicht gelaufen).

## Geprüfte Umgebung (2026-12-12)
| Umgebung | Details | Zweck |
|---|---|---|
| Cloud-Container | Ubuntu 24.04.5, x86_64, 4 Kerne, 15 GB RAM, GCC 13.3, Clang 18.1.3, CMake 3.28.3, Ninja 1.11.1, Python 3.13, Node 22, Git 2.43 | Linux-Builds, Tests, DSP-Messungen, Doku |
| Michaels Mac | MacBook Pro, Apple Silicon (arm64) | AU, AAX, macOS-Builds, Signierung, Host-Tests |
| CI (geplant) | GitHub Actions: ubuntu, macos (arm64), windows | Reproduzierbare Builds aller Formate |

## Linux-Abhängigkeiten für JUCE (laut JUCE 9.0.7 docs/Linux Dependencies.md, plus xvfb für Tests)
libasound2-dev, libjack-jackd2-dev, libcurl4-openssl-dev, libfreetype-dev,
libfontconfig1-dev, libx11-dev, libxcomposite-dev, libxcursor-dev, libxext-dev,
libxinerama-dev, libxrandr-dev, libxrender-dev, libxi-dev, libwebkit2gtk-4.1-dev, libegl-dev,
libglu1-mesa-dev, mesa-common-dev, xvfb

## Befehle
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release   # lädt JUCE, clap-juce-extensions, Catch2 (gepinnt)
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```
Optionen: `-DSAMPLEX_BUILD_PLUGIN=OFF` (nur Kern + Tests, schnell), `-DSAMPLEX_BUILD_TESTS=OFF`.

Artefakte: `build/source/plugin/SampleX_artefacts/Release/{VST3,CLAP,Standalone,AU}`.

## Validierung
```
xvfb-run -a pluginval --strictness-level 10 --validate-in-process build/source/plugin/SampleX_artefacts/Release/VST3/SampleX.vst3
xvfb-run -a clap-validator validate build/source/plugin/SampleX_artefacts/Release/CLAP/SampleX.clap
```
pluginval 1.0.4 (Release-Binary), clap-validator 0.4.1 (aus Quellcode mit cargo gebaut).

## Gepinnte Abhängigkeiten
| Paket | Version | Commit |
|---|---|---|
| JUCE | 9.0.7 | ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a |
| clap-juce-extensions | main 2026-12-09 | 6da5b6dc5b3c342c99409410c2251c3f95a0b761 |
| Catch2 | v3.16.1 | 5010924c4d8e912e64fd64a11819eecacf572c06 |
