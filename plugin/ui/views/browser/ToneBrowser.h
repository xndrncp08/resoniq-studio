// The library panel: TONE3000 beside the bench. A pinned head (its name and
// ×, the search box, the filter bar) and a paginator pinned at the foot,
// with the cards (or loading dots / empty copy / an error with Try again)
// scrolling between them, fading out under both. The query, filter row and
// last page live in the BrowserState, so the panel comes back as it was
// left. One column of cards, and another for every kMinCardWidth the panel
// is pulled out by.
//
// Searching needs a TONE3000 session. Signed out, the screen is a preview
// instead: the gear chips alone over TONE3000's trending feed (GET
// /tones/trending, which takes no token), and under the cards a sign-in
// call to action. A card leads to a sign-in page of its own (a ← in the
// head, the prompt centred); either CTA starts the browse-intent login, which
// comes straight back here signed in. Signed in, every query goes to the
// TONE3000 API through the session; native is only involved for the final
// load (selectTone), after which the panel is ready for the next one,
// and for auditioning: a card's play button plays its tone in the chain
// (ToneLoadFlow::toggleAudition) until it is stopped, another starts, a
// card is picked or the browser closes.
//
// Signed in, the search box ends in an Audio button, which asks for the
// Search by Audio dialog (onSearchByAudio). The dialog hands back
// an AudioSearch (startAudioSearch), which stands where the text search
// did: the box shows the clip as a chip, the filter row keeps only what
// that search narrows by, and the results are one unpaginated screen of the
// nearest tones (POST /models/similar). The chip's × goes back to the
// catalog. A results request that fails leaves the cards as they were and
// turns the chip into "Search failed. Try Again". A sign-out drops the
// search.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "AudioSearchField.h"
#include "BrowserPrompt.h"
#include "FilterBar.h"
#include "Paginator.h"
#include "ToneCard.h"
#include "core/AsyncScope.h"
#include "services/Services.h"
#include "widgets/BackLink.h"
#include "widgets/BusyOverlay.h"
#include "widgets/DragScroller.h"
#include "widgets/IconButton.h"
#include "widgets/LoadingDots.h"
#include "widgets/PillButton.h"
#include "widgets/TextField.h"
#include "widgets/AccessibleGroup.h"

namespace t3k::ui {

class ToneBrowser : public juce::Component,
                    private ToneSession::Listener,
                    private ToneAudition::Listener {
public:
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::groupHandler(*this); }
  static constexpr int kHeader = 40, kPadBottom = 12;
  static constexpr int kPadX = 16;
  static constexpr int kGridGap = 12;
  // Another column of cards once each can be this wide: 300 leaves a title
  // room to wrap beside the artwork.
  static constexpr int kMinCardWidth = 300;
  static constexpr int kPageSize = 12;
  static constexpr int kSearchHeight = 36;

  explicit ToneBrowser(Services& services);
  ~ToneBrowser() override;

  // The × in the head.
  std::function<void()> onClose;
  // The preview's sign-in CTAs: the browse-intent login that comes back here.
  std::function<void()> onSignIn;
  // The Audio button: open the Search by Audio dialog.
  std::function<void()> onSearchByAudio;

  // The dialog's result: search with this recording, from a clean query.
  void startAudioSearch(AudioSearch search);
  // The last pick is in the chain: the cards take another.
  void pickLanded();

  // The results list: the panel's main scroller.
  DragScroller& scroller() { return *scroller_; }

  void paint(juce::Graphics& g) override;
  void paintOverChildren(juce::Graphics& g) override { paintScrollFades(g); }
  void resized() override;

private:
  class Content;
  static constexpr int kHeaderGap = 10;  // head → search → filters
  // Filters → first row, and last row → paginator (or the bottom).
  static constexpr int kContentPadTop = 14, kContentPadBottom = 16;
  static constexpr int kPickErrorGap = 16;
  static constexpr int kDotsPadY = 64;
  static constexpr int kEmptyPadY = 48;
  static constexpr int kCopyMaxWidth = 420, kErrorMaxWidth = 340;

  void sessionChanged() override;
  void authFlowChanged() override;
  void auditionChanged() override;

  bool signedOut() const { return !services_.session.authenticated(); }
  // The signed-out screen: the trending preview, or its sign-in page.
  bool preview() const { return signedOut() && !authPending(); }
  // Pre-mounted while an OAuth return still resolves its code exchange.
  bool authPending() const { return services_.session.authPending(); }
  // The search box's text becomes the query (Enter, ×, Escape).
  void submit();
  void queryChanged();
  void setPage(int page);
  // The search page for the query (signed in), or the trending feed for
  // its gear (signed out).
  void fetch();
  void fetchTrending();
  void fetchSimilar();
  // A search by audio is in force (it needs the session).
  bool byAudio() const { return state_.audio.has_value() && !signedOut(); }
  void removeAudioSearch();
  void syncAudioButton();
  void pageLoaded(TonePage page);
  void pageFailed();
  void pick(const Tone& tone);
  // A card's play button and glow, from the audition.
  void syncAudition(ToneCard& card);
  // Resolve a pick through the session; the load flow lands it.
  void select(const Tone& tone);
  // The line over the cards: a failed pick, else a failed audition.
  const juce::String& errorLine() const { return pickError_.isNotEmpty() ? pickError_ : services_.audition.error(); }
  // The preview's card click: the sign-in page, and ← back to the cards.
  void setSignInPageShown(bool shown);
  void rebuildCards();
  void rebuildBody();
  void layoutContent();
  void paintScrollFades(juce::Graphics& g);
  const char* emptyCopy() const;

  Services& services_;
  BrowserState& state_;
  AsyncScope scope_;       // the component's lifetime (picks)
  AsyncScope fetchScope_;  // the current page request

  // This visit's state; the rest is in state_.
  bool loading_ = true;
  bool error_ = false;
  bool signInPage_ = false;  // the preview's card-click page
  std::optional<int> pickingId_;
  juce::String pickError_;

  IconButton close_{Icon::X, 24, 14};
  BackLink signInBack_;  // the sign-in page's ←: back to the cards

  TextField search_;
  AudioSearchField audioField_;  // in the search box's place during a search by audio
  AudioButton audioButton_;      // at the right end of whichever shows
  FilterBar filters_;
  std::unique_ptr<DragScroller> scroller_;
  std::unique_ptr<Content> content_;
  std::vector<std::unique_ptr<ToneCard>> cards_;
  std::unique_ptr<BusyOverlay> gridBusy_;
  std::unique_ptr<BrowserPrompt> bodyPrompt_;    // the sign-in page, or the fetch error
  std::unique_ptr<BrowserPrompt> footerPrompt_;  // the preview's CTA under the cards
  LoadingDots dots_;
  Paginator paginator_;
};

}  // namespace t3k::ui
