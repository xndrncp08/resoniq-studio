#include "Timeline.h"

#include <algorithm>
#include <cmath>

namespace t3k::ui::track {

namespace {
constexpr double kFewestBars = 8.0;  // in view of an empty session
}

void Timeline::setWidth(int width) {
  if (width == width_ || width <= 0) return;
  const bool first = width_ == 0;
  width_ = width;
  if (first) showAll();
  else place(left_);
}

void Timeline::setTempo(resoniq::Tempo tempo, double sampleRate) {
  tempo_ = tempo;
  rate_ = sampleRate;
}

void Timeline::place(double left) {
  // Up to a quarter of the page before the end, so there is always tape in view.
  const double last = std::max(0.0, static_cast<double>(end_) - 0.25 * width_ * scale_);
  left_ = juce::jlimit(-kLead * scale_, std::max(-kLead * scale_, last), left);
}

void Timeline::zoomBy(double factor, double aroundX) {
  const double widest = std::max(static_cast<double>(end_) * 1.2, kFewestBars * 4.0 * bar()) / std::max(1, width_);
  const double under = left_ + aroundX * scale_;
  scale_ = juce::jlimit(kClosest, std::max(kClosest, widest), scale_ / factor);
  place(under - aroundX * scale_);
}

void Timeline::scrollBy(double points) { place(left_ + points * scale_); }

void Timeline::show(std::int64_t start, std::int64_t end) {
  if (width_ <= 0) return;
  scale_ = std::max(kClosest, static_cast<double>(std::max<std::int64_t>(1, end - start)) / std::max(1, width_ - 3 * kLead));
  left_ = static_cast<double>(start) - kLead * scale_;
}

void Timeline::showAll() {
  show(0, std::max(static_cast<std::int64_t>(static_cast<double>(end_) * 1.02), static_cast<std::int64_t>(kFewestBars * bar())));
}

bool Timeline::follow(std::int64_t position) {
  const double at = x(static_cast<double>(position));
  if (at >= 0.0 && at < width_) return false;
  left_ = std::max(-kLead * scale_, static_cast<double>(position) - 0.08 * width_ * scale_);
  return true;
}

double Timeline::step(double apart) const {
  const double least = apart * scale_;
  double bars = bar();
  while (bars < least) bars *= 2.0;
  if (bars > bar() || beat() < least) return bars;
  double part = beat();
  while (part / 2.0 >= least && part > beat() / 16.0) part /= 2.0;
  return part;
}

std::int64_t Timeline::snapped(std::int64_t position) const {
  const double s = snapStep();
  return std::max<std::int64_t>(0, std::llround(std::round(static_cast<double>(position) / s) * s));
}

juce::String Timeline::label(double position) const {
  const auto beats = static_cast<int>(std::llround(std::floor(position / beat() + 1.0e-6)));
  const int bar = beats / tempo_.beatsPerBar + 1, in = beats % tempo_.beatsPerBar;
  return in == 0 ? juce::String(bar) : juce::String(bar) + "." + juce::String(in + 1);
}

}  // namespace t3k::ui::track
