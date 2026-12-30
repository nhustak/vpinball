// license:GPLv3+

#include "FrontendButtonActions.h"

namespace VPX::FrontendButtons
{

const char* ButtonLabel(Button button)
{
   switch (button)
   {
   case Button::Start: return "Start";
   case Button::LaunchBall: return "Launch Ball";
   case Button::LeftMagnaSave: return "Left MagnaSave";
   case Button::RightMagnaSave: return "Right MagnaSave";
   case Button::StagedLeftFlipper: return "Staged Left Flipper";
   case Button::StagedRightFlipper: return "Staged Right Flipper";
   }
   return "";
}

const char* ActionLabel(Action action)
{
   switch (action)
   {
   case Action::LaunchTable: return "Launch table";
   case Action::OpenTableActions: return "Open table actions";
   case Action::OpenMenu: return "Open menu";
   case Action::JumpByLetter: return "Jump by letter";
   case Action::OpenTableBrowser: return "Open Table Browser";
   case Action::Nothing: return "Nothing";
   }
   return "";
}

const char* ActionHint(Action action)
{
   switch (action)
   {
   case Action::LaunchTable: return "play";
   case Action::OpenTableActions: return "table actions";
   case Action::OpenMenu: return "menu";
   case Action::JumpByLetter: return "letter";
   case Action::OpenTableBrowser: return "browser";
   case Action::Nothing: return "";
   }
   return "";
}

int LetterDirection(Button button)
{
   switch (button)
   {
   case Button::Start:
   case Button::LeftMagnaSave:
   case Button::StagedLeftFlipper: return -1;
   case Button::LaunchBall:
   case Button::RightMagnaSave:
   case Button::StagedRightFlipper: return 1;
   }
   return 1;
}

Action DefaultAction(Button button)
{
   return (button == Button::LeftMagnaSave || button == Button::RightMagnaSave) ? Action::JumpByLetter : Action::LaunchTable;
}

Actions DefaultActions()
{
   Actions a {};
   for (size_t i = 0; i < kButtonCount; i++)
      a[i] = DefaultAction(static_cast<Button>(i));
   return a;
}

Action FromStored(Button button, int stored)
{
   if (stored < 0 || stored >= kActionCount)
      return DefaultAction(button);
   return static_cast<Action>(stored);
}

Action Resolve(Button button, std::optional<int> stored, std::optional<int> legacyMagnaSaveAction)
{
   if (stored.has_value())
      return FromStored(button, *stored);
   if ((button == Button::LeftMagnaSave || button == Button::RightMagnaSave) && legacyMagnaSaveAction.has_value())
   {
      if (*legacyMagnaSaveAction == 0)
         return Action::LaunchTable;
      if (*legacyMagnaSaveAction == 1)
         return Action::JumpByLetter;
   }
   return DefaultAction(button);
}

void Dispatcher::Block()
{
   m_wasPressed.fill(true);
   m_armed.fill(false);
}

std::vector<Command> Dispatcher::Update(const Pressed& pressed, const Actions& actions)
{
   std::vector<Command> commands;
   bool launched = false;
   for (size_t i = 0; i < kButtonCount; i++)
   {
      const Button button = static_cast<Button>(i);
      const Action action = actions[i];
      const bool down = pressed[i] && !m_wasPressed[i];
      const bool up = !pressed[i] && m_wasPressed[i];
      m_wasPressed[i] = pressed[i];
      if (action != Action::LaunchTable)
         m_armed[i] = false; // The setting changed while the button was held
      if (down)
      {
         if (action == Action::LaunchTable)
            m_armed[i] = true;
         else if (action != Action::Nothing)
            commands.push_back({ action, button, action == Action::JumpByLetter ? LetterDirection(button) : 0 });
      }
      else if (up && m_armed[i])
      {
         m_armed[i] = false;
         if (!launched)
         {
            launched = true;
            commands.push_back({ Action::LaunchTable, button, 0 });
         }
      }
   }
   if (launched)
      m_armed.fill(false); // Other buttons held during this launch must not launch again on release
   return commands;
}

std::vector<std::pair<std::string, std::string>> HintChips(const Actions& actions)
{
   std::vector<std::pair<std::string, std::string>> chips;
   const auto add = [&chips](const std::string& label, Action action)
   {
      if (action != Action::Nothing)
         chips.emplace_back(label, ActionHint(action));
   };
   add("Start", actions[static_cast<size_t>(Button::Start)]);
   add("Launch", actions[static_cast<size_t>(Button::LaunchBall)]);
   const Action left = actions[static_cast<size_t>(Button::LeftMagnaSave)];
   const Action right = actions[static_cast<size_t>(Button::RightMagnaSave)];
   if (left == right)
      add("Magna", left);
   else
   {
      add("L Magna", left);
      add("R Magna", right);
   }
   const Action stagedLeft = actions[static_cast<size_t>(Button::StagedLeftFlipper)];
   const Action stagedRight = actions[static_cast<size_t>(Button::StagedRightFlipper)];
   // Staged flippers are only listed when they do not simply launch the table like Launch Ball (the default)
   if (stagedLeft == stagedRight)
   {
      if (stagedLeft != Action::LaunchTable)
         add("Staged", stagedLeft);
   }
   else
   {
      add("L Staged", stagedLeft);
      add("R Staged", stagedRight);
   }
   return chips;
}

}
