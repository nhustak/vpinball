// license:GPLv3+

#include "InputLayers.h"

namespace VPX::InputLayers
{

const char* LayerName(Layer layer)
{
   switch (layer)
   {
   case Layer::None: return "none";
   case Layer::Game: return "game";
   case Layer::Frontend: return "frontend";
   case Layer::Settings: return "settings";
   case Layer::UpdatePrompt: return "update prompt";
   case Layer::TableBrowser: return "table browser";
   case Layer::UpdateInstall: return "update install";
   case Layer::QuitGuard: return "quit guard";
   }
   return "";
}

const char* ActionName(Action action)
{
   switch (action)
   {
   case Action::LeftFlipper: return "LeftFlipper";
   case Action::RightFlipper: return "RightFlipper";
   case Action::StagedLeftFlipper: return "StagedLeftFlipper";
   case Action::StagedRightFlipper: return "StagedRightFlipper";
   case Action::LeftMagna: return "LeftMagna";
   case Action::RightMagna: return "RightMagna";
   case Action::Start: return "Start";
   case Action::LaunchBall: return "LaunchBall";
   case Action::ExitGame: return "ExitGame";
   case Action::Menu: return "Menu";
   case Action::OpenTableBrowser: return "OpenTableBrowser";
   case Action::Enter: return "Enter";
   case Action::Escape: return "Escape";
   case Action::ArrowUp: return "ArrowUp";
   case Action::ArrowDown: return "ArrowDown";
   case Action::ArrowLeft: return "ArrowLeft";
   case Action::ArrowRight: return "ArrowRight";
   case Action::Space: return "Space";
   case Action::Tab: return "Tab";
   case Action::Letter: return "Letter";
   case Action::Credit: return "Credit";
   case Action::Other: return "Other";
   }
   return "";
}

Layer TopLayer(const State& s)
{
   if (s.updateInstallBlocking)
      return Layer::UpdateInstall;
   if (s.quitGuardOpen)
      return Layer::QuitGuard;
   if (s.tableBrowserOpen)
      return Layer::TableBrowser;
   if (s.updatePromptOpen)
      return Layer::UpdatePrompt;
   if (s.inGameUIOpen || s.editorOpen || s.buttonCaptureActive)
      return Layer::Settings;
   if (s.tableLoading)
      return Layer::None;
   if (s.frontendMode)
      return Layer::Frontend;
   if (s.tablePlaying)
      return Layer::Game;
   return Layer::None;
}

bool CanOpenTableBrowser(const State& s)
{
   switch (TopLayer(s))
   {
   case Layer::Game:
   case Layer::Frontend:
   case Layer::UpdatePrompt: return true;
   // From settings / menus (returns to the same page when closed), but never while editing, capturing a key binding
   case Layer::Settings: return !s.editorOpen && !s.buttonCaptureActive;
   case Layer::None:
   case Layer::TableBrowser:
   case Layer::UpdateInstall:
   case Layer::QuitGuard: return false;
   }
   return false;
}

Decision RoutePress(const State& s, Action action)
{
   const Layer top = TopLayer(s);
   switch (top)
   {
   case Layer::None: return {};
   case Layer::UpdateInstall:
   case Layer::QuitGuard:
   case Layer::TableBrowser:
      // Full capture: every press (incl. F8 / Menu / Exit, which close the browser) belongs to the top layer
      return { top, Reaction::Deliver };
   case Layer::UpdatePrompt:
   case Layer::Settings:
   case Layer::Frontend:
   case Layer::Game:
      break;
   }
   if (action == Action::OpenTableBrowser)
   {
      if (CanOpenTableBrowser(s))
         return { Layer::TableBrowser, Reaction::OpenTableBrowser };
      return top == Layer::Settings ? Decision { Layer::Settings, Reaction::Deliver } : Decision {};
   }
   if (action == Action::Menu && (top == Layer::Frontend || top == Layer::Game || top == Layer::UpdatePrompt))
      return { Layer::Settings, Reaction::OpenSettings };
   return { top, Reaction::Deliver };
}

PromptCommand MapPromptInput(Action action)
{
   switch (action)
   {
   case Action::LeftFlipper:
   case Action::StagedLeftFlipper:
   case Action::LeftMagna:
   case Action::ArrowLeft:
   case Action::ArrowUp: return PromptCommand::Prev;
   case Action::RightFlipper:
   case Action::StagedRightFlipper:
   case Action::RightMagna:
   case Action::ArrowRight:
   case Action::ArrowDown:
   case Action::Tab: return PromptCommand::Next;
   case Action::Start:
   case Action::LaunchBall:
   case Action::Enter:
   case Action::Space: return PromptCommand::Activate;
   case Action::ExitGame:
   case Action::Escape: return PromptCommand::Dismiss;
   default: return PromptCommand::None;
   }
}

Layer PressOwnership::OnPress(size_t id, Layer top)
{
   if (id < kMaxIds)
      m_owner[id] = top;
   return top;
}

Layer PressOwnership::OnRelease(size_t id, Layer top)
{
   if (id >= kMaxIds)
      return top;
   const Layer owner = m_owner[id];
   m_owner[id] = Layer::None;
   return owner == top ? owner : Layer::None;
}

}
