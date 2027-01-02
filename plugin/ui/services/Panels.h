// Which panels stand beside the bench and how wide they are: the user's
// arrangement of the workspace, remembered for the next start.
#pragma once

#include <juce_core/juce_core.h>

#include "UiPrefs.h"
#include "core/Workspace.h"

namespace t3k::ui {

class Panels {
public:
  struct Listener {
    virtual ~Listener() = default;
    virtual void panelsChanged() = 0;
  };
  enum class Id { library, inspector, console, tray, macros };

  explicit Panels(UiPrefs& prefs)
      : prefs_(prefs),
        library_{"studio.library", prefs.getBool("studio.library", false),
                 prefs.get("studio.libraryWidth").getIntValue(), workspace::kLibrary},
        inspector_{"studio.inspector", prefs.getBool("studio.inspector", false),
                   prefs.get("studio.inspectorWidth").getIntValue(), workspace::kInspector},
        console_{"studio.console", prefs.getBool("studio.console", true), 0, {}},
        tray_{"studio.tray", prefs.getBool("studio.tray", false), 0, {}},
        macros_{"studio.macros", prefs.getBool("studio.macros", false), 0, {}} {}

  bool isOpen(Id id) const { return get(id).open; }
  int width(Id id) const { return get(id).width; }

  void setOpen(Id id, bool open) {
    auto& panel = get(id);
    if (panel.open == open) return;
    panel.open = open;
    prefs_.setBool(panel.key, open);
    changed();
  }
  void toggle(Id id) { setOpen(id, !isOpen(id)); }

  // A divider while it is dragged; keep() stores where it was let go.
  void setWidth(Id id, int width) {
    auto& panel = get(id);
    width = juce::jlimit(panel.limits.least, panel.limits.most, width);
    if (panel.width == width) return;
    panel.width = width;
    changed();
  }
  void keepWidth(Id id) { prefs_.set(juce::String(get(id).key) + "Width", juce::String(get(id).width)); }
  void resetWidth(Id id) {
    setWidth(id, get(id).limits.preferred);
    keepWidth(id);
  }

  void addListener(Listener* l) { listeners_.add(l); }
  void removeListener(Listener* l) { listeners_.remove(l); }

private:
  struct State {
    State(const char* k, bool isOpen, int w, workspace::Panel l)
        : key(k), open(isOpen), width(w > 0 ? juce::jlimit(l.least, l.most, w) : l.preferred), limits(l) {}
    const char* key;
    bool open;
    int width;
    workspace::Panel limits;
  };
  const State& get(Id id) const {
    return id == Id::library ? library_ : id == Id::inspector ? inspector_ : id == Id::console ? console_ : id == Id::tray ? tray_ : macros_;
  }
  State& get(Id id) { return const_cast<State&>(std::as_const(*this).get(id)); }
  void changed() {
    listeners_.call([](Listener& l) { l.panelsChanged(); });
  }

  UiPrefs& prefs_;
  State library_, inspector_, console_, tray_, macros_;
  juce::ListenerList<Listener> listeners_;
};

}  // namespace t3k::ui
