// Everything the views share, owned by the editor for its lifetime. Views
// take a `Services&`, subscribe to the stores they need and call their
// actions; nothing here is global, so two editors in one process (two plugin
// instances) never see each other's state.
#pragma once

#include "AudioDeviceStore.h"
#include "AutoMeasure.h"
#include "Banners.h"
#include "BlockHealth.h"
#include "BrowserState.h"
#include "ChainStore.h"
#include "ConnectionGate.h"
#include "Groups.h"
#include "HintBus.h"
#include "ImageLoader.h"
#include "Lab.h"
#include "LocalFiles.h"
#include "MacroLearn.h"
#include "MeterStore.h"
#include "MidiMapStore.h"
#include "ModelLoads.h"
#include "Panels.h"
#include "Pointer.h"
#include "Practice.h"
#include "PresetStore.h"
#include "Studio.h"
#include "Toast.h"
#include "T3kConfig.h"
#include "ToneAudition.h"
#include "ToneIdentity.h"
#include "ToneLoadFlow.h"
#include "ToneSession.h"
#include "UiClock.h"
#include "UiPrefs.h"
#include "UpdateCheck.h"
#include "Zoom.h"
#include "backend/Backend.h"

namespace t3k::ui {

// What the window around the root provides (NativeEditor in the plugin, the
// testbed window in the testbed).
class Shell {
public:
  virtual ~Shell() = default;
  // Whether the window is Studio's own, to put on the whole screen.
  virtual bool canFillScreen() const { return false; }
  virtual void toggleFillScreen() {}
};

class Services {
public:
  // `prefs` outlives the services (the session persists its tokens there,
  // so the editor owns it first). `updateNotice` is the build's
  // T3K_UPDATE_NOTICE unless a shell (the testbed) decides otherwise.
  Services(Backend& b, ToneSession& t, Shell& s, UiPrefs& p, bool updateNotice = config::kUpdateNoticeEnabled)
      : backend(b),
        session(t),
        shell(s),
        prefs(p),
        hints(prefs),
        chain(b, clock),
        macroLearn(b, chain),
        meters(b, clock),
        health(b, clock, chain, meters),
        presets(b, chain),
        audioDevice(b),
        banners(audioDevice, meters, prefs),
        midiMap(b),
        autoBalance(b, toast, AutoMeasure::Kind::balance),
        autoAlign(b, toast, AutoMeasure::Kind::align),
        localFiles(chain, toast),
        modelLoads(chain, t),
        identity(chain, t),
        groups(b, chain, identity, p),
        connection(t),
        audition(chain, t, toast),
        loadFlow(chain, connection, t, audition, browser),
        updates(t, prefs, b.pluginVersion(), updateNotice),
        zoom(p),
        panels(p),
        studio(b, clock, p, audioDevice, toast),
        practice(studio, p, toast) {}

  Backend& backend;
  ToneSession& session;
  Shell& shell;
  UiPrefs& prefs;
  UiClock clock;  // before the stores and feeds that subscribe to it
  HintBus hints;
  ChainStore chain;
  MacroLearn macroLearn;  // which control a macro is to hold
  MeterStore meters;
  BlockHealth health;  // what is wrong with a block
  PresetStore presets;
  AudioDeviceStore audioDevice;
  BannerStore banners;
  MidiMapStore midiMap;
  Toast toast;
  AutoMeasure autoBalance;
  AutoMeasure autoAlign;
  ImageLoader images;
  BrowserState browser;
  LocalFiles localFiles;
  ModelLoads modelLoads;
  ToneIdentity identity;
  Groups groups;  // saved runs of blocks
  ConnectionGate connection;
  ToneAudition audition;
  ToneLoadFlow loadFlow;
  UpdateCheck updates;
  Zoom zoom;
  Panels panels;
  Pointer pointer;
  Studio studio;
  Practice practice;
  Lab lab;
  // The Settings screen, from any view (PluginRoot sets it).
  std::function<void()> openSettings;
};

}  // namespace t3k::ui
