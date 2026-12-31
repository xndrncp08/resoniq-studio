#include "Help.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>

#include "Design.h"

namespace t3k::ui::help {
namespace {

using juce::String;

constexpr bool kTouch = design::kCoarsePointer;

// The copy is full of typographic characters; juce::String(const char*)
// asserts on non-ASCII, so every literal goes through here.
String U(const char* utf8) { return String::fromUTF8(utf8); }

// OS-correct modifier chords: glyphs + hyphen on Apple platforms, spelled
// out + plus elsewhere.
String chord(const char* macGlyph, const char* name, const char* gesture) {
  return design::kAppleModifierGlyphs ? U(macGlyph) + "-" + gesture : String(name) + "+" + gesture;
}
String shift(const char* gesture) { return chord("\u21e7", "Shift", gesture); }
String alt(const char* gesture) { return chord("\u2325", "Alt", gesture); }
String command(const char* gesture) { return chord("\u2318", "Ctrl", gesture); }

// Shared legend for every knob (touch has no modifiers or second button).
const String& knobKeys() {
  static const String keys =
      kTouch ? U("drag up or down: adjust · double tap: reset · tap the name: type")
             : shift("drag") + U(": fine · double-click: type · ") + alt("click") + ": reset";
  return keys;
}

String knobDesktop(const char* name, const char* desc) {
  return U(name) + ": " + U(desc) + " " + knobKeys();
}

// The same for a fader lying on its side.
String slideHint(const char* name, const char* desc) {
  return U(name) + ": " + U(desc) + " " +
         (kTouch ? String("Double tap: reset.") : shift("drag") + U(": fine · ") + alt("click") + ": reset");
}

// Desktop pointer vocabulary rewritten for touch. `Right-click` first, since
// it contains `click`; everything a right-click reaches answers a touch and
// hold on a touch screen.
String touchify(String s) {
  if (!kTouch) return s;
  return s.replace("Right-click", "Touch and hold")
      .replace("right-click", "touch and hold")
      .replace("Click", "Tap")
      .replace("click", "tap");
}

std::map<Key, String> buildTable() {
  std::map<Key, String> t;

  // Faceplate: gains
  t[Key::inputLevel] = knobDesktop("Input", "chain input level, ±24 dB.");
  t[Key::inputMode] = U("Input Mode: how the stereo source feeds the chain. Click: choose.");
  // Menu rows. The first two are the same routing (the natural one for the
  // chain mode), worded for what it does there: a mono chain sums, stereo
  // chains take one channel each.
  t[Key::inputModeSum] = U("Stereo SUM (L+R): both channels folded to mono into the chain.");
  t[Key::inputModeStereo] = U("Stereo: channel 1 feeds the Left chain, channel 2 the Right.");
  t[Key::inputModeDualMono] =
      U("Dual Mono (L&R): L and R each run the chain separately, identical stereo chains. "
        "2× CPU (spread across cores with Multi-core). Spread off.");
  t[Key::inputModeLeft] = U("Left: channel 1 on both sides.");
  t[Key::inputModeRight] = U("Right: channel 2 on both sides.");
  t[Key::outputLevel] = knobDesktop("Output", "master output level, ±24 dB.");
  t[Key::outputBalance] = knobDesktop("Balance", "level trim between chains, ±12 dB (pre-pan). Center: off.");
  t[Key::autoBalance] = U("Auto Balance: click, play ~2 s to match chain levels. Click again: cancel.");

  // Faceplate: gate, tone stack, stereo image
  t[Key::gate] = knobDesktop("Gate", "noise gate threshold, -100 to 0 dB. Right-click: advanced.");
  // Same touch caveat as the spread power below: the deck answers a hold on
  // the Gate knob only.
  t[Key::gatePower] = kTouch ? U("Gate Power: noise gate on/off.")
                             : U("Gate Power: noise gate on/off. Right-click: advanced.");
  t[Key::gateRelease] =
      knobDesktop("Release", "how fast the gate closes, 5-500 ms. Short: tight · long: natural tails.");
  t[Key::gateHold] = knobDesktop("Hold", "time the gate stays open after the signal drops, 0-200 ms.");
  t[Key::gateRange] = knobDesktop("Range", "how deep the gate closes, 20-80 dB. 80: mute · 20: tame.");
  t[Key::pitch] = knobDesktop("Pitch Shift",
                              "transpose the input ±24 semitones. STEP off: whammy sweep. Right-click: advanced.");
  t[Key::pitchPower] = kTouch ? U("Pitch Power: pitch shift on/off. On adds latency.")
                              : U("Pitch Power: pitch shift on/off. On adds latency. Right-click: advanced.");
  t[Key::pitchStep] = U("STEP: snap the shift to whole semitones (transpose). Off: smooth sweep, like a whammy.");
  t[Key::pitchTonality] =
      knobDesktop("Tonality", "highs above this stay put, 1-20 kHz. Keeps pick attack bright; Off: pure shift.");
  t[Key::pitchWindow] = knobDesktop(
      "Buffer", "shifter delay buffer, 20-60 ms. Short: less latency · long: cleaner, more latency.");
  t[Key::pitchMix] =
      knobDesktop("Mix", "dry/shifted blend. 100%: pure shift · lower: mix the dry back in.");
  t[Key::toneBass] = knobDesktop("Bass", "tone stack lows, 0-10: ±20 dB shelf at 150 Hz.");
  t[Key::toneMiddle] = knobDesktop("Middle", "tone stack mids, 0-10: ±15 dB bell at 425 Hz.");
  t[Key::toneTreble] = knobDesktop("Treble", "tone stack highs, 0-10: ±10 dB shelf at 1.8 kHz.");
  t[Key::tonePower] = U("Tone Stack Power: Bass/Middle/Treble on/off.");
  t[Key::spreadOffset] =
      knobDesktop("Offset", "double-track lag, ≤24 ms toward L or R. Center: off. Right-click: advanced.");
  t[Key::spreadWobble] = knobDesktop("Wobble", "humanizing delay drift, up to ±1.2 ms.");
  t[Key::spreadWobblePower] =
      U("Wobble Power: delay drift on/off. Off: a static, more comb-like double.");
  t[Key::spreadCrossover] = knobDesktop("Crossover", "lows below the cutoff stay dual-mono, 33-520 Hz.");
  t[Key::spreadCrossoverPower] =
      U("Crossover Power: off doubles the full band (lows lose mono safety).");
  t[Key::spreadDiffuse] = U("Diffuse Power: phase-decorrelates the lagged side. Off: a pure delay.");
  t[Key::spreadPre] =
      U("PRE: Spread before the chain, each side plays the amp on its own (2x amp CPU). Off: after the chain.");
  t[Key::spreadAdvert] = U("Spread: mono-to-stereo double via a wobbling short lag. Click: enable.");
  // On touch the advanced deck answers a hold on the Offset knob only, so the
  // power rows drop the tail touchify would turn into a false promise.
  t[Key::spreadPower] = kTouch ? U("Spread Power: spread off; collapses its controls.")
                               : U("Spread Power: spread off; collapses its controls. Right-click: advanced.");
  t[Key::imageCorrelation] =
      U("Mono safety: dim: safe · yellow: caution · red: cancellation on mono sum.");
  t[Key::spreadMonoOutput] =
      U("Spread: unavailable, the output is mono (mono track or one-channel output device).");
  t[Key::spreadDualMono] =
      U("Spread off in Dual Mono: the chain already outputs two real channels.");
  t[Key::alignOffset] = knobDesktop(
      "Offset", "corrective chain alignment, ≤24 ms toward L or R. Center: off. Right-click: advanced.");
  t[Key::alignWobble] = knobDesktop("Wobble", "humanizing drift of the align delay, up to ±1.2 ms.");
  t[Key::alignWobblePower] = U("Wobble Power: drifts the delayed chain like an ADT double-track.");
  t[Key::alignCrossover] = knobDesktop("Crossover", "lows below the cutoff skip the deck, 33-520 Hz.");
  t[Key::alignCrossoverPower] = U("Crossover Power: on keeps lows out of the delay and diffusion.");
  t[Key::alignDiffuse] = U("Diffuse Power: phase-decorrelates the delayed chain for width.");
  t[Key::alignAdvert] = U("Align: corrective chain time alignment. Click: enable.");
  t[Key::alignPower] = kTouch ? U("Align Power: align off; collapses its controls.")
                              : U("Align Power: align off; collapses its controls. Right-click: advanced.");
  t[Key::autoAlign] =
      U("Auto Align: a ½ s internal sweep time-aligns the chains and fixes inverted polarity. Click again: cancel.");

  // Top bar
  t[Key::tuner] = U("Tuner: chromatic tuner. Click again: back.");
  t[Key::undo] = U("Undo: revert last chain edit.");
  t[Key::redo] = U("Redo: re-apply undone edit.");
  t[Key::settings] = U("Settings: plugin and audio options.");
  t[Key::account] = U("Account: settings and TONE3000 sign-out.");
  t[Key::monoMode] = U("Mono: one chain, both outputs.");
  t[Key::stereoMode] = U("Stereo: Left and Right chains, side by side.");
  t[Key::viewRig] = U("Rig: the signal chain and its controls.");
  t[Key::viewTrack] = U("Track: record, arrange takes and play them through other rigs.");
  t[Key::viewLab] = U("Lab: look into a tone, match one, and check the rig.");
  t[Key::transportStart] = U("Return to Start: go back to the beginning. Enter.");
  t[Key::transportPlay] = U("Play: start or stop. Space.");
  t[Key::transportRecord] = U("Record: onto the armed tracks, dry and through the rig. R.");
  t[Key::transportLoop] = U("Loop: play the marked range around. The first time, four bars from here.");
  t[Key::transportPosition] = U("Position: bars, beats and hundredths. Click for minutes and seconds.");
  t[Key::transportTempo] = U("Tempo: drag up or down, or double-click to type. Shift for tenths.");
  t[Key::transportClick] = U("Metronome: click along with the tempo.");
  t[Key::practiceTray] = U("Practice: metronome, drums, looper and backing tracks.");
  t[Key::viewStage] = U("Stage: large switches, preset name, tuner and meters for playing live.");
  t[Key::snapshot] = U("Snapshot: every block's settings, switched without a gap. Edits stay with it.");
  t[Key::snapshotRename] = U("Name: what this snapshot is for.");
  t[Key::stageBlock] = U("Block switch: on or bypassed.");
  t[Key::leaveStage] = U("Leave Stage: back to the rig.");

  // The practice tray
  t[Key::practiceOpen] = U("Open: all its controls. Another one folds away if there is no room for both.");
  t[Key::clickPendulum] = U("Pendulum: click to set it swinging on its own, with nothing playing. Click again to stop.");
  t[Key::clickBeat] = U("Beat: click for an accent, a beat or silence.");
  t[Key::clickMetre] = U("Metre: how many beats make a bar.");
  t[Key::clickSubdivision] = U("Subdivision: how many clicks to a beat.");
  t[Key::clickCountIn] = U("Count-in: bars counted before a recording, or a backing track tied to Play.");
  t[Key::clickTap] = U("Tap: the tempo from your taps, two or more.");
  t[Key::clickLevel] = knobDesktop("Click", "how loud the metronome is.");
  t[Key::drumsOn] = U("Drums: play along whenever the transport plays.");
  t[Key::drumsPattern] = U("Pattern: choose one, copy it or put it back. It brings its metre along.");
  t[Key::drumsChoose] = U("Pattern: choose. The metronome takes its metre.");
  t[Key::drumsCopy] = U("Copy: a pattern of your own, to change as you like.");
  t[Key::drumsReset] = U("Reset: the pattern as it came. Undo brings your changes back.");
  t[Key::drumsEmpty] = U("Empty: take every step out. Undo brings them back.");
  t[Key::drumsDelete] = U("Delete: remove this pattern of yours. Undo brings it back.");
  t[Key::drumsMetre] = U("Metre: the pattern and the metronome disagree. Click to follow the pattern.");
  t[Key::drumsUndo] = U("Undo: take back the last change to the drums.");
  t[Key::drumsSong] = U("Song: play patterns one after the other, each as often as you like.");
  t[Key::drumsPad] = U("Pad: play it, harder towards the right. Right-click: level, pan, tune and decay.");
  t[Key::drumsSteps] = U("Steps: click to set or clear, drag up or down for loudness, sideways for several. Right-click: chance.");
  t[Key::drumsBars] = U("Bar: click to see and edit it.");
  t[Key::drumsAddBar] = U("Add bar: a copy of the last one at the end.");
  t[Key::drumsDropBar] = U("Remove bar: take the last one off. Undo brings it back.");
  t[Key::drumsSwing] = knobDesktop("Swing", "how late every second step comes. 67%: a triplet feel.");
  t[Key::drumsLevel] = knobDesktop("Drums", "how loud the kit is.");
  t[Key::padLevel] = knobDesktop("Level", "how loud this drum is.");
  t[Key::padPan] = knobDesktop("Pan", "where this drum stands.");
  t[Key::padTune] = knobDesktop("Tune", "this drum's pitch, 12 semitones up or down.");
  t[Key::padDecay] = knobDesktop("Decay", "how long this drum rings.");
  t[Key::songPart] = U("Part: click for its pattern, drag up or down for how often it plays.");
  t[Key::songAddPart] = U("Add part: the chosen pattern at the end of the song.");
  t[Key::songDropPart] = U("Remove part: take it out of the song. Undo brings it back.");
  t[Key::loopSwitch] = U("Looper: record, then play, then play over it. Press again to go on playing.");
  t[Key::loopTrack] = U("Loop: choose which one the switch works on.");
  t[Key::loopStop] = U("Stop: this loop. The switch starts it again.");
  t[Key::loopStopAll] = U("All: stop every loop, or start them together.");
  t[Key::loopUndo] = U("Undo: take the last layer off this loop.");
  t[Key::loopRedo] = U("Redo: put the layer back.");
  t[Key::loopReverse] = U("Reverse: play this loop backwards.");
  t[Key::loopHalf] = U("Half speed: an octave down and twice as long.");
  t[Key::loopBar] = U("Bars: the first loop starts and ends on a bar while the transport plays. Off: where you press.");
  t[Key::loopFoot] = U("Foot control: play the looper with a MIDI switch.");
  t[Key::loopClear] = U("Clear: empty this loop. Restore brings it back until you record the next one.");
  t[Key::loopRestore] = U("Restore: bring back the loop you cleared.");
  t[Key::loopKeep] = U("Keep: save this loop as a file or make it a track.");
  t[Key::loopSave] = U("Save loop: this loop as a WAV file.");
  t[Key::loopSaveMix] = U("Save all: every loop mixed into one WAV file.");
  t[Key::loopToTrack] = U("To a track: a new track in your session that starts at this bar.");
  t[Key::loopPan] = knobDesktop("Pan", "where this loop stands.");
  t[Key::loopLevel] = knobDesktop("Level", "how loud this loop is.");
  t[Key::footSwitch] = U("Looper switch: press a pedal or a key on your MIDI controller.");
  t[Key::footPlay] = U("Play: press a pedal or a key on your MIDI controller.");
  t[Key::footStop] = U("Stop loops: press a pedal or a key on your MIDI controller.");
  t[Key::footUndo] = U("Undo layer: press a pedal or a key on your MIDI controller.");
  t[Key::footClear] = U("Clear loop: press a pedal or a key on your MIDI controller.");
  t[Key::songPlay] = U("Backing track: play it or stop it.");
  t[Key::songFile] = U("Song: choose an audio file, or drop one here.");
  t[Key::songClose] = U("Close: put the song away. The file stays where it is.");
  t[Key::songFollow] = U("Tie: the song plays with the transport, after the count-in.");
  t[Key::songWave] = U("Song: click to go there, drag for a loop. Scroll to zoom in.");
  t[Key::songLoop] = U("Loop: go round the marked part. Drag its edges to change it.");
  t[Key::songSpeed] = knobDesktop("Speed", "slower or faster at the same pitch, 50 to 150%.");
  t[Key::songPitch] = knobDesktop("Pitch", "higher or lower at the same speed, 12 semitones either way.");
  t[Key::songLevel] = knobDesktop("Level", "how loud the song is.");

  // Presets
  t[Key::presetPrev] = U("Previous Preset: step back through the list.");
  t[Key::presetNext] = U("Next Preset: step forward through the list.");
  t[Key::presetBrowse] = U("Presets: browse factory and user presets.");
  t[Key::presetSave] = U("Save Preset: store the current chain. Same name: overwrite.");
  t[Key::presetNew] = U("New: clear the chain and reset every control to its default.");
  t[Key::presetRename] = U("Rename: edit name. Enter: commit · Esc: cancel.");
  t[Key::presetDelete] = U("Delete: remove this preset.");
  t[Key::presetReorder] = U("Reorder: drag presets into a custom order. Prev/Next and MIDI follow it.");
  t[Key::presetDrag] = U("Drag: move this preset within its section.");
  t[Key::presetPcToggle] =
      U("MIDI PC: show each preset’s program change number. Prev/Next and PC follow the list order.");
  t[Key::presetPc] = U("PC: the MIDI program change number that loads this preset.");

  // Tone browser
  t[Key::browserSearch] = U("Search: find tones on TONE3000 by title, gear, tags or creator.");
  t[Key::browserSearchProfile] = U("Search: find tones in this list by title.");
  t[Key::browserMoreFilters] = U("Filters: sort, and narrow by format, tags, makes, creators or calibration.");
  t[Key::browserFewerFilters] = U("Fewer filters: fold these away. They stay applied.");
  t[Key::browserVerified] = U("Verified: only tones from verified creators.");
  t[Key::browserProfile] = U("Profile: your recently used, favorited or created tones.");
  t[Key::browserGear] = U("Gear: only tones of this type. Click again: all types.");
  t[Key::browserSort] = U("Sort: order the results.");
  t[Key::browserFormat] = U("Format: only NAM captures or impulse responses.");
  t[Key::browserTags] = U("Tags: only tones carrying any of the chosen tags.");
  t[Key::browserMakes] = U("Makes: only tones of the chosen makes and models.");
  t[Key::browserCreators] = U("Creators: only tones by the chosen creators.");
  t[Key::browserCalibrated] = U("Calibrated: only tones with a calibrated model.");
  t[Key::browserAudio] = U("Audio: find the captures that sound closest to a recording.");
  t[Key::browserAudioRemove] = U("Remove: leave the search by audio.");
  t[Key::browserAudioRetry] = U("Try again: run the search by audio again.");
  t[Key::browserAudioChoose] = U("Choose a recording: a 2 to 30 second audio file. Or drop one here.");
  t[Key::browserClearFilter] = U("Click the name: change this filter · ×: clear it.");
  t[Key::browserProfileLocked] =
      U("Unavailable while a profile filter is set: your own tones list by title and gear only. Clear the profile to use it.");
  t[Key::browserCalibratedIr] = U("Not for impulse responses: cabinets and spaces carry no calibration data.");
  t[Key::browserBackToTrending] = U("Back: to the trending tones.");
  t[Key::browserAudition] = U("Audition: hear this tone in your chain before you choose it.");
  t[Key::browserAuditionStop] = U("Stop: your chain goes back to how it was. Click the card to keep the tone.");

  // Sign-in screen
  t[Key::signInBack] = U("Back: stop signing in and return.");
  t[Key::signInCopyLink] = U("Copy Link: copy the sign-in link to paste into any browser on this machine.");
  t[Key::signInPhone] =
      U("Sign in on a different device: scan a QR code or type a code on your phone, no browser needed here.");
  t[Key::signInNewCode] = U("New code: get a fresh code for your phone.");
  t[Key::signInRetry] = U("Try again: start the sign-in over.");
  t[Key::signInDismiss] = U("Dismiss: drop the error and return.");

  // Library
  t[Key::libraryTones] = U("Tones: amps, pedals, cabs and rigs captured on TONE3000.");
  t[Key::libraryPedals] = U("Pedals: Studio's own effects. No account needed.");

  // Chain gallery
  t[Key::addTile] =
      U("Add: pick a tone or a pedal for this slot, or drop a .nam or IR .wav file (or a folder of them). Right-click: paste / load file · drag: move.");
  t[Key::closeToneBrowser] = U("Close: put the library away.");
  t[Key::copyBlock] = U("Copy: copy this block (tone, model and all settings).");
  t[Key::pasteBlock] = U("Paste: add a copy of the copied block in this slot.");
  t[Key::loadFileTile] =
      U("Load File: pick a local .nam or IR .wav file to load here. No account needed.");
  t[Key::loadFolderTile] =
      U("Load Folder: pick a folder of .nam or .wav files; loads as one multi-model block.");
  t[Key::blockPower] = U("Power: bypass this block.");
  t[Key::retryLoad] = U("Retry: re-download this model.");
  t[Key::swapTone] = U("Swap: replace this tone, keeping its slot.");
  t[Key::removeBlock] = U("Remove: delete this block.");
  t[Key::panLeft] = knobDesktop("Pan L", "Left chain, hard left ↔ center.");
  t[Key::panRight] = knobDesktop("Pan R", "Right chain, center ↔ hard right.");
  t[Key::panLink] = U("Link Pans: mirror both pan knobs.");
  t[Key::monoSum] =
      U("Mono output: both chains summed to one channel. Bal/S/Ø still shape the blend; pans are off.");
  t[Key::panMonoSum] =
      U("Pan: unavailable, the output is mono. The chains are summed instead (see MONO).");
  t[Key::soloLeft] = U("Solo L: hear the Left chain alone.");
  t[Key::soloRight] = U("Solo R: hear the Right chain alone.");
  t[Key::invertLeft] =
      U("Invert L: flip the Left chain polarity. Fixes chains that hollow out or cancel.");
  t[Key::invertRight] =
      U("Invert R: flip the Right chain polarity. Fixes chains that hollow out or cancel.");
  t[Key::swapChains] = U("Swap Chains: exchange Left/Right chains.");
  t[Key::routingGap] = U("Routing: split the chain into two here, or join the two chains into one here.");
  t[Key::branchJunction] = U("Branch Point: the blocks before it feed both chains. Click: remove the branch.");
  t[Key::mergeJunction] = U("Merge Point: both chains join here and share the blocks after it. Click: remove the merge.");
  t[Key::branchHere] = U("Branch: split here. The blocks up to this point become shared and feed both chains.");
  t[Key::mergeHere] =
      U("Merge: join both chains here. The blocks after this point become shared; an amp among them sums the chains to mono.");
  t[Key::mergedSum] =
      U("Merged: an amp follows the merge, so the chains are summed to mono for it. Bal/S/Ø still shape the blend; pans are off.");
  t[Key::alignDeckMerged] =
      U("Wobble, Crossover, Diffuse: off while the chains are merged. Only the Align delay acts at the merge.");
  t[Key::panMerged] =
      U("Pan: unavailable, the amp after the merge sums the chains to mono (see MONO).");

  // Block card
  t[Key::blockIn] = knobDesktop("In", "block input gain, ±24 dB.");
  t[Key::blockOut] = knobDesktop("Out", "block output gain, ±24 dB.");
  t[Key::blockOutIr] = knobDesktop("Out", "block output gain, ±24 dB (IR pre-trimmed -18 dB).");
  t[Key::blockMix] = knobDesktop("Mix", "dry/wet blend.");
  t[Key::blockNormalize] = U("Normalize: level this block’s loudness. Off: raw capture level.");
  t[Key::blockNormalizeOverridden] =
      U("Normalize: overridden. Calibration hands this model’s true output level to the next NAM block.");
  t[Key::irStereo] = U("Stereo IR: left and right use their own channels. Click: mono.");
  t[Key::irMonoUser] = U("Stereo IR in mono: the left channel on both sides. Click: stereo.");
  t[Key::irMonoFile] = U("Mono IR.");
  t[Key::irMonoNamAfter] = U("Stereo IR in mono: a NAM after it makes the signal mono.");
  t[Key::irMonoStereoChains] = U("Stereo IR in mono: each chain is mono in Stereo mode.");
  t[Key::irMonoDualMono] = U("Stereo IR in mono: Dual Mono runs each side on its own.");
  t[Key::irMonoOutput] = U("Stereo IR in mono: the output is mono.");
  t[Key::irMonoSpread] = U("Stereo IR in mono: Spread builds its image from the left channel.");
  t[Key::blockSize] = U("NAM Size: LITE saves CPU · FULL is highest quality. Sets this block only.");
  t[Key::blockSizeChip] =
      U("NAM Size: this block’s size differs from your default. To choose per block, enable it in Settings.");
  t[Key::blockCalibrated] =
      U("Calibration: active. Levels set from this model’s calibration data.");
  t[Key::blockUncalibrated] = U("Calibration: inactive. This model has no calibration data.");
  t[Key::eqToggle] = U("EQ: 6-band EQ editor. Outline: EQ shaping the sound.");
  t[Key::toneInfo] = U("Info: tone description, makes, and tags from TONE3000.");
  t[Key::toneInfoLogin] = U("Log In: sign in to TONE3000 to see tone details.");
  t[Key::viewOnT3k] = U("View on TONE3000: open this tone in your browser.");
  t[Key::favoriteTone] = U("Favorite: save this tone to your TONE3000 favorites.");
  t[Key::unfavoriteTone] = U("Favorited: click to remove from your TONE3000 favorites.");
  t[Key::eqSlidersView] = U("Sliders: gain-only fader view.");
  t[Key::eqCurveView] = U("Curve: parametric freq/gain/Q editor.");
  t[Key::eqReset] = U("Reset EQ: all bands flat, position post.");
  t[Key::eqPre] = U("PRE: EQ before the model. Off: after the model (wet only).");
  t[Key::eqPower] = U("EQ Power: bypass EQ, keep settings.");
  t[Key::shareTone] = U("Share: copy TONE3000 link.");
  t[Key::modelSelectSignedOut] = U("Models: sign in to TONE3000 to switch models.");
  t[Key::backToChain] = U("Back: chain overview.");

  // EQ editor
  t[Key::eqFader] = kTouch ? U("Band Fader: gain, ±15 dB. drag: adjust · double tap: reset.")
                           : U("Band Fader: gain, ±15 dB. ") + shift("drag") +
                                 U(": fine · double-click / ") + alt("click") + ": reset.";
  t[Key::eqFaderPass] = U("Pass Band: no gain. Shape it in Curve view.");
  t[Key::eqDot] = kTouch ? U("Band Dot: drag: freq + gain · double tap: reset. Q: two fingers, spread to widen the band, pinch to narrow it.")
                         : U("Band Dot: drag: freq + gain · scroll: Q · ") + shift("drag") +
                               U(": fine · ") + alt("click") + ": reset.";
  t[Key::eqFreqChip] = U("Freq: click to type (“800”, “1.2k”). Enter: commit · Esc: cancel.");
  t[Key::eqGainChip] = U("Gain: click to type, ±15 dB. Enter: commit · Esc: cancel.");
  t[Key::eqQChip] = kTouch ? U("Q: tap to type. Enter: commit · Esc: cancel.")
                           : "Q: scroll the graph (" + shift("scroll") + ": fine) or click to type.";

  // Meters
  t[Key::clipDot] = U("Clip: latches on clipping. Click: clear.");

  // The hint bar itself
  t[Key::cpuLoad] = U("CPU: audio engine load.");
  t[Key::libraryToggle] = U("Library: tones and pedals beside the rig.");
  t[Key::inspectorToggle] = U("Inspector: the selected block's controls.");
  t[Key::inspectorClose] = U("Close: hide the inspector.");
  t[Key::consoleFold] = U("Console: fold the global controls away, or bring them back.");
  t[Key::dividerLibrary] = U("Drag to resize the library. Double-click for its usual width.");
  t[Key::dividerInspector] = U("Drag to resize the inspector. Double-click for its usual width.");
  t[Key::zoomOut] = U("Zoom out: smaller controls, more room.");
  t[Key::zoomIn] = U("Zoom in: larger controls.");
  t[Key::zoomMenu] = U("Zoom: the size of everything in the window.");
  t[Key::zoomActual] = U("Actual Size: 100%.");
  t[Key::zoomFit] = U("Fit to Window: the zoom follows the window's size.");

  // The Lab
  t[Key::labMatch] = U("Match: bring your tone closer to a recording.");
  t[Key::labScope] = U("Scope: the sound as it is right now.");
  t[Key::labCheck] = U("Check: whether the rig is well, and what it costs to run.");
  t[Key::labPassport] = U("Passport: let Studio get to know your guitar.");
  t[Key::labBlind] = U("Blind: choose between tones without knowing which is which.");
  t[Key::labAtlas] = U("Atlas: your amps and cabinets on a map. Neighbours sound alike.");
  t[Key::labBreed] = U("Breed: new settings that take after the ones you have.");
  t[Key::scopeOutput] = U("Output: what the rig puts out.");
  t[Key::scopeInput] = U("Input: the guitar as it comes in, before the rig.");
  t[Key::scopeFreeze] = U("Freeze: keep this picture, in ivory, to compare with. Again: let it go.");
  t[Key::scopeSpectrum] = U("Spectrum: how much there is at every frequency.");
  t[Key::scopeChange] = U("Change: what the rig raises and cuts, against what you play.");
  t[Key::scopeCompare] = U("Compare: the sound now against the frozen picture.");
  t[Key::scopeReset] = U("Reset: start the held peaks and the average loudness over.");
  t[Key::checkAgain] = U("Check again: forget what was measured and start over. Then play for a while.");
  t[Key::checkRemedy] = U("Does it for you. Undo takes it back.");
  t[Key::matchChoose] = U("Choose: the recording to compare with. A guitar on its own works best.");
  t[Key::matchPart] = U("Part: drag over the stretch to compare with, or drag its ends. A minute at most.");
  t[Key::matchClear] = U("Remove: put the recording away. The file stays where it is.");
  t[Key::matchRecord] = U("Record: play something like the reference. It starts with your first note.");
  t[Key::matchTakes] = U("Takes: use the guitar of a take in this session.");
  t[Key::matchListen] = U("Listen: the two are played equally loud.");
  t[Key::matchApply] = U("Apply: make the moves that are lit, as one step to undo.");
  t[Key::matchBefore] = U("Before: hear the rig without the moves.");
  t[Key::matchAfter] = U("After: hear the rig with the moves.");
  t[Key::passportName] = U("Name: what you call this guitar.");
  t[Key::passportTuning] = U("Tuning: how it is tuned while it is measured.");
  t[Key::passportGuitars] = U("Guitars: those Studio has met. Pick up another one.");
  t[Key::passportStart] = U("Start: be quiet, play softly, play hard, ring the open strings. Under a minute.");
  t[Key::passportStop] = U("Stop: leave it. What Studio knew before stays.");
  t[Key::passportAgain] = U("Again: play this part once more.");
  t[Key::passportFinish] = U("Finish: leave out the strings that are not lit.");
  t[Key::passportUse] = U("Use: set the input gain and the gate for this guitar.");
  t[Key::passportBack] = U("Put back: the input gain and the gate as they were.");
  t[Key::blindSnapshots] = U("Snapshots: choose between A, B, C and D.");
  t[Key::blindPresets] = U("Presets: choose between presets and the rig as it is.");
  t[Key::blindTakes] = U("Takes: choose between recordings of this session.");
  t[Key::blindCandidate] = U("In or out. Two at least, eight at most.");
  t[Key::blindRecord] = U("Record: play the phrase every one of them will be heard with. It starts with your first note.");
  t[Key::blindListen] = U("Listen: the phrase as it left the guitar.");
  t[Key::blindStart] = U("Start: make them equally loud, hide their names and shuffle them.");
  t[Key::blindSlot] = U("Hear this one. The number keys do it too.");
  t[Key::blindVote] = U("This one: the best of this round. They are shuffled again for the next.");
  t[Key::blindReveal] = U("Reveal: which was which. A few rounds first say more.");
  t[Key::blindResult] = U("Hear this one again. On the right: how much louder it is in the rig than the quietest.");
  t[Key::blindUse] = U("Use: put the one you hear into the rig.");
  t[Key::blindAgain] = U("Again: a new test.");
  t[Key::atlasMap] = U("Pick one to see what it is like. Double-click to hear it.");
  t[Key::atlasCaptures] = U("Captures: amps and pedals.");
  t[Key::atlasCabinets] = U("Cabinets: how a cabinet and its microphone colour the sound.");
  t[Key::atlasStop] = U("Measuring: each is played through once, in the background, and never again.");
  t[Key::atlasFolders] = U("Folders: put captures and cabinets from a folder of yours on the map.");
  t[Key::atlasNear] = U("Go to this one. The figure says how many clear differences lie between.");
  t[Key::atlasWith] = U("Hear this cabinet behind the amp.");
  t[Key::atlasHear] = U("Hear: try the picked one in the rig, in place of the one that is there.");
  t[Key::atlasBack] = U("Back: the rig as it was.");
  t[Key::breedAmount] = U("Change: how far the settings may move from where they are.");
  t[Key::breedMate] = U("Cross with: another snapshot. Every block takes after one of the two.");
  t[Key::breedMay] = U("Lit: this may change. Dark: it stays as it is.");
  t[Key::breedParent] = U("Hear the rig as it is.");
  t[Key::breedChild] = U("Hear this one while you play. The number keys do it too, 0 is the rig as it is.");
  t[Key::breedGo] = U("Breed four: new settings that take after the one you hear. The amps and cabinets stay.");
  t[Key::breedKeep] = U("Keep: put the one you hear into a snapshot. Undo takes it back.");
  t[Key::matchKeep] = U("Keep: leave the rig as you hear it now and work out what is left.");

  // The rig in depth: a cabinet's microphones
  t[Key::cabMics] = U("Mics: the microphones in front of this cabinet, and what they add up to.");
  t[Key::cabAlign] = U("Align: delay and flip the microphones so none of them cancels another.");
  t[Key::cabAdd] = U("Add a microphone, up to four. A .wav file dropped here adds one too.");
  t[Key::cabFromTone] = U("From a tone: pick another cabinet or IR in the library.");
  t[Key::cabFromSame] = U("Same cabinet: another recording of this tone.");
  t[Key::cabFromFile] = U("From a file: an impulse response of your own, as a .wav.");
  t[Key::cabMicOn] = U("On: whether this microphone is heard.");
  t[Key::cabMicSolo] = U("Solo: hear this microphone alone, or with others that are soloed.");
  t[Key::cabMicInvert] = U("Invert: flips the polarity. The setting that sounds fuller is the right one.");
  t[Key::cabMicLevel] = slideHint("Level", "how much of this microphone is in the blend.");
  t[Key::cabMicPan] = knobDesktop("Pan", "where this microphone sits, left to right.");
  t[Key::cabMicDelay] = knobDesktop("Delay", "holds this microphone back, as distance would.");
  t[Key::cabMicLowCut] = knobDesktop("Low cut", "takes the lows out of this microphone.");
  t[Key::cabMicHighCut] = knobDesktop("High cut", "takes the highs out of this microphone.");
  t[Key::cabMicPlace] = U("Place: where the recording was made. A note for you and the picture, it does not change the sound.");
  t[Key::cabMicSwap] = U("Replace: another recording for this microphone. Its settings stay.");
  t[Key::cabMicRemove] = U("Remove this microphone.");
  t[Key::branchKey] = U("Branch: what each chain hears. Click to choose; split, drag sideways to move the crossover.");
  t[Key::branchFull] = U("Full: both chains hear everything.");
  t[Key::branchSplit] = U("Split: the left chain hears what is below the crossover, the right chain what is above it.");
  t[Key::branchCrossover] = slideHint("Crossover", "where the lows end and the highs begin, 60 Hz to 6 kHz.");
  t[Key::macroStrip] = U("Macros: eight knobs that each move several controls, and a slide between two snapshots.");
  t[Key::macroKnob] = knobDesktop("Macro", "moves everything it holds. Right-click to see what that is.");
  t[Key::macroLearn] = U("Learn: then move a control. The macro takes it from where it is to where you leave it.");
  t[Key::macroName] = U("What this macro holds, with its name, ranges and curves.");
  t[Key::macroAdd] = U("Add control: from a list of everything on the rig.");
  t[Key::macroBack] = U("Back to what this macro holds.");
  t[Key::macroChoice] = U("Add this control, from where it is now.");
  t[Key::macroClear] = U("Clear macro: lets go of everything and forgets its name. Undo brings it back.");
  t[Key::macroFrom] = slideHint("Start", "where this control is with the macro all the way down.");
  t[Key::macroTo] = slideHint("End", "where this control is with the macro all the way up. Lower than the start turns it over.");
  t[Key::macroTurn] = U("Which way the macro switches this. Click to turn it over.");
  t[Key::macroCurve] = U("Curve: even, logarithmic or with soft ends. Click for the next.");
  t[Key::macroLetGo] = U("Let go: the macro no longer moves this control.");
  t[Key::morph] = slideHint("Morph", "blends one snapshot into another.");
  t[Key::morphFrom] = U("Morph from: the snapshot at the left end.");
  t[Key::morphTo] = U("Morph to: the snapshot at the right end.");
  t[Key::morphKeep] = U("Keep: ends the morph and leaves this sound as an edit of the nearer snapshot.");
  t[Key::libraryGroups] = U("Groups: runs of blocks you saved, to drop into any rig.");
  t[Key::groupSave] = U("Save group: keeps the marked blocks and their settings in the library.");
  t[Key::groupKeep] = U("Save: puts it in the library under this name.");
  t[Key::groupRename] = U("Rename this group.");
  t[Key::groupDelete] = U("Delete this group. It can be had back until you delete another or close Studio.");
  t[Key::groupRestore] = U("Undo: puts the group back on the shelf.");
  t[Key::midiOptions] = U("How it plays: follow, toggle or momentary, its range and its curve.");
  t[Key::midiAbsolute] = U("Absolute: the control follows the pedal or knob.");
  t[Key::midiToggle] = U("Toggle: each press changes it over.");
  t[Key::midiMomentary] = U("Momentary: on while the switch is held.");
  t[Key::midiFrom] = slideHint("From", "where the control is with the pedal all the way back.");
  t[Key::midiTo] = slideHint("To", "where the control is with the pedal all the way down.");
  t[Key::midiInvert] = U("Invert: turns the pedal or switch the other way round.");
  t[Key::midiFine] = U("14-bit: reads a second CC, 32 above this one, for a smoother sweep. Only if your controller sends both.");
  t[Key::troubleHotIn] = U("Too hot going in. Turn In down.");
  t[Key::troubleHotOut] = U("Clipping at its output. Turn Out down.");
  t[Key::troubleFault] = U("It sent a broken signal, so it was silenced for a moment.");
  t[Key::troubleOff] = U("Switched off: this capture kept failing. Load it again, or swap it.");
  t[Key::troubleClear] = U("Clear: quiet until it happens again.");
  t[Key::troubleRetry] = U("Load again: starts this capture afresh.");
  t[Key::reduction] = U("Reduction: how far this pedal is turning the level down, in dB.");
  t[Key::morphReport] = U("Switches and choices have nothing in between, so they change over halfway. Click for the list.");
  // Track: the timeline
  t[Key::trackRuler] = U("Ruler: click or drag to move the play head. Pinch or ") + command("scroll") + " to zoom, F shows everything.";
  t[Key::trackLoop] = U("Loop: drag to mark a stretch, click it to turn it on or off.");
  t[Key::trackLane] = U("Click to move the play head, drag to look further along. + and - zoom, F shows everything.");
  t[Key::trackSong] = U("Song: click to go there, or drag the frame to look elsewhere.");
  t[Key::trackAdd] = U("Add Track: guitar, audio or bus.");
  t[Key::trackAddGuitar] = U("Guitar: records you dry and through the rig at once.");
  t[Key::trackAddAudio] = U("Audio: for a file, or what you hear without the dry signal.");
  t[Key::trackAddBus] = U("Bus: one level for several tracks.");
  t[Key::trackArm] = U("Arm: the next recording goes on this track.");
  t[Key::trackMute] = U("Mute this track.");
  t[Key::trackSolo] = U("Solo: hear only this track.");
  t[Key::trackLevel] = U("Level: drag, Shift for fine steps, double-click for 0 dB.");
  t[Key::trackPan] = U("Pan: drag, double-click for the middle.");
  t[Key::trackRename] = U("Rename: also with a double-click on the name.");
  t[Key::trackRemove] = U("Remove: takes the track out of the session. Its recordings stay in the session's folder.");
  t[Key::trackClip] = U("Drag to move, ") + command("drag") + " to leave the grid. S splits at the play head, " + command("D") + " duplicates, Delete removes, A reamps. Right-click for more.";
  t[Key::trackClipEdge] = U("Drag to trim. [ and ] trim to the play head.");
  t[Key::trackClipFade] = U("Drag the corner to fade. { and } fade to the play head.");
  t[Key::trackClipGain] = U("Clip level: drag up or down. Shift with the up and down arrows does the same.");
  t[Key::trackTakes] = U("Takes: lay them out to choose one, or drag over the parts you want. T.");
  t[Key::trackReamp] = U("Reamp: hear the dry recording through other rigs, side by side. A.");
  t[Key::trackUseRig] = U("Use This Rig: load the rig this take was played through. Undo brings yours back.");
  t[Key::trackSplit] = U("Split at the play head. S.");
  t[Key::trackFadeIn] = U("Fade in up to the play head. {");
  t[Key::trackFadeOut] = U("Fade out from the play head. }");
  t[Key::trackCrossfade] = U("Crossfade into the next clip. X.");
  t[Key::trackLoopClip] = U("Loop: play this stretch round and round.");
  t[Key::trackDuplicate] = U("Duplicate: a copy right after it. ") + command("D") + ".";
  t[Key::trackDelete] = U("Delete: the recording stays in the session's folder.");

  t[Key::trackTakeLane] = U("Take: click to hear all of it, or drag over the part you want.");
  t[Key::trackTakeChoose] = U("Choose: hear this take from start to end.");
  t[Key::trackTakeLoop] = U("Choose in Loop: hear this take between the ends of the loop.");
  t[Key::trackTakeDelete] = U("Delete Take: its recording stays in the session's folder.");
  t[Key::roomHear] = U("Click to hear this rig play the take, in the song and as loud as the others. Click again to stop.");
  t[Key::roomKeep] = U("Keep: add this as a take of the clip. What was there stays.");
  t[Key::roomDrop] = U("Remove this rig from the room.");
  t[Key::roomLive] = U("Play the take through the rig as it is now.");
  t[Key::roomSnapshot] = U("Play the take through a snapshot of the rig.");
  t[Key::roomPreset] = U("Play the take through this preset. Your rig stays as it is.");
  t[Key::roomClose] = U("Close the room. What was not kept is thrown away.");
  t[Key::trackAutomate] = U("Automate: draw the track's level or pan along the song.");
  t[Key::trackLaneLevel] = U("Level: draw the track's level.");
  t[Key::trackLanePan] = U("Pan: draw the track's place between left and right.");
  t[Key::trackLaneClose] = U("Close Lane: what is drawn stays in use.");
  t[Key::trackLanePoints] = U("Click to add a point, drag to move it, double-click to remove it. Shift keeps it in its place in time.");

  t[Key::trackImport] = U("Import Audio: put a file on this track at the play head. You can also drop files on the tracks.");
  t[Key::exportWhat] = U("Mix: one file. Tracks: one file for each. Session: everything, for someone else to open.");
  t[Key::exportRange] = U("The whole song, or only what the loop holds.");
  t[Key::exportType] = U("The kind of file.");
  t[Key::exportBits] = U("16 for a CD, 24 for most uses, 32 cannot clip.");
  t[Key::exportLevel] = U("As mixed, or with its loudest point at \u22121 dB. Tracks are all raised alike, so they still add up to the mix.");
  t[Key::exportGo] = U("Export: choose where to save it.");
  t[Key::exportShow] = U("Show the export in the Finder.");
  t[Key::exportClose] = U("Close.");

  // Track: sessions
  t[Key::sessionNew] = U("New Session: the open one is saved and closed.");
  t[Key::sessionRename] = U("Rename: give the session and its folder another name.");
  t[Key::sessionExport] = U("Export: the mix, its tracks, or the whole session as one file.");
  t[Key::rigTimeline] = U("Rig Timeline: the rigs saved in this session, newest first.");
  t[Key::rigCheckpoint] = U("Save current rig: keep its models and settings in this session's history.");
  t[Key::rigRestore] = U("Restore this rig. Studio saves the one you are playing first.");
  t[Key::sessionBackups] = U("Backups: go back to how the session was when it was saved earlier.");
  t[Key::sessionBackup] = U("Go back to this one. The session as it is now becomes a backup too.");
  t[Key::sessionClose] = U("Close: the session is saved first.");
  t[Key::sessionMenu] = U("Session: new, open, rename, export and backups.");
  t[Key::sessionOpen] = U("Open: choose a session's folder.");
  t[Key::welcomeRecord] = U("Record: starts a session and records onto its first track. R.");
  t[Key::welcomeSession] = U("Open this session.");

  for (auto& [key, value] : t) value = touchify(value);
  return t;
}

const std::map<Key, String>& table() {
  static const auto t = buildTable();
  return t;
}

}  // namespace

const String& text(Key key) {
  auto& t = table();
  auto it = t.find(key);
  jassert(it != t.end());
  static const String empty;
  return it == t.end() ? empty : it->second;
}

String toneTile(const String& title) {
  return kTouch ? title + U(". Tap: open · drag: reorder · touch and hold: menu.")
                : title + U(". Click: open · drag: reorder · ") + alt("drag") +
                      ": duplicate · shift-click: mark a run · right-click: menu.";
}

String shelfPedal(const String& name, const String& sound) {
  return name + ": " + sound + (kTouch ? " Tap to add it." : " Click to add it, or drag it onto the bench.");
}

String shelfGroup(const String& name) {
  return name + (kTouch ? ": tap to add it." : ": click to add it, or drag it onto the bench.");
}

String bandType(const String& label) { return label + ": band curve shape."; }

String lead(const String& hint) {
  const int colon = hint.indexOf(": ");
  return (colon > 0 ? hint.substring(0, colon) : hint).trim();
}

namespace {
std::function<void(const String&)>& announcementObserver() {
  static std::function<void(const String&)> observer;
  return observer;
}
}  // namespace

String spokenHelp(const String& name, const String& hint) {
  auto text = hint.trim();
  const auto n = name.trim();
  // Spoken only: the keyboard way to the same advanced panel.
  if (!kTouch) text = text.replace("Right-click: advanced.", "Right-click or Shift+F10: advanced.");
  if (n.isEmpty() || !text.startsWithIgnoreCase(n)) return text;
  const auto rest = text.substring(n.length());
  if (rest.isEmpty()) return {};
  if (rest[0] != ':' && rest[0] != '.') return text;  // the name runs on ("Undo all")
  text = rest.substring(1).trim();
  return text.isEmpty() ? text : text.substring(0, 1).toUpperCase() + text.substring(1);
}

void announce(const String& text) {
  if (text.isEmpty()) return;
  if (auto& observer = announcementObserver()) observer(text);
  juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void observeAnnouncements(std::function<void(const String&)> observer) { announcementObserver() = std::move(observer); }

}  // namespace t3k::ui::help
