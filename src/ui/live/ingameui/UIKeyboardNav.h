// license:GPLv3+

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace VPX::InGameUI::KeyboardNav
{

enum class NavKey
{
   Up,
   Down,
   Left,
   Right,
   Tab,
   Enter,
   Space,
   Escape,
   Backspace,
   Slash,
   LetterF,
   LetterS,
   Other
};

enum class NavAction
{
   None,
   MovePrev,
   MoveNext,
   AdjustDec,
   AdjustInc,
   Activate,
   Back,
   FocusFilter,
   TabPrev,
   TabNext,
   Save
};

struct KeyModifiers
{
   bool shift = false;
   bool ctrl = false;
   bool alt = false;
   bool super = false;
};

struct NavContext
{
   bool textInputActive = false;
   bool buttonCaptureActive = false;
   bool hasQuickFilter = false;
   bool popupActive = false;
};

enum class SaveIndicatorKind
{
   None,
   UnsavedChanges,
   SavedToast
};

// Pure state machine for page save-status UI feedback:
// - Shows UnsavedChanges whenever a saveable page has modified settings
// - Shows a brief SavedToast (default 2.0s, fading out over the final 0.5s) after a save
// - Immediately clears any SavedToast if the page becomes modified again
struct SaveIndicatorState
{
   static constexpr float kDefaultSavedToastDurationS = 2.0f;
   static constexpr float kDefaultSavedToastFadeS = 0.5f;

   float savedToastRemainingS = 0.f;
   float savedToastDurationS = kDefaultSavedToastDurationS;

   void OnSaved(float durationS = kDefaultSavedToastDurationS);
   void OnModified();
   void Update(float elapsedS, bool isModified);
   void Reset();

   SaveIndicatorKind GetKind(bool isModified, bool canSave) const;
   float GetSavedToastAlpha() const;
};

// Maps a keyboard key press to a high-level UI navigation action.
// Returns NavAction::None when a text input or button-capture modal owns keyboard input.
NavAction MapKeyToNavAction(NavKey key, KeyModifiers mods, const NavContext& ctx);

struct TextInputKeyResult
{
   bool exitTextInput = false;
   bool clearFilter = false;
   bool focusFirstListItem = false;
};

// Evaluates a key press while a single-line text input (such as the Quick Filter search bar) is active.
// Typing and editing keys stay inside the text input; Down, Tab, Enter, and Escape exit cleanly to list navigation.
TextInputKeyResult EvaluateTextInputKey(NavKey key, bool hasText);

// Returns whether a fallback keyboard key should be suppressed because it is already bound to an
// action that fires while the UI is open. Keys bound only to gameplay actions (e.g. Space -> CenterNudge)
// are NOT suppressed so standard keyboard navigation always works.
bool ShouldSuppressFallbackKey(bool isBoundToUIActiveAction);

// Key repeat delay in milliseconds for held navigation keys (0 -> 500ms, 1 -> 250ms, 2+ -> 125ms).
uint32_t GetRepeatDelayMs(int repeatCount);

// Edge-detection helper for keyboard navigation keys with suppression support when modals or
// text inputs own focus (prevents key-bleed on the frame a modal or text input closes).
struct KeyEdgeLatch
{
   bool wasDown = false;

   // Updates the latch and returns true only on a fresh rising edge (not down -> down).
   bool Update(bool isDown);

   // Marks the key as already consumed so holding it across a modal/text-input close will not re-fire.
   void Suppress();

   void Reset();
};

// Defers bare keyboard modifier keys (LShift/RShift/LCtrl/RCtrl, which VPX binds by default to
// Flipper/Magna actions) while InGameUI is open so modifier chords like Shift+Left/Right,
// Shift+Tab, Ctrl+Tab, and Ctrl+Shift+Tab never misfire Flipper/Magna actions, while standalone
// taps and holds still work for keyboard-only flipper navigation.
struct ModifierChordGuard
{
   bool active = false;
   uint64_t pressTimeMs = 0;
   bool chordConsumed = false;
   bool holdFired = false;

   void OnPress(uint64_t nowMs, bool otherModifierOrChordKeyDown = false);
   void OnChordKeyPressed();
   bool UpdateHold(uint64_t nowMs, uint32_t holdThresholdMs = 250);
   bool OnRelease();
   bool IsContinuousHoldActive() const { return active && holdFired && !chordConsumed; }
   void Reset();
};

struct NavItemDesc
{
   bool selectable = false;
   bool isInteractive = false;
   bool isFooterAction = false;
   bool isEnabled = true;
};

struct NavItemIdentity
{
   int type = 0;
   std::string label;
   std::string path;
   std::string propGroup;
   std::string propId;
   bool selectable = false;
};

// Resolves the selected item index after a dynamic page rebuild (e.g. toggling Cabinet/VR mode
// or changing Output mode), preserving focus on the exact same control even when items are
// inserted or removed above it so focus never backpedals or jumps unexpectedly.
int ResolveFocusIndexAfterRebuild(const std::vector<NavItemIdentity>& rebuiltItems, const NavItemIdentity& previousItem, int previousIndex);

// Selects a sensible default focus index when a page, wizard step, or modal opens:
// prefers the first enabled interactive control, falling back to the first enabled selectable item
// (e.g. scrollable Markdown on read-only pages). Returns -1 if no item is selectable.
int FindInitialFocusIndex(const std::vector<NavItemDesc>& items);

// Moves focus vertically (direction < 0 = previous, direction > 0 = next) across enabled selectable items.
// Supports wrapping or clamping at the ends. Returns -1 if no selectable item exists.
int StepFocusIndex(const std::vector<NavItemDesc>& items, int currentIndex, int direction, bool wrap = true);

// Moves focus horizontally across enabled footer actions (e.g. Previous / Next / Finish, or Reset / Undo / Save).
// Returns -1 if currentIndex is not an enabled footer action; otherwise returns the new footer index.
int StepHorizontalGroupIndex(const std::vector<NavItemDesc>& items, int currentIndex, int direction, bool wrap = true);

// Moves focus across top-bar tabs, skipping non-activatable entries (such as title-only tabs).
// Returns -1 if no tab is activatable.
int StepActivatableTabIndex(const std::vector<bool>& activatableTabs, int currentIndex, int direction, bool wrap = true);

// Finds the first activatable tab index (preferring preferredIndex if activatable), or -1 if none.
int FindValidTabIndex(const std::vector<bool>& activatableTabs, int preferredIndex);

// Steps an enum index in [0, count - 1] with wrap-around. Returns 0 when count <= 0.
int StepEnumIndex(int currentIndex, int count, int direction);

// Steps an integer slider value clamped to [minVal, maxVal].
int StepIntValue(int currentValue, int minVal, int maxVal, int step, int direction);

// Steps a floating-point slider value snapped to the step grid and clamped to [minVal, maxVal].
float StepFloatValue(float currentValue, float minVal, float maxVal, float step, float direction);

enum class ChromeNavLevel
{
   TopTabs,
   SideRail,
   PageItems
};

struct ChromeNavState
{
   ChromeNavLevel level = ChromeNavLevel::PageItems;
   int tabIndex = -1;
   int railIndex = -1;
   int itemIndex = -1;
};

struct ChromeNavLayout
{
   std::vector<bool> activatableTabs;
   std::vector<bool> categoryTabs;
   int railCount = 0;
   std::vector<NavItemDesc> items;
   bool isSubPageOrPopup = false;
   bool hasChrome = true;
};

enum class ChromeNavOutcome
{
   None,
   FocusMoved,
   ActivateTab,
   ActivateRail,
   ActivateItem,
   AdjustItemDec,
   AdjustItemInc,
   NavigateBackPage,
   CloseUI,
   SwitchCategoryTab
};

// Pure state-machine transition for keyboard navigation inside the multi-level desktop chrome.
ChromeNavOutcome ApplyChromeNavAction(ChromeNavState& state, NavAction action, const ChromeNavLayout& layout);

struct FrontendInputGate
{
   bool inGameUIOpened = false;
   bool editorUIOpened = false;
   bool updatePromptOpened = false;
   bool modalPopupOpened = false;
   bool textInputActive = false;
   bool tableLoading = false;
   bool jukeboxInputSuppressed = false;
   bool tableBrowserOpened = false; // Dedicated Table Browser view (a layer above the frontend)
};

// Strict input isolation: returns true ONLY when no Settings/Wizard/Editor/Updater/Modal overlay owns input.
bool ShouldFrontendHandleInput(const FrontendInputGate& gate);

enum class PageItemKind
{
   Label,
   Markdown,
   Runnable,
   Navigation,
   ActionInputMapping,
   PropertySlider,
   PropertyEnum,
   PropertyBool,
   PropertyString,
   FooterAction,
   Back
};

struct ArrowAdjustPolicy
{
   bool allowInitialAdjust = false;
   bool allowContinuousAdjust = false;
   bool stepHorizontalFooter = false;
   bool moveToSideRail = false;
};

// Defines what keyboard Left/Right Arrow may do on a focused PageItems control.
// Runnable items (e.g. "Play" on FrontendTablePage) NEVER execute on Left/Right Arrow,
// non-adjustable items move focus to the left SideRail on Left Arrow, and discrete controls
// never run continuous-hold adjustment.
ArrowAdjustPolicy EvaluateKeyboardArrowOnPageItem(PageItemKind kind, int direction);

// Returns whether a keyboard key should route directly through InGameUI's unified keyboard navigation.
// Standard arrow keys, Tab/Shift+Tab, and modifier tab-switching chords are NEVER suppressed by
// UIUp/UIDown/UILeft/UIRight or other UI bindings because InGameUI handles them directly.
bool ShouldUseDirectKeyboardNavKey(NavKey key, KeyModifiers mods, bool isBoundToNonArrowUIAction);

// Focus stack preserving each page/modal's navigation state across push/pop transitions.
struct FocusFrame
{
   std::string pageId;
   ChromeNavLevel level = ChromeNavLevel::PageItems;
   int selectedItem = -1;
   int railIndex = -1;
   int tabIndex = -1;
};

class FocusStack
{
public:
   void Clear();
   bool Empty() const { return m_frames.empty(); }
   size_t Size() const { return m_frames.size(); }

   void Push(const FocusFrame& frame);
   bool Pop(FocusFrame& outRestored);
   FocusFrame* Top();
   const FocusFrame* Top() const;

   // Updates the current top frame's selected item index (no-op if empty).
   void UpdateTopSelection(int selectedItem, ChromeNavLevel level);

private:
   std::vector<FocusFrame> m_frames;
};

// Maps a 2D physical screen coordinate (x, y) to rotated UI space matching LiveUI::AddMousePosEvent
// (rotate: 0 = 0 deg, 1 = 90 deg, 2 = 180 deg, 3 = 270 deg).
// Keyboard arrow directions in rotated UI space are invariant (Up/Down/Left/Right always match
// visual reading order because ImGui's layout space is already rotated).
struct Vec2f
{
   float x = 0.f;
   float y = 0.f;
};

Vec2f TransformPhysicalPointToUI(Vec2f physicalPt, Vec2f uiDisplaySize, int uiRotateQuarterTurns);

// Maps a physical direction to visual UI direction. Because VPX rotates the UI layout itself by
// m_rotate * 90 deg so text is upright for the viewer, keyboard arrows always map 1:1 to visual UI directions.
NavKey MapKeyboardDirectionForRotation(NavKey key, int uiRotateQuarterTurns);

}
