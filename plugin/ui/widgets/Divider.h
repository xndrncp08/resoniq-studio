// The edge between the bench and a docked panel: drag it, move it with the
// arrow keys, double-click it for the panel's usual width. It lies over the
// panel's own hairline, so at rest there is nothing to see.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

#include "core/Theme.h"
#include "core/Workspace.h"
#include "widgets/Accessible.h"

namespace t3k::ui {

class Divider : public juce::Component {
public:
  static constexpr int kGrab = 9, kStep = 16;

  // `side` is the way the panel grows: +1 towards the right (a panel on the
  // left of its divider), -1 towards the left.
  Divider(const juce::String& name, int side) : side_(side) {
    setName(name);
    setTitle(name);
    setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
  }

  std::function<int()> width;           // the panel's, now
  std::function<void(int)> onDrag;      // the width asked for
  std::function<void()> onDone, onReset;

  void paint(juce::Graphics& g) override {
    if (!isMouseOverOrDragging() && !hasKeyboardFocus(false)) return;
    g.setColour(theme::kAmber.withAlpha(isMouseButtonDown() ? 1.0f : 0.6f));
    g.fillRect(juce::Rectangle<float>(2, static_cast<float>(getHeight())).withCentre(getLocalBounds().toFloat().getCentre()));
  }
  void mouseEnter(const juce::MouseEvent&) override { repaint(); }
  void mouseExit(const juce::MouseEvent&) override { repaint(); }
  void mouseDown(const juce::MouseEvent& e) override {
    from_ = width ? width() : 0;
    pressX_ = e.getEventRelativeTo(getParentComponent()).x;
    repaint();
  }
  void mouseDrag(const juce::MouseEvent& e) override {
    // Against the parent: the divider itself moves as the panel does.
    auto* parent = getParentComponent();
    if (parent == nullptr || !onDrag || !e.mouseWasDraggedSinceMouseDown()) return;
    onDrag(from_ + side_ * (e.getEventRelativeTo(parent).x - pressX_));
  }
  void mouseUp(const juce::MouseEvent& e) override {
    if (e.mouseWasDraggedSinceMouseDown() && onDone) onDone();
    repaint();
  }
  void mouseDoubleClick(const juce::MouseEvent&) override {
    if (onReset) onReset();
  }
  bool keyPressed(const juce::KeyPress& key) override {
    const int dir = key == juce::KeyPress::rightKey ? 1 : key == juce::KeyPress::leftKey ? -1 : 0;
    if (dir == 0 || !width || !onDrag) return false;
    onDrag(width() + side_ * dir * kStep);
    if (onDone) onDone();
    return true;
  }
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
    a11y::Spec spec;
    spec.role = juce::AccessibilityRole::slider;
    struct Width : juce::AccessibilityRangedNumericValueInterface {
      explicit Width(Divider& d) : edge(d), limits(d.side_ > 0 ? workspace::kLibrary : workspace::kInspector) {}
      bool isReadOnly() const override { return false; }
      double getCurrentValue() const override { return edge.width ? edge.width() : 0; }
      AccessibleValueRange getRange() const override {
        return {{static_cast<double>(limits.least), static_cast<double>(limits.most)}, kStep};
      }
      void setValue(double next) override {
        if (!edge.onDrag || !std::isfinite(next)) return;
        edge.onDrag(juce::roundToInt(std::clamp(next, double(limits.least), double(limits.most))));
        if (edge.onDone) edge.onDone();
        a11y::valueChanged(edge);
      }
      Divider& edge;
      workspace::Panel limits;
    };
    spec.interfaces.value = std::make_unique<Width>(*this);
    spec.title = [this] { return getTitle(); };
    spec.help = [this] { return getHelpText(); };
    return a11y::handler(*this, std::move(spec));
  }

private:
  int side_, from_ = 0, pressX_ = 0;
};

}  // namespace t3k::ui
