# Resoniq Studio: build state

Compact working record. Read this first in a new session. Update it with every milestone.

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

The UI is laid out in a 1024 x 578 design box that scales as one piece; extra height stretches the column.

## Decisions

- Extend the existing chain with an effect block type. No second audio engine.
- Recording, practice tools and analysis live in `studio/`, which never includes a plugin header and tests alone.
  One `Transport` is the clock for all of them.
- Views talk to the processor only through `ui::Backend`; the redesign keeps that boundary.
- Own bundle ID, plugin codes and data folder, so it can sit beside the official TONE3000 plugin.
- Audio callback: no allocation, blocking lock, file access or network.
- Equipment visuals are Blender renders of real geometry, pre-rendered to sprites. No AI-generated imagery.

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
- Needs its own launch, onboarding, empty states and performance view, plus icon, installer and docs.

## Milestones

Brief: Project Unbound (2026-12-28). It extends the earlier briefs and replaces the first milestone list.
A box is ticked only when the feature works in the app and has tests.

- [x] Baseline: upstream built, 376 tests passed, screens captured
- [ ] Identity: name, IDs, data folder, icon, typefaces, strings
- [ ] 1 Engine
  - [x] A1, A2 Full, A2 Lite, LSTM from disk; ten pedals; four snapshots
  - [ ] frequency-split routing, multi-IR blocks, per-block metrics
- [ ] 2 Sound design: larger effects library, Signal Lab (effect groups), Cabinet Lab, macros, Tone Morph
- [ ] 3 Tone intelligence: ToneMatch, Microscope, Atlas, Smart Pairing, Genetics, Blind Audition, Passport, Diagnostics
- [ ] 4 Recording: timeline, DI and wet, takes, loop recording, automation, fades, export, reamping,
  Reamp Room, Rig Timeline, Session Capsule, backing player, looper, metronome, drums
- [ ] 5 Integration: offline library, MIDI and expression, GX-1 check, all formats, optional interop
- [ ] Interface
  - [x] rendered equipment, lit cables, playable pedals, snapshots, Stage (performance view)
  - [ ] pedal picker, inspector, library, launch, onboarding, menus, Cabinet Lab, Lab, Tracks
- [ ] Release: before and after benchmarks, validators, install to /Applications, launch, report

## Workstreams

One branch and worktree each, under `~/Developer/resoniq-studio-worktrees/`. Only the lead merges to `main`.

| Branch | Owns | Must not touch |
|---|---|---|
| `ws/practice` | `studio/**/practice/` | anything else |
| `ws/recording` | `studio/**/recording/` | anything else |
| `ws/analysis` | `studio/**/analysis/` | anything else |
| `ws/fx` | `FxEngine.*`, `fx_engine_tests.cpp` | the processor |
| `ws/engine` | processor, chain, presets, their tests | `plugin/ui`, `studio` |
| `main` (lead) | `plugin/ui`, `design`, wiring `studio/` into the processor, docs | |

Never link a worktree's `libs` to the main checkout before configuring the plugin: a fresh configure
deletes `libs/juce` and clones it again, through the link. Give it its own `libs` folder. (Happened on
2026-12-28; the pinned JUCE 9.0.7 was cloned again and all tests passed.) `studio/` alone may use a link.

`studio/README.md` holds the rules for new modules. CPU figures taken while other work is
running do not count; the lead measures on an idle machine.

## Interface tests

`UiTestbed --selftest` drives real windows, so it needs keyboard focus. If the Mac is in use while it runs,
focus and scroll checks fail at random. Rerun a failing suite alone (`T3K_UI_TEST_FILTER="Suite name"`)
before believing it. On 2026-12-29 the untouched upstream build failed 10 scroll checks in one run and none in the next.

## Needs the physical guitar or GX-1

- GX-1 was not connected on 2026-12-28. Its channels, sample rates and MIDI ports are unverified.
- Real playing feel, round-trip latency and input calibration.

## Measured results

None yet.
