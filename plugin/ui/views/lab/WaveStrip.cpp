#include "WaveStrip.h"

#include "core/Fonts.h"
#include "core/Paint.h"
#include "widgets/Accessible.h"

namespace t3k::ui::lab {

namespace {
constexpr float kGrip = 7.0f;
}

juce::String clock(double seconds) {
  const int s = juce::roundToInt(std::floor(seconds));
  return juce::String(s / 60) + ":" + juce::String(s % 60).paddedLeft('0', 2);
}

WaveStrip::WaveStrip(const juce::String& name) {
  setTitle(name);
  setSize(200, kHeight);
}

void WaveStrip::setWave(std::vector<float> peaks, double seconds) {
  if (peaks == peaks_ && juce::approximatelyEqual(seconds, seconds_)) return;
  peaks_ = std::move(peaks);
  seconds_ = seconds;
  setWantsKeyboardFocus(onPart != nullptr && !peaks_.empty());
  repaint();
}

void WaveStrip::setPart(juce::Range<double> part) {
  if (part == part_) return;
  part_ = part;
  a11y::valueChanged(*this);
  repaint();
}

void WaveStrip::setPlayed(std::optional<double> at) {
  if (at == played_) return;
  played_ = at;
  repaint();
}

void WaveStrip::setLive(bool live) {
  if (live == live_) return;
  live_ = live;
  repaint();
}

float WaveStrip::xOf(double seconds) const { return seconds_ > 0 ? static_cast<float>(seconds / seconds_) * static_cast<float>(getWidth()) : 0.0f; }
double WaveStrip::secondsAt(float x) const { return juce::jlimit(0.0, seconds_, static_cast<double>(x) / std::max(1, getWidth()) * seconds_); }

void WaveStrip::paint(juce::Graphics& g) {
  const auto box = getLocalBounds().toFloat();
  paint::well(g, box);
  if (hasKeyboardFocus(false)) paint::border(g, box, theme::kKeyCorner, theme::kAmber.withAlpha(0.7f));
  if (peaks_.empty()) return;
  const auto area = box.reduced(2.0f, 5.0f);
  const float mid = area.getCentreY();
  float loudest = 0.05f;
  for (const float p : peaks_) loudest = std::max(loudest, p);
  const bool some = onPart != nullptr && part_.getLength() < seconds_ - 0.01;
  if (some) {
    g.setColour(theme::kWhite.withAlpha(0.07f));
    g.fillRect(juce::Rectangle<float>(xOf(part_.getStart()), box.getY() + 1.5f, xOf(part_.getEnd()) - xOf(part_.getStart()), box.getHeight() - 3.0f));
  }
  const auto played = [&]() -> std::optional<float> {
    if (!played_) return {};
    const auto whole = onPart != nullptr ? part_ : juce::Range<double>(0.0, seconds_);
    return xOf(whole.getStart() + *played_ * whole.getLength());
  }();
  for (float x = area.getX(); x < area.getRight(); x += 3.0f) {
    const auto from = static_cast<size_t>((x - area.getX()) / area.getWidth() * static_cast<float>(peaks_.size()));
    const auto to = std::max(from + 1, static_cast<size_t>((x + 3.0f - area.getX()) / area.getWidth() * static_cast<float>(peaks_.size())));
    float peak = 0.0f;
    for (size_t i = from; i < std::min(to, peaks_.size()); ++i) peak = std::max(peak, peaks_[i]);
    const bool in = !some || (x >= xOf(part_.getStart()) && x <= xOf(part_.getEnd()));
    const float h = std::max(1.0f, peak / loudest * area.getHeight());
    g.setColour(live_ ? theme::kAmber : played && x <= *played && in ? theme::kAmber : theme::kWhite.withAlpha(in ? 0.72f : 0.22f));
    g.fillRoundedRectangle(x, mid - h / 2, 2.0f, h, 1.0f);
  }
  if (some)
    for (const double at : {part_.getStart(), part_.getEnd()}) {
      const float x = juce::jlimit(1.5f, box.getRight() - 1.5f, xOf(at));
      g.setColour(theme::kWhite);
      g.fillRoundedRectangle(x - 1.0f, box.getY() + 2.0f, 2.0f, box.getHeight() - 4.0f, 1.0f);
      g.fillRoundedRectangle(x - 2.5f, mid - 6.0f, 5.0f, 12.0f, 2.0f);
    }
  if (played) {
    g.setColour(theme::kAmber);
    g.fillRect(juce::Rectangle<float>(*played - 0.5f, box.getY() + 2.0f, 1.5f, box.getHeight() - 4.0f));
  }
}

WaveStrip::Grip WaveStrip::gripAt(float x) const {
  if (onPart == nullptr || peaks_.empty()) return Grip::none;
  const float from = xOf(part_.getStart()), to = xOf(part_.getEnd());
  if (std::abs(x - from) <= kGrip) return Grip::start;
  if (std::abs(x - to) <= kGrip) return Grip::end;
  if (part_.getLength() < seconds_ - 0.01 && x > from && x < to) return Grip::whole;
  return Grip::fresh;
}

void WaveStrip::mouseMove(const juce::MouseEvent& e) {
  const auto grip = gripAt(e.position.x);
  setMouseCursor(grip == Grip::start || grip == Grip::end ? juce::MouseCursor::LeftRightResizeCursor
                 : grip == Grip::whole                    ? juce::MouseCursor::DraggingHandCursor
                 : grip == Grip::fresh                    ? juce::MouseCursor::IBeamCursor
                                                          : juce::MouseCursor::NormalCursor);
}

void WaveStrip::mouseDown(const juce::MouseEvent& e) {
  grip_ = gripAt(e.position.x);
  held_ = part_;
}

void WaveStrip::mouseDrag(const juce::MouseEvent& e) {
  if (grip_ == Grip::none || e.getDistanceFromDragStart() < 3) return;
  const double at = secondsAt(e.position.x), from = secondsAt(e.mouseDownPosition.x), least = Phrase::kLeastSeconds;
  auto part = held_;
  switch (grip_) {
    case Grip::start: part = part.withStart(std::min(at, held_.getEnd() - least)); break;
    case Grip::end: part = part.withEnd(std::max(at, held_.getStart() + least)); break;
    case Grip::whole: part = held_.movedToStartAt(juce::jlimit(0.0, seconds_ - held_.getLength(), held_.getStart() + at - from)); break;
    case Grip::fresh: part = juce::Range<double>::between(from, at); break;
    case Grip::none: return;
  }
  move(part, false);
}

void WaveStrip::mouseUp(const juce::MouseEvent& e) {
  if (grip_ != Grip::none && e.mouseWasDraggedSinceMouseDown()) move(part_, true);
  grip_ = Grip::none;
}

void WaveStrip::move(juce::Range<double> part, bool done) {
  if (done && part.getLength() < Phrase::kLeastSeconds) part = part.withLength(Phrase::kLeastSeconds);
  setPart(part);
  if (onPart) onPart(part, done);
}

bool WaveStrip::keyPressed(const juce::KeyPress& key) {
  const bool left = key.isKeyCode(juce::KeyPress::leftKey), right = key.isKeyCode(juce::KeyPress::rightKey);
  if (onPart == nullptr || peaks_.empty() || (!left && !right)) return false;
  const double by = left ? -1.0 : 1.0;
  if (key.getModifiers().isShiftDown())
    move(part_.withEnd(juce::jlimit(std::min(seconds_, part_.getStart() + Phrase::kLeastSeconds), seconds_, part_.getEnd() + by)), true);
  else move(part_.movedToStartAt(juce::jlimit(0.0, std::max(0.0, seconds_ - part_.getLength()), part_.getStart() + by)), true);
  return true;
}

std::unique_ptr<juce::AccessibilityHandler> WaveStrip::createAccessibilityHandler() {
  a11y::Spec spec;
  spec.role = onPart != nullptr ? juce::AccessibilityRole::slider : juce::AccessibilityRole::image;
  spec.value = [this] {
    if (peaks_.empty()) return juce::String("empty");
    return onPart != nullptr ? clock(part_.getStart()) + " to " + clock(part_.getEnd()) + " of " + clock(seconds_) : clock(seconds_);
  };
  if (onPart != nullptr) spec.help = a11y::fixed("The arrow keys move the part. With Shift they change its length.");
  return a11y::handler(*this, std::move(spec));
}

std::vector<Mark> captureMarks() {
  std::vector<Mark> marks;
  const int most = juce::roundToInt(Phrase::kMostSeconds);
  for (int s = 0; s <= most; ++s) marks.push_back({static_cast<float>(s) / static_cast<float>(most), s % 5 == 0 ? juce::String(s) + (s == most ? " s" : "") : juce::String(), s % 10 == 0});
  return marks;
}

void paintCapture(juce::Graphics& g, juce::Rectangle<float> area, const PhraseCapture& capture) {
  if (capture.state() != PhraseCapture::State::recording) return atRest(g, area, "Listening", "It starts with your first note");
  const auto& peaks = capture.peaks();
  const auto wave = area.withTrimmedTop(44.0f).reduced(0.0f, 12.0f);
  // Whole bars of a few points, each as loud as the loudest moment in it.
  constexpr float kBar = 4.0f;
  const float perSecond = wave.getWidth() / static_cast<float>(Phrase::kMostSeconds);
  const float each = static_cast<float>(capture.seconds()) / static_cast<float>(std::max<size_t>(1, peaks.size())) * perSecond;
  g.setColour(theme::kAmber);
  float loudest = 0.0f, x = wave.getX() + 1.0f;
  for (size_t i = 0; i < peaks.size(); ++i) {
    loudest = std::max(loudest, peaks[i]);
    if (wave.getX() + static_cast<float>(i + 1) * each < x + kBar) continue;
    const float h = std::max(2.0f, (1.0f + juce::Decibels::gainToDecibels(loudest, -48.0f) / 48.0f) * wave.getHeight());
    g.fillRoundedRectangle(x, wave.getCentreY() - h / 2, kBar - 1.5f, h, 1.2f);
    x += kBar;
    loudest = 0.0f;
  }
  const auto head = area.reduced(16.0f, 12.0f).removeFromTop(26.0f).toNearestInt();
  paint::text(g, clock(capture.seconds()), head, Fonts::mono(20.0f), theme::kWhite);
  paint::text(g, capture.seconds() < 10.0 ? "Keep playing" : "Enough. Stop when you like", head, Fonts::sans(13.0f), theme::kMuted, juce::Justification::centredRight);
}

// --- A sound in the column ---------------------------------------------------

SoundModule::SoundModule(const juce::String& title, const juce::String& waveName, const juce::String& firstLabel, help::Key firstHint, Key::Glyph firstGlyph,
                         const juce::String& secondLabel, help::Key secondHint, Key::Glyph secondGlyph, help::Key playHint)
    : Module(title),
      wave(waveName),
      first(firstLabel, firstHint, firstGlyph),
      second(secondLabel, secondHint, secondGlyph),
      play("Listen", playHint, Key::Glyph::play) {
  addAndMakeVisible(wave);
  for (auto* k : {&first, &second, &play}) addAndMakeVisible(k);
  play.setToggleable(true);
}

void SoundModule::resized() {
  auto area = body();
  wave.setBounds(area.removeFromTop(WaveStrip::kHeight));
  area.removeFromTop(8);
  auto row = area.removeFromTop(Key::kHeight);
  first.setBounds(row.removeFromLeft(first.idealWidth()));
  row.removeFromLeft(4);
  if (second.isVisible()) second.setBounds(row.removeFromLeft(second.idealWidth()));
  // Without the room for its word it is a play sign.
  play.setBounds(row.removeFromRight(row.getWidth() - 4 >= play.idealWidth() ? play.idealWidth() : 30));
}

void openTakes(MenuHolder& menu, juce::Component& at, Services& services, std::function<void(const DryTake&)> onChoose) {
  std::vector<MenuHolder::Item> items;
  if (const auto data = services.studio.data())
    for (const auto& take : dryTakes(*data)) {
      if (items.size() == 12) break;
      items.push_back({take.name + "  " + clock(static_cast<double>(take.length) / data->sampleRate), [onChoose, take] { onChoose(take); }});
    }
  if (items.empty()) items.push_back({"No guitar takes yet", [] {}, true});
  menu.open(at, items, help::Key::matchTakes);
}

}  // namespace t3k::ui::lab
