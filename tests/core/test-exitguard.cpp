// license:GPLv3+

// Quit guard while a table install runs: Wait / Quit after this file / Force quit, keyboard and cabinet driven

#include "utils/ExitGuard.h"

#include "doctest.h"

using VPX::ExitGuard;
using Phase = ExitGuard::Phase;
using Choice = ExitGuard::Choice;
using Effect = ExitGuard::Effect;
using Command = ExitGuard::Command;

TEST_CASE("ExitGuard: no install running quits right away")
{
   ExitGuard g;
   CHECK(g.OnQuitRequest(false));
   CHECK_FALSE(g.IsOpen());
   CHECK(g.Update(false) == Effect::None);
   CHECK(g.OnCommand(Command::Activate, false) == Effect::None); // Closed dialog ignores input
   CHECK(g.Choose(Choice::ForceQuit, false) == Effect::None);
   CHECK(g.Choices().empty());
}

TEST_CASE("ExitGuard: a quit during an install asks, Wait is the default")
{
   ExitGuard g;
   CHECK_FALSE(g.OnQuitRequest(true));
   CHECK(g.GetPhase() == Phase::Asking);
   CHECK(g.Choices() == std::vector<Choice> { Choice::Wait, Choice::QuitAfterFile, Choice::ForceQuit });
   CHECK(g.FocusedChoice() == Choice::Wait);
   // Repeated quit requests (Esc again, window close again, Stream Deck) never bypass the dialog
   CHECK_FALSE(g.OnQuitRequest(true));
   CHECK_FALSE(g.OnQuitRequest(false));
   CHECK(g.GetPhase() == Phase::Asking);
   // Still installing: nothing happens
   CHECK(g.Update(true) == Effect::None);
   // Activate the default: wait, then quit once the install is done
   CHECK(g.OnCommand(Command::Activate, true) == Effect::None);
   CHECK(g.GetPhase() == Phase::WaitingForImport);
   CHECK(g.Choices() == std::vector<Choice> { Choice::ForceQuit, Choice::CancelQuit });
   CHECK(g.FocusedChoice() == Choice::CancelQuit); // Force quit is never the default
   CHECK(g.Update(true) == Effect::None);
   CHECK(g.Update(false) == Effect::QuitNow);
   CHECK_FALSE(g.IsOpen());
}

TEST_CASE("ExitGuard: install finishing while the dialog is still asking quits (Wait default)")
{
   ExitGuard g;
   CHECK_FALSE(g.OnQuitRequest(true));
   CHECK(g.Update(false) == Effect::QuitNow);
   CHECK(g.GetPhase() == Phase::Idle);
   CHECK(g.Focus() == 0);
}

TEST_CASE("ExitGuard: quit after this file")
{
   ExitGuard g;
   g.OnQuitRequest(true);
   CHECK(g.OnCommand(Command::Next, true) == Effect::None);
   CHECK(g.FocusedChoice() == Choice::QuitAfterFile);
   CHECK(g.OnCommand(Command::Activate, true) == Effect::StopAfterFile);
   CHECK(g.GetPhase() == Phase::WaitingForFile);
   CHECK(g.FocusedChoice() == Choice::CancelQuit);
   CHECK(g.Update(true) == Effect::None);
   CHECK(g.Update(false) == Effect::QuitNow); // Importer stopped (rolled back, resumed next start)
}

TEST_CASE("ExitGuard: force quit from every phase")
{
   for (int path = 0; path < 3; path++)
   {
      INFO(path);
      ExitGuard g;
      g.OnQuitRequest(true);
      if (path == 1)
         g.Choose(Choice::Wait, true);
      if (path == 2)
         CHECK(g.Choose(Choice::QuitAfterFile, true) == Effect::StopAfterFile);
      CHECK(g.Choose(Choice::ForceQuit, true) == Effect::AbortAndQuitNow);
      CHECK_FALSE(g.IsOpen());
   }
   // By navigation: Prev from Wait wraps to Force quit
   ExitGuard g;
   g.OnQuitRequest(true);
   g.OnCommand(Command::Prev, true);
   CHECK(g.FocusedChoice() == Choice::ForceQuit);
   CHECK(g.OnCommand(Command::Activate, true) == Effect::AbortAndQuitNow);
}

TEST_CASE("ExitGuard: Esc / Exit in the dialog cancels the quit, from every phase")
{
   for (int path = 0; path < 3; path++)
   {
      INFO(path);
      ExitGuard g;
      g.OnQuitRequest(true);
      if (path == 1)
         g.Choose(Choice::Wait, true);
      if (path == 2)
         g.Choose(Choice::QuitAfterFile, true);
      CHECK(g.OnCommand(Command::Dismiss, true) == Effect::Closed);
      CHECK_FALSE(g.IsOpen());
      CHECK(g.Update(false) == Effect::None); // Cancelled: the install finishing does not quit anymore
      // A new quit request asks again
      CHECK_FALSE(g.OnQuitRequest(true));
      CHECK(g.FocusedChoice() == Choice::Wait);
   }
   ExitGuard g;
   g.OnQuitRequest(true);
   g.Choose(Choice::Wait, true);
   CHECK(g.OnCommand(Command::Activate, true) == Effect::Closed); // Default button while waiting: Cancel quit
}

TEST_CASE("ExitGuard: focus navigation wraps in both directions and None is ignored")
{
   ExitGuard g;
   g.OnQuitRequest(true);
   const Choice order[] = { Choice::Wait, Choice::QuitAfterFile, Choice::ForceQuit };
   for (int i = 0; i < 7; i++)
   {
      CHECK(g.FocusedChoice() == order[i % 3]);
      g.OnCommand(Command::Next, true);
   }
   for (int i = 0; i < 7; i++)
      g.OnCommand(Command::Prev, true);
   CHECK(g.FocusedChoice() == Choice::Wait);
   CHECK(g.OnCommand(Command::None, true) == Effect::None);
   CHECK(g.GetPhase() == Phase::Asking);
   g.Choose(Choice::Wait, true);
   g.OnCommand(Command::Next, true);
   CHECK(g.FocusedChoice() == Choice::ForceQuit);
   g.OnCommand(Command::Next, true);
   CHECK(g.FocusedChoice() == Choice::CancelQuit);
}

TEST_CASE("ExitGuard: choosing when the install already ended")
{
   ExitGuard g;
   g.OnQuitRequest(true);
   CHECK(g.Choose(Choice::Wait, false) == Effect::QuitNow);
   g.OnQuitRequest(true);
   CHECK(g.Choose(Choice::QuitAfterFile, false) == Effect::QuitNow);
}

TEST_CASE("ExitGuard: labels, title and percent")
{
   CHECK(std::string(ExitGuard::ChoiceLabel(Choice::Wait)) == "Wait");
   CHECK(std::string(ExitGuard::ChoiceLabel(Choice::QuitAfterFile)) == "Quit after this file");
   CHECK(std::string(ExitGuard::ChoiceLabel(Choice::ForceQuit)) == "Force quit");
   CHECK(std::string(ExitGuard::ChoiceLabel(Choice::CancelQuit)) == "Cancel quit");
   CHECK(ExitGuard::Title("Medieval Madness", 42) == "Installing Medieval Madness... 42%");
   CHECK(ExitGuard::Title("", 0) == "Installing a table... 0%");
   CHECK(ExitGuard::Title("X", 150) == "Installing X... 100%");
   CHECK(ExitGuard::Title("X", -5) == "Installing X... 0%");
   CHECK(ExitGuard::Percent(0, 0) == 0);
   CHECK(ExitGuard::Percent(0, 10) == 0);
   CHECK(ExitGuard::Percent(5, 10) == 50);
   CHECK(ExitGuard::Percent(999, 1000) == 99);
   CHECK(ExitGuard::Percent(10, 10) == 100);
   CHECK(ExitGuard::Percent(20, 10) == 100);
   CHECK(ExitGuard::Percent(UINT64_MAX / 50, UINT64_MAX / 25) == 50); // No overflow on huge sizes
}
