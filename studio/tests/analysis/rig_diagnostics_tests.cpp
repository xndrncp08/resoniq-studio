#include <gtest/gtest.h>

#include "studio/analysis/RigDiagnostics.h"

using namespace resoniq;
using Kind = Finding::Kind;
using Severity = Finding::Severity;

namespace {
BlockFacts block(const char* name, BlockFacts::Kind kind, int lane, int position) {
  BlockFacts b;
  b.name = name;
  b.kind = kind;
  b.lane = lane;
  b.position = position;
  b.peakInDb = -14.0f;
  b.peakOutDb = -10.0f;
  b.cpuMicros = 90.0;
  b.dcOffset = 0.0004f;
  return b;
}

// Two lanes, played normally: nothing here deserves a word.
RigFacts healthy() {
  RigFacts r;
  r.sampleRate = 48000.0;
  r.blockSize = 64;
  r.inputPeakDb = -14.0f;
  r.outputPeakDb = -3.0f;
  r.deviceLatencySamples = 280;
  r.blocks = {block("Drive", BlockFacts::Kind::other, 0, 0), block("Amp", BlockFacts::Kind::amp, 0, 1), block("Cab", BlockFacts::Kind::cabinet, 0, 2),
              block("Amp B", BlockFacts::Kind::amp, 1, 0), block("Cab B", BlockFacts::Kind::cabinet, 1, 1)};
  r.blocks[1].nativeSampleRate = 48000.0;
  r.blocks[3].nativeSampleRate = 44100.0;
  r.blocks[3].resampled = true;
  r.lanes = {{0, 1, 0.6f, -20.0f, -21.0f}};
  return r;
}

const Finding* find(const std::vector<Finding>& all, Kind kind) {
  for (const auto& f : all)
    if (f.kind == kind) return &f;
  return nullptr;
}

Finding only(const RigFacts& facts, Kind kind) {
  const auto all = diagnoseRig(facts);
  EXPECT_EQ(all.size(), 1u);
  const auto* f = find(all, kind);
  EXPECT_NE(f, nullptr);
  if (f == nullptr) return {};
  EXPECT_TRUE(f->title.isNotEmpty() && f->fix.isNotEmpty());
  EXPECT_TRUE(f->evidence.containsAnyOf("0123456789")) << f->evidence;
  return *f;
}
}  // namespace

TEST(RigDiagnostics, AHealthyRigIsLeftAlone) {
  EXPECT_TRUE(diagnoseRig(healthy()).empty());
  EXPECT_TRUE(diagnoseRig({}).empty());
  auto idle = healthy();  // nobody plays
  idle.inputPeakDb = -75.0f;
  for (auto& b : idle.blocks) b.peakInDb = -75.0f;
  EXPECT_TRUE(diagnoseRig(idle).empty());
  auto heavyButFast = healthy();  // one block dominates a rig that has time to spare
  heavyButFast.blocks[1].cpuMicros = 400.0;
  EXPECT_TRUE(diagnoseRig(heavyButFast).empty());
}

TEST(RigDiagnostics, UnknownFactsLeadToNoFinding) {
  auto r = healthy();
  for (auto& b : r.blocks) b.peakInDb = b.dcOffset = std::nanf("");
  r.inputPeakDb.reset();
  r.outputPeakDb = std::nanf("");
  r.lanes[0].correlation = std::nanf("");
  EXPECT_TRUE(diagnoseRig(r).empty());
}

TEST(RigDiagnostics, Clipping) {
  auto r = healthy();
  r.inputClips = 12;
  EXPECT_TRUE(only(r, Kind::inputClipping).evidence.contains("12"));
  r = healthy();
  r.outputPeakDb = 2.4f;
  const auto f = only(r, Kind::outputClipping);
  EXPECT_EQ(f.severity, Severity::problem);
  EXPECT_TRUE(f.fix.contains("3.4 dB")) << f.fix;
  r = healthy();
  r.blocks[0].clippedSamples = 40;
  EXPECT_EQ(only(r, Kind::blockClipping).block, 0);
}

TEST(RigDiagnostics, GainStagingForACapture) {
  auto r = healthy();
  r.blocks[1].peakInDb = 5.0f;
  EXPECT_TRUE(only(r, Kind::tooHot).fix.contains("6.0 dB"));
  r.blocks[1].peakInDb = -44.0f;
  EXPECT_TRUE(only(r, Kind::tooQuiet).fix.contains("30.0 dB"));  // lost inside the chain
  r.inputPeakDb = -44.0f;
  EXPECT_TRUE(only(r, Kind::tooQuiet).fix.contains("interface"));
  r.blocks[1].bypassed = true;
  EXPECT_TRUE(diagnoseRig(r).empty());
}

TEST(RigDiagnostics, LanesThatCancel) {
  auto r = healthy();
  r.lanes = {{0, 1, -0.9f, -20.0f, -20.0f}};  // 1 - 0.9 of the energy is left: 10 dB
  const auto f = only(r, Kind::phaseCancellation);
  EXPECT_EQ(f.severity, Severity::problem);
  EXPECT_TRUE(f.evidence.contains("10.0 dB")) << f.evidence;
  r.lanes = {{0, 1, -0.9f, -20.0f, -45.0f}};  // the other lane is too quiet to matter
  EXPECT_TRUE(diagnoseRig(r).empty());
}

TEST(RigDiagnostics, CpuNamesTheBlockThatCosts) {
  auto r = healthy();
  r.blocks[1].cpuMicros = 700.0;  // 1060 of 1333
  auto f = only(r, Kind::cpu);
  EXPECT_EQ(f.severity, Severity::warning);
  EXPECT_EQ(f.block, 1);
  EXPECT_TRUE(f.evidence.contains("80%") && f.evidence.contains("66%")) << f.evidence;
  r.chainMicros = 1300.0;
  EXPECT_EQ(only(r, Kind::cpu).severity, Severity::problem);
  r = healthy();
  r.dropouts = 3;
  f = only(r, Kind::cpu);
  EXPECT_EQ(f.severity, Severity::problem);
  EXPECT_TRUE(f.fix.contains("other busy apps")) << f.fix;
}

TEST(RigDiagnostics, LatencyCountsLanesOnceAndNamesItsCause) {
  auto r = healthy();
  r.blocks[0].latencySamples = 200;
  r.blocks[3].latencySamples = 200;  // the other lane runs alongside: 480 samples in all, 10 ms
  EXPECT_TRUE(diagnoseRig(r).empty());
  r.blocks[0].latencySamples = 900;
  const auto f = only(r, Kind::latency);
  EXPECT_EQ(f.block, 0);
  EXPECT_TRUE(f.evidence.contains("24.6 ms")) << f.evidence;
  r = healthy();
  r.deviceLatencySamples = 2100;
  EXPECT_TRUE(only(r, Kind::latency).fix.contains("buffer"));
}

TEST(RigDiagnostics, OrderRateAndOffset) {
  auto r = healthy();
  std::swap(r.blocks[1].position, r.blocks[2].position);
  EXPECT_EQ(only(r, Kind::cabinetBeforeAmp).block, 2);
  r.blocks[2].bypassed = true;
  EXPECT_TRUE(diagnoseRig(r).empty());
  r = healthy();
  r.blocks[3].resampled = false;
  EXPECT_TRUE(only(r, Kind::sampleRateMismatch).evidence.contains("1.5 semitones too high"));
  r = healthy();
  r.blocks[1].dcOffset = 0.04f;
  r.blocks[2].dcOffset = 0.038f;  // passed on by the cab
  EXPECT_EQ(only(r, Kind::dcOffset).block, 1);
}

TEST(RigDiagnostics, WorstFirst) {
  auto r = healthy();
  r.blocks[1].dcOffset = 0.04f;
  r.inputClips = 3;
  r.lanes = {{0, 1, -0.6f, -20.0f, -20.0f}};
  const auto all = diagnoseRig(r);
  ASSERT_EQ(all.size(), 3u);
  EXPECT_EQ(all[0].kind, Kind::inputClipping);
  for (std::size_t i = 1; i < all.size(); ++i) EXPECT_GE(all[i].severity, all[i - 1].severity);
}
