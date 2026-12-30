// license:GPLv3+

#pragma once

// Input layers: exactly one UI layer owns the cabinet buttons and keys at any time, the topmost one.
// Order (top first): auto-updater install screen, quit guard ("Installing <table>... n%"), Table Browser, update prompt, settings / in-game UI
// (incl. editor and key-binding capture), frontend, game. Lower layers never see input while a higher
// layer is shown, and a press is always delivered (with its release) to the layer that owned it when
// it was pressed, so a press that opens or closes a layer is consumed by that transition and never
// reaches the layer below. Pure logic, unit tested with an action x layer-state matrix.

#include <array>
#include <cstddef>
#include <cstdint>

namespace VPX::InputLayers
{

enum class Layer : uint8_t
{
   None,          // Nothing owns input (e.g. a table is loading)
   Game,
   Frontend,
   Settings,      // In-game UI pages (settings, home menu, wizard), editor UI, key-binding capture
   UpdatePrompt,  // "Update available" prompt
   TableBrowser,  // Dedicated full-screen Table Browser view
   UpdateInstall, // Blocking auto-updater install screen
   QuitGuard,     // "Installing <table>... n%" quit dialog (a quit was requested during a table install)
};
const char* LayerName(Layer layer);

struct State
{
   bool updateInstallBlocking = false;
   bool quitGuardOpen = false;
   bool tableBrowserOpen = false;
   bool updatePromptOpen = false;
   bool inGameUIOpen = false;      // A settings / menu page is shown (or still animating out)
   bool editorOpen = false;
   bool buttonCaptureActive = false;
   bool frontendMode = false;      // The mini frontend is the play mode
   bool tablePlaying = false;      // A table is running
   bool tableLoading = false;
};

Layer TopLayer(const State& state);

// Actions the routing cares about
enum class Action : uint8_t
{
   LeftFlipper, RightFlipper, StagedLeftFlipper, StagedRightFlipper, LeftMagna, RightMagna,
   Start, LaunchBall, ExitGame, Menu /* F12 / Open in-game UI */, OpenTableBrowser /* F8 */,
   Enter, Escape, ArrowUp, ArrowDown, ArrowLeft, ArrowRight, Space, Tab, Letter, Credit, Other,
};
inline constexpr size_t kActionCount = static_cast<size_t>(Action::Other) + 1;
const char* ActionName(Action action);

enum class Reaction : uint8_t
{
   Ignore,         // Nobody reacts (dropped)
   Deliver,        // The owner layer handles it as its own input
   OpenTableBrowser,
   OpenSettings,
};

struct Decision
{
   Layer target = Layer::None; // The one layer that reacts (None when dropped)
   Reaction reaction = Reaction::Ignore;
};

// What a press does in a given layer state: exactly one layer reacts (or none)
Decision RoutePress(const State& state, Action action);

// Global action policy: may F8 open the Table Browser in this state?
bool CanOpenTableBrowser(const State& state);

// "Update available" prompt and quit guard dialog driven by the cabinet: flippers / MagnaSaves / arrows move between its buttons,
// Start / Launch Ball / Enter press the focused one, Exit / Esc means "Later"
enum class PromptCommand : uint8_t
{
   None,
   Prev,
   Next,
   Activate,
   Dismiss,
};
PromptCommand MapPromptInput(Action action);

// Remembers which layer owned each press so its release goes to the same layer, and only while that
// layer is still on top (a release after a transition is consumed by the transition)
class PressOwnership final
{
public:
   static constexpr size_t kMaxIds = 256;
   // Returns the layer that receives this press / release (Layer::None = drop)
   Layer OnPress(size_t id, Layer top);
   Layer OnRelease(size_t id, Layer top);
   Layer OwnerOf(size_t id) const { return id < kMaxIds ? m_owner[id] : Layer::None; }
   void Reset() { m_owner.fill(Layer::None); }

private:
   std::array<Layer, kMaxIds> m_owner {};
};

}
