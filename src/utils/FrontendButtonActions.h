// license:GPLv3+

#pragma once

// Frontend Button Actions: what each cabinet button does on the frontend table select screen.
// Pure logic (no player / settings dependency) so the mapping, the legacy MagnaSaveAction migration
// and the edge detection of the dispatcher can be unit tested.

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace VPX::FrontendButtons
{

// Buttons with a configurable action, in settings / dispatch order
enum class Button
{
   Start,
   LaunchBall,
   LeftMagnaSave,
   RightMagnaSave,
   StagedLeftFlipper,
   StagedRightFlipper,
};
inline constexpr size_t kButtonCount = 6;

// Values of the Frontend.<Button>Action enum settings (stored as int, keep the order)
enum class Action
{
   LaunchTable = 0,
   OpenTableActions = 1,
   OpenMenu = 2,
   JumpByLetter = 3,
   OpenTableBrowser = 4,
   Nothing = 5,
};
inline constexpr int kActionCount = 6;

using Actions = std::array<Action, kButtonCount>;
using Pressed = std::array<bool, kButtonCount>;

const char* ButtonLabel(Button button);  // "Start", "Left MagnaSave", ...
const char* ActionLabel(Action action);  // "Launch table", ... (the setting's option labels)
const char* ActionHint(Action action);   // Short hint bar text: "play", "table actions", "menu", "letter", "browser", ""

// Jump by letter direction: previous for Start and the left buttons, next for the right ones and Launch Ball
int LetterDirection(Button button);

// Default action of each button: Start, Launch Ball and the staged flippers launch the table, the MagnaSaves jump by letter
Action DefaultAction(Button button);
Actions DefaultActions();

// Clamps a stored enum value (out of range values, e.g. from a newer build, fall back to the default)
Action FromStored(Button button, int stored);

// Effective action of a button from its stored setting (nullopt when not set) and the legacy
// Frontend.MagnaSaveAction value (nullopt when not set; 0 = Launch table, 1 = Jump by letter), which
// only applies to the MagnaSave buttons that have no setting of their own yet.
Action Resolve(Button button, std::optional<int> stored, std::optional<int> legacyMagnaSaveAction);

// One thing to do, produced by the dispatcher
struct Command
{
   Action action = Action::Nothing;
   Button button = Button::Start;
   int letterDirection = 0; // JumpByLetter only: -1 / +1
   bool operator==(const Command&) const = default;
};

// Table driven dispatcher with per-button edge detection.
// - Every action except Launch table runs on the press edge.
// - Launch table runs on the release edge of a press that the frontend saw: the button is up again when
//   the table starts, so a single press can neither launch twice nor reach the newly loaded table as a
//   Start / Launch Ball / flipper / MagnaSave press. At most one launch is produced per update.
// - Block() is called while the frontend does not own the input (menu, modal, table loading): held buttons
//   must be released before they act again, and pending launches are cancelled.
class Dispatcher
{
public:
   Dispatcher() { Block(); }
   void Block();
   std::vector<Command> Update(const Pressed& pressed, const Actions& actions);
   bool IsArmed(Button button) const { return m_armed[static_cast<size_t>(button)]; }

private:
   Pressed m_wasPressed {};
   Pressed m_armed {};
};

// Hint bar chips ("Start" -> "play", ...) for the configured actions; Nothing is not shown, both
// MagnaSaves share one "Magna" chip when they do the same thing (Jump by letter shows "letter"), the staged
// flippers are only listed when they do something else than launching the table.
std::vector<std::pair<std::string, std::string>> HintChips(const Actions& actions);

}
