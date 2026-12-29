// RigBench: how much of the audio callback each kind of rig uses.
//
// Runs fixed rigs from the test assets through the whole processor on a
// realtime-priority thread, paced like a device, and prints JSON to stdout:
// callback times as a share of the buffer's own duration, callbacks over
// budget, reported latency, resident memory and preset switch time.
//
// Paced rather than flat out on purpose: a realtime thread that never sleeps
// is demoted by the scheduler, and back-to-back calls hide the cold caches
// and worker wake-ups a real device sees. There is no device here, so the
// worker pool runs without an audio workgroup.
//
// Uses only processor functions that existed at the upstream baseline
// (413fa8f), so the same file measures before and after. Rigs for later
// features sit behind __has_include.
//
//   RigBench [seconds per measurement, default 0.33]
#include "Processor.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <iostream>
#include <vector>

#if JUCE_MAC
#include <mach/mach.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;

constexpr double kRate = 48000.0;
constexpr int kPasses = 3;
constexpr double kWarmupSeconds = 0.1;

double residentMb() {
#if JUCE_MAC
  mach_task_basic_info info{};
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info),
                &count) == KERN_SUCCESS)
    return static_cast<double>(info.resident_size) / (1024.0 * 1024.0);
#endif
  return 0.0;
}

double msSince(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> properties) {
  juce::DynamicObject::Ptr o = new juce::DynamicObject();
  for (const auto& [name, value] : properties)
    o->setProperty(name, value);
  return juce::var(o.get());
}

// Block trees in saved-state shape with the file's bytes embedded, so loads
// never touch the network or the user's own files.
juce::ValueTree makeBlock(const char* type, int id, const juce::File& file, double slimSize = 0.0) {
  juce::MemoryBlock bytes;
  if (!file.loadFileAsData(bytes)) {
    std::cerr << "missing asset: " << file.getFullPathName() << std::endl;
    std::exit(1);
  }
  juce::ValueTree block("ChainBlock");
  block.setProperty("id", "bench-" + juce::String(id), nullptr);
  block.setProperty("type", type, nullptr);
  block.setProperty("slimSize", slimSize, nullptr);
  block.setProperty("toneId", id, nullptr);
  block.setProperty("toneJson",
                    "{\"id\":" + juce::String(id) + ",\"title\":\"Bench\",\"format\":\"" + type +
                        "\",\"models\":[{\"id\":" + juce::String(id) +
                        ",\"name\":\"m\",\"model_url\":\"https://test.invalid/m\"}]}",
                    nullptr);
  block.setProperty("activeModelId", id, nullptr);
  juce::ValueTree cached("CachedModel");
  cached.setProperty("modelId", id, nullptr);
  cached.setProperty("data", juce::var(bytes), nullptr);
  juce::ValueTree cache("ModelCache");
  cache.appendChild(cached, nullptr);
  block.appendChild(cache, nullptr);
  return block;
}

juce::File asset(const char* name) { return juce::File(T3K_TEST_FILES_DIR).getChildFile(name); }

#if __has_include("CabBlend.h")
// A cabinet with four panned microphones, one kernel for all of them.
juce::ValueTree makeFourMicCab(int id) {
  juce::ValueTree block = makeBlock("ir", id, asset("cab-ir-test.wav"));
  juce::MemoryBlock bytes;
  asset("cab-ir-test-2.wav").loadFileAsData(bytes);
  juce::ValueTree mics("Mics");
  for (int i = 0; i < 4; ++i) {
    juce::ValueTree mic("Mic");
    mic.setProperty("pan", i / 3.0f, nullptr);
    if (i > 0) {
      mic.setProperty("toneJson",
                      "{\"id\":9,\"title\":\"Mic\",\"format\":\"ir\",\"models\":[{\"id\":9,"
                      "\"name\":\"m\",\"model_url\":\"https://test.invalid/mic" +
                          juce::String(i) + "\"}]}",
                      nullptr);
      mic.setProperty("data", bytes, nullptr);
    }
    mics.appendChild(mic, nullptr);
  }
  block.appendChild(mics, nullptr);
  return block;
}
#endif

struct Rig {
  const char* name;
  std::vector<juce::ValueTree> left;
  std::vector<juce::ValueTree> right;  // non-empty: stereo mode
  int oversample = 1;
};

std::vector<Rig> makeRigs() {
  const auto nam = [](int id, double slim = 0.0) {
    return makeBlock("nam", id, asset("a2-amp-test.nam"), slim);
  };
  const auto ir = [](int id) { return makeBlock("ir", id, asset("cab-ir-test.wav")); };
  std::vector<Rig> rigs;
  rigs.push_back({"empty", {}, {}});
  rigs.push_back({"a2Lite", {nam(1)}, {}});
  rigs.push_back({"a2Full", {nam(1, 1.0)}, {}});
  rigs.push_back({"a1Standard",
                  {makeBlock("nam", 1,
                             juce::File(T3K_NAM_EXAMPLES_DIR)
                                 .getChildFile("wavenet_a1_standard.nam"))},
                  {}});
  rigs.push_back({"a2LiteIr", {nam(1), ir(2)}, {}});
#if __has_include("CabBlend.h")
  rigs.push_back({"a2LiteFourMicCab", {nam(1), makeFourMicCab(2)}, {}});
#endif
  rigs.push_back({"stereoTwoA2LiteTwoIr", {nam(1), ir(2)}, {nam(3), ir(4)}});
  rigs.push_back({"a2Lite2x", {nam(1)}, {}, 2});
  rigs.push_back({"a2Lite4x", {nam(1)}, {}, 4});
  rigs.push_back({"a2Lite8x", {nam(1)}, {}, 8});
  return rigs;
}

void restore(TONE3000Processor& proc, const Rig& rig) {
  juce::ValueTree snapshot("ChainSnapshot");
  snapshot.setProperty("stereoEnabled", !rig.right.empty(), nullptr);
  juce::ValueTree left("ChainBlocks"), right("RightChainBlocks");
  for (const auto& block : rig.left)
    left.appendChild(block.createCopy(), nullptr);
  for (const auto& block : rig.right)
    right.appendChild(block.createCopy(), nullptr);
  snapshot.appendChild(left, nullptr);
  snapshot.appendChild(right, nullptr);
  juce::ValueTree state("TONE3000State");
  state.setProperty("schemaVersion", 1, nullptr);
  state.appendChild(snapshot, nullptr);

  juce::MemoryBlock data;
  {
    juce::MemoryOutputStream out(data, false);
    out.write("T3KB", 4);
    state.writeToStream(out);
  }
  proc.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
}

bool rigIsReady(TONE3000Processor& proc) {
  const juce::var state = proc.getChainState(-1);
  for (const char* key : {"chain", "chainRight"})
    if (const auto* lane = state[key].getArray())
      for (const auto& item : *lane)
        if (item["kind"].toString() == "tone" && !static_cast<bool>(item["loaded"]))
          return false;
  return !proc.isChainEditFadeHeld();
}

bool pumpUntil(const std::function<bool()>& done, int timeoutMs = 30000) {
  const auto start = Clock::now();
  while (msSince(start) < timeoutMs) {
    if (done())
      return true;
    juce::MessageManager::getInstance()->runDispatchLoopUntil(2);
  }
  return false;
}

// Stands in for the device: one processBlock per buffer period until told to
// stop or `callbacks` are done. The first `warmup` calls are not recorded.
struct DeviceThread : juce::Thread {
  DeviceThread(TONE3000Processor& p, int size, int warmupCalls, int calls)
      : juce::Thread("RigBench audio"), proc(p), blockSize(size), warmup(warmupCalls) {
    micros.reserve(static_cast<size_t>(calls));
    total = warmupCalls + calls;
    realtime = startRealtimeThread(
        RealtimeOptions{}.withApproximateAudioProcessingTime(blockSize, kRate));
    if (!realtime)
      startThread(Priority::highest);
  }
  ~DeviceThread() override { stopThread(5000); }

  void run() override {
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    juce::Random random(1);
    const auto period = std::chrono::nanoseconds(static_cast<long long>(1.0e9 * blockSize / kRate));
    auto next = Clock::now();
    for (int call = 0; call < total && !threadShouldExit(); ++call) {
      for (int i = 0; i < blockSize; ++i) {
        const float x = 0.2f * (random.nextFloat() - 0.5f);
        buffer.setSample(0, i, x);
        buffer.setSample(1, i, x);
      }
      const auto start = Clock::now();
      proc.processBlock(buffer, midi);
      const auto end = Clock::now();
      if (call >= warmup)
        micros.push_back(std::chrono::duration<double, std::micro>(end - start).count());
      next = std::max(next + period, end);  // an overrun drops the slot, as a device would
      std::this_thread::sleep_until(next);
    }
  }

  TONE3000Processor& proc;
  const int blockSize, warmup;
  int total = 0;
  bool realtime = false;
  std::vector<double> micros;
};

void setOversampling(TONE3000Processor& proc, int factor) {
  auto& parameters = proc.getParameters();
  auto* enabled = parameters.getParameter("osEnabled");
  auto* choice = parameters.getParameter("osFactor");
  choice->setValueNotifyingHost(factor == 8 ? 1.0f : factor == 4 ? 0.5f : 0.0f);
  enabled->setValueNotifyingHost(factor > 1 ? 1.0f : 0.0f);
}

juce::var measureRig(const Rig& rig, double seconds, bool& realtime) {
  const double memoryBefore = residentMb();
  TONE3000Processor proc;
  proc.setMultiCoreEnabled(true, /*persist=*/false);
  setOversampling(proc, rig.oversample);
  proc.setPlayConfigDetails(2, 2, kRate, 256);
  proc.prepareToPlay(kRate, 256);
  restore(proc, rig);
  const bool ready = pumpUntil([&] { return rigIsReady(proc); });

  const std::vector<int> sizes{32, 64, 128, 256};
  std::vector<std::vector<double>> times(sizes.size());
  for (int pass = 0; pass < kPasses; ++pass)
    for (size_t s = 0; s < sizes.size(); ++s) {
      proc.setPlayConfigDetails(2, 2, kRate, sizes[s]);
      proc.prepareToPlay(kRate, sizes[s]);
      pumpUntil([&] { return rigIsReady(proc); });
      const auto calls = [&](double secs) { return juce::roundToInt(secs * kRate / sizes[s]); };
      DeviceThread device(proc, sizes[s], calls(kWarmupSeconds), calls(seconds));
      realtime = realtime && device.realtime;
      device.waitForThreadToExit(-1);
      times[s].insert(times[s].end(), device.micros.begin(), device.micros.end());
    }

  juce::Array<juce::var> rows;
  for (size_t s = 0; s < sizes.size(); ++s) {
    auto& t = times[s];
    std::sort(t.begin(), t.end());
    const double budget = 1.0e6 * sizes[s] / kRate;
    const auto percent = [&](double q) {
      return 100.0 * t[static_cast<size_t>(q * static_cast<double>(t.size() - 1))] / budget;
    };
    rows.add(object({{"bufferSize", sizes[s]},
                     {"callbacks", static_cast<int>(t.size())},
                     {"medianPercent", percent(0.5)},
                     {"p99Percent", percent(0.99)},
                     {"worstPercent", percent(1.0)},
                     {"overBudget", static_cast<int>(t.end() - std::upper_bound(t.begin(), t.end(),
                                                                                budget))}}));
  }
  return object({{"rig", rig.name},
                 {"loaded", ready},
                 {"latencySamples", proc.getLatencySamples()},
                 {"residentMb", residentMb()},
                 {"residentGrowthMb", residentMb() - memoryBefore},
                 {"buffers", rows}});
}

// Two amp + cab presets that share no model, switched back and forth while
// audio runs. `readyMs`: request to the new rig sounding. `mutedMs`: how long
// the output was silent for it.
juce::var measurePresetSwitch() {
  const juce::File store = juce::File::getSpecialLocation(juce::File::tempDirectory)
                               .getChildFile("rig-bench-" + juce::Uuid().toString());
  store.createDirectory();
  juce::Array<juce::var> ready, muted;
  {
    TONE3000Processor proc;
    proc.setPresetStoreForTesting(store);
    proc.setPlayConfigDetails(2, 2, kRate, 128);
    proc.prepareToPlay(kRate, 128);
    juce::StringArray ids;
    const auto save = [&](const char* name, int id, const char* amp, const char* cab) {
      restore(proc, {name,
                     {makeBlock("nam", id, asset(amp)), makeBlock("ir", id + 1, asset(cab))},
                     {}});
      pumpUntil([&] { return rigIsReady(proc); });
      ids.add(proc.savePreset(name)["id"].toString());
    };
    save("A", 10, "a2-amp-test.nam", "cab-ir-test.wav");
    save("B", 20, "a2-am-test-2.nam", "cab-ir-test-2.wav");

    DeviceThread device(proc, 128, std::numeric_limits<int>::max() - 1, 1);
    juce::Thread::sleep(300);
    for (int i = 0; i < 6; ++i) {
      const juce::String& id = ids[i % 2];
      const auto start = Clock::now();
      proc.loadPreset(id);
      const bool done = pumpUntil([&] {
        return proc.getChainState(-1)["preset"]["id"].toString() == id && rigIsReady(proc);
      });
      ready.add(done ? juce::var(msSince(start)) : juce::var());
      muted.add(proc.getLastChainEditMute().ms);
      juce::Thread::sleep(100);
    }
  }
  store.deleteRecursively();
  return object({{"bufferSize", 128}, {"readyMs", ready}, {"mutedMs", muted}});
}

}  // namespace

int main(int argc, char** argv) {
  juce::ScopedJuceInitialiser_GUI juceInit;
  TONE3000Processor::disableMachineDefaultParametersForTesting();
  const double seconds = argc > 1 ? juce::jlimit(0.05, 60.0, juce::String(argv[1]).getDoubleValue())
                                  : 0.33;

  const auto start = Clock::now();
  bool realtime = true;
  juce::Array<juce::var> rigs;
  for (const Rig& rig : makeRigs()) {
    std::cerr << rig.name << std::endl;
    rigs.add(measureRig(rig, seconds, realtime));
  }
  const juce::var switching = measurePresetSwitch();
  std::cout << juce::JSON::toString(object({{"sampleRate", kRate},
                                            {"cpu", juce::SystemStats::getCpuModel()},
                                            {"realtimeThread", realtime},
                                            {"passes", kPasses},
                                            {"secondsPerPass", seconds},
                                            {"totalSeconds", msSince(start) / 1000.0},
                                            {"rigs", rigs},
                                            {"presetSwitch", switching}}))
            << std::endl;
  return 0;
}
