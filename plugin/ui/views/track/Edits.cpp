#include "Edits.h"

#include <algorithm>

namespace t3k::ui::track {

using namespace resoniq;

namespace {
constexpr double kCutFade = 0.005;    // seconds, as the session's own cuts
constexpr double kCrossfade = 0.040;  // when there is no overlap to go by

std::int64_t samples(const SessionData& d, double seconds) { return juce::roundToInt(d.sampleRate * seconds); }

bool sameTakes(const Clip& a, const Clip& b) {
  return a.takes.size() == b.takes.size() &&
         std::equal(a.takes.begin(), a.takes.end(), b.takes.begin(), [](const Take& x, const Take& y) { return x.id == y.id; });
}

juce::StringArray idsOf(const std::vector<const Clip*>& pieces) {
  juce::StringArray ids;
  for (const auto* c : pieces) ids.add(c->id);
  return ids;
}

// Joins neighbouring pieces that play the same take with the same gain.
void heal(SessionData& d, const juce::String& clipId) {
  for (bool again = true; again;) {
    again = false;
    const auto pieces = piecesOf(d, clipId);
    for (std::size_t i = 0; i + 1 < pieces.size(); ++i) {
      const auto &a = *pieces[i], &b = *pieces[i + 1];
      // Only where one ends in the other: a gap was cut on purpose.
      if (a.takeId != b.takeId || a.gainDb != b.gainDb || b.position > a.end()) continue;
      // The one asked about is what the caller holds on to.
      const bool keepB = b.id == clipId;
      const auto keep = keepB ? b.id : a.id, drop = keepB ? a.id : b.id;
      const auto start = a.position, end = std::max(a.end(), b.end());
      const auto in = a.fadeIn, out = b.fadeOut;
      removeClip(d, drop);
      trimClip(d, keep, start, end);
      setFades(d, keep, in, out);
      again = true;
      break;
    }
  }
}
}  // namespace

bool moveClips(SessionData& d, const juce::StringArray& ids, std::int64_t by, const juce::String& trackId) {
  bool any = false;
  for (const auto& id : ids)
    if (const auto [track, clip] = findClip(d, id); clip != nullptr) by = std::max(by, -clip->position);
  for (const auto& id : ids)
    if (const auto [track, clip] = findClip(d, id); clip != nullptr) any |= moveClip(d, id, clip->position + by, trackId);
  return any;
}

bool removeClips(SessionData& d, const juce::StringArray& ids) {
  bool any = false;
  for (const auto& id : ids) any |= removeClip(d, id);
  return any;
}

bool duplicateClips(SessionData& d, const juce::StringArray& ids, juce::StringArray& made) {
  std::int64_t start = std::numeric_limits<std::int64_t>::max(), end = 0;
  for (const auto& id : ids)
    if (const auto [track, clip] = findClip(d, id); clip != nullptr) {
      start = std::min(start, clip->position);
      end = std::max(end, clip->end());
    }
  made.clear();
  for (const auto& id : ids)
    if (const auto [track, clip] = findClip(d, id); clip != nullptr)
      if (const auto copy = duplicateClip(d, id, clip->position + end - start); copy.isNotEmpty()) made.add(copy);
  return !made.isEmpty();
}

std::vector<const Clip*> piecesOf(const SessionData& d, const juce::String& clipId) {
  std::vector<const Clip*> pieces;
  const auto [track, clip] = findClip(d, clipId);
  if (clip == nullptr) return pieces;
  for (const auto& c : track->clips)
    if (c.id == clipId || (c.origin() == clip->origin() && sameTakes(c, *clip))) pieces.push_back(&c);
  std::sort(pieces.begin(), pieces.end(), [](const Clip* a, const Clip* b) { return a->position < b->position; });
  return pieces;
}

bool compPieces(SessionData& d, const juce::String& clipId, const juce::String& takeId, std::int64_t start, std::int64_t end) {
  bool any = false;
  for (const auto& id : idsOf(piecesOf(d, clipId))) {
    const auto* piece = findClip(d, id).second;
    if (piece == nullptr || piece->takeId == takeId) continue;
    auto from = std::max(start, piece->position), to = std::min(end, piece->end());
    const auto sliver = samples(d, kCutFade) * 2;
    if (to - from <= sliver) continue;  // only the crossfade of the next one
    // Nor is that left standing where a piece is played over to its end.
    if (from - piece->position <= sliver) from = piece->position;
    if (piece->end() - to <= sliver) to = piece->end();
    any |= compTake(d, id, takeId, from, to, samples(d, kCutFade)).isNotEmpty();
  }
  if (any) heal(d, clipId);
  return any;
}

bool choosePieces(SessionData& d, const juce::String& clipId, const juce::String& takeId) {
  bool any = false;
  for (const auto& id : idsOf(piecesOf(d, clipId)))
    if (findClip(d, id).second->takeId != takeId) any |= chooseTake(d, id, takeId);
  if (any) heal(d, clipId);
  return any;
}

bool removeTakeOfPieces(SessionData& d, const juce::String& clipId, const juce::String& takeId) {
  const auto ids = idsOf(piecesOf(d, clipId));
  if (ids.isEmpty() || findClip(d, clipId).second->takes.size() < 2) return false;
  auto draft = d;
  for (const auto& id : ids)
    if (!removeTake(draft, id, takeId)) return false;
  heal(draft, clipId);
  d = std::move(draft);
  return true;
}

bool crossfadeWithNext(SessionData& d, const juce::String& clipId) {
  const auto [track, clip] = findClip(d, clipId);
  if (clip == nullptr) return false;
  const Clip* next = nullptr;
  for (const auto& c : track->clips)
    if (c.id != clipId && c.position > clip->position && (next == nullptr || c.position < next->position)) next = &c;
  if (next == nullptr || next->position > clip->end()) return false;
  const auto over = std::max(clip->end() - next->position, samples(d, kCrossfade));
  return crossfade(d, clipId, juce::String(next->id), over, FadeCurve::equalPower);
}

bool putPoint(SessionData& d, const juce::String& trackId, const juce::String& target, int index, AutomationPoint p) {
  auto* track = findTrack(d, trackId);
  if (track == nullptr) return false;
  p.position = std::max<std::int64_t>(0, p.position);
  std::vector<AutomationPoint> points;
  if (const auto* lane = track->lane(target)) points = lane->points;
  if (index >= 0 && index < static_cast<int>(points.size())) points.erase(points.begin() + index);
  std::erase_if(points, [&](const auto& q) { return q.position == p.position; });
  points.insert(std::find_if(points.begin(), points.end(), [&](const auto& q) { return q.position > p.position; }), p);
  setLane(*track, target, std::move(points));
  return true;
}

bool removePoint(SessionData& d, const juce::String& trackId, const juce::String& target, int index) {
  auto* track = findTrack(d, trackId);
  const auto* lane = track != nullptr ? track->lane(target) : nullptr;
  if (lane == nullptr || index < 0 || index >= static_cast<int>(lane->points.size())) return false;
  auto points = lane->points;
  points.erase(points.begin() + index);
  setLane(*track, target, std::move(points));
  return true;
}

}  // namespace t3k::ui::track
