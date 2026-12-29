# studio/

What Studio adds around the tone engine: recording, practice tools, analysis.
It never includes a plugin header. The plugin calls it, not the reverse.

| Folder under `include/studio` and `src` | Owns |
|---|---|
| `Transport.h` | the one clock everything here follows |
| `Workstation.h` | all of it together: what the plugin owns and calls |
| `practice/` | metronome, drum sequencer, looper, backing player |
| `recording/` | sessions, takes, disk streaming, mixing, export, reamping, capsules, versions |
| `analysis/` | microscope, tone matching, atlas, pairing, passport, diagnostics, blind audition |

## Rules

- A function marked `// audio thread` never locks, allocates, frees, reads a
  file or logs. Its tests wrap it in `RealtimeGuard` and expect a count of 0.
- `prepare(sampleRate, maxBlockSize)` runs with audio stopped and is the only
  place buffers are sized. Hosts may send any block up to that size.
- Control reaches the audio thread through atomics or a lock-free queue.
  Objects it hands back are freed on the message thread.
- Every start, stop, seek and level change glides. Tests check for clicks.
- Positions are `int64_t` samples. Lengths in seconds stop at the UI.
- Saved data is JSON or a `ValueTree` with a `version`. Unknown fields survive,
  a damaged file is reported, and writes go through a temporary file.
