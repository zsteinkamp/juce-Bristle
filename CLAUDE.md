# Bristle (JUCE)

VST3/AU/Standalone instrument (C++17, CMake, JUCE via FetchContent, tag in `BR_JUCE_TAG`). Same scheme as `../juce-SimulScrub` and `../juce-TapPanZeit`.

## How the sound is made (`Source/Engine.cpp`)

- A note is a train of ticks convolved with the impulse. Each tick is a click through the low-pass for its distance, scaled for its place, so filtering and placing cost nothing per sample. **Don't go back to one sample-reading voice per impulse:** that took 228% of a core for 6,000 hand bells; this takes 1.6%.
- The whole train is known at note-on, so each block of the partitioned convolution is computed at once: no latency. Each stream works in bursts of `blockSize`; Scatter uses 12 streams (one pitch each) with staggered block starts.
- The FFT is PFFFT (`ThirdParty/pffft`) on every platform. JUCE's own is fast only on Apple; its fallback made Scatter use 70-100% of a core on Windows.
- Spectra live in a preallocated pool (`poolParts`). When it runs low, the oldest note is faded. Nothing allocates on the audio thread.
- `strokeGain` keeps loudness even across impulses, counts and spreads, using the impulse's spectrum and the arrival distribution's characteristic function. Low frequencies add up in step (with Thump), highs add like noise.
- Arrival times are a skew-normal with its PEAK at 0, so Skew reshapes a stroke without moving it.
- MPE has no switch: channel 1 reaches every note, channels 2-16 only the notes held there (`BristleProcessor::touchChanged`).
- What moves during a note is applied to its finished output (`Engine::pullShaped`): a varispeed read for bends (no latency, since the rest of the note is already known), a filter that swaps one low-pass frequency for another, a level, and a rotation for pan. A new live target goes in `liveKnobs`, `express()` and `Expression`. **At rest it must change nothing** ("a route that isn't moving" test): rendering notes bright and closing them down was tried, and lost the near/far brightness differences.
- With Look-ahead, expression is held back in `Shaper::later` as long as the sound is.
- Live, the stroke is shifted so its first 1% lands on the note. With Look-ahead it plays 100 ms late and reports that latency.

## Gotchas

- In `PluginEditor.h`, attachments must be declared after every slider they touch, or closing the window crashes the host.
- Factory impulses are saved in songs by NAME. Don't rename them.
- Modulation sources and knobs are saved by position, so add new ones at the end.
- Dropped sounds are embedded in the saved state as 16-bit PCM.

## Build / test

- `make install` builds, then installs to `~/Library/Audio/Plug-Ins`; `make clean` uninstalls (it leaves `build/` alone).
- `BristleTests` runs every check; `BristleTests Timing` runs one section, so sections can run side by side. Run `Speed` alone. `BristleTests Export <folder>` writes a WAV per impulse and `ui.png`.
- AU: `auval -v aumu Brsl Zstk`.
- About (`AboutPanel`) copies the M4L devices' about window (via `../juce-SimulScrub`), but as an overlay in the plug-in window, so it can't hide behind the DAW. `UpdateCheck` reads `https://plugins.steinkamp.us/version/juce-Bristle`, which only changes when the site syncs: **after a release, run `make sync` on the site or nobody is told about it.** The devices' usage ping isn't copied.
- **The bundles are signed (ad hoc) as the very last build step.** JUCE signs the VST3 and then writes `moduleinfo.json` into it; Live's scanner then says "a sealed resource is missing or invalid" and lists no plug-in. pluginval and auval don't notice. `make install` and `build-pkg.sh` fail on a broken signature. When Live can't find a plug-in, read `~/Library/Preferences/Ableton/Live <version>/PluginScanner.txt`.
- CI (`.github/workflows/build.yml`) builds and tests macOS and Windows on every push; a `v*` tag publishes a GitHub Release. Versions are the release date without leading zeros (`2026.12.29`): set `project(... VERSION)` in `CMakeLists.txt`, then tag `v2026.12.29`. Speed is reported there but can't fail the build.
- Installers: `installer/macos/build-pkg.sh <version>` and `installer/windows/Bristle.iss` (Inno Setup). Both unsigned. `make clean` also removes what the macOS installer put in `/Library` (asks for sudo).
- The picture in the README is `ui.png` from `BristleTests Export`, copied to `docs/bristle.png`.
