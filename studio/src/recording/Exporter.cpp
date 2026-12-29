#include "studio/recording/Exporter.h"

#include "OfflineMix.h"
#include "studio/recording/Resampler.h"
#include "studio/recording/SafeFile.h"

namespace resoniq {

namespace {

struct Job {
  juce::File file;
  juce::String name;
  int track{-1};  // -1: the whole mix
};

std::unique_ptr<juce::AudioFormat> formatFor(ExportSettings::Type type) {
  if (type == ExportSettings::Type::aiff) return std::make_unique<juce::AiffAudioFormat>();
  if (type == ExportSettings::Type::flac) return std::make_unique<juce::FlacAudioFormat>();
  return std::make_unique<juce::WavAudioFormat>();
}
const char* extensionFor(ExportSettings::Type type) {
  return type == ExportSettings::Type::aiff ? ".aiff" : type == ExportSettings::Type::flac ? ".flac" : ".wav";
}

// Hands the finished mix over in blocks of two channels, at the export's rate.
// False if the sink gave up.
bool render(const SessionData& d, const juce::File& audioFolder, int track, const ExportSettings& s, std::int64_t end,
            double rate, juce::StringArray& problems, const std::function<bool(const float* const*, int)>& sink) {
  rec::OfflineMix mix(d, audioFolder, s.start, track);
  const bool convert = !juce::approximatelyEqual(rate, d.sampleRate);
  rec::Resampler resampler(d.sampleRate, rate, 2);
  juce::AudioBuffer<float> block(2, rec::OfflineMix::kMaxBlock);
  std::vector<std::vector<float>> converted(2);
  const auto pass = [&] {
    const float* const channels[2] = {converted[0].data(), converted[1].data()};
    const bool good = converted[0].empty() || sink(channels, static_cast<int>(converted[0].size()));
    for (auto& c : converted) c.clear();
    return good;
  };
  bool good = true;
  for (auto at = s.start; good && at < end;) {
    const int n = static_cast<int>(std::min<std::int64_t>(block.getNumSamples(), end - at));
    mix.render(block.getWritePointer(0), block.getWritePointer(1), n);
    if (convert) {
      resampler.process(block.getArrayOfReadPointers(), n, converted);
      good = pass();
    } else {
      good = sink(block.getArrayOfReadPointers(), n);
    }
    at += n;
  }
  if (good && convert) {
    resampler.finish(converted);
    good = pass();
  }
  for (const auto& p : mix.problems()) problems.addIfNotAlreadyThere(p);
  return good;
}

// Turns floats into whole steps of the file's bit depth.
class Quantiser {
public:
  Quantiser(int bits, bool useDither) : shift(32 - bits), dither(useDither), steps(std::ldexp(1.0, bits - 1)) {}
  void convert(const float* in, int* out, int n, double gain) {
    for (int i = 0; i < n; ++i) {
      double v = in[i] * gain * steps;
      if (dither) v += random.nextDouble() - random.nextDouble();
      v = std::clamp(std::isfinite(v) ? std::floor(v + 0.5) : 0.0, -steps, steps - 1.0);
      out[i] = static_cast<int>(static_cast<std::uint32_t>(static_cast<int>(v)) << shift);
    }
  }

private:
  int shift;
  bool dither;
  double steps;
  juce::Random random{1};  // the same export twice gives the same file
};

juce::Result writeFile(const Job& job, const ExportSettings& s, double rate, std::int64_t frames, double gain,
                       const std::function<bool(const std::function<bool(const float* const*, int)>&)>& produce, float& peak) {
  const auto failed = [&](const juce::String& why) {
    return juce::Result::fail("Could not export " + job.file.getFileName() + ": " + why);
  };
  const juce::TemporaryFile temporary(job.file, juce::TemporaryFile::useHiddenFile);
  const auto format = formatFor(s.type);
  bool complete = false;
  {
    auto file = std::make_unique<juce::FileOutputStream>(temporary.getFile(), 1 << 18);
    if (file->failedToOpen()) return failed(file->getStatus().getErrorMessage());
    auto* const raw = file.get();
    std::unique_ptr<juce::OutputStream> stream(std::move(file));
    using SampleFormat = juce::AudioFormatWriterOptions::SampleFormat;
    const auto writer = format->createWriterFor(
        stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(s.bits).withSampleFormat(
                    s.bits == 32 ? SampleFormat::floatingPoint : SampleFormat::integral));
    if (writer == nullptr) return failed("this format cannot be written at " + juce::String(rate) + " Hz.");
    Quantiser quantiser(s.bits, s.dither);
    std::vector<int> steps[2];
    std::vector<float> scaled[2];
    bool wrote = true;
    complete = produce([&](const float* const* in, int n) {
      const auto size = static_cast<std::size_t>(n);
      const int* ints[2];
      const float* floats[2];
      for (int c = 0; c < 2; ++c) {
        scaled[c].assign(in[c], in[c] + n);
        juce::FloatVectorOperations::multiply(scaled[c].data(), static_cast<float>(gain), n);
        const auto range = juce::FloatVectorOperations::findMinAndMax(scaled[c].data(), n);
        peak = std::max({peak, -range.getStart(), range.getEnd()});
        steps[c].resize(size);
        if (s.bits < 32) quantiser.convert(in[c], steps[c].data(), n, gain);
        ints[c] = steps[c].data();
        floats[c] = scaled[c].data();
      }
      wrote = s.bits < 32 ? writer->write(ints, n) : writer->writeFromFloatArrays(floats, 2, n);
      wrote = wrote && raw->getStatus().wasOk();
      return wrote;
    });
    if (!wrote) return failed(raw->getStatus().failed() ? raw->getStatus().getErrorMessage() : juce::String("the disk is full."));
  }
  if (!complete) return juce::Result::fail("Cancelled.");
  // The writers do not report every failure, so ask the file itself.
  const std::unique_ptr<juce::AudioFormatReader> check(format->createReaderFor(temporary.getFile().createInputStream().release(), true));
  if (check == nullptr || check->lengthInSamples != frames) return failed("the file is incomplete. The disk may be full.");
  if (!temporary.overwriteTargetFileWithTemporary()) return failed("the folder cannot be written to.");
  return juce::Result::ok();
}

juce::Result runJobs(const std::vector<Job>& jobs, const SessionData& d, const juce::File& audioFolder,
                     const ExportSettings& s, ExportReport& report, const Progress& progress) {
  report = {};
  const auto end = s.end < 0 ? d.end() : s.end;
  if (jobs.empty() || s.start < 0 || end <= s.start) return juce::Result::fail("There is nothing to export.");
  if (s.bits != 16 && s.bits != 24 && !(s.bits == 32 && s.type == ExportSettings::Type::wav))
    return juce::Result::fail("This format holds 16 or 24 bits. Choose WAV for 32-bit float.");
  const double rate = s.sampleRate > 0 ? s.sampleRate : d.sampleRate;
  const auto frames = juce::approximatelyEqual(rate, d.sampleRate) ? end - s.start : rec::Resampler::lengthAfter(end - s.start, d.sampleRate, rate);
  const double total = static_cast<double>(frames) * static_cast<double>(jobs.size()) * (s.normalise ? 2 : 1);
  double done = 0.0;
  const auto advance = [&](int n) {
    done += n;
    return !progress || progress(std::min(1.0, done / total));
  };
  double gain = 1.0;
  if (s.normalise) {
    float peak = 0.0f;
    for (const auto& job : jobs) {
      const bool complete = render(d, audioFolder, job.track, s, end, rate, report.problems, [&](const float* const* in, int n) {
        for (int c = 0; c < 2; ++c) {
          const auto range = juce::FloatVectorOperations::findMinAndMax(in[c], n);
          peak = std::max({peak, -range.getStart(), range.getEnd()});
        }
        return advance(n);
      });
      if (!complete) {
        report.cancelled = true;
        return juce::Result::fail("Cancelled.");
      }
    }
    if (peak > 0.0f) gain = juce::Decibels::decibelsToGain(s.peakDb) / static_cast<double>(peak);
  }
  for (const auto& job : jobs) {
    float peak = 0.0f;
    const auto produce = [&](const std::function<bool(const float* const*, int)>& write) {
      return render(d, audioFolder, job.track, s, end, rate, report.problems, [&](const float* const* in, int n) {
        if (!write(in, n)) return false;
        report.cancelled = !advance(n);
        return !report.cancelled;
      });
    };
    if (const auto r = writeFile(job, s, rate, frames, gain, produce, peak); r.failed()) {
      for (const auto& f : report.files) f.file.deleteFile();  // the stems before this one
      report.files.clear();
      return r;
    }
    report.files.push_back({job.file, job.name, juce::Decibels::gainToDecibels(peak)});
  }
  return juce::Result::ok();
}

}  // namespace

juce::Result exportMix(const SessionData& d, const juce::File& audioFolder, const ExportSettings& s, const juce::File& target,
                       ExportReport& report, const Progress& progress) {
  return runJobs({{target, "Mix", -1}}, d, audioFolder, s, report, progress);
}

juce::Result exportStems(const SessionData& d, const juce::File& audioFolder, const ExportSettings& s, const juce::File& folder,
                         ExportReport& report, const Progress& progress) {
  if (const auto made = folder.createDirectory(); made.failed()) return made;
  const rec::MixPlan plan(d);
  std::vector<Job> jobs;
  juce::StringArray names;
  for (std::size_t i = 0; i < d.tracks.size(); ++i) {
    const auto& t = d.tracks[i];
    if (t.kind == TrackKind::bus || t.clips.empty() || !plan.strips[i].gain.audible) continue;
    auto name = rec::fileNameFrom(t.name, "Track");
    for (int n = 2; names.contains(name, true); ++n) name = rec::fileNameFrom(t.name, "Track") + " " + juce::String(n);
    names.add(name);
    jobs.push_back({folder.getNonexistentChildFile(name, extensionFor(s.type)), t.name, static_cast<int>(i)});
  }
  return runJobs(jobs, d, audioFolder, s, report, progress);
}

}  // namespace resoniq
