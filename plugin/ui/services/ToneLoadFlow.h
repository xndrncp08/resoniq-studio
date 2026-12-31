// The "get a tone into the chain" flow (port of useToneLoadFlow.ts): the
// add (+) and swap entry points that open the tone browser, and the landing
// that routes a resolved tone into the remembered slot or block. The web
// parked the pending targets in sessionStorage to survive the OAuth
// redirect; this process does not reload across it, so they are fields here.
//
// While the browser is open a tone can be auditioned at the same target
// (ToneAudition): heard in the chain, then kept by picking it, or dropped
// by stopping it, picking another, or leaving the browser.
//
// The flow also decides where the browser opens. An add opens it where it
// was left. A swap opens it on the search the block's tone was picked from
// (BrowserState's origins, recorded when a pick lands); a block with no
// such record (from a preset, an earlier session) opens it on its gear type
// with every other filter clear, and a block whose gear the filter row does
// not offer (a local file) opens it where it was left.
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "BrowserState.h"
#include "ChainStore.h"
#include "ConnectionGate.h"
#include "ToneAudition.h"
#include "ToneSession.h"

namespace t3k::ui {

class ToneLoadFlow {
public:
  ToneLoadFlow(ChainStore& chain, ConnectionGate& connection, ToneSession& session, ToneAudition& audition,
               BrowserState& browser);
  ~ToneLoadFlow();

  // Open the library; `tones`: on its tones, the only thing that can take a
  // tone's place.
  std::function<void(bool tones)> onBrowse;
  // Something picked is in the chain, as this block.
  std::function<void(const std::string& blockId)> onLanded;

  // The gallery's + / swap and the detail card's ⇄: `targetId` is an insert
  // slot (add there) or a tone block (replace it). A swap needs TONE3000 and
  // passes the connection gate first; pedals and files need nothing. In
  // stereo the active side follows the tapped lane, the fallback for when
  // the slot id goes stale mid-flow.
  void select(ChainSide side, const std::string& targetId);
  // A tone for one of a cabinet's microphones: `slot`, or a new one for -1.
  void selectMic(const std::string& blockId, int slot);
  // The engine would not take what was picked, and says why.
  std::function<void(const juce::String& problem)> onRefused;
  // Abandon the pending target (browser closed without picking, logout,
  // preset load), and with it whatever was auditioning there.
  void clearPendingTargets();

  // A card's play button: hear `tone` at the pending target, or stop it if
  // it is the one auditioning.
  void toggleAudition(const Tone& tone);
  // A card was picked: when its tone is the one auditioning it lands as it
  // plays (true, and the browser closes). Otherwise the caller resolves the
  // pick through the session as usual.
  bool pickAuditioned(const Tone& tone);

  // A pedal from the shelf, at the pending slot or the first free one, or at
  // a place in a lane.
  void addPedal(const FxSpec& pedal);
  void addPedal(const FxSpec& pedal, ChainSide side, int index);
  // A saved group, likewise.
  void addGroup(const juce::String& id, const juce::String& name);
  void addGroup(const juce::String& id, const juce::String& name, ChainSide side, int index);

private:
  void addModel(ChainSide side, const std::string& insertBlockId);
  void swapBlock(const std::string& blockId);
  // A resolved tone landed (a browser pick).
  void toneSelected(const Tone& tone);
  void landed(const std::string& blockId, const juce::String& name);

  ChainStore& chain_;
  ConnectionGate& connection_;
  ToneSession& session_;
  ToneAudition& audition_;
  BrowserState& browser_;
  std::string pendingSwapId_;
  std::string pendingInsertId_;
  struct Mic {
    std::string blockId;
    int slot = -1;
  };
  std::optional<Mic> pendingMic_;
};

}  // namespace t3k::ui
