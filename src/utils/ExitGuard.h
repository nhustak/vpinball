// license:GPLv3+

#pragma once

// Quit guard while a table import / install is unpacking or moving files: a quit request (Exit or Esc in
// the frontend, closing the window, a Stream Deck Esc, the tray menu) shows "Installing <table>... n%"
// with Wait (default: quit automatically once the install is done), Quit after this file (the install
// stops after the current file, is rolled back and resumed on the next start) and Force quit (VPX quits
// now: the staged files never look installed and the install is resumed on the next start). Exit / Esc
// in the dialog cancels the quit. Downloads that are only watched never block a quit.
//
// Pure state machine (no UI): the dialog is driven by keyboard and cabinet commands, unit tested.

#include <cstdint>
#include <string>
#include <vector>

namespace VPX
{

class ExitGuard final
{
public:
   enum class Phase : uint8_t
   {
      Idle,            // No quit pending
      Asking,          // Dialog: Wait / Quit after this file / Force quit
      WaitingForImport,// Quit as soon as the install is done (dialog shows progress, Force quit / Cancel)
      WaitingForFile,  // Quit once the install stopped after its current file
   };
   enum class Choice : uint8_t
   {
      Wait,
      QuitAfterFile,
      ForceQuit,
      CancelQuit,
   };
   enum class Effect : uint8_t
   {
      None,
      QuitNow,           // Proceed with the quit that was requested
      StopAfterFile,     // Ask the importer to stop after its current file (then QuitNow follows)
      AbortAndQuitNow,   // Ask the importer to abort (rollback / resume next start) and quit right away
      Closed,            // Quit cancelled: dialog closed, VPX keeps running
   };
   enum class Command : uint8_t // Keyboard / cabinet commands (same mapping as the update prompt)
   {
      None,
      Prev,
      Next,
      Activate,
      Dismiss,
   };

   // A quit was requested. True: nothing is installing, quit now. False: the dialog is shown (or already shown).
   bool OnQuitRequest(bool importActive);
   // Called every frame while the dialog is up: quits once the install is done (Wait is the default, so an
   // install finishing while the user has not chosen yet also quits)
   Effect Update(bool importActive);
   Effect OnCommand(Command command, bool importActive);
   Effect Choose(Choice choice, bool importActive);

   Phase GetPhase() const { return m_phase; }
   bool IsOpen() const { return m_phase != Phase::Idle; }
   // Buttons of the current phase, in focus order, and the focused one
   std::vector<Choice> Choices() const;
   int Focus() const { return m_focus; }
   Choice FocusedChoice() const;
   static const char* ChoiceLabel(Choice choice);

   // "Installing <table>... 42%"
   static std::string Title(const std::string& tableName, int percent);
   static int Percent(uint64_t done, uint64_t total);

private:
   Effect Finish(Effect effect);
   Phase m_phase = Phase::Idle;
   int m_focus = 0;
};

}
