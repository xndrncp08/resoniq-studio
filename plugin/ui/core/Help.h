// Hint-bar copy (port of helpText.ts). Every control
// publishes a one-line hint while hovered; all wording lives here so it stays
// consistent. Desktop copy is authored once and re-worded for touch devices
// in a single pass (`Right-click` -> `Touch and hold`, `click` -> `tap`).
#pragma once

#include <functional>

#include <juce_core/juce_core.h>

namespace t3k::ui::help {

enum class Key {
  // Faceplate: gains (the inputMode* rows are the input-mode menu's entries)
  inputLevel, inputMode, inputModeSum, inputModeStereo, inputModeDualMono, inputModeLeft,
  inputModeRight, outputLevel, outputBalance, autoBalance,
  // Faceplate: gate, pitch shift, tone stack, stereo image (spread / align)
  gate, gatePower, gateRelease, gateHold, gateRange,
  pitch, pitchPower, pitchStep, pitchTonality, pitchWindow, pitchMix,
  toneBass, toneMiddle, toneTreble, tonePower,
  spreadOffset, spreadWobble, spreadWobblePower, spreadCrossover, spreadCrossoverPower,
  spreadDiffuse, spreadPre, spreadAdvert, spreadPower, imageCorrelation, spreadMonoOutput, spreadDualMono,
  alignOffset, alignWobble, alignWobblePower, alignCrossover, alignCrossoverPower,
  alignDiffuse, alignAdvert, alignPower, autoAlign,
  // Top bar
  tuner, undo, redo, settings, account, monoMode, stereoMode, viewRig, viewTrack, viewLab, viewStage,
  // Snapshots and Stage
  snapshot, snapshotRename, stageBlock, leaveStage,
  // Presets
  presetPrev, presetNext, presetBrowse, presetSave, presetNew, presetRename, presetDelete,
  presetReorder, presetDrag, presetPcToggle, presetPc,
  // Tone browser
  browserSearch, browserSearchProfile, browserMoreFilters, browserFewerFilters, browserVerified, browserProfile, browserGear,
  browserSort, browserFormat, browserTags, browserMakes, browserCreators, browserCalibrated,
  browserClearFilter, browserProfileLocked, browserCalibratedIr, browserBackToTrending,
  browserAudio, browserAudioRemove, browserAudioRetry, browserAudioChoose,
  browserAudition, browserAuditionStop,
  // Sign-in screen
  signInBack, signInCopyLink, signInPhone, signInNewCode, signInRetry, signInDismiss,
  // Library
  libraryTones, libraryPedals,
  // Chain gallery
  addTile, closeToneBrowser, copyBlock, pasteBlock, loadFileTile, loadFolderTile, blockPower,
  retryLoad, swapTone, removeBlock, panLeft, panRight, panLink, monoSum, panMonoSum, soloLeft,
  soloRight, invertLeft, invertRight, swapChains, routingGap, branchJunction, mergeJunction,
  branchHere, mergeHere, mergedSum, panMerged, alignDeckMerged,
  // Block card
  blockIn, blockOut, blockOutIr, blockMix, blockNormalize, blockNormalizeOverridden, blockSize,
  irStereo, irMonoUser, irMonoFile, irMonoNamAfter, irMonoStereoChains, irMonoDualMono, irMonoOutput,
  irMonoSpread,
  blockSizeChip, blockCalibrated, blockUncalibrated, eqToggle, toneInfo, toneInfoLogin, viewOnT3k,
  favoriteTone, unfavoriteTone, eqSlidersView, eqCurveView, eqReset, eqPre, eqPower, shareTone,
  modelSelectSignedOut, backToChain,
  // EQ editor
  eqFader, eqFaderPass, eqDot, eqFreqChip, eqGainChip, eqQChip,
  // Meters
  clipDot,
  // The strip: transport and load
  transportStart, transportPlay, transportRecord, transportLoop, transportPosition, transportTempo, transportClick,
  practiceTray, cpuLoad,
  // The workspace
  libraryToggle, inspectorToggle, inspectorClose, consoleFold, dividerLibrary, dividerInspector,
  zoomOut, zoomIn, zoomMenu, zoomActual, zoomFit,
  // The Lab
  labMatch, labScope, labCheck, labPassport, labBlind, labAtlas, labBreed,
  scopeOutput, scopeInput, scopeFreeze, scopeSpectrum, scopeChange, scopeCompare, scopeReset,
  checkAgain, checkRemedy,
  matchChoose, matchPart, matchClear, matchRecord, matchTakes, matchListen, matchApply, matchBefore, matchAfter, matchKeep,
  atlasMap, atlasCaptures, atlasCabinets, atlasStop, atlasFolders, atlasNear, atlasWith, atlasHear, atlasBack,
  passportName, passportTuning, passportGuitars, passportStart, passportStop, passportAgain, passportFinish, passportUse, passportBack,
  blindSnapshots, blindPresets, blindTakes, blindCandidate, blindRecord, blindListen, blindStart, blindSlot, blindVote, blindReveal, blindResult, blindUse, blindAgain,
  breedAmount, breedMate, breedMay, breedParent, breedChild, breedGo, breedKeep,
  // The rig in depth: a cabinet's microphones
  cabMics, cabAlign, cabAdd, cabFromTone, cabFromSame, cabFromFile, cabMicOn, cabMicSolo, cabMicInvert, cabMicLevel,
  cabMicPan, cabMicDelay, cabMicLowCut, cabMicHighCut, cabMicPlace, cabMicSwap, cabMicRemove,
  // the branch's split
  branchKey, branchFull, branchSplit, branchCrossover,
  // macros and morph
  macroStrip, macroKnob, macroLearn, macroName, macroAdd, macroBack, macroChoice, macroClear, macroFrom, macroTo,
  macroTurn, macroCurve, macroLetGo, morph, morphFrom, morphTo, morphKeep, morphReport,
  // groups
  libraryGroups, groupSave, groupKeep, groupRename, groupDelete, groupRestore,
  // how a MIDI control plays, and health
  midiOptions, midiAbsolute, midiToggle, midiMomentary, midiFrom, midiTo, midiInvert, midiFine,
  troubleHotIn, troubleHotOut, troubleFault, troubleOff, troubleClear, troubleRetry, reduction,
  // Track: the timeline
  trackRuler, trackLoop, trackLane, trackSong, trackAdd, trackAddGuitar, trackAddAudio, trackAddBus,
  trackArm, trackMute, trackSolo, trackLevel, trackPan, trackRename, trackRemove,
  trackClip, trackClipEdge, trackClipFade, trackClipGain, trackTakes, trackReamp, trackUseRig, trackSplit,
  trackFadeIn, trackFadeOut, trackCrossfade, trackLoopClip, trackDuplicate, trackDelete,
  trackTakeLane, trackTakeChoose, trackTakeLoop, trackTakeDelete,
  roomHear, roomKeep, roomDrop, roomLive, roomSnapshot, roomPreset, roomClose,
  trackAutomate, trackLaneLevel, trackLanePan, trackLaneClose, trackLanePoints,
  // Track: sessions
  exportWhat, exportRange, exportType, exportBits, exportLevel, exportGo, exportShow, exportClose,
  trackImport, sessionNew, sessionRename, sessionExport, sessionBackups, sessionBackup, sessionClose, rigTimeline, rigCheckpoint, rigRestore,
  sessionMenu, sessionOpen, welcomeRecord, welcomeSession,
  // The practice tray
  practiceOpen,
  clickPendulum, clickBeat, clickMetre, clickSubdivision, clickCountIn, clickTap, clickLevel,
  drumsOn, drumsPattern, drumsChoose, drumsCopy, drumsReset, drumsEmpty, drumsDelete, drumsMetre, drumsUndo, drumsSong,
  drumsPad, drumsSteps, drumsBars, drumsAddBar, drumsDropBar, drumsSwing, drumsLevel,
  padLevel, padPan, padTune, padDecay,
  songPart, songAddPart, songDropPart,
  loopSwitch, loopTrack, loopStop, loopStopAll, loopUndo, loopRedo, loopReverse, loopHalf, loopBar, loopFoot,
  loopClear, loopRestore, loopKeep, loopSave, loopSaveMix, loopToTrack, loopPan, loopLevel,
  footSwitch, footPlay, footStop, footUndo, footClear,
  songPlay, songFile, songClose, songFollow, songWave, songLoop, songSpeed, songPitch, songLevel,
};

// The (touch-reworded when applicable) copy for a key.
const juce::String& text(Key key);

// Gallery tile: leads with the tone's own name.
juce::String toneTile(const juce::String& title);
// A pedal on the library's shelf: its name and what it sounds like.
juce::String shelfPedal(const juce::String& name, const juce::String& sound);
// A group on its shelf.
juce::String shelfGroup(const juce::String& name);
// Curve-type selector buttons in the EQ editor.
juce::String bandType(const juce::String& label);

// A control's name from its hint, for screen readers: the lead before the
// first ": " ("Undo: step back..." -> "Undo"), or the whole hint without one.
juce::String lead(const juce::String& hint);

// A hint as a screen reader's help: without a lead that repeats the
// control's name ("Undo: revert last chain edit." after "Undo" becomes
// "Revert last chain edit."), so the name is not spoken twice. The hint bar
// keeps the full hint.
// Desktop "Right-click: advanced." also names Shift+F10, the keyboard way.
juce::String spokenHelp(const juce::String& name, const juce::String& hint);

// Speak a status change that only paints somewhere else (a toast, a banner,
// results landing) through the platform's screen reader, if one is running.
// Interrupts nothing: it queues after whatever is being read.
void announce(const juce::String& text);

// Also hand every announcement to `observer` (nullptr stops). For the UI
// self-tests, which check what would be spoken; the product never sets it.
void observeAnnouncements(std::function<void(const juce::String&)> observer);

}  // namespace t3k::ui::help
