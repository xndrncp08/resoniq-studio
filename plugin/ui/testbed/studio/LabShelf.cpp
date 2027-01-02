#include "LabShelf.h"

#include <juce_core/juce_core.h>

namespace t3k::ui::testbed {

namespace {

struct Made {
  const char *title, *capture, *gear, *place;
  float drive, lowHz, highHz, mids;  // mids: how much is added around 800 Hz
};
constexpr Made kMade[] = {
    {"Small combo", "Clean", "amp", "Sunday Clean", 0.6f, 90, 5200, 0.1f},
    {"Small combo", "On the edge", "amp", "Edge of Breakup", 3.0f, 100, 5000, 0.3f},
    {"Small combo", "Flat out", "amp", "Late Show", 9.0f, 120, 4800, 0.6f},
    {"Twin combo", "Bright", "amp", "Surf", 0.8f, 70, 8200, -0.2f},
    {"Studio amp", "Rhythm", "amp", "Tight Rhythm", 14.0f, 160, 5600, 0.5f},
    {"Studio amp", "Lead", "amp", "Tight Rhythm", 30.0f, 170, 5200, 0.8f},
    {"Hundred watt stack", "", "amp", "Arena", 11.0f, 110, 6400, 0.4f},
    {"Bass head", "", "amp", "Low End", 2.0f, 35, 3000, 0.0f},
    {"Modern lead head", "", "amp", "Drop Tune", 45.0f, 190, 6000, -0.3f},
    {"Boost", "", "pedal", "Arena", 1.6f, 220, 7600, 0.5f},
    {"Fuzz", "", "pedal", "Late Show", 60.0f, 60, 3600, -0.4f},
    {"4 x 12, close", "", "cab", "Arena", 0, 75, 5000, 0.3f},
    {"4 x 12, off centre", "", "cab", "Arena", 0, 80, 3800, 0.3f},
    {"2 x 12 open back", "", "cab", "Surf", 0, 95, 6200, 0.0f},
    {"1 x 12", "", "cab", "Sunday Clean", 0, 115, 5400, 0.4f},
    {"1 x 10", "", "cab", "Late Show", 0, 140, 6000, 0.6f},
    {"Ribbon, far", "", "cab", "Low End", 0, 60, 3000, 0.1f},
    {"8 x 10", "", "cab", "Low End", 0, 45, 4200, 0.0f},
};

class Shelf : public ToneShelf {
public:
  Shelf(std::function<juce::var()> rig, std::shared_ptr<const ShelfOptions> options) : now_(std::move(rig)), options_(std::move(options)) {}

  void look() override {
    rig_.clear();
    const auto chain = now_();
    int n = 0;
    for (const char* lane : {"chainHead", "chain", "chainRight", "chainTail"})
      if (const auto* blocks = chain[lane].getArray())
        for (const auto& b : *blocks) {
          const auto format = b["tone"]["format"].toString();
          if (format != "nam" && format != "ir") continue;
          Held held;
          held.modelId = b["activeModelId"];
          held.id = "rig-" + juce::String(held.modelId);
          held.cabinet = format == "ir";
          held.title = b["tone"]["title"].toString();
          held.gear = b["tone"]["gear"].toString();
          // Each one a little different from the last.
          const float s = static_cast<float>((n++ * 7 + 3) % 10) / 10.0f;
          rig_.push_back({held, held.cabinet ? Made{"", "", "", "", 0, 80 + 30 * s, 4400 + 900 * s, 0.2f} : Made{"", "", "", "", 2 + 10 * s, 90 + 50 * s, 5000 + 1200 * s, 0.4f}});
        }
  }

  std::vector<Held> list(const juce::StringArray& folders, const std::atomic<bool>&) override {
    all_ = rig_;
    int id = 1;
    if (!options_->empty)
      for (const auto& m : kMade) {
        Held held;
        held.modelId = 90000 + id;
        held.id = "made-" + juce::String(id++);
        held.cabinet = juce::String(m.gear) == "cab";
        held.title = m.title;
        held.capture = m.capture;
        held.gear = m.gear;
        held.place = m.place;
        all_.push_back({held, m});
      }
    for (const auto& f : folders)
      for (const auto& file : juce::File(f).findChildFiles(juce::File::findFiles, true, "*.wav")) {
        Held held;
        held.id = "file-" + file.getFileName();
        held.modelId = file.getFileName().hashCode() & 0xffff;
        held.cabinet = true;
        held.title = file.getFileNameWithoutExtension();
        held.place = juce::File(f).getFileName();
        held.file = file;
        all_.push_back({held, Made{"", "", "", "", 0, 100, 4500, 0.2f}});
      }
    std::vector<Held> out;
    for (const auto& [held, made] : all_) out.push_back(held);
    return out;
  }

  Contents open(const Held& held) override {
    if (held.file != juce::File() && !held.file.existsAsFile()) return {};
    auto model = std::make_unique<juce::DynamicObject>(), tone = std::make_unique<juce::DynamicObject>();
    model->setProperty("id", held.modelId);
    model->setProperty("name", held.capture);
    tone->setProperty("id", held.modelId);
    tone->setProperty("title", held.title);
    tone->setProperty("gear", held.gear);
    tone->setProperty("format", held.cabinet ? "ir" : "nam");
    tone->setProperty("models", juce::Array<juce::var>{juce::var(model.release())});
    return {juce::JSON::toString(juce::var(tone.release())), {1}};
  }

  resoniq::CaptureFeatures measure(const Held& held, const Contents&, const std::atomic<bool>& stop) override {
    const auto start = juce::Time::getMillisecondCounter();
    while (juce::Time::getMillisecondCounter() - start < static_cast<juce::uint32>(options_->pauseMs.load()) && !stop)
      juce::Thread::sleep(5);
    if (stop) return {};
    Made made{};
    for (const auto& [h, m] : all_)
      if (h.id == held.id) made = m;
    constexpr double kRate = 48000.0;
    float low = 0, high = 0, high2 = 0, band = 0, band2 = 0;
    const auto amount = [](float hz) { return 1.0f - std::exp(-juce::MathConstants<float>::twoPi * hz / static_cast<float>(kRate)); };
    const float a = amount(made.lowHz), b = amount(made.highHz), c = amount(600.0f), d = amount(1100.0f);
    const auto run = [&](float* x, int n) {
      for (int i = 0; i < n; ++i) {
        low += a * (x[i] - low);
        float v = x[i] - low;
        if (made.drive > 0) v = std::tanh(v * made.drive + 0.12f) - std::tanh(0.12f);
        band += c * (v - band);
        band2 += d * (v - band2);
        v += 3.0f * made.mids * (band2 - band);
        high += b * (v - high);
        high2 += b * (high - high2);
        x[i] = high2;
      }
    };
    if (!held.cabinet) return resoniq::measureCapture(run, kRate);
    std::vector<float> impulse(4096, 0.0f);
    impulse[8] = 1.0f;
    run(impulse.data(), static_cast<int>(impulse.size()));
    return resoniq::measureIr(impulse.data(), static_cast<int>(impulse.size()), kRate);
  }

private:
  const std::function<juce::var()> now_;
  const std::shared_ptr<const ShelfOptions> options_;
  std::vector<std::pair<Held, Made>> rig_, all_;
};

}  // namespace

std::unique_ptr<ToneShelf> makeLabShelf(std::function<juce::var()> rig, std::shared_ptr<const ShelfOptions> options) {
  return std::make_unique<Shelf>(std::move(rig), std::move(options));
}

}  // namespace t3k::ui::testbed
