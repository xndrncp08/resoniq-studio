// Edits of the timeline that are more than one of the session's own. Like
// those, they change nothing and return false when they cannot be done.
#pragma once

#include "studio/recording/SessionData.h"

namespace t3k::ui::track {

// As much as every one of them can move: none starts before the song does.
bool moveClips(resoniq::SessionData&, const juce::StringArray& ids, std::int64_t by, const juce::String& trackId = {});
bool removeClips(resoniq::SessionData&, const juce::StringArray& ids);
// A copy of each, all moved on by the stretch they cover together. `made` gets
// the copies' ids.
bool duplicateClips(resoniq::SessionData&, const juce::StringArray& ids, juce::StringArray& made);

// The clips of a track that hold the same takes at the same place: what one
// recording has been cut into. In order; one clip on its own is a group too.
std::vector<const resoniq::Clip*> piecesOf(const resoniq::SessionData&, const juce::String& clipId);
// Hear `takeId` from `start` to `end`, over the cuts there are. Neighbours that
// come to play the same take are one clip again.
bool compPieces(resoniq::SessionData&, const juce::String& clipId, const juce::String& takeId, std::int64_t start, std::int64_t end);
// The same for all of it.
bool choosePieces(resoniq::SessionData&, const juce::String& clipId, const juce::String& takeId);
// Not the last one, nor one that a piece still plays with no other to take over.
bool removeTakeOfPieces(resoniq::SessionData&, const juce::String& clipId, const juce::String& takeId);

// Crossfades two neighbours: over what they overlap by, or a short stretch
// round the cut between them.
bool crossfadeWithNext(resoniq::SessionData&, const juce::String& clipId);

// Points of a lane. A new one that lands on another replaces it.
bool putPoint(resoniq::SessionData&, const juce::String& trackId, const juce::String& target, int index, resoniq::AutomationPoint);
bool removePoint(resoniq::SessionData&, const juce::String& trackId, const juce::String& target, int index);

}  // namespace t3k::ui::track
