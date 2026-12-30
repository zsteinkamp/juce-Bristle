# Bristle (VST3 / AU)

An instrument modeled on a drummer's brush. Every note scatters up to 6,000 copies of one short sound (the impulse) in time, left to right and near to far, each in its own bell curve. With a click it's a brush; with a clap it's a crowd; with a bell it's a cloud.

It comes with 21 impulses, takes your own by drag and drop, and responds to MPE.

![Bristle's window: the list of impulses, the current sound, the last stroke as a cloud of dots, and the knobs](docs/bristle.png)

Built with [JUCE](https://juce.com). Formats: VST3 (macOS and Windows), AU (macOS), and a Standalone app if you build it yourself.

## Download and install

Get the latest installer from the [Releases page](https://github.com/zsteinkamp/juce-Bristle/releases).

- **macOS 11 or newer:** open `Bristle-<version>-macOS.pkg`. It installs the VST3 and the Audio Unit (click **Customize** to choose one). The installer isn't notarized, so macOS refuses to open it at first. Go to **System Settings → Privacy & Security**, scroll down, and click **Open Anyway** next to the Bristle message.
- **Windows (64-bit):** run `Bristle-<version>-Windows-Setup.exe`. It installs the VST3. The installer isn't code-signed, so SmartScreen may say "Windows protected your PC". Click **More info → Run anyway**. Uninstall from Settings → Apps.

Then rescan plug-ins in your DAW. Bristle is an instrument, listed under **Zack Steinkamp**.

<details>
<summary>Manual install (zip files)</summary>

- **Windows:** copy `Bristle.vst3` into `C:\Program Files\Common Files\VST3\`.
- **macOS:** copy `Bristle.vst3` into `~/Library/Audio/Plug-Ins/VST3/` and `Bristle.component` into `~/Library/Audio/Plug-Ins/Components/`, then clear the download quarantine flag:

  ```sh
  xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Bristle.vst3 ~/Library/Audio/Plug-Ins/Components/Bristle.component
  ```

</details>

## Playing it

- Notes play the stroke at different pitches. C3 is the impulse's own pitch.
- Pick a built-in impulse on the left, or drop any audio file on the window. Up to 3 seconds are kept, silence in front is trimmed, and the sound is saved inside your song.
- Click the dots to hear the stroke. Each dot is an impulse: time runs left to right, up and down is left and right, and bigger is nearer.

| Knob | What it does |
| --- | --- |
| Impulses | How many copies each note scatters |
| Spread | How smeared in time the stroke is |
| Skew | Left: bunches up early and trails off. Right: builds up to the end |
| Early | How far ahead of the note the densest moment lands. Needs Look-ahead |
| Thump | How much the impulses push the same way: hiss at 0, weight at 100 |
| Tune, Key Track | Pitch, and how closely it follows the keys |
| Scatter | A random pitch spread within the stroke (12 pitches per note) |
| Length | Cuts each impulse short |
| Pan, Width | Center and spread, left to right. Above 100% Width pushes impulses outward, and at 200% each one is hard left or hard right, with Pan setting the odds |
| Distance, Depth | Center and spread, near to far. Far is quieter, duller and wetter |
| Low-pass, Reverb, Room | Brightness at 1 m, how much room you hear and how long it rings |

**Look-ahead** lets impulses land before the note, as a real brush does. It adds 100 ms, which the DAW compensates for on playback, so use it for sequenced parts and turn it off to play live. With it off, the stroke starts when you press the key.

**Modulation:** six slots, each moving one knob from Key, Velocity, Mod Keys, Mod Wheel, Pitch Bend, Pressure, Random, Slide, Glide or Lift. Tune, Pan, Distance, Low-pass, Reverb and Level keep following while a note sounds. The other knobs shape how the impulses scatter, so they're read when the note starts. When modulation moves a dial, a blue arc shows how far, and the number under it turns blue and shows the resulting value for the last note played. Point at the dial to see the value you set. **Mod Keys Below** sets aside the low end of the keyboard: those notes are silent, and the two octaves under the split set the Mod Keys value for the notes that follow.

## MPE

Bristle always listens for MPE, so there is nothing to turn on in the plug-in itself.

### Turn on MPE in Ableton Live

Live doesn't know that a VST3 plug-in supports MPE, so you have to tell it. Right-click Bristle's title bar in the device view and choose **Enable MPE Mode**. "MPE" then appears in the title bar. To have it on every time you add Bristle, choose **Save as Default Configuration** from the same menu afterwards.

<img src="docs/enable-mpe.png" width="301" alt="The menu on Bristle's title bar in Live, with Enable MPE Mode checked">

### What each finger does

| Finger | Source | At first |
| --- | --- | --- |
| Strike | Velocity | Loudness |
| Press | Pressure | Level, +25% |
| Slide | Slide, 0 in the middle | Low-pass, +50% |
| Glide | Glide, 100% at an octave | Bends the note's pitch |
| Lift | Lift, set when the finger leaves | Nothing |

Channel 1 plays and bends every note, as on an ordinary keyboard. Channels 2 to 16 carry one finger each.

**Glide Range** has to match the controller, usually 48. At 0, gliding doesn't bend but still modulates. **Bend Range** is the pitch wheel's.

## Updates

**About**, at the bottom left, shows your version and links to the website. Bristle asks the website for the latest version once when you first open its window, and again each time you open About. It sends nothing about you or your music. When there's a newer version, the button says **Update available**.

## Building

Needs CMake 3.22+ and a C++17 compiler (Xcode on macOS, Visual Studio 2022 on Windows). JUCE is downloaded at configure time.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
./build/BristleTests_artefacts/Release/BristleTests   # sound checks
make install                                          # macOS: VST3 + AU into ~/Library/Audio/Plug-Ins
```

## Releases

GitHub Actions builds macOS (universal) and Windows on every push. Pushing a tag also publishes a release with the installers and zipped plug-ins:

```sh
git tag v2026.12.30 && git push origin v2026.12.30
```

## Credits

The built-in sounds are public domain; sources are in [SAMPLES.md](https://github.com/zsteinkamp/juce-Bristle/blob/main/SAMPLES.md).

## License

GPLv3, see [LICENSE](https://github.com/zsteinkamp/juce-Bristle/blob/main/LICENSE). JUCE is used under the AGPLv3, and [PFFFT](https://bitbucket.org/jpommier/pffft) under the FFTPACK license (see `ThirdParty/pffft/pffft.h`).
