#include <algorithm>

#include "studio/recording/SessionData.h"

namespace resoniq {

namespace {

// Where the clip's takes have audio, on the timeline.
std::pair<std::int64_t, std::int64_t> reach(const Clip& c) {
  std::int64_t first = c.end(), last = c.position;
  for (const auto& t : c.takes) {
    first = std::min(first, c.origin() + t.at);
    last = std::max(last, c.origin() + t.at + t.length + t.tail);
  }
  return {std::max<std::int64_t>(0, first), last};
}

void limitFades(Clip& c) {
  c.fadeIn.length = std::clamp<std::int64_t>(c.fadeIn.length, 0, c.length);
  c.fadeOut.length = std::clamp<std::int64_t>(c.fadeOut.length, 0, c.length - c.fadeIn.length);
}

void setEdges(Clip& c, std::int64_t start, std::int64_t end) {
  c.offset += start - c.position;
  c.position = start;
  c.length = end - start;
  limitFades(c);
}

template <class T>
auto byId(std::vector<T>& list, const juce::String& id) {
  return std::find_if(list.begin(), list.end(), [&](const T& item) { return item.id == id; });
}

// The same performance at the same place: a crossfade between the two adds
// one signal to itself, so only a linear one keeps its level.
FadeCurve curveBetween(const Clip& a, const Clip& b) {
  const auto *x = a.take(), *y = b.take();
  const bool same = x != nullptr && y != nullptr && x->wet.file == y->wet.file && x->di.file == y->di.file &&
                    a.origin() + x->at - x->wet.start == b.origin() + y->at - y->wet.start;
  return same ? FadeCurve::linear : FadeCurve::equalPower;
}

void crossfadeCut(SessionData& d, const juce::String& left, const juce::String& right, std::int64_t length) {
  const auto a = findClip(d, left), b = findClip(d, right);
  if (a.second != nullptr && b.second != nullptr) crossfade(d, left, right, length, curveBetween(*a.second, *b.second));
}

}  // namespace

juce::String newId() { return juce::Uuid().toString(); }

const Track* findTrack(const SessionData& d, const juce::String& id) {
  for (const auto& t : d.tracks)
    if (t.id == id) return &t;
  return nullptr;
}
Track* findTrack(SessionData& d, const juce::String& id) {
  return const_cast<Track*>(findTrack(std::as_const(d), id));
}

std::pair<const Track*, const Clip*> findClip(const SessionData& d, const juce::String& id) {
  for (const auto& t : d.tracks)
    for (const auto& c : t.clips)
      if (c.id == id) return {&t, &c};
  return {nullptr, nullptr};
}
std::pair<Track*, Clip*> findClip(SessionData& d, const juce::String& id) {
  const auto found = findClip(std::as_const(d), id);
  return {const_cast<Track*>(found.first), const_cast<Clip*>(found.second)};
}

juce::String addTrack(SessionData& d, TrackKind kind, const juce::String& name) {
  auto& t = d.tracks.emplace_back();
  t.id = newId();
  t.name = name;
  t.kind = kind;
  return t.id;
}

bool removeTrack(SessionData& d, const juce::String& id) {
  if (std::erase_if(d.tracks, [&](const Track& t) { return t.id == id; }) == 0) return false;
  for (auto& t : d.tracks)
    if (t.output == id) t.output = {};
  return true;
}

void setLane(Track& track, const juce::String& target, std::vector<AutomationPoint> points) {
  std::erase_if(points, [](const AutomationPoint& p) { return p.position < 0 || !std::isfinite(p.value); });
  std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.position < b.position; });
  // Two points on one sample: the later one wins.
  std::vector<AutomationPoint> clean;
  for (const auto& p : points) {
    if (!clean.empty() && clean.back().position == p.position) clean.pop_back();
    clean.push_back(p);
  }
  const auto found = std::find_if(track.lanes.begin(), track.lanes.end(), [&](const auto& l) { return l.target == target; });
  if (clean.empty()) {
    if (found != track.lanes.end()) track.lanes.erase(found);
  } else if (found != track.lanes.end()) {
    found->points = std::move(clean);
  } else {
    track.lanes.push_back({target, std::move(clean), {}});
  }
}

bool moveClip(SessionData& d, const juce::String& clipId, std::int64_t position, const juce::String& trackId) {
  const auto [from, clip] = findClip(d, clipId);
  auto* to = trackId.isEmpty() ? from : findTrack(d, trackId);
  if (clip == nullptr || to == nullptr || to->kind == TrackKind::bus) return false;
  clip->position = std::max<std::int64_t>(0, position);
  if (to != from) {
    to->clips.push_back(std::move(*clip));
    from->clips.erase(from->clips.begin() + (clip - from->clips.data()));
  }
  return true;
}

bool trimClip(SessionData& d, const juce::String& clipId, std::int64_t start, std::int64_t end) {
  auto* clip = findClip(d, clipId).second;
  if (clip == nullptr) return false;
  const auto [first, last] = reach(*clip);
  start = std::max(start, first);
  end = std::min(end, last);
  if (end <= start) return false;
  setEdges(*clip, start, end);
  return true;
}

juce::String splitClip(SessionData& d, const juce::String& clipId, std::int64_t at) {
  const auto [track, clip] = findClip(d, clipId);
  if (clip == nullptr || at <= clip->position || at >= clip->end()) return {};
  auto right = *clip;
  right.id = newId();
  // Each half keeps the fade at its own outer edge; the cut itself is seamless.
  clip->fadeOut.length = 0;
  right.fadeIn.length = 0;
  setEdges(right, at, right.end());
  setEdges(*clip, clip->position, at);
  track->clips.push_back(right);
  return right.id;
}

juce::String duplicateClip(SessionData& d, const juce::String& clipId, std::int64_t position) {
  const auto [track, clip] = findClip(d, clipId);
  if (clip == nullptr) return {};
  auto copy = *clip;
  copy.id = newId();
  copy.position = std::max<std::int64_t>(0, position);
  track->clips.push_back(copy);
  return copy.id;
}

bool removeClip(SessionData& d, const juce::String& clipId) {
  auto* track = findClip(d, clipId).first;
  if (track == nullptr) return false;
  track->clips.erase(byId(track->clips, clipId));
  return true;
}

bool setFades(SessionData& d, const juce::String& clipId, Fade in, Fade out) {
  auto* clip = findClip(d, clipId).second;
  if (clip == nullptr) return false;
  clip->fadeIn = in;
  clip->fadeOut = out;
  limitFades(*clip);
  return true;
}

bool crossfade(SessionData& d, const juce::String& leftId, const juce::String& rightId, std::int64_t length,
               FadeCurve curve) {
  const auto [track, left] = findClip(d, leftId);
  const auto [other, right] = findClip(d, rightId);
  if (left == nullptr || right == nullptr || track != other || left == right || length <= 0 ||
      left->position >= right->position || left->take() == nullptr || right->take() == nullptr)
    return false;
  auto a = *left, b = *right;
  length = std::min({length, a.length, b.length});
  // First run the left clip on under the right one, then start the right one
  // earlier for whatever its take could not cover.
  const auto leftReach = std::max(a.end(), a.origin() + a.take()->at + a.take()->length + a.take()->tail);
  const auto rightReach = std::min(b.position, std::max<std::int64_t>(0, b.origin() + b.take()->at));
  const auto end = std::min({b.position + length, leftReach, b.end()});
  if (end <= a.position) return false;
  setEdges(a, a.position, end);
  setEdges(b, std::clamp(a.end() - length, std::max(rightReach, a.position), b.position), b.end());
  const auto overlap = std::min(length, a.end() - b.position);
  if (overlap <= 0) return false;
  a.fadeOut = {overlap, curve};
  b.fadeIn = {overlap, curve};
  a.fadeIn.length = std::min(a.fadeIn.length, a.length - overlap);
  b.fadeOut.length = std::min(b.fadeOut.length, b.length - overlap);
  *left = std::move(a);
  *right = std::move(b);
  return true;
}

bool addTake(SessionData& d, const juce::String& clipId, Take take, bool choose) {
  auto* clip = findClip(d, clipId).second;
  if (clip == nullptr || take.length <= 0) return false;
  if (take.id.isEmpty() || byId(clip->takes, take.id) != clip->takes.end()) take.id = newId();
  if (take.name.isEmpty()) take.name = "Take " + juce::String(clip->takes.size() + 1);
  if (choose) clip->takeId = take.id;
  clip->takes.push_back(std::move(take));
  return true;
}

bool chooseTake(SessionData& d, const juce::String& clipId, const juce::String& takeId) {
  auto* clip = findClip(d, clipId).second;
  if (clip == nullptr || byId(clip->takes, takeId) == clip->takes.end()) return false;
  clip->takeId = takeId;
  return true;
}

bool removeTake(SessionData& d, const juce::String& clipId, const juce::String& takeId) {
  auto* clip = findClip(d, clipId).second;
  if (clip == nullptr || clip->takes.size() < 2) return false;
  const auto found = byId(clip->takes, takeId);
  if (found == clip->takes.end()) return false;
  clip->takes.erase(found);
  if (clip->takeId == takeId) clip->takeId = clip->takes.back().id;
  return true;
}

juce::String compTake(SessionData& d, const juce::String& clipId, const juce::String& takeId, std::int64_t start,
                      std::int64_t end, std::int64_t fade) {
  auto* clip = findClip(d, clipId).second;
  if (clip == nullptr || byId(clip->takes, takeId) == clip->takes.end()) return {};
  start = std::max(start, clip->position);
  end = std::min(end, clip->end());
  if (end <= start) return {};
  auto middle = clipId;
  const auto after = splitClip(d, clipId, end);
  if (const auto cut = splitClip(d, clipId, start); cut.isNotEmpty()) middle = cut;
  chooseTake(d, middle, takeId);
  if (middle != clipId) crossfadeCut(d, clipId, middle, fade);
  if (after.isNotEmpty()) crossfadeCut(d, middle, after, fade);
  return middle;
}

juce::String placeTakes(SessionData& d, const juce::String& trackId, std::int64_t start, std::int64_t end,
                        std::vector<Take> takes, std::int64_t fade) {
  auto* track = findTrack(d, trackId);
  if (track == nullptr || track->kind == TrackKind::bus || takes.empty() || start < 0 || end <= start) return {};
  for (const auto cut : {start, end}) {
    std::vector<juce::String> crossing;
    for (const auto& c : track->clips)
      if (c.position < cut && c.end() > cut) crossing.push_back(c.id);
    for (const auto& id : crossing) splitClip(d, id, cut);
  }
  Clip fresh;
  fresh.id = newId();
  fresh.position = start;
  fresh.length = end - start;
  std::vector<Clip> kept;
  for (auto& old : track->clips) {
    if (old.position < start || old.end() > end) {
      kept.push_back(std::move(old));
      continue;
    }
    for (auto& take : old.takes) {
      take.at += old.origin() - start;
      const auto same = byId(fresh.takes, take.id);
      if (same != fresh.takes.end() && same->at == take.at) continue;  // the other half of a split
      if (same != fresh.takes.end()) take.id = newId();
      fresh.takes.push_back(std::move(take));
    }
  }
  track->clips = std::move(kept);
  // The newest take that is as long as any: a loop is often stopped just
  // after it wraps, and that scrap should not be what is heard.
  std::int64_t longest = 0;
  for (const auto& take : takes) longest = std::max(longest, take.length);
  for (auto& take : takes) {
    if (take.id.isEmpty()) take.id = newId();
    if (take.name.isEmpty()) take.name = "Take " + juce::String(fresh.takes.size() + 1);
    if (take.length == longest) fresh.takeId = take.id;
    fresh.takes.push_back(std::move(take));
  }
  fresh.fadeIn.length = fresh.fadeOut.length = fade;
  limitFades(fresh);
  juce::String before, after;
  for (const auto& c : track->clips) {
    if (c.end() == start) before = c.id;
    if (c.position == end) after = c.id;
  }
  const auto id = fresh.id;
  track->clips.push_back(std::move(fresh));
  if (before.isNotEmpty()) crossfadeCut(d, before, id, fade);
  if (after.isNotEmpty()) crossfadeCut(d, id, after, fade);
  return id;
}

}  // namespace resoniq
