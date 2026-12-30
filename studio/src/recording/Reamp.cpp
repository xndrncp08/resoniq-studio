#include "studio/recording/Reamp.h"

#include <atomic>
#include <mutex>
#include <thread>

#include "studio/recording/ClipLayer.h"
#include "studio/recording/IntegratedLoudness.h"
#include "studio/recording/SafeFile.h"
#include "studio/recording/WavFile.h"

namespace resoniq {

namespace {

constexpr int kBlock = 512;

// Gives n samples of the dry signal from `at` on. Asked in order, from a
// little before 0 up to the length.
using Dry = std::function<void(std::int64_t at, float* left, float* right, int n)>;

juce::File newFile(const juce::File& folder, const juce::String& name, const char* suffix) {
  const auto stamp = juce::Time::getCurrentTime().formatted(" %Y%m%d-%H%M%S");
  return folder.getNonexistentChildFile(rec::fileNameFrom(name, "Reamp") + stamp + suffix, ".wav");
}

// Runs the rig over a dry signal and writes it from the first sample to the
// end of the tail. The rig hears `warmUp` samples of what came before, so amp
// and echoes are already in motion where the recording begins.
void renderInto(rec::WavWriter& out, const Dry& dry, std::int64_t length, int warmUp, double rate, const NamedRig& rig,
                RigRenderer& renderer, const Progress& progress, Reamped& done) {
  const auto fail = [&](const juce::String& why) { done.result = juce::Result::fail(why); };
  juce::String error;
  if (!renderer.prepare(rig.rig, rate, kBlock, error))
    return fail(rig.name + " could not be loaded" + (error.isEmpty() ? juce::String(".") : ": " + error));
  const auto latency = std::max(0, renderer.latencySamples());
  const auto tail = static_cast<std::int64_t>(std::clamp(renderer.tailSeconds(), 0.0, 20.0) * rate);
  const auto last = length + tail + latency;
  rec::IntegratedLoudness loudness(rate);
  juce::AudioBuffer<float> block(2, kBlock);
  std::vector<float> interleaved(2 * kBlock);
  float peak = 0.0f;
  for (std::int64_t at = -warmUp; at < last; at += kBlock) {
    auto *l = block.getWritePointer(0), *r = block.getWritePointer(1);
    block.clear();
    if (const auto n = std::min<std::int64_t>(kBlock, length - at); n > 0) dry(at, l, r, static_cast<int>(n));
    renderer.process(block);
    // Sample i of this block belongs at `at + i - latency`.
    const int first = static_cast<int>(std::clamp<std::int64_t>(latency - at, 0, kBlock));
    const int end = static_cast<int>(std::min<std::int64_t>(kBlock, last - at));
    if (end <= first) continue;
    for (int i = first; i < end; ++i) {
      if (!std::isfinite(l[i]) || !std::isfinite(r[i])) return fail(rig.name + " produced a broken signal.");
      peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
      interleaved[static_cast<std::size_t>(2 * (i - first))] = l[i];
      interleaved[static_cast<std::size_t>(2 * (i - first) + 1)] = r[i];
    }
    if (const auto heard = std::min<std::int64_t>(end, length + latency - at) - first; heard > 0)
      loudness.add(l + first, r + first, static_cast<int>(heard));
    if (!out.write(interleaved.data(), end - first)) return fail(out.status().getErrorMessage());
    if (progress && !progress(std::min(1.0, static_cast<double>(at + warmUp + kBlock) / static_cast<double>(last + warmUp))))
      return fail("Cancelled.");
  }
  if (!out.close()) return fail(out.status().getErrorMessage());
  done.take.length = length;
  done.take.tail = tail;
  done.lufs = loudness.lufs();
  done.peakDb = juce::Decibels::gainToDecibels(peak);
}

// The part of the heard take that a reamp of this clip covers, counted from
// the clip's origin.
std::pair<std::int64_t, std::int64_t> stretchOf(const Clip& clip, const Take& take, double rate) {
  const auto extra = static_cast<std::int64_t>(2.0 * rate);
  return {std::max(take.at, clip.offset - extra), std::min(take.at + take.length, clip.offset + clip.length + extra)};
}

void openForTail(SessionData& d, const juce::String& clipId) {
  const auto [track, clip] = findClip(d, clipId);
  if (clip == nullptr || clip->take() == nullptr) return;
  auto end = clip->origin() + clip->take()->at + clip->take()->length + clip->take()->tail;
  for (const auto& other : track->clips)
    if (other.end() > clip->end()) end = std::min(end, std::max(clip->end(), other.position));
  if (end > clip->end()) trimClip(d, clipId, clip->position, end);
}

}  // namespace

Reamped reampClip(const SessionData& d, const juce::File& audioFolder, const juce::String& clipId, const NamedRig& rig,
                  RigRenderer& renderer, const Progress& progress) {
  Reamped done;
  done.name = rig.name;
  const auto* clip = findClip(d, clipId).second;
  const auto* take = clip == nullptr ? nullptr : clip->take();
  if (take == nullptr || take->di.file.isEmpty()) {
    done.result = juce::Result::fail("This clip has no dry recording.");
    return done;
  }
  const auto [from, to] = stretchOf(*clip, *take, d.sampleRate);
  if (to <= from) {
    done.result = juce::Result::fail("The take that is heard has no audio in this clip.");
    return done;
  }
  const auto start = take->di.start + from - take->at;  // in the dry file
  const int warmUp = static_cast<int>(std::min<std::int64_t>(start, juce::roundToInt(d.sampleRate)));
  rec::AudioFiles files(audioFolder, d.sampleRate);
  rec::WavWriter out;
  const auto file = newFile(audioFolder, rig.name, "");
  done.result = out.open(file, d.sampleRate, 2);
  if (done.result.failed()) return done;
  renderInto(out, [&](std::int64_t at, float* l, float* r, int n) { files.read(take->di.file, start + at, n, l, r); },
             to - from, warmUp, d.sampleRate, rig, renderer, progress, done);
  if (done.result.wasOk() && !files.problems().isEmpty()) done.result = juce::Result::fail(files.problems().joinIntoString(" "));
  if (done.result.failed()) {
    out.close();
    file.deleteFile();
    return done;
  }
  done.take.id = newId();
  done.take.name = rig.name;
  done.take.rig = rig.rig;
  done.take.at = from;
  done.take.di = {take->di.file, start};
  done.take.wet = {file.getFileName(), 0};
  done.take.lostSamples = take->lostSamples;
  return done;
}

Reamped reampRange(const SessionData& d, const juce::File& audioFolder, const juce::String& trackId, std::int64_t start,
                   std::int64_t end, const NamedRig& rig, RigRenderer& renderer, const Progress& progress) {
  Reamped done;
  done.name = rig.name;
  const auto* track = findTrack(d, trackId);
  const auto layer = track == nullptr ? rec::ClipLayer() : rec::ClipLayer::of(*track, true, d.sampleRate);
  if (start < 0 || std::none_of(layer.parts.begin(), layer.parts.end(), [&](const auto& p) { return p.start < end && p.end > start; })) {
    done.result = juce::Result::fail("There is no dry recording in this range.");
    return done;
  }
  const int warmUp = static_cast<int>(std::min<std::int64_t>(start, juce::roundToInt(d.sampleRate)));
  rec::AudioFiles files(audioFolder, d.sampleRate);
  rec::LayerPath path(start - warmUp, 0, 0);
  rec::WavWriter wet, di;
  const auto wetFile = newFile(audioFolder, rig.name, ""), diFile = newFile(audioFolder, rig.name, " DI");
  done.result = wet.open(wetFile, d.sampleRate, 2);
  if (done.result.wasOk()) done.result = di.open(diFile, d.sampleRate, 2);
  std::vector<float> interleaved(2 * kBlock);
  if (done.result.wasOk())
    renderInto(wet, [&](std::int64_t at, float* l, float* r, int n) {
      path.render(layer, files, l, r, n);
      const int first = static_cast<int>(std::clamp<std::int64_t>(-at, 0, n));
      for (int i = first; i < n; ++i) {
        interleaved[static_cast<std::size_t>(2 * (i - first))] = l[i];
        interleaved[static_cast<std::size_t>(2 * (i - first) + 1)] = r[i];
      }
      if (n > first) di.write(interleaved.data(), n - first);
    }, end - start, warmUp, d.sampleRate, rig, renderer, progress, done);
  if (done.result.wasOk() && !di.close()) done.result = di.status();
  if (done.result.wasOk() && !files.problems().isEmpty()) done.result = juce::Result::fail(files.problems().joinIntoString(" "));
  if (done.result.failed()) {
    for (auto* f : {&wet, &di})
      if (f->path() != juce::File()) {
        f->close();
        f->path().deleteFile();
      }
    return done;
  }
  done.take.id = newId();
  done.take.name = rig.name;
  done.take.rig = rig.rig;
  done.take.di = {diFile.getFileName(), 0};
  done.take.wet = {wetFile.getFileName(), 0};
  return done;
}

std::vector<Reamped> reampRoom(const SessionData& d, const juce::File& audioFolder, const juce::String& clipId,
                               const std::vector<NamedRig>& rigs, const std::function<std::unique_ptr<RigRenderer>()>& makeRenderer,
                               int workers, const Progress& progress) {
  std::vector<Reamped> results(rigs.size());
  std::vector<double> fractions(rigs.size(), 0.0);
  std::atomic<std::size_t> nextRig{0};
  std::atomic<bool> cancelled{false};
  std::mutex progressLock;
  const auto work = [&](RigRenderer& renderer) {
    for (std::size_t i; (i = nextRig++) < rigs.size();)
      results[i] = reampClip(d, audioFolder, clipId, rigs[i], renderer, [&, i](double fraction) {
        const std::lock_guard lock(progressLock);
        fractions[i] = fraction;
        double total = 0.0;
        for (const double f : fractions) total += f;
        if (progress && !progress(total / static_cast<double>(rigs.size()))) cancelled = true;
        return !cancelled;
      });
  };
  std::vector<std::unique_ptr<RigRenderer>> renderers;
  for (int i = 0; i < std::clamp(workers, 1, static_cast<int>(std::max<std::size_t>(1, rigs.size()))); ++i)
    if (auto r = makeRenderer()) renderers.push_back(std::move(r));
  if (renderers.empty()) {
    for (std::size_t i = 0; i < rigs.size(); ++i) {
      results[i].name = rigs[i].name;
      results[i].result = juce::Result::fail("The tone engine could not be started.");
    }
    return results;
  }
  std::vector<std::thread> threads;
  for (const auto& r : renderers) threads.emplace_back([&work, renderer = r.get()] { work(*renderer); });
  for (auto& t : threads) t.join();
  if (cancelled) {  // the ones that had finished as well
    for (auto& r : results) {
      if (r.result.wasOk() && r.take.wet.file.isNotEmpty()) audioFolder.getChildFile(r.take.wet.file).deleteFile();
      r.result = juce::Result::fail("Cancelled.");
    }
    return results;
  }

  matchLoudness(d, audioFolder, clipId, results);
  return results;
}

std::optional<double> matchLoudness(const SessionData& d, const juce::File& audioFolder, const juce::String& clipId,
                                    std::vector<Reamped>& results) {
  std::optional<double> heard;
  if (const auto* clip = findClip(d, clipId).second; clip != nullptr && clip->take() != nullptr && clip->take()->wet.file.isNotEmpty()) {
    const auto& take = *clip->take();
    rec::AudioFiles files(audioFolder, d.sampleRate);
    rec::IntegratedLoudness loudness(d.sampleRate);
    std::vector<float> l(kBlock), r(kBlock);
    const auto [from, to] = stretchOf(*clip, take, d.sampleRate);
    for (auto at = from; at < to; at += kBlock) {
      const int n = static_cast<int>(std::min<std::int64_t>(kBlock, to - at));
      files.read(take.wet.file, take.wet.start + at - take.at, n, l.data(), r.data());
      loudness.add(l.data(), r.data(), n);
    }
    if (const auto lufs = loudness.lufs()) heard = *lufs + take.gainDb;
  }
  auto target = heard;
  for (const auto& r : results) {
    if (r.result.failed() || !r.lufs) continue;
    const double most = *r.lufs - 1.0 - static_cast<double>(r.peakDb);
    target = target ? std::min(*target, most) : most;
  }
  for (auto& r : results)
    if (r.result.wasOk() && r.lufs && target) r.take.gainDb = *target - *r.lufs;
  return heard;
}

bool addReamped(SessionData& d, const juce::String& clipId, const Reamped& reamped, bool choose) {
  const auto* clip = findClip(d, clipId).second;
  if (reamped.result.failed() || clip == nullptr) return false;
  const auto* heard = clip->take();
  const bool toTheEnd = heard != nullptr && clip->end() >= clip->origin() + heard->at + heard->length;
  if (!addTake(d, clipId, reamped.take, choose)) return false;
  if (choose && toTheEnd) openForTail(d, clipId);
  return true;
}

juce::String placeReamped(SessionData& d, const juce::String& trackId, std::int64_t start, const Reamped& reamped) {
  if (reamped.result.failed()) return {};
  const auto id = placeTakes(d, trackId, start, start + reamped.take.length, {reamped.take}, juce::roundToInt(d.sampleRate * 0.005));
  if (id.isNotEmpty()) openForTail(d, id);
  return id;
}

}  // namespace resoniq
