# Macros

Eight knobs per preset, each moving up to eight controls at once. Code:
`Processor.h` (API), `ProcessorMacros.cpp`, `Macros.h` (what a macro holds,
the curves), `BlockControls.h` (what can be held, and in which unit).

A macro knob is a host parameter, `macro1` to `macro8`, so it is automated,
MIDI-learned and driven by an expression pedal like any other.

## What a macro holds

An assignment is a target, a minimum, a maximum and a curve.

- **Target**: a block's gains, mix, power, an EQ band's gain or frequency, any
  pedal parameter; or a faceplate parameter a preset carries.
  `getMacroTargets()` lists them all.
- **Range**: in the target's own unit. A minimum above the maximum inverts.
- **Curve**: `linear`; `log`, equal ratios, for frequencies and times (a range
  that touches zero takes the 20:1 taper of an audio pot); `s`, slow at both
  ends.

An assignment follows its block through moves. Duplicating the block
duplicates the assignment, while the macro has room. Removing the block
removes it, and undo brings both back.

## Who wins

**The last one to move.** A macro writes to its targets only when its own knob
moves.

- Assigning moves nothing. The target jumps to the knob at the knob's next move.
- Moving a target by hand works as always and holds. The macro takes it back
  the next time its knob moves.
- Two macros on one target: the same rule. If both move in one audio block, the
  higher number wins; a running morph wins over both.

## Snapshots

Assignments and names belong to the preset: they are the same in all four
snapshots. **Each snapshot stores its own knob positions**, together with the
faceplate parameters macros hold (its blocks are stored anyway).

Selecting a snapshot puts everything back exactly as it was left, knobs
included. That is not a turn of the knob: a target moved by hand after its
macro comes back where the hand left it.

A faceplate parameter no macro holds stays common to all snapshots.

## Undo and saving

A knob drag is one undo step, from the start of the gesture to its end.
Automation and MIDI leave none. Undo restores the knobs, and what they hold on
the faceplate, with the blocks.

Macros are saved in presets, in the host's session and in undo. A rig that uses
none stores none, and a preset from before macros opens with all eight empty at
zero.

## Sound

The audio thread moves the targets once per callback, and each target's own
glide joins the steps: 50 ms for gains and mix, 15 ms for the EQs and pedals,
20 ms for the faceplate levels, 25 ms for a block's power. A switch that would
click (a pedal's mode, for instance) flips while the block's wet signal is
muted for a few milliseconds.
