#include "MacroLearn.h"

#include <cmath>
#include <utility>

#include "ParamBinding.h"

namespace t3k::ui {

struct MacroLearn::Ear : juce::AudioProcessorParameter::Listener {
  Ear(MacroLearn& o, juce::RangedAudioParameter& p) : owner(o), param(p) { param.addListener(this); }
  ~Ear() override { param.removeListener(this); }
  void parameterValueChanged(int, float) override {}
  void parameterGestureChanged(int, bool starting) override {
    // A host may report its own gestures from another thread.
    if (starting && juce::MessageManager::existsAndIsCurrentThread()) owner.touched({}, param.paramID);
  }
  MacroLearn& owner;
  juce::RangedAudioParameter& param;
};

MacroLearn::MacroLearn(Backend& backend, ChainStore& chain) : backend_(backend), chain_(chain) {
  chain_.onTouched = [this](const std::string& blockId, const juce::String& target) { touched(blockId, target); };
}

MacroLearn::~MacroLearn() { chain_.onTouched = nullptr; }

void MacroLearn::arm(int index) {
  if (index == armed_) return cancel();
  cancel();
  armed_ = index;
  const auto targets = backend_.getMacroTargets();
  if (const auto* all = targets.getArray())
    for (const auto& target : *all)
      if (target["blockId"].toString().isEmpty())
        if (auto* param = backend_.parameter(target["target"].toString())) ears_.push_back(std::make_unique<Ear>(*this, *param));
  changed();
}

void MacroLearn::cancel() {
  if (std::exchange(armed_, -1) < 0) return;
  before_ = juce::var();
  quiet_.cancel();
  ears_.clear();
  changed();
}

void MacroLearn::changed() {
  listeners_.call([](Listener& l) { l.macroLearnChanged(); });
}

juce::var MacroLearn::find(const std::string& blockId, const juce::String& id) const {
  const auto targets = backend_.getMacroTargets();
  if (const auto* all = targets.getArray())
    for (const auto& target : *all)
      if (target["target"].toString() == id && target["blockId"].toString().toStdString() == blockId) return target;
  return {};
}

// Called ahead of every write a control makes, so the first call still sees
// where the control stood.
void MacroLearn::touched(const std::string& blockId, const juce::String& id) {
  if (armed_ < 0) return;
  if (before_.isVoid()) before_ = find(blockId, id);
  // Not something a macro can hold, or a second control while the first is
  // still in hand.
  if (before_["target"].toString() != id || before_["blockId"].toString().toStdString() != blockId) return;
  quiet_.start(kQuietMs, [this] { settle(); });
}

void MacroLearn::settle() {
  if (juce::Component::isMouseButtonDownAnywhere()) return quiet_.start(kQuietMs, [this] { settle(); });
  const auto before = std::exchange(before_, juce::var());
  const int index = std::exchange(armed_, -1);
  ears_.clear();
  const auto now = find(before["blockId"].toString().toStdString(), before["target"].toString());
  bool held = false;
  if (now.isObject()) {
    const double from = before["value"], to = now["value"], span = static_cast<double>(now["max"]) - static_cast<double>(now["min"]);
    // Only nudged: that says which control, not how far.
    held = std::abs(to - from) < 0.03 * span ? hold(index, now) : give(index, now, from, to, true);
  }
  changed();
  listeners_.call([&](Listener& l) { l.macroLearned(index, held); });
}

bool MacroLearn::hold(int index, const juce::var& target) {
  const double lo = target["min"], hi = target["max"], now = target["value"];
  const auto way = [&](double v) { return target["isLog"] && lo > 0.0 ? std::log(v / lo) / std::log(hi / lo) : (v - lo) / (hi - lo); };
  return give(index, target, now, way(now) > 0.5 ? lo : hi, false);
}

bool MacroLearn::give(int index, const juce::var& target, double from, double to, bool atEnd) {
  MacroAssignment held{target["blockId"].toString().toStdString(), target["target"].toString(), from, to, target["isLog"] ? "log" : "linear"};
  if (!chain_.setMacroAssignment(index, held)) return false;
  // With nothing else on it the knob can go to where its control already is,
  // which nobody hears; otherwise the control would jump at its next turn.
  if (chain_.state().macros[static_cast<size_t>(index)].assignments.size() == 1)
    ParamBinding(backend_, "macro" + juce::String(index + 1)).set(atEnd ? 1.0f : 0.0f);
  return true;
}

}  // namespace t3k::ui
