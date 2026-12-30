#include "Bridge.h"

#include <cmath>

#include "Tape.h"
#include "core/Help.h"
#include "core/Paint.h"

namespace t3k::ui::track {

namespace {
constexpr int kReel = 74, kGap = 22;
constexpr float kHub = 0.30f, kFull = 0.93f;       // of a reel's radius
constexpr double kInchesPerSecond = 7.5, kReelInches = 3.5;  // half the width of a 7 inch reel
const juce::Colour kPack{0xff3a2a1e};
}  // namespace

// ---- a reel ----

void Reel::set(float wound, float angle) {
  // Less than this cannot be seen.
  if (std::abs(wound - wound_) < 0.002f && std::abs(angle - angle_) < 0.004f) return;
  wound_ = wound;
  angle_ = angle;
  repaint();
}

void Reel::paint(juce::Graphics& g) {
  const auto b = getLocalBounds().toFloat().reduced(1.0f);
  const float r = b.getWidth() / 2.0f;
  const auto c = b.getCentre();
  // Turned aluminium: bright where the turning marks face the light.
  const int side = juce::roundToInt(static_cast<float>(getWidth()) * std::max(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()));
  if (metal_.getWidth() != side) {
    metal_ = juce::Image(juce::Image::ARGB, side, side, false);
    juce::Image::BitmapData pixels(metal_, juce::Image::BitmapData::writeOnly);
    juce::Random grain(7);
    std::vector<float> rings(static_cast<std::size_t>(side));
    for (auto& v : rings) v = grain.nextFloat();
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x) {
        const float dx = (static_cast<float>(x) + 0.5f) / static_cast<float>(side) - 0.5f, dy = (static_cast<float>(y) + 0.5f) / static_cast<float>(side) - 0.5f;
        const float turn = std::cos(2.0f * (std::atan2(dy, dx) + 0.9f)), soft = std::cos(2.0f * (std::atan2(dy, dx) - 0.2f));
        const float ring = rings[static_cast<std::size_t>(std::min(side - 1.0f, std::hypot(dx, dy) * static_cast<float>(side) * 1.6f))];
        const float v = 0.34f + 0.42f * std::pow(std::max(0.0f, turn), 5.0f) + 0.12f * std::max(0.0f, soft) + 0.05f * (ring - 0.5f) - 0.12f * dy;
        const auto tone = [&](float warmth) { return static_cast<juce::uint8>(juce::jlimit(0.0f, 255.0f, v * 255.0f * warmth)); };
        pixels.setPixelColour(x, y, juce::Colour(tone(1.0f), tone(0.965f), tone(0.90f)));
      }
  }
  // Its shadow on the plate, and the lower flange.
  g.setGradientFill(juce::ColourGradient(theme::kBlack.withAlpha(0.65f), c.x, c.y + 3.0f, theme::kBlack.withAlpha(0.0f), c.x, c.y + r + 6.0f, true));
  g.fillEllipse(b.expanded(4.0f).translated(0.0f, 3.0f));
  g.setColour(juce::Colour(0xff14120f));
  g.fillEllipse(b);
  // The tape on it.
  const float pack = r * (kHub + (kFull - kHub) * std::sqrt(juce::jlimit(0.0f, 1.0f, wound_)));
  const auto packBox = juce::Rectangle<float>(pack * 2.0f, pack * 2.0f).withCentre(c);
  g.setGradientFill(juce::ColourGradient(kPack.brighter(0.35f), c.x - pack * 0.6f, c.y - pack * 0.8f, kPack.darker(0.55f), c.x + pack * 0.5f, c.y + pack, false));
  g.fillEllipse(packBox);
  g.setColour(theme::kBlack.withAlpha(0.22f));
  for (float ring = pack - 2.5f; ring > r * kHub; ring -= 3.0f)
    g.drawEllipse(juce::Rectangle<float>(ring * 2.0f, ring * 2.0f).withCentre(c), 0.6f);
  g.setColour(theme::kWhite.withAlpha(0.16f));
  g.drawEllipse(packBox.reduced(0.5f), 1.0f);

  // The upper flange, with its three openings.
  juce::Path flange;
  flange.setUsingNonZeroWinding(false);
  flange.addEllipse(b);
  const float in = r * 0.36f, out = r * 0.86f, half = 0.80f;
  for (int i = 0; i < 3; ++i) {
    const float at = angle_ + static_cast<float>(i) * juce::MathConstants<float>::twoPi / 3.0f;
    juce::Path hole;
    hole.addCentredArc(c.x, c.y, out, out, 0.0f, at - half, at + half, true);
    hole.addCentredArc(c.x, c.y, in, in, 0.0f, at + half * 0.55f, at - half * 0.55f, false);
    hole.closeSubPath();
    flange.addPath(hole.createPathWithRoundedCorners(r * 0.09f));
  }
  const float spindle = r * 0.10f;
  flange.addEllipse(juce::Rectangle<float>(spindle * 2.0f, spindle * 2.0f).withCentre(c));
  {
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(flange);
    g.setOpacity(1.0f);
    g.drawImage(metal_, getLocalBounds().toFloat());
  }
  g.setColour(theme::kBlack.withAlpha(0.55f));
  g.strokePath(flange, juce::PathStrokeType(0.8f));
  g.setColour(theme::kWhite.withAlpha(0.30f));
  g.drawEllipse(b.reduced(0.8f), 0.8f);
  // The spindle's three lugs hold it.
  g.setColour(juce::Colour(0xff1b1916));
  for (int i = 0; i < 3; ++i) {
    const float at = angle_ + (static_cast<float>(i) + 0.5f) * juce::MathConstants<float>::twoPi / 3.0f;
    g.fillEllipse(juce::Rectangle<float>(3.2f, 3.2f).withCentre(c.getPointOnCircumference(r * 0.22f, at)));
  }
}

// ---- the bridge ----

Bridge::Bridge(Desk& desk) : desk_(desk) {
  setHelpText(help::text(help::Key::trackSong));
  setTitle("Song");
  addAndMakeVisible(left_);
  addAndMakeVisible(right_);
  desk_.addListener(this);
}

Bridge::~Bridge() { desk_.removeListener(this); }

void Bridge::resized() {
  const int y = (getHeight() - kReel) / 2;
  left_.setBounds(kGap, y, kReel, kReel);
  right_.setBounds(getWidth() - kGap - kReel, y, kReel, kReel);
  sessionShown();
}

juce::Rectangle<int> Bridge::song() const {
  return {left_.getRight() + 34, 20, std::max(1, right_.getX() - 34 - left_.getRight() - 34), getHeight() - 40};
}

double Bridge::length() const {
  const auto& t = desk_.timeline;
  const auto* d = desk_.data();
  const double end = d != nullptr ? static_cast<double>(d->end()) : 0.0;
  return std::max({end * 1.02, t.bar() * 8.0, static_cast<double>(desk_.studio.position())});
}

float Bridge::x(double position) const { return static_cast<float>(song().getX() + whole_.x(position)); }

void Bridge::sessionShown() {
  if (const auto* d = desk_.data()) {
    whole_.setTempo(d->tempo, d->sampleRate);
    whole_.setWidth(song().getWidth() + 3 * Timeline::kLead);
    whole_.show(0, static_cast<std::int64_t>(length()));
    whole_.scrollBy(Timeline::kLead);  // from its very end
  }
  turnReels();
  repaint();
}

void Bridge::timelineMoved() { repaint(song().expanded(2, 8)); }

void Bridge::transportMoved() {
  const auto* d = desk_.data();
  if (d == nullptr) return;
  if (static_cast<double>(desk_.studio.position()) > static_cast<double>(whole_.at(song().getWidth()))) sessionShown();
  const int now = juce::roundToInt(x(static_cast<double>(desk_.studio.position())));
  if (now != headX_) {
    const auto s = song();
    repaint(headX_ - 4, s.getY() - 6, 9, s.getHeight() + 12);
    repaint(now - 4, s.getY() - 6, 9, s.getHeight() + 12);
    headX_ = now;
  }
  turnReels();
}

void Bridge::turnReels() {
  const double seconds = static_cast<double>(desk_.studio.position()) / desk_.timeline.sampleRate();
  const auto done = static_cast<float>(juce::jlimit(0.0, 1.0, static_cast<double>(desk_.studio.position()) / std::max(1.0, length())));
  // The tape runs at one speed, so the fuller reel turns the slower.
  const auto turned = [&](float wound) {
    const double radius = kReelInches * (kHub + (kFull - kHub) * std::sqrt(wound));
    return static_cast<float>(std::fmod(seconds * kInchesPerSecond / radius, juce::MathConstants<double>::twoPi));
  };
  left_.set(0.08f + 0.92f * (1.0f - done), turned(0.5f));
  right_.set(0.08f + 0.92f * done, turned(0.5f) + 0.6f);
}

void Bridge::paint(juce::Graphics& g) {
  const auto b = getLocalBounds().toFloat();
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff26231f), 0, juce::Colour(0xff191714), b.getBottom()));
  g.fillRect(b);
  paint::hairlineH(g, 0, b.getRight(), b.getBottom() - 1.0f, theme::kBlack);
  const auto s = song().toFloat();
  // The tape comes off one reel, over a roller, past the heads and on to the other.
  const float run = s.getCentreY();
  const auto tapeInk = kPack.brighter(0.25f);
  for (const bool first : {true, false}) {
    const auto reel = (first ? left_ : right_).getBounds().toFloat();
    const float rollerX = first ? s.getX() - 13.0f : s.getRight() + 13.0f;
    const juce::Point<float> roller(rollerX, s.getBottom() + 1.0f);
    g.setColour(tapeInk);
    g.drawLine({reel.getCentreX() + (first ? 1.0f : -1.0f) * reel.getWidth() * 0.22f, reel.getBottom() - 6.0f, roller.x, roller.y + 5.0f}, 1.6f);
    g.drawLine({roller.x + (first ? 5.0f : -5.0f), roller.y, first ? s.getX() : s.getRight(), run + 6.0f}, 1.6f);
    const auto wheel = juce::Rectangle<float>(11.0f, 11.0f).withCentre(roller);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffa79f92), wheel.getX(), wheel.getY(), juce::Colour(0xff3d3830), wheel.getRight(), wheel.getBottom(), false));
    g.fillEllipse(wheel);
    g.setColour(theme::kBlack.withAlpha(0.7f));
    g.drawEllipse(wheel, 1.0f);
    g.fillEllipse(wheel.withSizeKeepingCentre(3.0f, 3.0f));
  }
  paint::well(g, s.expanded(3.0f, 3.0f), theme::kKeyCorner);
  const auto* d = desk_.data();
  if (d == nullptr || d->tracks.empty()) return;
  {
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(s.toNearestInt());
    // What is being recorded, until it is a clip.
    for (const auto& p : desk_.studio.workstation().recordingSoFar().passes) {
      const auto end = p.length >= 0 ? p.position + p.length : desk_.studio.position();
      g.setColour(theme::kAlert.withAlpha(0.18f));
      g.fillRect(juce::Rectangle<float>::leftTopRightBottom(x(static_cast<double>(p.position)), s.getY() + 1.0f, x(static_cast<double>(end)), s.getBottom() - 1.0f));
    }
    const float each = s.getHeight() / static_cast<float>(d->tracks.size());
    for (std::size_t i = 0; i < d->tracks.size(); ++i)
      for (const auto& c : d->tracks[i].clips) {
        const auto box = juce::Rectangle<float>::leftTopRightBottom(x(static_cast<double>(c.position)), s.getY() + each * static_cast<float>(i) + 1.0f,
                                                                    std::max(x(static_cast<double>(c.position)) + 1.5f, x(static_cast<double>(c.end())) - 0.5f),
                                                                    s.getY() + each * static_cast<float>(i + 1) - 1.0f);
        g.setColour(desk_.isSelected(c.id) ? juce::Colour(0xff4a3c30) : juce::Colour(0xff2a221b));
        g.fillRoundedRectangle(box, 1.5f);
        if (const auto* take = c.take()) {
          const auto dry = desk_.shape(take->di), wet = desk_.shape(take->wet);
          tape::drawTake(g, whole_, c, *take, dry.get(), wet.get(), s.getX(), box, d->tracks[i].mute ? 0.35f : 0.9f);
        }
      }
    // What the lanes show of it.
    const auto& t = desk_.timeline;
    const float from = std::max(s.getX(), x(static_cast<double>(t.left()))), to = std::min(s.getRight(), x(static_cast<double>(t.right())));
    if (to - from < s.getWidth() - 4.0f) {
      g.setColour(theme::kBlack.withAlpha(0.45f));
      g.fillRect(s.withRight(from));
      g.fillRect(s.withLeft(to));
      paint::border(g, juce::Rectangle<float>::leftTopRightBottom(from, s.getY(), to, s.getBottom()), 3.0f, theme::kWhite.withAlpha(0.55f));
    }
  }
  const float head = x(static_cast<double>(desk_.studio.position()));
  if (head <= s.getRight() + 1.0f) {
    g.setColour(desk_.studio.isRecording() ? theme::kAlert : desk_.studio.isPlaying() ? theme::kAmber : theme::kWhite);
    g.fillRect(juce::Rectangle<float>(1.0f, s.getHeight() + 8.0f).withCentre({std::round(head) + 0.5f, s.getCentreY()}));
  }
}

void Bridge::mouseDown(const juce::MouseEvent& e) {
  if (!song().expanded(0, 6).contains(e.getPosition())) return;
  const auto& t = desk_.timeline;
  const float from = x(static_cast<double>(t.left())), to = x(static_cast<double>(t.right()));
  const auto s = song().toFloat();
  // Zoomed in, the frame can be taken hold of; else a press goes there.
  dragsView_ = to - from < s.getWidth() - 4.0f && e.position.x >= from && e.position.x <= to;
  grabbed_ = static_cast<double>(whole_.at(e.position.x - s.getX()) - t.left());
  if (!dragsView_) mouseDrag(e);
}

void Bridge::mouseDrag(const juce::MouseEvent& e) {
  if (!song().expanded(0, 6).contains(e.getMouseDownPosition())) return;
  const auto at = whole_.at(e.position.x - static_cast<float>(song().getX()));
  if (dragsView_) {
    desk_.moveTimeline([&](Timeline& t) { t.scrollBy((static_cast<double>(at) - grabbed_ - static_cast<double>(t.left())) / t.samplesPerPoint()); });
    return;
  }
  desk_.studio.workstation().seek(std::max<std::int64_t>(0, desk_.timeline.snapped(at)));
  desk_.moveTimeline([&](Timeline& t) { t.follow(at); });
}

}  // namespace t3k::ui::track
