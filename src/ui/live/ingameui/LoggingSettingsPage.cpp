// license:GPLv3+

#include "core/stdafx.h"
#include "LoggingSettingsPage.h"

#include "ui/live/LiveUI.h"
#include "utils/Logger.h"

#include <sstream>

namespace VPX::InGameUI
{

namespace
{
   // imgui_markdown has no escape character: neutralize whitespace before '*'/'_' (which triggers
   // emphasis), leading heading/list markers, line breaks, and '['/']' (which can form links).
   constexpr const char* kNoBreakSpace = "\xC2\xA0";
   string MarkdownSafe(const string& text)
   {
      string out;
      out.reserve(text.size() + 8);
      if (!text.empty() && (text[0] == '#' || text[0] == '-' || text[0] == '*' || text[0] == '_'))
         out += kNoBreakSpace;
      for (size_t i = 0; i < text.size(); i++)
      {
         const char c = text[i];
         const char next = i + 1 < text.size() ? text[i + 1] : '\0';
         if ((c == ' ' || c == '\t') && (next == '*' || next == '_'))
            out += kNoBreakSpace;
         else if (c == '\n' || c == '\r')
            out += ' ';
         else if (c == '[')
            out += '(';
         else if (c == ']')
            out += ')';
         else
            out += c;
      }
      return out;
   }
}

LoggingSettingsPage::LoggingSettingsPage()
   : InGameUIPage("Logging Settings"s, ""s, SaveMode::Global)
{
}

void LoggingSettingsPage::Update(float elapsedS)
{
   if (Logger::GetErrorLogRevision() != m_displayedErrorRevision)
      RequestRebuild();
   InGameUIPage::Update(elapsedS);
}

void LoggingSettingsPage::BuildPage()
{
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propGlobal_EnableLog, //
      [this]() { return g_settingsService.GetActiveSettings().GetGlobal_EnableLog(); }, //
      [this](bool v)
      {
         g_settingsService.GetActiveSettings().SetGlobal_EnableLog(v, false);
         Logger::SetupLogger(v);
      }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propGlobal_LogScriptOutput, //
      [this]() { return g_settingsService.GetActiveSettings().GetGlobal_LogScriptOutput(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetGlobal_LogScriptOutput(v, false); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propGlobal_ResetLogOnPlay, //
      [this]() { return g_settingsService.GetActiveSettings().GetGlobal_ResetLogOnPlay(); }, //
      [this](bool v) { g_settingsService.GetActiveSettings().SetGlobal_ResetLogOnPlay(v, false); }));

   m_displayedErrorRevision = Logger::GetErrorLogRevision();
   const std::vector<Logger::ErrorEntry> errors = Logger::GetRecentErrors();

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Header,
      errors.empty() ? "Recent Failures"s : std::format("Recent Failures ({})", errors.size())));

   AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info,
      std::format("Failure log: {}", PathToUTF8(Logger::GetErrorLogPath()))));

   AddItem(std::make_unique<InGameUIItem>("Clear failure log"s, "Clear the in-memory failure list and truncate errors.log."s,
      [this]()
      {
         Logger::ClearErrorLog();
         m_player->m_liveUI->PushNotification("Failure log cleared"s, 3000, 0, false);
         RequestRebuild();
      }));

   if (errors.empty())
   {
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Info, "No recent failures recorded."s));
   }
   else
   {
      std::ostringstream md;
      for (auto it = errors.rbegin(); it != errors.rend(); ++it)
      {
         const Logger::ErrorEntry& entry = *it;
         md << "**" << MarkdownSafe(entry.timestamp) << "**";
         if (!entry.tableName.empty())
            md << " *" << MarkdownSafe(entry.severity) << " - " << MarkdownSafe(entry.tableName) << '*';
         else
            md << " *" << MarkdownSafe(entry.severity) << '*';
         md << '\n' << MarkdownSafe(entry.message) << "\n\n";
      }
      AddItem(std::make_unique<InGameUIItem>(InGameUIItem::LabelType::Markdown, md.str()));
   }
}

}
