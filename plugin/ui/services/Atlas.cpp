#include "Atlas.h"

#include "Services.h"

namespace t3k::ui {

namespace {
constexpr const char* kFolders = "studio.atlas.folders";
constexpr const char* kFiles[] = {"Captures.json", "Cabinets.json"};
// Amps that come with their cabinet need no other.
bool wantsCabinet(const juce::String& gear) { return gear.isEmpty() || gear == "amp"; }
bool isPedal(const juce::String& gear) { return gear == "pedal"; }
}  // namespace

Atlas::Atlas(Services& services) : services_(services), shelf_(services.backend.toneShelf()) {
  folders_ = juce::StringArray::fromLines(services_.prefs.get(kFolders));
  folders_.removeEmptyStrings();
  // Only measurements: one that cannot be read is made again.
  for (size_t i = 0; i < atlases_.size(); ++i)
    if (file(i).existsAsFile()) known_[i].load(file(i));
}

Atlas::~Atlas() { leave(); }

juce::File Atlas::file(size_t which) const { return services_.backend.labFolder().getChildFile(kFiles[which]); }

void Atlas::attend(std::function<void()> onChange) {
  onChange_ = std::move(onChange);
  look();
}

void Atlas::leave() {
  onChange_ = nullptr;
  work_.cancel();
  looking_ = false;
  save();
  // Whatever else is on trial was started elsewhere, and stays.
  const auto* tried = services_.chain.state().auditionBlock();
  if (mine_ != 0 && tried != nullptr && tried->activeModelId == mine_) return back();
  mine_ = 0;
  reading_.cancel();
  coming_.clear();
}

void Atlas::changed() {
  if (onChange_) onChange_();
}

// --- What there is -------------------------------------------------------------

void Atlas::look() {
  shelf_->look();
  looking_ = true;
  work_.run([this, shelf = shelf_, lock = shelfLock_, folders = folders_](Background::Job& job) -> Background::Finish {
    const std::scoped_lock hold(*lock);
    auto all = shelf->list(folders, job.stop);
    return [this, all = std::move(all)] { found(all); };
  });
}

void Atlas::found(std::vector<Held> all) {
  looking_ = false;
  held_.clear();
  waiting_.clear();
  done_ = 0;
  atlases_ = {};
  for (const auto& held : all) held_.emplace(held.id, held);
  // The rig's own come first on the shelf, so they are measured first.
  for (auto it = all.rbegin(); it != all.rend(); ++it) {
    const size_t which = it->cabinet ? 1 : 0;
    if (const auto* f = known_[which].find(it->id)) atlases_[which].add(it->id, name(it->id), *f);
    else if (problems_.count(it->id) == 0) waiting_.push_back(it->id);
  }
  for (size_t i = 0; i < 2; ++i) {
    chart(i);
    auto& pick = picked_[i];
    if (held_.count(pick) == 0) pick.clear();
    // The one that is playing is where to start from.
    for (const auto& held : all)
      if (pick.isEmpty() && held.cabinet == (i == 1) && !isPedal(held.gear) && inRig(held.id) != InRig::no) pick = held.id;
  }
  changed();
  if (!paused_) next();
}

void Atlas::chart(size_t which) { maps_[which] = atlases_[which].map(); }

void Atlas::next() {
  if (waiting_.empty()) return;
  const auto held = held_.at(waiting_.back());
  work_.run([this, held, shelf = shelf_, lock = shelfLock_](Background::Job& job) -> Background::Finish {
    resoniq::CaptureFeatures features;
    {
      ToneShelf::Contents contents;
      {
        const std::scoped_lock hold(*lock);
        contents = shelf->open(held);
      }
      features = shelf->measure(held, contents, job.stop);
    }
    return [this, held, features] {
      waiting_.pop_back();
      ++done_;
      const size_t which = held.cabinet ? 1 : 0;
      if (features.valid) {
        known_[which].add(held.id, name(held.id), features);
        ++unsaved_;
        atlases_[which].add(held.id, name(held.id), features);
        chart(which);
      } else {
        problems_[held.id] = features.problem;
      }
      // Not each time: a large library makes a large file.
      if (unsaved_ >= 10 || waiting_.empty()) save();
      next();
      changed();
    };
  });
}

void Atlas::save() {
  if (std::exchange(unsaved_, 0) == 0) return;
  for (size_t i = 0; i < known_.size(); ++i) known_[i].save(file(i));
}

void Atlas::stop() {
  paused_ = true;
  work_.cancel();
  looking_ = false;
  save();
  changed();
}

void Atlas::goOn() {
  paused_ = false;
  if (!work_.busy()) next();
  changed();
}

void Atlas::addFolder(const juce::File& folder) {
  if (!folder.isDirectory()) return;
  folders_.addIfNotAlreadyThere(folder.getFullPathName());
  services_.prefs.set(kFolders, folders_.joinIntoString("\n"));
  look();
  changed();
}

void Atlas::removeFolder(const juce::String& path) {
  folders_.removeString(path);
  services_.prefs.set(kFolders, folders_.joinIntoString("\n"));
  look();
  changed();
}

// --- On the map ------------------------------------------------------------------

void Atlas::setKind(Kind kind) {
  if (std::exchange(kind_, kind) != kind) changed();
}

void Atlas::pick(const juce::String& id) {
  const auto* held = find(id);
  if (held == nullptr) return;
  kind_ = held->cabinet ? Kind::cabinets : Kind::captures;
  problem_.clear();
  picked_[index(kind_)] = id;
  changed();
}

const Atlas::Held* Atlas::find(const juce::String& id) const {
  const auto it = held_.find(id);
  return it != held_.end() ? &it->second : nullptr;
}

juce::String Atlas::name(const juce::String& id) const {
  const auto* held = find(id);
  if (held == nullptr) return {};
  if (held->capture.isEmpty()) return held->title;
  for (const auto& [other, h] : held_)
    if (other != id && h.cabinet == held->cabinet && h.title == held->title) return held->capture;
  return held->title;
}

const resoniq::CaptureFeatures* Atlas::features(const juce::String& id) const {
  const auto* held = find(id);
  return held != nullptr ? atlases_[held->cabinet ? 1 : 0].find(id) : nullptr;
}

std::vector<resoniq::ToneAtlas::Neighbour> Atlas::near(const juce::String& id, int count) const {
  const auto* held = find(id);
  return held != nullptr ? atlases_[held->cabinet ? 1 : 0].nearest(id, count) : std::vector<resoniq::ToneAtlas::Neighbour>();
}

juce::String Atlas::character(const juce::String& id) const {
  using resoniq::CaptureFeatures;
  const auto* own = features(id);
  if (own == nullptr) return {};
  const auto& all = maps_[find(id)->cabinet ? 1 : 0].places;
  if (all.size() < 3) return {};  // nothing to be different from
  std::array<double, CaptureFeatures::kCount> middle{};
  for (const auto& place : all)
    if (const auto* f = features(place.id)) {
      const auto v = f->vector();
      for (size_t i = 0; i < middle.size(); ++i) middle[i] += static_cast<double>(v[i]) / static_cast<double>(all.size());
    }
  std::vector<std::pair<double, size_t>> apart;
  const auto mine = own->vector();
  for (size_t i = 0; i < middle.size(); ++i) apart.push_back({(static_cast<double>(mine[i]) - middle[i]) / static_cast<double>(CaptureFeatures::info()[i].scale), i});
  std::sort(apart.begin(), apart.end(), [](const auto& a, const auto& b) { return std::abs(a.first) > std::abs(b.first); });
  juce::StringArray words;
  for (size_t n = 0; n < 2; ++n)
    if (std::abs(apart[n].first) >= 0.8) words.add(apart[n].first > 0 ? CaptureFeatures::info()[apart[n].second].high : CaptureFeatures::info()[apart[n].second].low);
  return words.isEmpty() ? juce::String("in the middle of them all") : words.joinIntoString(", ");
}

std::vector<resoniq::CabMatch> Atlas::cabinetsFor(const juce::String& id, int count) const {
  const auto* held = find(id);
  const auto* amp = features(id);
  if (held == nullptr || amp == nullptr || held->cabinet || !wantsCabinet(held->gear)) return {};
  std::vector<resoniq::CabCandidate> cabinets;
  for (const auto& place : maps_[1].places)
    if (const auto* f = features(place.id)) cabinets.push_back({place.id, place.name, *f});
  auto ranked = resoniq::rankCabinets(*amp, cabinets);
  if (static_cast<int>(ranked.size()) > count) ranked.resize(static_cast<size_t>(count));
  return ranked;
}

// --- In the rig --------------------------------------------------------------------

Atlas::InRig Atlas::inRig(const juce::String& id) const {
  const auto* held = find(id);
  if (held == nullptr) return InRig::no;
  if (coming_ == id) return InRig::coming;
  const auto& state = services_.chain.state();
  for (const auto* block : state.toneBlocks())
    if (!block->fx && block->activeModelId == held->modelId && block->tone.isNam() != held->cabinet) {
      if (block->blockId != state.auditionBlockId) return InRig::part;
      return block->loaded && !block->modelLoading ? InRig::trying : InRig::coming;
    }
  return InRig::no;
}

std::string Atlas::slotFor(const Held& held) const {
  const auto& state = services_.chain.state();
  const auto blocks = state.toneBlocks();
  for (const auto* b : blocks)
    if (!b->fx && (held.cabinet ? !b->tone.isNam() && !b->irLong : b->tone.isNam() && isPedal(b->tone.gear) == isPedal(held.gear))) return b->blockId;
  // Nothing to stand in for: a free slot where it belongs. A pedal goes in
  // front, an amp behind what is there, a cabinet behind the amp.
  std::string slot;
  bool amp = false;
  for (const auto side : kChainSides)
    for (const auto& item : state.lane(side)) {
      if (!item.isInsert) {
        if (!item.fx && item.tone.isNam()) amp = true;
        if (held.cabinet && item.tone.isNam()) slot.clear();
        continue;
      }
      if (isPedal(held.gear) && !amp) return item.blockId;
      if (slot.empty()) slot = item.blockId;
    }
  return slot;
}

void Atlas::hear(const juce::String& id) {
  const auto* held = find(id);
  if (held == nullptr || inRig(id) != InRig::no) return;
  problem_.clear();
  coming_ = id;
  reading_.run([this, wanted = *held, shelf = shelf_, lock = shelfLock_](Background::Job&) -> Background::Finish {
    ToneShelf::Contents contents;
    {
      const std::scoped_lock hold(*lock);
      contents = shelf->open(wanted);
    }
    return [this, wanted, contents] {
      coming_.clear();
      // A tone under trial makes room, unless this one takes over its place.
      if (const auto* tried = services_.chain.state().auditionBlock(); tried != nullptr && (tried->tone.isNam() == wanted.cabinet || isPedal(tried->tone.gear) != isPedal(wanted.gear)))
        services_.chain.cancelAudition();
      if (contents.bytes.empty()) problem_ = "It is not where it was. Look again.";
      else if (services_.backend.beginAudition(contents, slotFor(wanted))) mine_ = wanted.modelId;
      else problem_ = "The rig did not take it.";
      services_.chain.refresh(true);
      changed();
    };
  });
  changed();
}

bool Atlas::keep() {
  mine_ = 0;
  const bool kept = services_.chain.commitAudition();
  changed();
  return kept;
}

void Atlas::back() {
  reading_.cancel();
  coming_.clear();
  mine_ = 0;
  if (services_.chain.state().auditionBlock() != nullptr) services_.chain.cancelAudition();
  changed();
}

}  // namespace t3k::ui
