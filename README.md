# Resoniq Studio

A native macOS workstation for guitar and bass: build a rig from amp captures,
cabinets and pedals, play it, and keep what you play.

It stands on the open-source [TONE3000 plugin](https://github.com/tone-3000/tone3000-plugin),
which is where its amp engine, its access to the TONE3000 catalogue and much of
its groundwork come from. Studio is a personal project of its own. It is not
made, endorsed or supported by TONE3000.

![Rig with the cabinet microphone mixer open](docs/images/rig-cab.png)

## What it does

- **Rig.** Amp captures (NAM A1, A2 Full and A2 Lite), impulse responses and
  twenty pedals on a bench you rearrange by dragging. One chain or two, with a
  branch and a merge, and a six-band EQ on every block. Search and audition
  tones from [TONE3000](https://www.tone3000.com) in the library, or drop in your
  own NAM and WAV files, which need no account and no connection.
- **Snapshots.** Switch between four states while playing or morph between two.
  Use Macros to move several controls together. Save runs of effects in the
  library, split by frequency, or open a cabinet to place and align microphones.
- **Lab.** Compare your playing with a recording in Match. Inspect the live
  signal in Scope, check the rig for problems, or measure a guitar in Passport.
  Blind hides names while you compare sounds. Atlas maps local captures and
  cabinets, and Breed creates variations you can keep as snapshots.
- **Track.** Records the dry guitar and the rig together, so a take can be played
  again through another rig: the reamp room lines several up at the same loudness.
  Loop takes, comping, fades, level and pan automation, export to WAV, AIFF or
  FLAC, and a whole session in one file, which leaves out tones whose licence does
  not allow sharing. Click the session name and choose Rig Timeline to save
  or restore a rig. That history stays in the local session folder.
- **Practice.** A metronome, a drum machine, an eight-track looper and a player that
  slows a song down or changes its key, on a tray that opens over any view.
- **Stage.** The preset, the tuner and eight footswitches, readable from standing
  height. The switches can be mapped to a MIDI pedal.
- **A window that is a window.** Panels you drag and fold, fullscreen, and a zoom
  from 75 to 200 % that is separate from the window's size.

### MIDI pedals

Turn the controller on in Settings, Audio, MIDI Inputs. The monitor there shows
what it sends. Then choose a control in Settings, Studio, MIDI Mapping and move
the switch or pedal: control changes, notes and program changes can step through
presets, pick one by name, switch effects, tap the tempo, open the tuner or sweep
any knob. A map can be saved for each set of controllers.

A BOSS GX-1 works as the audio interface: Studio takes its dry guitar, inputs 3
and 4, and leaves its effects out. It is not a foot controller for Studio. Nothing
arrived over USB MIDI from its switches or its pedal, and BOSS's guides describe
no such messages. `swift script/monitor-gx1.swift` shows what yours sends.

It runs as an app and as a VST3, AU or CLAP plugin; Track, Practice and Lab are the
app's only. Sessions are folders in `~/Music/Resoniq Studio`. They, your presets and
downloaded tones stay on your Mac. Nothing is sent anywhere except the TONE3000
requests you make.

| Track · Rig Timeline | Lab · Scope |
| --- | --- |
| ![Track session menu with Rig Timeline](docs/images/track-menu.png) | ![Lab showing a held spectrum](docs/images/lab-scope-small.png) |

These captures use the native editor in UiTestbed with example rigs and test signals.

## Install

There is no download. Build it (below), then:

```sh
ditto "build/plugin/TONE3000_artefacts/Release/Standalone/Resoniq Studio.app" "/Applications/Resoniq Studio.app"
./script/install-plugin.sh        # VST3, AU and CLAP, for your user only
```

or make an installer with `./script/create-pkg.sh`. It keeps its own names and
folders, so the official TONE3000 plugin can stay installed beside it.

## Build

You need Xcode, CMake 3.22 or later, and an Apple Silicon Mac. JUCE is fetched
when you configure.

```sh
git clone --recursive https://github.com/xndrncp08/resoniq-studio.git
cd resoniq-studio
cp .env.example .env              # TONE3000's community key, for signing in
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target TONE3000_Standalone TONE3000_VST3 TONE3000_AU TONE3000_CLAP -j
```

## Test

```sh
./script/test-dsp.sh              # the engine, against real models
./script/test-studio.sh           # recording, practice tools and analysis
./script/validate-plugin.sh       # pluginval, auval and clap-validator
```

To check a local preset offline, build the RigBench target and run
`build/test/bench/RigBench_artefacts/Release/RigBench --offline "/path/to/file.t3kpreset"`.
It removes network locations from a temporary copy and checks for finite audio
from embedded models. The original preset stays untouched. Use `--switch` for
six staged switches. The reported mute time includes the fade down and ends
when the upward ramp is released.

The interface has its own testbed, which draws every screen to a picture and
tests it: see [plugin/ui/README.md](plugin/ui/README.md).

## Where things are

| Path | What it holds |
| --- | --- |
| `plugin/` | The processor: chain, effects, cabinets, presets, MIDI ([engine](plugin/docs/engine.md), [other notes](plugin/docs)) |
| `plugin/ui/` | The interface ([guide](plugin/ui/README.md), [design](plugin/docs/native-ui.md)) |
| `studio/` | Recording, practice tools and tone analysis, on their own ([guide](studio/README.md)) |
| `design/equipment/` | The Blender scripts that model and render the equipment |
| `test/`, `script/` | Engine tests; build, install and packaging scripts |
| `BUILD_STATE.md` | Where the work stands |

## Licence and credits

[MIT](LICENSE), with TONE3000's copyright notice kept. JUCE is under
[its own licence](https://juce.com/legal/juce-9-licence/).

The amp modelling is [Neural Amp Modeler](https://github.com/sdatkinson/neural-amp-modeler)
by Steven Atkinson, and the full list of what the engine owes to whom is in
[engine.md](plugin/docs/engine.md#credits). The pedals, amplifiers, cabinets and
microphones on screen are original models, rendered in Blender. Fonts, textures
and icons are listed with their licences in
[ATTRIBUTION.md](plugin/ui/assets/ATTRIBUTION.md).
