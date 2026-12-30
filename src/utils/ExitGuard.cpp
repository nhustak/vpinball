// license:GPLv3+

#include "ExitGuard.h"

#include <algorithm>
#include <cstdint>

namespace VPX
{

bool ExitGuard::OnQuitRequest(bool importActive)
{
   if (m_phase != Phase::Idle)
      return false; // Already asking / waiting: a repeated quit request does not bypass the dialog
   if (!importActive)
      return true;
   m_phase = Phase::Asking;
   m_focus = 0; // Wait
   return false;
}

ExitGuard::Effect ExitGuard::Finish(Effect effect)
{
   m_phase = Phase::Idle;
   m_focus = 0;
   return effect;
}

ExitGuard::Effect ExitGuard::Update(bool importActive)
{
   if (m_phase == Phase::Idle || importActive)
      return Effect::None;
   // The install is done (or stopped after its file): proceed with the quit
   return Finish(Effect::QuitNow);
}

std::vector<ExitGuard::Choice> ExitGuard::Choices() const
{
   switch (m_phase)
   {
   case Phase::Asking: return { Choice::Wait, Choice::QuitAfterFile, Choice::ForceQuit };
   case Phase::WaitingForImport:
   case Phase::WaitingForFile: return { Choice::ForceQuit, Choice::CancelQuit };
   case Phase::Idle: break;
   }
   return {};
}

ExitGuard::Choice ExitGuard::FocusedChoice() const
{
   const auto choices = Choices();
   if (choices.empty())
      return Choice::CancelQuit;
   return choices[static_cast<size_t>(std::clamp(m_focus, 0, static_cast<int>(choices.size()) - 1))];
}

const char* ExitGuard::ChoiceLabel(Choice choice)
{
   switch (choice)
   {
   case Choice::Wait: return "Wait";
   case Choice::QuitAfterFile: return "Quit after this file";
   case Choice::ForceQuit: return "Force quit";
   case Choice::CancelQuit: return "Cancel quit";
   }
   return "";
}

ExitGuard::Effect ExitGuard::OnCommand(Command command, bool importActive)
{
   if (m_phase == Phase::Idle)
      return Effect::None;
   const int count = static_cast<int>(Choices().size());
   switch (command)
   {
   case Command::Prev: m_focus = (m_focus + count - 1) % count; return Effect::None;
   case Command::Next: m_focus = (m_focus + 1) % count; return Effect::None;
   case Command::Activate: return Choose(FocusedChoice(), importActive);
   case Command::Dismiss: return Choose(Choice::CancelQuit, importActive);
   case Command::None: break;
   }
   return Effect::None;
}

ExitGuard::Effect ExitGuard::Choose(Choice choice, bool importActive)
{
   if (m_phase == Phase::Idle)
      return Effect::None;
   switch (choice)
   {
   case Choice::Wait:
      if (!importActive)
         return Finish(Effect::QuitNow);
      m_phase = Phase::WaitingForImport;
      m_focus = 1; // Cancel quit (Force quit is never the default)
      return Effect::None;
   case Choice::QuitAfterFile:
      if (!importActive)
         return Finish(Effect::QuitNow);
      m_phase = Phase::WaitingForFile;
      m_focus = 1;
      return Effect::StopAfterFile;
   case Choice::ForceQuit: return Finish(Effect::AbortAndQuitNow);
   case Choice::CancelQuit: return Finish(Effect::Closed);
   }
   return Effect::None;
}

std::string ExitGuard::Title(const std::string& tableName, int percent)
{
   return "Installing " + (tableName.empty() ? std::string("a table") : tableName) + "... " + std::to_string(std::clamp(percent, 0, 100)) + '%';
}

int ExitGuard::Percent(uint64_t done, uint64_t total)
{
   if (total == 0)
      return 0;
   if (done >= total)
      return 100;
   if (total > UINT64_MAX / 100ull)
      return static_cast<int>(std::min<uint64_t>(done / (total / 100ull), 99ull));
   return static_cast<int>((done * 100ull) / total);
}

}
