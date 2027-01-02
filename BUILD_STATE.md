# Resoniq Studio: build state

Compact working record. Read this first in a new session. Update it with every milestone.

## Takeover from Codex, 2026-12-31 (late)

Picked up at 7c121e7, clean and pushed.

- **Reviewed** the merged Lab and Rig work (a2ae1e5), 9fb1982, 763d72c and 7c121e7: outward calls, file deletion, thread hand-offs, and everything on the audio thread. Nothing to fix. The UI files were scanned and looked at in captures, not read line by line.
- **Fixed** the console at 720 px with two chains: the output meter was pushed out of sight. Modules now close up to 6 px and the plate may shrink to 72 %. One chain keeps full size. `Window layout` checks every knob and meter in the console, where it only checked the Output knob.
- **Checks on this build:** DspTests 787 passed (five shards), StudioTests 275 passed, pluginval strictness 10 on the VST3, auval on the installed AU, clap-validator 35 passed, 0 warnings, 9 skipped. all 77 classes pass on this build, in several runs: 52 without the keyboard, 25 with real focus once the Mac was idle. Preset reorder, and one check in Scroll surfaces, only passed after moving the test window: JUCE drops a pointer event where another app's window lies on top, and macOS dialogs were open mid-screen. So answer or close system dialogs before a UI run, and run classes that drag or click one at a time; six at once lost events.
- **Installed** the app and the three plug-ins (ad-hoc signed). The app restored its rig and painted at 1710 x 1033. macOS asks for the microphone again after every install, and the audio device stays closed until someone answers.
- **Benchmark** (RigBench 0.33, one run in use and one idle): 0 late of 27,870 callbacks in both, preset ready 34 and 43 ms, muted 8 and 8 ms. The heaviest rig, a1Standard, read 39 to 42 % median where the table below says 28 %. The 29 December binary reads the same tonight, run in turn with this one, so it is the machine's state and not the code. Compare builds only side by side.

### GX-1: what is known (1 January 2027)

| Question | Answer | Evidence |
| --- | --- | --- |
| USB audio | 4 in, 4 out, 48 kHz, unnamed channels | CoreAudio; no gaps in 12 s with both MIDI ports open |
| Which inputs are dry | **3 and 4 are the dry guitar, 1 and 2 the processed sound** | At rest 1 and 2 carry the noise of 3 and 4, 27 dB louder and 0.48 ms later (coherence 0.93 over 30 s, chance 0.006; a known 2 ms shift read 2.00). BOSS lists EFX OUT and DRY OUT as separate USB levels |
| Switches and pedal over USB MIDI | Nothing arrives | The player went through them on 1 January; the log is empty, and the unit answered an identity request on both ports before and after. They were not timed against the log or repeated. Once, at 18:00:34, the processed sound rose 10 dB and stayed there with the dry guitar unchanged, so something on the unit probably changed; neither USB nor the open Bluetooth link carried a message. What was touched is not known |
| USB MIDI itself | Works both ways | Identity reply on both ports: `F0 7E 10 06 02 41 0D 06 01 00 00 00 00 00 F7` (41 is Roland) |
| Bluetooth | Offers standard Bluetooth MIDI as "GX-1 MIDI 1". Connects, notifications turn on | Nothing came over it in 10 minutes, not even an identity reply, and macOS made no MIDI input of it. **The switches were not knowingly pressed while it was connected** |
| What BOSS says | No MIDI for switches or pedal | The [Parameter Guide](https://static.roland.com/assets/media/pdf/GX-1_Parameter_eng01_W.pdf) has only internal targets, and no MIDI implementation is published. The Bluetooth link is for BOSS TONE STUDIO, one device at a time |
| Computer sound through its effects | Not at the unit's present settings | Sweeps to outputs 1/2 (to -36 dBFS) and 3/4 (to -30 dBFS) came back on no input. So no round trip was measured; that needs a cable, or DRY TO EFX turned up |

So the GX-1 is Studio's interface, not its foot controller, and no preset navigation was built on it. Any controller that sends CC, notes or program changes works through MIDI Mapping. Do not send the GX-1 undocumented SysEx to look for more.

**Fixed:** Studio took an interface's first input by default, so a GX-1 was played through its own effects and then through Studio's amp. `GuitarInput.h` starts it on 3 and names the four inputs. A setup that was already remembered keeps its channel; the one for GX-1 with the MacBook speakers was corrected by hand on this Mac (settings backed up beside the original). In the installed app the input meter at rest read about -20 dB on channel 1 and the bottom of the scale on 3.

## Precision and GX-1, 2026-12-31

- Continued from a2ae1e5 on feat/unbound-studio. PR #1 targets main. The first Precision push 9fb1982 passed the macOS Studio modules workflow.
- Studio → MIDI Mapping learns CC, note-on and program changes. Choose a preset by name to bind its ID. A learned PC takes priority over bank order. Existing previous/next, block bypass, tap, tuner, expression range, curves and 14-bit CC use the same mapper. Active channels and controls remain shared across enabled ports.
- System → MIDI Inputs lists JUCE CoreMIDI sources including Bluetooth devices connected in macOS. Enable the port to see its last four non-clock messages with source, channel, raw bytes or SysEx length. Save profile stores the map and channel in local app settings keyed by the sorted enabled input IDs. Recall replaces the map explicitly. Hotplug reopens remembered IDs without discarding unsaved edits. A changed endpoint ID may require re-enabling and saving again.
- Actual USB probe detected GX-1 and GX-1 DAW CTRL as both sources and destinations. Both source connections returned success. During passive monitoring a separate silent-output CoreAudio probe received 1,126 callbacks over 12 s, 48 kHz, 512 frames, four channels, zero timestamp gaps. Channel peaks 0.1245 / 0.1262 / 0.00136 / 0.00136. No dry channel assignment inferred. No switch or expression messages observed yet. No GX-10 defaults, Bluetooth test, physical loopback or measured round trip.
- Release build succeeded for standalone, AU, VST3, CLAP, testbed and benchmarks. 21 targeted MIDI tests passed, including direct ID selection, release filtering, PC fallback and map XML. Native MIDI UI suites passed. These are software checks only.

- Local UI regression passed 25,724 assertions across 434 cases and 77 suites with no OS focus skips. Seven touch pans unavailable on macOS. Three offline tone lookups skipped. Panel dividers now expose a writable, bounded width to accessibility clients. Hit testing, keyboard increments, compressed layouts, direct width setting and clamping passed in Window layout.

### What changed since Unbound

- Preset loading stages the new chain before the swap and releases the output before old engines are disposed. Polling is 5 ms, the guard is 25 ms plus one buffer, and the two 6 ms fades are retained. The benchmark's mutedMs starts with the fade request. It includes fade-down and does not measure sample silence.
- FFT scratch space is lazy and shared across slots on the analysis thread. Downloaded model data goes straight to a byte vector. The equipment cache is bounded at roughly 48 MiB, with clipping and decode reuse. Existing equipment licenses and presets are unchanged.
- Shared workspace tabs and the adaptive Resoniq logo, Stage identification, Track recording stripe and CPU warnings distinguish the four workspaces. Inspected native testbed captures across rigs, Lab, Track, Stage and Practice. The prior installed build entered and exited native fullscreen (3420 × 2130 window, 3420 × 2146 fullscreen at 2×). Precision's installed build showed 75%, 100%, 175% and 200% and returned to 100%. No external-display test.
- Verified existing signed-in TONE3000 session and a live authorized HTTP 200 model download (292,011 bytes) in the installed app. The model prepared at 48 kHz. Canceled the audition and verified the five original blocks and free slot. No fresh login. RigBench --offline renders an isolated, URL-stripped copy using embedded bytes, without writing the source preset. This does not test an expired session or a network outage in the live UI.
- Run `swift script/monitor-gx1.swift` for an independent timestamped USB or paired MIDI trace. It opens matching sources read-only. Record the order of individual presses and releases, sweep heel to toe and back, then test the toe switch. Match packets to gestures before assigning any defaults. Absence of a packet without a confirmed gesture is inconclusive.
- Original bundles saved in ~/Developer/Studio-before-Precision-3x3gkh56. The Unbound results and open items below describe the earlier baseline.

## Unbound handoff, 2026-12-30

- Started at clean main 21c9e28. The checkout has no local CLAUDE.md or AGENTS.md. Read the home guidance, Claude's Studio handoff, build notes and both worktrees.
- Integrated the working files of ui/lab (f98abe4 plus its unfinished merge of 836f7a5) and ui/rig (a8e3986) on feat/unbound-studio. The original Lab index is still mid-merge. Do not apply those branches again.
- Track > session name > Rig Timeline saves versions to rig-history.json beside session.json. Restore saves the outgoing rig first and refuses to switch while recording. Session capsules continue to include takes and their permitted assets only.
- Fixed panel drag origins after compression, fit indicator state at equal zoom, keyboard reveal at high zoom, and device-pixel cache keys for equipment. Only the standalone window can enter fullscreen.
- First integration run exposed an app-only Scope crash with a plugin fixture. Guarded the page boundary and corrected the fixture. Lab also exposed a mock reorder that returned success without moving a block, and reference reads that did not report busy.
- Lab jobs can cancel a model load when leaving a comparison. Block health polls by elapsed time. The UI copies counters under the chain lock and formats the metrics after releasing it.
- Local renders use the project's original Blender meshes and CC0 lighting and surfaces. See plugin/ui/assets/ATTRIBUTION.md. No new third-party equipment images were added.

## What this is

A personal native macOS guitar and bass workstation (standalone, AU, VST3, CLAP),
built on the MIT-licensed [TONE3000 plugin](https://github.com/tone-3000/tone3000-plugin).
Target: Apple Silicon, developed on an M4 MacBook Air with 24 GB.

- `origin`: public repo `resoniq-studio`. `upstream`: tone-3000/tone3000-plugin, full history kept for merges.
- Forked from upstream `39e0060` (tag v0.0.14).
- Keep `LICENSE` and every third-party notice. JUCE is fetched into `libs/` at configure time and is not committed.
- Never commit `.env`, tokens, or tone files downloaded from TONE3000.

## Upstream audit

Already in the engine, keep and reuse:

- NAM through NeuralAmpModelerCore, plus nam-a2-engine (NEON) for A2 Full and A2 Lite.
- Chain anchored at 48 kHz, 2x/4x/8x oversampling, realtime worker pool, latency reporting.
- Four lanes: Head, Left, Right, Tail (one branch, one merge). Block types: NAM, IR, INSERT.
- Click-free fades for edits and preset switches, per-block 6-band EQ, gate, pitch shift, spread, auto-align.
- Presets with embedded model bytes (offline), undo/redo, MIDI learn, tuner.
- TONE3000 OAuth (PKCE), tone browser and auditioning.
- UI is native JUCE with no browser engine. `plugin/ui/testbed` renders every screen to PNG and runs UI tests.

Upstream laid the UI out in a 1024 x 578 box that scaled as one piece. Studio replaced that: see Interface.

## Decisions

- Extend the existing chain with an effect block type. No second audio engine.
- Recording, practice tools and analysis live in `studio/`, which never includes a plugin header and tests alone.
  One `Transport` is the clock for all of them.
- Views talk to the processor only through `ui::Backend`; the redesign keeps that boundary.
- Own bundle ID, plugin codes and data folder, so it can sit beside the official TONE3000 plugin.
- Audio callback: no allocation, blocking lock, file access or network.
- Equipment visuals are Blender renders of real geometry, pre-rendered to sprites. No AI-generated imagery.

## Interface

- `core/Workspace.h` places every region for a window size. A bigger window shows more; only the zoom (75 to 200%) magnifies.
  Least size 720 x 440. Below that, or at a high zoom, the window scrolls.
- Views (`views/ViewTabs.h`): Rig, Track, Lab, Stage. Track and Lab (`views/Page.h`) take the bench and its panels'
  place; the console stays. Stage covers the window. Track and Lab are the app's only: a plugin has no workstation.
- The practice tray (`Panels::Id::tray`) slides up over the console in any view, because those tools are used while playing.
- The strip holds the transport (`views/TransportBar`). Space, R and Enter work it with nothing focused.
- First launch opens `views/SetupView` ("Plug in"): input, output and a rig between them, one cable lit as far as the
  signal gets. Cmd+U reopens it. `views/Opening.h` plays once per launch, not with Reduce Motion on.
- Settings is one plate with seams (`views/settings`); wide rows put the control beside its label. Tones are rows
  (`views/browser/ToneCard`), five to a panel.
- Undo is the session's in Track, the rig's elsewhere.
- Views reach the recorder and practice tools through `services/Studio`, sessions are folders in `~/Music/Resoniq Studio`.
- The testbed's backend runs the real `Workstation` on synthetic notes: `MockBackend::playAudio(seconds)`.
- The log is opened once per process and never closed: loader threads and other instances write to it. Closing it with
  one instance crashed others (found 2026-12-29 by the sharded tests).

## Asset policy

- Record source URL, author, licence and changes for every asset in `plugin/ui/assets/ATTRIBUTION.md`.
- The repo is public: commit a source model only if its licence allows redistribution.
- Reject non-commercial-unclear, no-derivatives, editorial-only and unlicensed assets.
- No real brand names, logos or recognisable proprietary designs. Model original geometry when nothing suitable exists.

Search on 2026-12-28 (Poly Haven, Sketchfab, BlenderKit): almost every amp and pedal model
copies a real brand or is not clearly redistributable. So: original geometry for all equipment,
Poly Haven (CC0) for materials and studio lighting.

## Identity

Studio is its own product. Share no components, layouts, assets, colours or navigation with
Resoniq Web or Resoniq Live.

- Palette: graphite, titanium, warm ivory, restrained amber instrument light. No red accent.
- Type: Archivo (text, and an expanded cut for panel lettering) and Martian Mono (figures), both OFL.
- Mark: two identical plates turned half a revolution, split by one slot (`design/studio/mark.svg`).
  Redrawn from concept 02 of the owner's sheet; chosen by Claude, not yet confirmed by the owner.
- Amber means live signal or an active state, never decoration.
- The TONE3000 logo appears only where a person signs in to that service. `plugin/docs/engine.md` keeps upstream's
  engine reference and credits.

## Milestones

Brief: Project Unbound (2026-12-28). It extends the earlier briefs and replaces the first milestone list.
A box is ticked only when the feature works in the app and has tests.

- [x] Baseline: upstream built, 376 tests passed, screens captured
- [x] Identity: name, IDs, data folder, icon, typefaces, strings, installer, README
- [x] 1 Engine. A1, A2 Full, A2 Lite and LSTM from disk, four snapshots, frequency splits, multi-mic cabinets, block health and runaway mute.
- [x] 2 Sound design. Twenty pedals, saved groups, Cabinet Lab, macros and morph between snapshots.
- [x] 3 Tone intelligence. Lab includes Match, Scope, Check, Passport, Blind, Atlas with pairing, and Breed.
- [x] 4 Recording. DI and wet, takes, loop recording, comping, automation, fades, export, Reamp Room, Session Capsule, backing player, looper, metronome and drums.
  - [x] Rig Timeline saves and restores local versions. Split and reamp a clip for a change within a song. There is no live rig automation lane.
- [ ] 5 Integration
  - [x] Local NAM and IR library, Atlas, MIDI mapping and expression, standalone, AU, VST3 and CLAP. Interchange via rendered audio and Studio capsules.
  - [ ] Confirm GX-1 signal path, expression and switching while playing. Live account and download testing remains open.
- [ ] Interface
  - [x] Rendered equipment, lit cables, playable pedals, snapshots, Stage, inspector, library and transport
  - [x] Setup, Settings, browser, Track, Practice, Lab and rig controls
  - [x] Adaptive layout, resizable panels, 75–200% zoom and Retina captures in UiTestbed
  - [ ] Confirm fullscreen transitions and input on the installed app
- [x] Local Release build, before and after benchmarks, validators, install and launch. Manual verification remains below.

## Original workstreams (historical)

One branch and worktree each, under `~/Developer/resoniq-studio-worktrees/`. Only the lead merges to `main`.

| Branch | Owns | Must not touch |
|---|---|---|
| `ui/lab` | `plugin/ui/views/lab/`, `testbed/studio/Lab.cpp` | other areas' folders |
| `ui/rig` | cabinet mics, split, groups, macros, morph, metrics on the bench and in the inspector | other areas' folders |
| `main` (lead) | shared UI (`core`, `services`, `widgets`, `PluginRoot`), `design`, engine wiring, docs | |

Merged and finished: `ui/practice`, `ui/track`, `ws/practice`, `ws/recording`, `ws/analysis`, `ws/fx`, `ws/engine`, `ws/morph`.

Never link a worktree's `libs` to the main checkout before configuring the plugin: a fresh configure
deletes `libs/juce` and clones it again, through the link. Give it its own `libs` folder. (Happened on
2026-12-28; the pinned JUCE 9.0.7 was cloned again and all tests passed.) `studio/` alone may use a link.

`studio/README.md` holds the rules for new modules. CPU figures taken while other work is
running do not count; the lead measures on an idle machine.

## Interface tests

`UiTestbed --selftest` drives real windows, so it needs keyboard focus. If the Mac is in use while it runs,
focus and scroll checks fail at random, faked mouse drags fail every time, and many classes exit 0 having logged
"could not take OS focus … not exercised". Count those lines before believing a pass. No window gets focus while the
screen is locked. All 68 classes passed with focus on 2026-12-30 at `8927c0f`, before Track and Practice were merged. Rerun a failing suite alone (`T3K_UI_TEST_FILTER="Suite name"`)
before believing it. On 2026-12-29 the untouched upstream build failed 10 scroll checks in one run and none in the next.

## Needs the physical guitar or GX-1

- On 2026-12-30 CoreAudio enumerated BOSS GX-1 with 4 inputs and 4 outputs, 44.1/48/96 kHz available, 48 kHz and 512 frames selected on the device. CoreMIDI reported GX-1 and GX-1 DAW CTRL in both directions. No routing changes. Actual channel assignments, MIDI messages and audio through the unit still need a playing test.
- Real playing feel, round-trip latency and input calibration.

## Measured results

- StudioTests passed 275 tests across 41 suites. Final DspTests passed 783 tests across 96 suites in isolation. A concurrent run missed the NAM maximum-block CPU limit. The isolated rerun kept the original threshold. Added an impulse comparison between Lab EQ preview and BlockEq with cuts and shelves from 48 to 384 kHz. All results here are local.
- Final UiTestbed run passed 25,714 assertions in 434 cases across 77 classes, with no skipped OS focus tests. Seven finger pans were unavailable on macOS. Earlier failures in focus and drag passed both in isolation and in this full rerun. See docs/images for three 2x captures with the mock backend.
- Rebuilt Release standalone, AU, VST3 and CLAP on Apple Silicon. Installed to /Applications and the user's Audio/Plug-Ins folders and verified all four ad-hoc signatures. The old app and AU are in ~/Developer/Studio-before-Unbound-h1224gu3. No notarization.
- Launched the installed standalone. Its log recorded two displays and a 2x primary, existing preset restore, two cached NAM models prepared at 48 kHz, 95 ms startup mute while loading, and a CoreGraphics first paint at 1280 x 800. Direct desktop inspection was denied. Visual checks used the native testbed, and both pluginval runs exercised editor automation and opening during processing.
- Installed AU passed auval. AU and VST3 passed pluginval at strictness 10, with an AU current-program warning (-1). CLAP validation had 34 passes, zero failures, nine skips and one state-invalid-random warning. The JUCE wrapper reports success after a void state load. The processor rejects invalid input before restoring, tested in ProcessorTest.IgnoresGarbageLegacyAndNewerSchemaState.

### Audio benchmark

RigBench, Apple M4, 48 kHz, real-time thread. Ten rigs, 32/64/128/256 samples, three 0.33 s passes per combination, separate from tests and builds. All ten loaded in both runs. Each load figure below is the largest across 40 measurements.

| Measurement | Before integration (21c9e28) | Unbound |
| --- | ---: | ---: |
| Late callbacks / measured | 0 / 27,870 | 0 / 27,870 |
| Median callback load | 29.38% | 27.78% |
| 99th percentile load | 47.22% | 45.67% |
| Worst callback | 68.82% | 65.19% |
| Largest reported DSP latency in these rigs | 0 samples | 0 samples |
| Peak sampled resident memory | 67.73 MiB | 67.63 MiB |
| Median preset ready time (six switches) | 39.17 ms | 40.84 ms |
| Median muted time during switch | 25 ms | 24 ms |

Short processor runs exclude the editor and physical I/O. These are observations, insufficient to claim a speedup, glitch-free switching or measured hardware latency. The largest p99 was A1 Standard in both runs. Raw logs, JSON and screenshots are in the local ignored output/unbound folder.

### Remaining acceptance

- Verify the opening animation, fullscreen enter and exit, external display scaling and resizing while playing on the installed app. Verify account-backed TONE3000 browsing and downloads separately.
- Preset changes still briefly mute. Microphone settings are outside morph and macros. Measure cabinet rebuilds under continuous dragging before promising live automation.
- The GX-1 checks above cover enumeration. No input was unmuted for a listening test.
