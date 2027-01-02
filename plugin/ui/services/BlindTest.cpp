#include "BlindTest.h"

#include "Services.h"
#include "studio/recording/ClipLayer.h"

namespace t3k::ui {

namespace {
constexpr const char* kNow = "now";  // the rig as it stands, among the presets
constexpr int kMost = resoniq::BlindAudition::kMost;

// The same sound twice over: what is left between them lies 50 dB under it.
bool alike(const juce::AudioBuffer<float>& a, float gainA, const juce::AudioBuffer<float>& b, float gainB) {
  const int n = std::min(a.getNumSamples(), b.getNumSamples());
  double sum = 0, apart = 0;
  for (int c = 0; c < std::min(a.getNumChannels(), b.getNumChannels()); ++c) {
    const auto *x = a.getReadPointer(c), *y = b.getReadPointer(c);
    for (int i = 0; i < n; ++i) {
      const double u = gainA * x[i], v = gainB * y[i];
      sum += u * u;
      apart += (u - v) * (u - v);
    }
  }
  return apart <= 1.0e-5 * sum;
}
}  // namespace

BlindTest::BlindTest(Services& services) : services_(services) { list(); }
BlindTest::~BlindTest() { leave(); }

void BlindTest::attend(std::function<void()> onChange) {
  onChange_ = std::move(onChange);
  if (stage_ == Stage::choosing) list();
  if (stage_ == Stage::listening || stage_ == Stage::revealed) {
    if (std::abs(services_.studio.workstation().sampleRate() - rate_) > 0.5) return stop();
    sendVoices();  // another instrument may have played since
  }
}

void BlindTest::leave() {
  onChange_ = nullptr;
  if (stage_ == Stage::preparing) {
    work_.cancel();
    stage_ = Stage::choosing;
  }
  setPlaying(false);
}

void BlindTest::changed() {
  if (onChange_) onChange_();
}

// --- Choosing ----------------------------------------------------------------

void BlindTest::setKind(Kind kind) {
  if (stage_ != Stage::choosing || kind == kind_) return;
  kind_ = kind;
  candidates_.clear();
  problem_.clear();
  list();
  changed();
}

void BlindTest::list() {
  auto was = std::move(candidates_);
  candidates_.clear();
  switch (kind_) {
    case Kind::snapshots:
      for (int i = 0; i < kNumSnapshots; ++i) {
        const auto& name = services_.chain.state().snapshotNames[static_cast<size_t>(i)];
        const auto letter = juce::String::charToString(static_cast<juce::juce_wchar>('A' + i));
        candidates_.push_back({juce::String(i), name.isEmpty() ? letter : letter + "  " + name, true});
      }
      break;
    case Kind::presets:
      candidates_.push_back({kNow, "As it is now", true});
      for (const auto& p : services_.presets.presets()) candidates_.push_back({p.id, p.name, false});
      break;
    case Kind::takes:
      if (const auto data = services_.studio.data())
        for (const auto& track : data->tracks)
          for (const auto& clip : track.clips)
            for (const auto& take : clip.takes)
              if (!take.wet.file.isEmpty()) candidates_.push_back({take.id, take.name.isEmpty() ? track.name : track.name + ", " + take.name, false});
      std::reverse(candidates_.begin(), candidates_.end());  // the newest first
      for (size_t i = 0; i < std::min<size_t>(2, candidates_.size()); ++i) candidates_[i].on = true;
      break;
  }
  if (was.empty()) return;
  for (auto& c : candidates_)
    for (const auto& w : was)
      if (w.id == c.id) c.on = w.on;
}

int BlindTest::chosen() const {
  return static_cast<int>(std::count_if(candidates_.begin(), candidates_.end(), [](const auto& c) { return c.on; }));
}

void BlindTest::choose(size_t i, bool on) {
  if (stage_ != Stage::choosing || i >= candidates_.size()) return;
  problem_.clear();
  if (on && !candidates_[i].on && chosen() >= kMost) problem_ = "Eight is the most ears can keep apart.";
  else candidates_[i].on = on;
  changed();
}

void BlindTest::setPhrase(Phrase phrase) {
  phrase_ = std::move(phrase);
  problem_.clear();
  if (stage_ != Stage::choosing) stop();
  changed();
}

void BlindTest::takeFrom(const DryTake& take) {
  auto* session = services_.studio.workstation().session();
  if (session == nullptr || stage_ == Stage::preparing) return;
  work_.run([this, take, folder = session->folder().getChildFile("Audio"), rate = session->data()->sampleRate](Background::Job&) -> Background::Finish {
    juce::String why;
    auto read = readTake(take, folder, rate, why);
    return [this, read, why] {
      if (!read.empty()) return setPhrase(read);
      problem_ = why;
      changed();
    };
  });
}

bool BlindTest::canStart() const { return stage_ == Stage::choosing && chosen() >= resoniq::BlindAudition::kLeast && (!needsPhrase() || !phrase_.empty()); }

// --- Making the sounds -------------------------------------------------------

void BlindTest::start() {
  if (!canStart()) return;
  problem_.clear();
  same_.clear();
  leftOut_.clear();
  struct Job {
    size_t candidate;
    juce::String name;
    juce::var rig;
    std::shared_ptr<resoniq::RigRenderer> engine;
    resoniq::Take take;
  };
  std::vector<Job> jobs;
  const auto data = services_.studio.data();
  for (size_t i = 0; i < candidates_.size(); ++i) {
    const auto& c = candidates_[i];
    if (!c.on) continue;
    Job job{i, c.name, {}, nullptr, {}};
    if (kind_ == Kind::takes) {
      for (const auto& track : data->tracks)
        for (const auto& clip : track.clips)
          for (const auto& take : clip.takes)
            if (take.id == c.id) job.take = take;
    } else {
      juce::String error;
      job.rig = kind_ == Kind::snapshots ? services_.backend.captureSnapshotRig(c.id.getIntValue(), error)
              : c.id == kNow             ? services_.backend.captureRig(error)
                                         : services_.backend.capturePresetRig(c.id, error);
      if (job.rig.isVoid()) {
        problem_ = c.name + ": " + (error.isEmpty() ? juce::String("could not be read.") : error);
        return changed();
      }
      job.engine = services_.backend.makeRigRenderer();
    }
    jobs.push_back(std::move(job));
  }
  const double heard = services_.studio.workstation().sampleRate();
  auto* session = services_.studio.workstation().session();
  const auto folder = session != nullptr ? session->folder().getChildFile("Audio") : juce::File();
  stage_ = Stage::preparing;
  work_.run([this, jobs = std::move(jobs), phrase = phrase_, folder, sessionRate = data != nullptr ? data->sampleRate : heard, heard](Background::Job& job) mutable -> Background::Finish {
    std::vector<Rendered> made;
    const auto fail = [this, heard](const juce::String& why) -> Background::Finish { return [this, heard, why] { ready({}, heard, why); }; };
    std::int64_t shortest = std::numeric_limits<std::int64_t>::max();
    for (const auto& j : jobs)
      if (j.engine == nullptr) shortest = std::min(shortest, j.take.length);
    for (size_t i = 0; i < jobs.size(); ++i) {
      auto& j = jobs[i];
      const auto share = [&](double done) {
        job.progress = static_cast<float>((static_cast<double>(i) + done) / static_cast<double>(jobs.size()));
        return !job.stop.load();
      };
      juce::String why;
      Audio audio;
      double rate = phrase.sampleRate;
      if (j.engine != nullptr) {
        audio = playThrough(job, *j.engine, j.rig, phrase, [&](double done) { return share(0.9 * done); }, why);
        j.engine = nullptr;
      } else {
        rate = sessionRate;
        const auto n = static_cast<int>(std::min<std::int64_t>(shortest, static_cast<std::int64_t>(Phrase::kMostSeconds * rate)));
        auto read = std::make_shared<juce::AudioBuffer<float>>(2, std::max(1, n));
        resoniq::rec::AudioFiles files(folder, rate);
        files.read(j.take.wet.file, j.take.wet.start, read->getNumSamples(), read->getWritePointer(0), read->getWritePointer(1));
        why = files.problems().joinIntoString(" ");
        if (why.isEmpty()) audio = read;
      }
      if (job.stop) return {};
      if (audio == nullptr) return fail(j.name + ": " + why);
      const auto measured = resoniq::BlindAudition::measure(juce::String(j.candidate), *audio, rate);
      if (!measured) return fail(j.name + " is silent, so there is nothing to compare.");
      made.push_back({j.candidate, atRate(*audio, rate, heard), *measured});
      share(1.0);
    }
    return [this, heard, made = std::move(made)]() mutable { ready(std::move(made), heard, {}); };
  });
  changed();
}

void BlindTest::ready(std::vector<Rendered> made, double rate, juce::String why) {
  stage_ = Stage::choosing;
  problem_ = why;
  rate_ = rate;
  voices_.clear();
  gains_.clear();
  float quietest = made.empty() ? 0.0f : made.front().measured.lufs;
  for (const auto& m : made) quietest = std::min(quietest, m.measured.lufs);
  // Two that are the same sound would only split the votes.
  for (auto& m : made) {
    const float gain = juce::Decibels::decibelsToGain(quietest - m.measured.lufs);
    const auto twin = std::find_if(voices_.begin(), voices_.end(), [&](const Rendered& v) {
      return alike(*v.audio, juce::Decibels::decibelsToGain(quietest - v.measured.lufs), *m.audio, gain);
    });
    if (twin == voices_.end()) {
      voices_.push_back(std::move(m));
      continue;
    }
    same_.add(candidates_[m.candidate].name + " is the same sound as " + candidates_[twin->candidate].name);
    leftOut_.push_back(m.candidate);
  }
  if (why.isEmpty() && voices_.size() < 2) problem_ = "They all make the same sound, so there is nothing to choose.";
  if (problem_.isEmpty()) {
    std::vector<resoniq::BlindAudition::Candidate> list;
    for (const auto& v : voices_) {
      list.push_back(v.measured);
      gains_.push_back(quietest - v.measured.lufs);
    }
    const auto began = blind_.startPreference(std::move(list), static_cast<std::uint64_t>(juce::Random::getSystemRandom().nextInt64()));
    if (began.failed()) problem_ = began.getErrorMessage() + ".";
  }
  if (problem_.isEmpty()) {
    stage_ = Stage::listening;
    if (onChange_) {
      sendVoices();
      setPlaying(true);
    }
  } else {
    voices_.clear();
  }
  changed();
}

void BlindTest::stop() {
  work_.cancel();
  setPlaying(false);
  blind_ = {};
  voices_.clear();
  scores_.clear();
  same_.clear();
  leftOut_.clear();
  shown_ = 0;
  stage_ = Stage::choosing;
  list();
  changed();
}

// --- Listening ---------------------------------------------------------------

void BlindTest::sendVoices() {
  std::vector<resoniq::AuditionPlayer::Voice> list;
  for (size_t i = 0; i < voices_.size(); ++i) list.push_back({voices_[i].audio, juce::Decibels::decibelsToGain(gains_[i])});
  services_.studio.workstation().comparison.setVoices(std::move(list));
  hear();
}

void BlindTest::hear() {
  int voice = blind_.playing();
  if (stage_ == Stage::revealed)
    for (size_t i = 0; i < voices_.size(); ++i)
      if (voices_[i].candidate == scores_[static_cast<size_t>(shown_)].candidate) voice = static_cast<int>(i);
  services_.studio.workstation().comparison.select(voice);
}

int BlindTest::slots() const { return stage_ == Stage::revealed ? static_cast<int>(scores_.size()) : stage_ == Stage::listening ? blind_.slots() : 0; }
int BlindTest::selected() const { return stage_ == Stage::revealed ? shown_ : blind_.selected(); }

void BlindTest::select(int slot) {
  if (slot < 0 || slot >= slots()) return;
  if (stage_ == Stage::revealed) shown_ = slot;
  else blind_.select(slot);
  hear();
  setPlaying(true);
  changed();
}

bool BlindTest::isPlaying() const { return playing_ && services_.studio.workstation().comparison.isPlaying(); }

void BlindTest::setPlaying(bool on) {
  if (on == playing_ || (on && voices_.empty())) return;
  playing_ = on;
  services_.studio.workstation().comparison.setPlaying(on);
  changed();
}

double BlindTest::playedTo() const { return services_.studio.workstation().comparison.progress(); }

void BlindTest::vote() {
  if (stage_ != Stage::listening) return;
  blind_.vote();
  hear();
  changed();
}

void BlindTest::reveal() {
  const auto results = blind_.reveal();
  if (!results) return;
  scores_.clear();
  float quietest = 0.0f;
  for (const auto& s : results->scores) quietest = std::max(quietest, s.gainDb);
  for (const auto& s : results->scores) {
    const auto candidate = static_cast<size_t>(s.id.getIntValue());
    scores_.push_back({candidate, candidates_[candidate].name, s.votes, quietest - s.gainDb});
  }
  stage_ = Stage::revealed;
  shown_ = 0;
  hear();
  changed();
}

void BlindTest::use() {
  if (!canUse()) return;
  const auto& id = candidates_[scores_[static_cast<size_t>(shown_)].candidate].id;
  setPlaying(false);
  if (kind_ == Kind::snapshots) services_.chain.selectSnapshot(id.getIntValue());
  else if (id != kNow) services_.presets.load(id);
  changed();
}

}  // namespace t3k::ui
