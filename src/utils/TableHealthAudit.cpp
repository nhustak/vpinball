// license:GPLv3+

// Table health audit: see TableHealthAudit.h.

#include "TableHealthAudit.h"

#include "miniz/miniz.h"
#include "pole/pole.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>
#include <system_error>

namespace VPX::TableHealth
{

namespace
{

namespace fs = std::filesystem;

std::string Lower(std::string_view s)
{
   std::string out(s);
   std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return out;
}

std::string Trim(std::string_view s)
{
   const size_t a = s.find_first_not_of(" \t\r\n");
   if (a == std::string_view::npos)
      return {};
   const size_t b = s.find_last_not_of(" \t\r\n");
   return std::string(s.substr(a, b - a + 1));
}

std::string FromPath(const fs::path& p)
{
   const std::u8string s = p.u8string();
   return std::string(s.begin(), s.end());
}


bool IsDir(const fs::path& p)
{
   std::error_code ec;
   return !p.empty() && fs::is_directory(p, ec);
}

// Case insensitive lookup of a file in a folder (Windows is case insensitive, the NAS / Linux may not be)
std::optional<fs::path> FindFileNoCase(const fs::path& folder, std::string_view fileName)
{
   if (!IsDir(folder))
      return std::nullopt;
   const std::string want = Lower(fileName);
   std::error_code ec;
   const fs::path direct = folder / fs::path(std::u8string(fileName.begin(), fileName.end()));
   if (fs::is_regular_file(direct, ec))
      return direct;
   for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (Lower(FromPath(it->path().filename())) == want && it->is_regular_file(fec))
         return it->path();
   }
   return std::nullopt;
}

std::optional<fs::path> FindDirNoCase(const fs::path& folder, std::string_view name)
{
   if (!IsDir(folder))
      return std::nullopt;
   const std::string want = Lower(name);
   std::error_code ec;
   for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (Lower(FromPath(it->path().filename())) == want && it->is_directory(fec))
         return it->path();
   }
   return std::nullopt;
}

bool DirHasAnyFile(const fs::path& dir)
{
   std::error_code ec;
   for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
      return true;
   return false;
}

void AddUnique(std::vector<fs::path>& list, const fs::path& p)
{
   if (p.empty())
      return;
   const fs::path n = p.lexically_normal();
   const std::string key = Lower(FromPath(n));
   for (const fs::path& e : list)
      if (Lower(FromPath(e)) == key)
         return;
   list.push_back(n);
}

// ---------------------------------------------------------------------------------------------------
// VBScript lexing: statements split on newlines and ':', comments removed, strings kept

struct Token
{
   enum class Type : uint8_t { Ident, String, Number, Amp, Eq, LParen, RParen, Comma, Other } type = Type::Other;
   std::string text; // Ident: lower case; String: content
};

using Statement = std::vector<Token>;

std::vector<Statement> Lex(std::string_view script)
{
   std::vector<Statement> out;
   Statement cur;
   const auto flush = [&]()
   {
      if (!cur.empty())
         out.push_back(std::move(cur));
      cur.clear();
   };
   size_t i = 0;
   const size_t n = script.size();
   bool atStatementStart = true;
   while (i < n)
   {
      const char c = script[i];
      if (c == '\n' || c == '\r')
      {
         // Line continuation " _" joins the next line
         bool continuation = false;
         if (!cur.empty() && cur.back().type == Token::Type::Other && cur.back().text == "_")
         {
            // underscore must be preceded by whitespace: check raw text before it
            continuation = true;
            cur.pop_back();
         }
         flush();
         atStatementStart = !continuation;
         if (continuation && !out.empty())
         {
            // keep building the previous statement
            cur = std::move(out.back());
            out.pop_back();
            atStatementStart = false;
         }
         i++;
         continue;
      }
      if (c == ' ' || c == '\t')
      {
         i++;
         continue;
      }
      if (c == '\'')
      {
         while (i < n && script[i] != '\n')
            i++;
         continue;
      }
      if (c == ':')
      {
         flush();
         atStatementStart = true;
         i++;
         continue;
      }
      if (c == '"')
      {
         std::string s;
         i++;
         while (i < n && script[i] != '\n')
         {
            if (script[i] == '"')
            {
               if (i + 1 < n && script[i + 1] == '"')
               {
                  s += '"';
                  i += 2;
                  continue;
               }
               i++;
               break;
            }
            s += script[i++];
         }
         cur.push_back({ Token::Type::String, s });
         atStatementStart = false;
         continue;
      }
      if (std::isalpha(static_cast<unsigned char>(c)) || c == '_')
      {
         size_t j = i;
         while (j < n && (std::isalnum(static_cast<unsigned char>(script[j])) || script[j] == '_'))
            j++;
         std::string id = Lower(script.substr(i, j - i));
         i = j;
         if (atStatementStart && id == "rem")
         {
            while (i < n && script[i] != '\n')
               i++;
            continue;
         }
         cur.push_back({ Token::Type::Ident, id });
         atStatementStart = false;
         continue;
      }
      atStatementStart = false;
      switch (c)
      {
      case '&':
         // "&H1F" hex literals: keep as number
         if (i + 1 < n && (script[i + 1] == 'H' || script[i + 1] == 'h'))
         {
            size_t j = i + 2;
            while (j < n && std::isxdigit(static_cast<unsigned char>(script[j])))
               j++;
            cur.push_back({ Token::Type::Number, std::string(script.substr(i, j - i)) });
            i = j;
            continue;
         }
         cur.push_back({ Token::Type::Amp, "&" });
         break;
      case '=': cur.push_back({ Token::Type::Eq, "=" }); break;
      case '(': cur.push_back({ Token::Type::LParen, "(" }); break;
      case ')': cur.push_back({ Token::Type::RParen, ")" }); break;
      case ',': cur.push_back({ Token::Type::Comma, "," }); break;
      case '_': break;
      default:
         if (c == '_')
            break;
         cur.push_back({ Token::Type::Other, std::string(1, c) });
         break;
      }
      i++;
   }
   flush();
   return out;
}

struct Value
{
   bool known = false;
   std::string text;
};

// Evaluates a string expression: literals, known identifiers, & concatenation, parentheses, Chr(...) ignored
Value Eval(const Statement& st, size_t& pos, const std::map<std::string, std::string>& consts, int depth = 0);

Value EvalTerm(const Statement& st, size_t& pos, const std::map<std::string, std::string>& consts, int depth)
{
   Value v;
   if (pos >= st.size() || depth > 16)
      return v;
   const Token& t = st[pos];
   if (t.type == Token::Type::String)
   {
      pos++;
      return { true, t.text };
   }
   if (t.type == Token::Type::LParen)
   {
      pos++;
      v = Eval(st, pos, consts, depth + 1);
      if (pos < st.size() && st[pos].type == Token::Type::RParen)
         pos++;
      return v;
   }
   if (t.type == Token::Type::Ident)
   {
      const std::string id = t.text;
      pos++;
      if (pos < st.size() && st[pos].type == Token::Type::LParen)
      {
         // function call: skip arguments, unknown result
         int level = 0;
         while (pos < st.size())
         {
            if (st[pos].type == Token::Type::LParen)
               level++;
            else if (st[pos].type == Token::Type::RParen && --level == 0)
            {
               pos++;
               break;
            }
            pos++;
         }
         return v;
      }
      if (const auto it = consts.find(id); it != consts.end())
         return { true, it->second };
      return v;
   }
   pos++;
   return v;
}

Value Eval(const Statement& st, size_t& pos, const std::map<std::string, std::string>& consts, int depth)
{
   Value v = EvalTerm(st, pos, consts, depth);
   while (pos < st.size() && (st[pos].type == Token::Type::Amp || (st[pos].type == Token::Type::Other && st[pos].text == "+")))
   {
      pos++;
      const Value rhs = EvalTerm(st, pos, consts, depth);
      if (v.known && rhs.known)
         v.text += rhs.text;
      else
         v.known = false;
   }
   return v;
}

bool IsNameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.'; }

std::string CleanRom(std::string s)
{
   s = Lower(Trim(s));
   if (s.ends_with(".zip") || s.ends_with(".7z"))
      s = s.substr(0, s.rfind('.'));
   if (s.empty() || s.size() > 32)
      return {};
   for (const char c : s)
      if (!IsNameChar(c))
         return {};
   return s;
}

} // namespace

namespace
{

// Whether the script drives PinMAME in code that can run. A table only needs a ROM when it does: original and
// EM tables also set cGameName (DOF / B2S / high score names), talk to a B2S.Server "Controller" and often carry
// a copy of controller.vbs with an unused LoadVPM / LoadVPinMAME, so neither the cGameName constant nor the word
// Controller is enough. Code that can run: statements outside any Sub / Function, event handlers (names with an
// underscore: Table1_Init, sw14_Hit, ...) and the routines they call, transitively. In that code PinMAME is driven
// by a LoadVPM / LoadVPMALT or vpmInit call, a CreateObject("VPinMAME.Controller") or LoadController("VPM").
bool DrivesPinMame(const std::vector<Statement>& statements)
{
   // The controller.vbs entry points: their calls are judged by their arguments, their bodies (holding every
   // table type's code path) are never followed
   static const std::set<std::string> kEntryPoints = { "loadcontroller", "loadvpm", "loadvpmalt", "loadem", "loadproc" };
   const auto isIdent = [](const Token& t, std::string_view text) { return t.type == Token::Type::Ident && t.text == text; };

   // Routines and the statements they own
   constexpr size_t kTopLevel = std::numeric_limits<size_t>::max();
   std::vector<size_t> owner(statements.size(), kTopLevel);
   std::vector<bool> isDefinition(statements.size(), false);
   std::vector<std::string> routineNames;
   std::map<std::string, std::vector<size_t>> routinesByName;
   size_t current = kTopLevel;
   for (size_t i = 0; i < statements.size(); i++)
   {
      const Statement& st = statements[i];
      size_t p = 0;
      while (p < st.size() && (isIdent(st[p], "private") || isIdent(st[p], "public") || isIdent(st[p], "default")))
         p++;
      if (current == kTopLevel && p < st.size() && (isIdent(st[p], "sub") || isIdent(st[p], "function") || isIdent(st[p], "property")))
      {
         size_t n = p + 1;
         if (isIdent(st[p], "property") && n < st.size() && (isIdent(st[n], "get") || isIdent(st[n], "let") || isIdent(st[n], "set")))
            n++;
         if (n < st.size() && st[n].type == Token::Type::Ident)
         {
            current = routineNames.size();
            routineNames.push_back(st[n].text);
            routinesByName[st[n].text].push_back(current);
            owner[i] = current;
            isDefinition[i] = true;
            continue;
         }
      }
      owner[i] = current;
      if (current != kTopLevel && st.size() >= 2 && isIdent(st[0], "end") && (isIdent(st[1], "sub") || isIdent(st[1], "function") || isIdent(st[1], "property")))
         current = kTopLevel;
   }

   // Names each routine (and the top level) refers to: identifiers, and routine names passed as strings
   // (timers, GetRef). Index routineNames.size() is the top level.
   const size_t topIndex = routineNames.size();
   std::vector<std::set<std::string>> refs(routineNames.size() + 1);
   for (size_t i = 0; i < statements.size(); i++)
   {
      if (isDefinition[i])
         continue;
      std::set<std::string>& out = refs[owner[i] == kTopLevel ? topIndex : owner[i]];
      for (const Token& t : statements[i])
      {
         if (t.type == Token::Type::Ident && routinesByName.contains(t.text))
            out.insert(t.text);
         else if (t.type == Token::Type::String)
         {
            const std::string s = Lower(Trim(t.text));
            size_t end = 0;
            while (end < s.size() && (std::isalnum(static_cast<unsigned char>(s[end])) || s[end] == '_'))
               end++;
            if (end > 0 && routinesByName.contains(s.substr(0, end)))
               out.insert(s.substr(0, end));
         }
      }
   }

   // Reachability from the top level and the event handlers
   std::vector<bool> live(routineNames.size() + 1, false);
   std::vector<size_t> work;
   live[topIndex] = true;
   work.push_back(topIndex);
   for (size_t r = 0; r < routineNames.size(); r++)
      if (routineNames[r].find('_') != std::string::npos && !kEntryPoints.contains(routineNames[r]))
      {
         live[r] = true;
         work.push_back(r);
      }
   while (!work.empty())
   {
      const size_t r = work.back();
      work.pop_back();
      for (const std::string& name : refs[r])
      {
         if (kEntryPoints.contains(name))
            continue;
         for (const size_t callee : routinesByName[name])
            if (!live[callee])
            {
               live[callee] = true;
               work.push_back(callee);
            }
      }
   }

   // PinMAME use in live code
   for (size_t i = 0; i < statements.size(); i++)
   {
      if (isDefinition[i] || !live[owner[i] == kTopLevel ? topIndex : owner[i]])
         continue;
      const Statement& st = statements[i];
      for (size_t k = 0; k < st.size(); k++)
      {
         const Token& t = st[k];
         if (t.type == Token::Type::String && Lower(Trim(t.text)) == "vpinmame.controller")
            return true;
         if (t.type != Token::Type::Ident)
            continue;
         if (t.text == "loadvpm" || t.text == "loadvpmalt" || t.text == "vpminit")
            return true;
         if (t.text == "loadcontroller")
         {
            size_t a = k + 1;
            if (a < st.size() && st[a].type == Token::Type::LParen)
               a++;
            if (a < st.size() && st[a].type == Token::Type::String)
            {
               const std::string type = Lower(Trim(st[a].text));
               if (type == "vpm" || type == "vpmalt")
                  return true;
            }
         }
      }
   }
   return false;
}

} // namespace

std::string ExtractRomName(std::string_view script)
{
   return AnalyzeScript(script).romName;
}

bool IsRequiredScript(std::string_view fileName)
{
   static const std::set<std::string> required = {
      "core.vbs", "controller.vbs", "vpmkeys.vbs", "b2s.vbs",
      // VPM system scripts (LoadVPM second argument)
      "wpc.vbs", "wpcalpha.vbs", "s11.vbs", "s7.vbs", "s6.vbs", "s4.vbs", "sam.vbs", "bally.vbs", "ballyg.vbs", "stern.vbs", "gts1.vbs", "gts3.vbs",
      "sega.vbs", "sega2.vbs", "sys80.vbs", "atari.vbs", "atari1.vbs", "atari1b.vbs", "atari2.vbs", "capcom.vbs", "de.vbs", "de2.vbs", "taito.vbs",
      "alving.vbs", "gameplan.vbs", "hankin.vbs", "inder.vbs", "ltd.vbs", "ltd3.vbs", "ltd4a.vbs", "mrgame.vbs", "peyper.vbs", "play1.vbs", "play2.vbs",
      "play4.vbs", "sleic.vbs", "spinball.vbs", "zac.vbs", "zac1.vbs", "zac2.vbs", "zacproto.vbs", "idsa.vbs", "nuova.vbs", "jvh.vbs", "lancelot.vbs",
      "mac.vbs", "pdb.vbs", "ali.vbs", "solarwars.vbs", "6803.vbs", "fpvpx.vbs", "antar.vbs", "juegos.vbs", "juegos2.vbs",
   };
   const std::string n = Lower(fs::path(std::string(fileName)).filename().string());
   return required.contains(n);
}

ScriptFacts AnalyzeScript(std::string_view script)
{
   ScriptFacts facts;
   const std::vector<Statement> statements = Lex(script);
   std::map<std::string, std::string> consts;
   std::string cGameName, assignedGameName;
   bool sawCGameName = false, sawAssigned = false;

   const auto addScript = [&](std::string file, bool fromLoadVpm)
   {
      file = Trim(file);
      if (file.empty())
         return;
      const std::string key = Lower(fs::path(file).filename().string());
      for (const ScriptDependency& d : facts.scripts)
         if (Lower(fs::path(d.file).filename().string()) == key)
            return;
      facts.scripts.push_back({ file, fromLoadVpm || IsRequiredScript(file) });
   };

   for (const Statement& st : statements)
   {
      // Scan for calls: GetTextFile("x"), LoadScript("x"), LoadVPM "v", "sys.vbs", n
      for (size_t k = 0; k < st.size(); k++)
      {
         if (st[k].type != Token::Type::Ident)
            continue;
         const std::string& id = st[k].text;
         if (id == "gettextfile" || id == "loadscript" || id == "executeglobal" || id == "loadvpm")
         {
            size_t p = k + 1;
            const bool paren = p < st.size() && st[p].type == Token::Type::LParen;
            if (paren)
               p++;
            if (id == "loadvpm")
            {
               // second argument
               size_t q = p;
               Value first = Eval(st, q, consts);
               if (q < st.size() && st[q].type == Token::Type::Comma)
               {
                  q++;
                  const Value second = Eval(st, q, consts);
                  if (second.known && Lower(second.text).ends_with(".vbs"))
                     addScript(second.text, true);
               }
               continue;
            }
            if (id == "executeglobal")
               continue; // The GetTextFile inside is picked up on its own
            if (p < st.size())
            {
               size_t q = p;
               const Value v = Eval(st, q, consts);
               if (v.known && Lower(v.text).ends_with(".vbs"))
                  addScript(v.text, false);
            }
         }
      }

      // Assignments: [Const] [Set] name = expr, or <obj>.GameName = expr
      size_t p = 0;
      bool isConst = false;
      if (p < st.size() && st[p].type == Token::Type::Ident && (st[p].text == "const" || st[p].text == "dim"))
      {
         isConst = st[p].text == "const";
         p++;
      }
      if (p < st.size() && st[p].type == Token::Type::Ident && st[p].text == "set")
         p++;
      bool dotGameName = false;
      if (p + 1 < st.size() && st[p].type == Token::Type::Other && st[p].text == "." && st[p + 1].type == Token::Type::Ident && st[p + 1].text == "gamename")
      {
         dotGameName = true;
         p += 2;
      }
      else if (p + 2 < st.size() && st[p].type == Token::Type::Ident && st[p + 1].type == Token::Type::Other && st[p + 1].text == "." && st[p + 2].type == Token::Type::Ident
         && st[p + 2].text == "gamename")
      {
         dotGameName = true;
         p += 3;
      }
      if (dotGameName)
      {
         if (p < st.size() && st[p].type == Token::Type::Eq)
         {
            p++;
            const Value v = Eval(st, p, consts);
            if (v.known)
            {
               assignedGameName = v.text;
               sawAssigned = true;
            }
         }
         continue;
      }
      if (p < st.size() && st[p].type == Token::Type::Ident)
      {
         // Const a = 1, b = 2 : handle comma separated declarators
         while (p < st.size() && st[p].type == Token::Type::Ident)
         {
            const std::string name = st[p].text;
            p++;
            if (p < st.size() && st[p].type == Token::Type::Eq)
            {
               p++;
               size_t q = p;
               const Value v = Eval(st, q, consts);
               if (v.known)
               {
                  consts[name] = v.text;
                  if (name == "cgamename" || name == "gamename")
                  {
                     cGameName = v.text;
                     sawCGameName = true;
                  }
               }
               p = q;
            }
            if (isConst && p < st.size() && st[p].type == Token::Type::Comma)
            {
               p++;
               continue;
            }
            break;
         }
      }
   }

   facts.usesPinMame = DrivesPinMame(statements);

   std::string rom;
   if (sawAssigned && !CleanRom(assignedGameName).empty())
      rom = CleanRom(assignedGameName);
   else if (sawCGameName)
      rom = CleanRom(cGameName);
   else if (sawAssigned)
      rom = CleanRom(assignedGameName);
   // Only a table that drives PinMAME needs the ROM (cGameName is also used by DOF on original tables)
   if (!facts.usesPinMame)
      rom.clear();
   facts.romName = rom;

   const std::string lower = Lower(script);
   facts.usesB2S = lower.find("b2s.server") != std::string::npos || lower.find("b2scontroller") != std::string::npos || lower.find("b2s_controller") != std::string::npos
      || lower.find("loadtexture \"b2s\"") != std::string::npos || lower.find(".b2sname") != std::string::npos || lower.find("b2sstartdmusic") != std::string::npos;
   // Ignore mentions that are only in comments: check statements for B2S identifiers
   if (facts.usesB2S)
   {
      bool inCode = false;
      for (const Statement& st : statements)
         for (const Token& t : st)
            if ((t.type == Token::Type::Ident && t.text.find("b2s") != std::string::npos) || (t.type == Token::Type::String && Lower(t.text).find("b2s") != std::string::npos))
               inCode = true;
      facts.usesB2S = inCode;
   }
   const auto inCode = [&](std::string_view needle)
   {
      for (const Statement& st : statements)
         for (const Token& t : st)
            if ((t.type == Token::Type::Ident && t.text.find(needle) != std::string::npos) || (t.type == Token::Type::String && Lower(t.text).find(needle) != std::string::npos))
               return true;
      return false;
   };
   facts.mentionsAltSound = inCode("altsound") || inCode("g-sound");
   facts.mentionsAltColor = inCode("altcolor") || inCode("serum") || inCode("pin2dmd");
   // Whole word-ish match so identifiers like dtDropUp do not count as PUP
   const auto wordInCode = [&](std::string_view needle)
   {
      const auto scan = [&](const std::string& text)
      {
         size_t pos = 0;
         while ((pos = text.find(needle, pos)) != std::string::npos)
         {
            const bool leftOk = pos == 0 || !std::isalnum(static_cast<unsigned char>(text[pos - 1]));
            const size_t end = pos + needle.size();
            const bool rightOk = end >= text.size() || !std::isalpha(static_cast<unsigned char>(text[end]));
            if (leftOk && rightOk)
               return true;
            pos++;
         }
         return false;
      };
      for (const Statement& st : statements)
         for (const Token& t : st)
            if ((t.type == Token::Type::Ident && scan(t.text)) || (t.type == Token::Type::String && scan(Lower(t.text))))
               return true;
      return false;
   };
   facts.mentionsPup = wordInCode("pinup") || wordInCode("pinupplayer") || wordInCode("pup") || wordInCode("pupvideos");
   if (const auto it = consts.find("cpuppack"); it != consts.end())
       facts.pupPackName = Trim(it->second);
   // ROM sets the script names through Controller.Games("<rom>"): PUP tables often start PinMAME with an alias
    // (Aliens: cGameName = "alienspupver", aliased to sorcr_l1) and address the real ROM set in Games(...)
   for (const Statement& st : statements)
      for (size_t k = 0; k + 3 < st.size(); k++)
         if (st[k].type == Token::Type::Ident && st[k].text == "games" && st[k + 1].type == Token::Type::LParen && st[k + 2].type == Token::Type::String
            && st[k + 3].type == Token::Type::RParen)
         {
            const std::string rom = CleanRom(st[k + 2].text);
            if (!rom.empty() && std::ranges::find(facts.referencedRoms, rom) == facts.referencedRoms.end())
               facts.referencedRoms.push_back(rom);
          }
   return facts;
}

// ---------------------------------------------------------------------------------------------------
// Script reading

namespace
{

bool ReadWhole(const fs::path& p, std::string& out)
{
   std::ifstream in(p, std::ios::binary);
   if (!in)
      return false;
   out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
   return true;
}

std::string DecodeText(std::string s)
{
   if (s.starts_with("\xEF\xBB\xBF"))
      s.erase(0, 3);
   return s;
}

int32_t ReadI32(const std::vector<uint8_t>& d, size_t pos)
{
   return static_cast<int32_t>(static_cast<uint32_t>(d[pos]) | (static_cast<uint32_t>(d[pos + 1]) << 8) | (static_cast<uint32_t>(d[pos + 2]) << 16) | (static_cast<uint32_t>(d[pos + 3]) << 24));
}

ScriptRead ReadVpxScript(const fs::path& path)
{
   ScriptRead r;
   POLE::Storage storage(POLE::PathToFilename(path).c_str());
   if (!storage.open() || storage.result() != POLE::Storage::Ok)
   {
      r.error = "The table file is not a readable Visual Pinball table (damaged or incomplete).";
      r.partial = true;
      return r;
   }
   if (!storage.exists("GameStg/GameData"))
   {
      r.error = "The table file has no game data (damaged or incomplete).";
      r.partial = true;
      return r;
   }
   int version = 1060;
   if (storage.exists("GameStg/Version"))
   {
      POLE::Stream vs(&storage, "GameStg/Version");
      int32_t v = 0;
      if (vs.read(reinterpret_cast<unsigned char*>(&v), sizeof(v)) == sizeof(v))
         version = v;
   }
   POLE::Stream gs(&storage, "GameStg/GameData");
   const uint64_t size = gs.size();
   if (size > 512ull * 1024 * 1024)
   {
      r.error = "The table's game data is unreasonably large.";
      return r;
   }
   std::vector<uint8_t> d(static_cast<size_t>(size));
   const uint64_t got = size ? gs.read(d.data(), size) : 0;
   if (got != size)
   {
      r.error = "The table file is truncated.";
      r.partial = true;
      return r;
   }
   size_t pos = 0;
   bool ended = false;
   while (pos + 4 <= d.size())
   {
      int32_t rec = 0;
      if (version > 30)
      {
         if (pos + 8 > d.size())
            break;
         rec = ReadI32(d, pos);
         pos += 4;
      }
      const int32_t tag = ReadI32(d, pos);
      pos += 4;
      if (tag == 0x42444E45) // ENDB
      {
         ended = true;
         break;
      }
      if (tag == 0x45444F43) // CODE
      {
         if (pos + 4 > d.size())
            break;
         const int32_t n = ReadI32(d, pos);
         pos += 4;
         if (n < 0 || pos + static_cast<size_t>(n) > d.size())
         {
            r.error = "The table script is truncated.";
            r.partial = true;
            return r;
         }
         r.script = DecodeText(std::string(reinterpret_cast<const char*>(d.data() + pos), static_cast<size_t>(n)));
         r.ok = true;
         return r;
      }
      if (version <= 30)
      {
         r.error = "Very old table format: the script cannot be read.";
         return r;
      }
      if (rec < 4 || pos + static_cast<size_t>(rec - 4) > d.size())
         break;
      pos += static_cast<size_t>(rec - 4);
   }
   (void)ended;
   // No CODE record: a table without a script is valid but unusual
   r.ok = true;
   return r;
}

ScriptRead ReadVpzScript(const fs::path& path)
{
   ScriptRead r;
   mz_zip_archive zip {};
   if (!mz_zip_reader_init_file(&zip, FromPath(path).c_str(), 0))
   {
      r.error = "The table pack is not a readable .vpz (damaged or incomplete).";
      r.partial = true;
      return r;
   }
   size_t size = 0;
   void* data = mz_zip_reader_extract_file_to_heap(&zip, "script.vbs", &size, 0);
   if (data)
   {
      r.script = DecodeText(std::string(static_cast<const char*>(data), size));
      mz_free(data);
   }
   mz_zip_reader_end(&zip);
   r.ok = true;
   return r;
}

} // namespace

ScriptRead ReadTableScript(const fs::path& tablePath)
{
   ScriptRead r;
   std::error_code ec;
   const std::string name = Lower(FromPath(tablePath.filename()));
   // Partial downloads
   for (const std::string_view suffix : { ".crdownload", ".part", ".partial", ".download", ".tmp", ".opdownload" })
      if (name.ends_with(suffix))
      {
         r.error = "The file looks like a partial download.";
         r.partial = true;
         return r;
      }
   if (!fs::is_regular_file(tablePath, ec))
   {
      r.error = "The table file cannot be found.";
      return r;
   }
   const uint64_t size = fs::file_size(tablePath, ec);
   if (ec || size == 0)
   {
      r.error = "The table file is empty.";
      r.partial = true;
      return r;
   }
   {
      std::ifstream in(tablePath, std::ios::binary);
      unsigned char magic[8] = {};
      in.read(reinterpret_cast<char*>(magic), 8);
      const bool ole = magic[0] == 0xD0 && magic[1] == 0xCF && magic[2] == 0x11 && magic[3] == 0xE0;
      const bool zip = magic[0] == 'P' && magic[1] == 'K';
      if (!ole && !zip)
      {
         r.error = "The file is not a Visual Pinball table (damaged or not a table).";
         return r;
      }
      r = zip && !ole ? ReadVpzScript(tablePath) : ReadVpxScript(tablePath);
   }
   // External script override next to the table (<table>.vbs), as VPX loads it
   if (r.ok)
   {
      fs::path vbs = tablePath;
      vbs.replace_extension(".vbs");
      if (const auto ext = FindFileNoCase(tablePath.parent_path(), FromPath(vbs.filename())))
      {
         std::string text;
         if (ReadWhole(*ext, text))
            r.script = DecodeText(std::move(text));
      }
   }
   return r;
}

// ---------------------------------------------------------------------------------------------------
// Folders

std::vector<fs::path> SplitPathList(std::string_view list)
{
   std::vector<fs::path> out;
   size_t start = 0;
   while (start <= list.size())
   {
      size_t end = list.find(';', start);
      if (end == std::string_view::npos)
         end = list.size();
      const std::string part = Trim(list.substr(start, end - start));
      if (!part.empty())
         out.emplace_back(std::u8string(part.begin(), part.end()));
      start = end + 1;
   }
   return out;
}

Folders ResolveFolders(const FolderInputs& in)
{
   Folders f;
   f.tablePath = in.tablePath;
   const fs::path tableFolder = in.tablePath.parent_path();
   f.backglassFolder = tableFolder;
   AddUnique(f.romFolders, tableFolder / "pinmame" / "roms");
   AddUnique(f.romFolders, tableFolder / "roms");
   AddUnique(f.romFolders, in.configuredRomsFolder);
   if (!in.pinmamePluginPath.empty())
      AddUnique(f.romFolders, in.pinmamePluginPath / "roms");
   for (const fs::path& p : in.vpinmameRomPaths)
      AddUnique(f.romFolders, p);
   if (!in.vpinmameInstallPath.empty())
      AddUnique(f.romFolders, in.vpinmameInstallPath / "roms");

   // Scripts: FileLocator::SearchScript order
   AddUnique(f.scriptFolders, tableFolder);
   AddUnique(f.scriptFolders, tableFolder / "user");
   AddUnique(f.scriptFolders, tableFolder / "scripts");
   for (const fs::path& base : { in.appPath, in.prefPath })
   {
      if (base.empty())
         continue;
      AddUnique(f.scriptFolders, base);
      AddUnique(f.scriptFolders, base / "user");
      AddUnique(f.scriptFolders, base / "scripts");
      if (base == in.appPath)
         AddUnique(f.scriptFolders, base / "tables");
   }

   // Alt sound / alt color / PUP: next to the roms folders (pinmame/altsound/<rom>) and next to the table
   const auto addPack = [&](std::vector<fs::path>& list, const fs::path& roms, std::string_view sub)
   {
      if (roms.empty())
         return;
      const fs::path n = roms.lexically_normal();
      const fs::path parent = n.has_filename() ? n.parent_path() : n.parent_path().parent_path();
      AddUnique(list, parent / sub);
   };
   for (const fs::path& r : f.romFolders)
   {
      addPack(f.altSoundFolders, r, "altsound");
      addPack(f.altColorFolders, r, "altcolor");
   }
   AddUnique(f.altSoundFolders, tableFolder / "pinmame" / "altsound");
   AddUnique(f.altSoundFolders, tableFolder / "altsound");
   AddUnique(f.altColorFolders, tableFolder / "pinmame" / "altcolor");
   AddUnique(f.altColorFolders, tableFolder / "altcolor");
   for (const fs::path& p : in.extraAltSound)
      AddUnique(f.altSoundFolders, p);
   for (const fs::path& p : in.extraAltColor)
      AddUnique(f.altColorFolders, p);
   for (const fs::path& p : in.pupFolders)
      AddUnique(f.pupFolders, p);
   AddUnique(f.pupFolders, tableFolder / "pupvideos");

   // Where to put a missing ROM: the ROMs folder set in VPX, else the PinMAME plugin folder, else the table's own
   // pinmame/roms folder. PinMAME looks there first, and it travels with the table, so it works on every PC that
   // shares the table folders. Visual PinMAME's registry folders are still searched, but often belong to an old
   // install (another VPX version) and are not suggested.
   if (!in.configuredRomsFolder.empty())
      f.preferredRomsFolder = in.configuredRomsFolder;
   else if (!in.pinmamePluginPath.empty())
      f.preferredRomsFolder = in.pinmamePluginPath / "roms";
   else
      f.preferredRomsFolder = tableFolder / "pinmame" / "roms";
   return f;
}

std::optional<bool> IsRomHosted(const RomHosting& hosting, std::string_view rom)
{
   if (!hosting.catalogLoaded)
      return std::nullopt;
   const std::string r = Lower(rom);
   if (hosting.hosted.contains(r))
      return true;
   return false;
}

// ---------------------------------------------------------------------------------------------------
// Report helpers

int Report::Count(Severity severity) const
{
   return static_cast<int>(std::ranges::count_if(findings, [&](const Finding& f) { return f.severity == severity; }));
}

std::string Report::Summary() const
{
   switch (status)
   {
   case Status::Unknown: return "Not checked yet";
   case Status::Checking: return "Checking...";
   case Status::Ok:
      return Count(Severity::Info) > 0 ? "OK (" + std::to_string(Count(Severity::Info)) + " note" + (Count(Severity::Info) == 1 ? "" : "s") + ")" : "OK";
   case Status::Warning:
   {
      const int w = Count(Severity::Warning);
      return std::to_string(w) + (w == 1 ? " warning" : " warnings");
   }
   case Status::Broken:
   {
      for (const Finding& f : findings)
         if (f.severity == Severity::Broken)
            return "Broken: " + [&]
            {
               std::string s = f.summary;
               if (!s.empty())
                  s[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[0])) == s[0] ? s[0] : std::tolower(static_cast<unsigned char>(s[0])));
               return s;
            }();
      return "Broken";
   }
   }
   return {};
}

std::vector<std::string> Report::Lines() const
{
   std::vector<std::string> lines;
   lines.push_back("Audit: " + Summary());
   for (const Finding& f : findings)
   {
      const char* tag = f.severity == Severity::Broken ? "Broken: " : f.severity == Severity::Warning ? "Warning: " : "Note: ";
      lines.push_back(std::string(tag) + f.summary);
      if (!f.hint.empty())
         lines.push_back("   " + f.hint);
   }
   if (findings.empty() && status == Status::Ok)
      for (const std::string& n : notes)
         lines.push_back("   " + n);
   return lines;
}

std::vector<std::string> Report::AttentionLines(size_t maxReasons) const
{
   std::vector<std::string> lines;
   if (status != Status::Broken && status != Status::Warning)
      return lines;
   std::vector<const Finding*> reasons;
   for (const Severity sev : { Severity::Broken, Severity::Warning })
      for (const Finding& f : findings)
         if (f.severity == sev)
            reasons.push_back(&f);
   if (status == Status::Broken)
      lines.push_back(Summary());
   else if (!reasons.empty())
      lines.push_back("Warning: " + reasons.front()->summary);
   else
      lines.push_back(Summary());
   for (size_t i = 1; i < reasons.size() && i < maxReasons; i++)
      lines.push_back("Also: " + reasons[i]->summary);
   if (reasons.size() > maxReasons)
      lines.push_back("and " + std::to_string(reasons.size() - maxReasons) + " more (Audit Table lists them)");
   if (!reasons.empty() && !reasons.front()->hint.empty())
   {
      // The folder list searched is long: the Audit Table page has it
      std::string hint = reasons.front()->hint;
      if (const size_t looked = hint.find(" Looked in: "); looked != std::string::npos)
         hint.resize(looked);
      lines.push_back(hint);
   }
   return lines;
}

const char* BadgeText(Status status)
{
   switch (status)
   {
   case Status::Ok: return "OK";
   case Status::Warning: return "!";
   case Status::Broken: return "BROKEN";
   default: return "";
   }
}

const char* StatusName(Status status)
{
   switch (status)
   {
   case Status::Unknown: return "Not checked";
   case Status::Checking: return "Checking";
   case Status::Ok: return "OK";
   case Status::Warning: return "Warning";
   case Status::Broken: return "Broken";
   }
   return "";
}

// ---------------------------------------------------------------------------------------------------
// Audit

constexpr uint64_t kMissingTable = std::numeric_limits<uint64_t>::max();

fs::path IncompleteTablePath(const fs::path& folder)
{
   fs::path f = folder;
   if (f.filename().empty())
      f = f.parent_path();
   return f / (f.filename().native() + fs::path(".vpx").native());
}

namespace
{
bool IsAssetDir(const fs::path& dir)
{
   const std::string n = Lower(FromPath(dir.filename()));
   static const std::set<std::string> assets { "pinmame", "roms", "altsound", "altcolor", "pupvideos", "nvram", "music", "user", "medias", "media", "cache",
      "b2s", "serum", "scripts", "vni", "dmd", "__macosx" };
   return n.empty() || n[0] == '.' || assets.contains(n);
}

bool DirHasRomArchive(const fs::path& dir)
{
   std::error_code ec;
   if (!fs::is_directory(dir, ec))
      return false;
   for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      if (!it->is_regular_file(fec))
         continue;
      const std::string ext = Lower(FromPath(it->path().extension()));
      if (ext == ".zip" || ext == ".7z")
         return true;
   }
   return false;
}

// Looks at one folder: table file present? backglass? ROM?
struct FolderContents
{
   bool hasTable = false;
   bool hasBackglass = false;
   bool hasRom = false;
};

FolderContents ContentsOf(const fs::path& folder)
{
   FolderContents c;
   std::error_code ec;
   for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      std::error_code fec;
      const std::string ext = Lower(FromPath(it->path().extension()));
      if (it->is_regular_file(fec))
      {
         if (ext == ".vpx" || ext == ".vpz")
            c.hasTable = true;
         else if (ext == ".directb2s")
            c.hasBackglass = true;
      }
      else if (it->is_directory(fec) && ext == ".vpz")
         c.hasTable = true;
      else if (it->is_directory(fec) && fs::exists(it->path() / "manifest.json", fec))
         c.hasTable = true; // Folder pack
   }
   c.hasRom = DirHasRomArchive(folder / "pinmame" / "roms") || DirHasRomArchive(folder / "roms");
   return c;
}

IncompleteFolder InspectFolder(const fs::path& folder)
{
   const FolderContents c = ContentsOf(folder);
   IncompleteFolder f;
   f.folder = folder;
   f.tablePath = IncompleteTablePath(folder);
   f.hasBackglass = c.hasBackglass;
   f.hasRom = c.hasRom;
   return f;
}
} // namespace

std::vector<IncompleteFolder> FindIncompleteTableFolders(const std::vector<fs::path>& roots, int maxDepth)
{
   std::vector<IncompleteFolder> out;
   std::set<fs::path> seen;
   for (const fs::path& root : roots)
   {
      std::vector<std::pair<fs::path, int>> pending { { root, 0 } };
      while (!pending.empty())
      {
         const auto [dir, depth] = pending.back();
         pending.pop_back();
         std::error_code ec;
         if (!fs::is_directory(dir, ec) || !seen.insert(dir.lexically_normal()).second)
            continue;
         const FolderContents c = ContentsOf(dir);
         if (depth > 0 && !c.hasTable && (c.hasBackglass || c.hasRom))
         {
            IncompleteFolder f;
            f.folder = dir;
            f.tablePath = IncompleteTablePath(dir);
            f.hasBackglass = c.hasBackglass;
            f.hasRom = c.hasRom;
            out.push_back(std::move(f));
         }
         if (c.hasTable || depth >= maxDepth)
            continue; // A table folder's subfolders are its own data
         for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
         {
            std::error_code dec;
            if (it->is_directory(dec) && !IsAssetDir(it->path()))
               pending.push_back({ it->path(), depth + 1 });
         }
      }
   }
   std::sort(out.begin(), out.end(), [](const IncompleteFolder& a, const IncompleteFolder& b) { return a.folder < b.folder; });
   return out;
}

std::string IncompleteImportSummary(const fs::path& tableFolder)
{
   if (tableFolder.empty())
      return {};
   const FolderContents c = ContentsOf(tableFolder);
   if (c.hasTable || (!c.hasBackglass && !c.hasRom))
      return {};
   std::string have;
   if (c.hasRom)
      have = "ROM";
   if (c.hasBackglass)
      have += have.empty() ? "backglass" : ", backglass";
   return "Already imported: " + have + ". Missing: table file (.vpx)";
}

bool FolderLacksTableFile(const fs::path& tableFolder)
{
   if (tableFolder.empty())
      return false;
   std::error_code ec;
   if (!fs::is_directory(tableFolder, ec))
      return false;
   return !ContentsOf(tableFolder).hasTable;
}

std::string MissingTableFileImportMessage(const fs::path& tableFolder)
{
   if (!FolderLacksTableFile(tableFolder))
      return {};
   const FolderContents c = ContentsOf(tableFolder);
   if (!c.hasBackglass && !c.hasRom)
      return {};
   const std::string what = c.hasBackglass && c.hasRom ? "backglass and ROM" : c.hasBackglass ? "backglass" : "ROM";
   return "Imported " + what + "; table file (.vpx) still needed";
}

Report Audit(const Folders& folders, const AuditOptions& options)
{
   Report r;
   r.tablePath = folders.tablePath;
   const fs::path table = folders.tablePath;
   const fs::path tableFolder = table.parent_path();
   const std::string stem = FromPath(table.stem());

   const auto add = [&](Severity sev, Kind kind, std::string subject, std::string summary, std::string hint, Action action, fs::path folder, std::string query = {})
   {
      Finding f;
      f.severity = sev;
      f.kind = kind;
      f.subject = std::move(subject);
      f.summary = std::move(summary);
      f.hint = std::move(hint);
      f.action = action;
      f.folder = std::move(folder);
      f.browserQuery = std::move(query);
      r.findings.push_back(std::move(f));
   };

   const ScriptRead script = ReadTableScript(table);
   std::error_code missingEc;
   if (!script.ok && !fs::exists(table, missingEc) && !tableFolder.empty())
   {
      const IncompleteFolder inc = InspectFolder(tableFolder);
      if (inc.hasBackglass || inc.hasRom)
      {
         const std::string only = inc.hasBackglass && inc.hasRom ? "only the backglass/ROM were downloaded" : inc.hasBackglass ? "only the backglass was downloaded" : "only the ROM was downloaded";
         add(Severity::Broken, Kind::TableFile, FromPath(tableFolder.filename()), "Table file (.vpx) missing: " + only,
            "Get the table file from the table sites (Get table file) and put it in this folder.", Action::GetTableFile, tableFolder, stem);
         r.status = Status::Broken;
         return r;
      }
   }
   if (!script.ok)
   {
      add(Severity::Broken, Kind::TableFile, FromPath(table.filename()), "Table file problem", script.error + " Download or copy the table again.", Action::OpenFolder, tableFolder);
      r.status = Status::Broken;
      return r;
   }

   const ScriptFacts facts = AnalyzeScript(script.script);
   r.romName = facts.romName;
   r.usesB2S = facts.usesB2S;

   // ROM
   std::string pupAliasRom; // Real ROM set behind a cGameName that is only a PinMAME alias named like the PUP pack
   if (!facts.romName.empty())
   {
      const auto findRom = [&](const std::string& rom) -> std::optional<fs::path>
      {
         for (const fs::path& dir : folders.romFolders)
         {
            for (const char* ext : { ".zip", ".7z" })
               if (FindFileNoCase(dir, rom + ext))
                  return dir;
            // Some sets are stored unzipped in a folder named after the ROM
            if (const auto d = FindDirNoCase(dir, rom); d && DirHasAnyFile(*d))
               return dir;
         }
         return std::nullopt;
      };
      std::optional<fs::path> found = findRom(facts.romName);
      // cGameName equals the PUP pack name (cPuPPack): the table starts PinMAME with an alias of that name
      // (VPMAlias.txt maps it to the real set). When the alias file is missing, the ROM set the script
      // addresses with Games("<rom>") stands in for it, so an installed sorcr_l1 is not "Missing ROM alienspupver".
      if (!found && !facts.pupPackName.empty() && Lower(facts.pupPackName) == facts.romName)
      {
         std::vector<fs::path> aliasFiles;
         for (const fs::path& dir : folders.romFolders)
            if (!dir.empty())
               aliasFiles.push_back(dir.parent_path() / "VPMAlias.txt");
         for (const fs::path& f : aliasFiles)
         {
            std::ifstream in(f, std::ios::binary);
            if (!in)
               continue;
            std::string line;
            while (std::getline(in, line))
            {
               const size_t comma = line.find(',');
               if (comma == std::string::npos)
                  continue;
               const std::string from = Lower(Trim(line.substr(0, comma)));
               std::string to = Trim(line.substr(comma + 1));
               if (const size_t cut = to.find_first_of(", \t\r"); cut != std::string::npos)
                  to = to.substr(0, cut);
               to = Lower(to);
               if (from == facts.romName && !to.empty())
                  if (const auto d = findRom(to))
                  {
                     found = d;
                     pupAliasRom = to;
                  }
               if (found)
                  break;
            }
            if (found)
               break;
         }
         if (!found)
            for (const std::string& rom : facts.referencedRoms)
               if (rom != facts.romName)
                  if (const auto d = findRom(rom))
                  {
                     found = d;
                     pupAliasRom = rom;
                     break;
                  }
      }
      if (found)
         r.romFoundIn = FromPath(*found);
      if (found)
         if (pupAliasRom.empty())
            r.notes.push_back("ROM " + facts.romName + " found in " + r.romFoundIn);
         else
            r.notes.push_back("ROM " + pupAliasRom + " found in " + r.romFoundIn + " (" + facts.romName + " is the table's PinMAME alias / PUP pack name)");
      else
      {
         std::string searched;
         for (const fs::path& dir : folders.romFolders)
            searched += (searched.empty() ? "" : ", ") + FromPath(dir);
         const std::optional<bool> hosted = options.hosting ? IsRomHosted(*options.hosting, facts.romName) : std::nullopt;
         const fs::path dest = folders.preferredRomsFolder.empty() ? tableFolder / "pinmame" / "roms" : folders.preferredRomsFolder;
         if (hosted.has_value() && !*hosted)
         {
            add(Severity::Broken, Kind::Rom, facts.romName, "Missing ROM " + facts.romName,
               "ROM " + facts.romName + " isn't hosted on the table sites; copy " + facts.romName + ".zip into " + FromPath(dest), Action::OpenRomsFolder, dest);
         }
         else
         {
            std::string query = facts.romName;
            if (options.hosting)
               if (const auto g = options.hosting->gameOfRom.find(facts.romName); g != options.hosting->gameOfRom.end())
                  query = g->second;
            if (query == facts.romName && !options.tableTitle.empty())
               query = options.tableTitle;
            add(Severity::Broken, Kind::Rom, facts.romName, "Missing ROM " + facts.romName,
               "Copy " + facts.romName + ".zip into " + FromPath(dest) + (hosted.has_value() ? ". The Table Browser can fetch it with Get it." : "") + " Looked in: " + searched,
               hosted.has_value() ? Action::FindInBrowser : Action::OpenRomsFolder, dest, query);
         }
      }
   }

   // Scripts
   for (const ScriptDependency& dep : facts.scripts)
   {
      bool found = false;
      const fs::path rel(std::u8string(dep.file.begin(), dep.file.end()));
      for (const fs::path& dir : folders.scriptFolders)
      {
         if (rel.has_parent_path())
         {
            std::error_code ec;
            if (fs::is_regular_file(dir / rel, ec))
            {
               found = true;
               break;
            }
         }
         if (FindFileNoCase(dir, FromPath(rel.filename())))
         {
            found = true;
            break;
         }
      }
      if (found)
         continue;
      const fs::path scriptsDir = folders.scriptFolders.empty() ? tableFolder : folders.scriptFolders.back();
      fs::path hintDir = tableFolder;
      for (const fs::path& dir : folders.scriptFolders)
         if (Lower(FromPath(dir.filename())) == "scripts")
         {
            hintDir = dir;
            break;
         }
      (void)scriptsDir;
      if (dep.required)
         add(Severity::Broken, Kind::Script, dep.file, "Missing script " + dep.file,
            "The table loads " + dep.file + " and cannot run without it. Install the VPX scripts package into " + FromPath(hintDir) + ".", Action::OpenFolder, hintDir);
      else
         add(Severity::Warning, Kind::Script, dep.file, "Optional script " + dep.file + " is missing",
            "The table tries to load " + dep.file + ". It usually still runs, but features from that script are off. Put " + dep.file + " in " + FromPath(hintDir) + " if you use it.",
            Action::OpenFolder, hintDir);
   }

   // Backglass
   if (facts.usesB2S)
   {
      const fs::path bgFolder = folders.backglassFolder.empty() ? tableFolder : folders.backglassFolder;
      if (FindFileNoCase(bgFolder, stem + ".directb2s"))
         r.notes.push_back("Backglass " + stem + ".directb2s found");
      else
         add(Severity::Warning, Kind::Backglass, stem + ".directb2s", "Backglass file is missing",
            "The table uses a B2S backglass but " + stem + ".directb2s is not next to the table. The table plays, but the backglass stays blank.", Action::FindInBrowser, bgFolder,
            options.tableTitle.empty() ? stem : options.tableTitle);
   }

   // Packs
   const auto packPresent = [&](const std::vector<fs::path>& parents, const std::string& rom)
   {
      for (const fs::path& p : parents)
         if (const auto d = FindDirNoCase(p, rom); d && DirHasAnyFile(*d))
            return true;
      return false;
   };
   if (!facts.romName.empty())
   {
      if (facts.mentionsAltSound && !packPresent(folders.altSoundFolders, facts.romName))
         add(Severity::Info, Kind::AltSound, facts.romName, "Alt sound pack not installed",
            "The script mentions alt sound, but no pinmame/altsound/" + facts.romName + " folder was found. Optional.", Action::FindInBrowser, tableFolder,
            options.tableTitle.empty() ? stem : options.tableTitle);
      if (facts.mentionsAltColor && !packPresent(folders.altColorFolders, facts.romName))
         add(Severity::Info, Kind::AltColor, facts.romName, "Alt color pack not installed",
            "The script mentions alt color (Serum / Pin2DMD), but no pinmame/altcolor/" + facts.romName + " folder was found. Optional.", Action::FindInBrowser, tableFolder,
            options.tableTitle.empty() ? stem : options.tableTitle);
      if (facts.mentionsPup)
      {
         // The PUP plugin opens pupvideos/<name the script passes to B2SInit>, which is cPuPPack when the script sets it
         const std::string pack = facts.pupPackName.empty() ? facts.romName : Lower(facts.pupPackName);
         if (!packPresent(folders.pupFolders, pack))
            add(Severity::Info, Kind::PupPack, pack, "PUP pack not installed",
               "The script mentions PinUP Player, but no pupvideos/" + pack + " folder was found. Optional.", Action::FindInBrowser, tableFolder,
               options.tableTitle.empty() ? stem : options.tableTitle);
      }
   }

   if (r.Count(Severity::Broken) > 0)
      r.status = Status::Broken;
   else if (r.Count(Severity::Warning) > 0)
      r.status = Status::Warning;
   else
      r.status = Status::Ok;
   if (r.status == Status::Ok && r.notes.empty())
      r.notes.push_back(facts.romName.empty() ? "No ROM needed" : "All checked files are present");
   return r;
}

LaunchPrompt LaunchCheck(const Report& report, bool warnBeforeLaunch)
{
   LaunchPrompt p;
   if (!warnBeforeLaunch || report.status != Status::Broken)
      return p;
   p.ask = true;
   p.title = "This table looks broken";
   for (const Finding& f : report.findings)
      if (f.severity == Severity::Broken)
      {
         p.lines.push_back(f.summary);
         if (!f.hint.empty())
            p.lines.push_back(f.hint);
      }
   p.lines.push_back("Start it anyway?");
   return p;
}

// ---------------------------------------------------------------------------------------------------
// Cache

AuditCache::AuditCache(Job job)
   : m_job(std::move(job))
{
   m_thread = std::thread([this]() { Worker(); });
}

AuditCache::~AuditCache()
{
   {
      std::lock_guard lock(m_mutex);
      m_stop = true;
   }
   m_cv.notify_all();
   if (m_thread.joinable())
      m_thread.join();
}

bool AuditCache::Fresh(const fs::path& table, const Entry& e) const
{
   if (!e.valid)
      return false;
   std::error_code ec;
   if (!fs::exists(table, ec))
   {
      // Incomplete table folder (no table file): keyed by the folder's own stamp
      if (e.size != kMissingTable)
         return false;
      const auto folderTime = fs::last_write_time(table.parent_path(), ec);
      return !ec && folderTime == e.mtime;
   }
   const auto mtime = fs::last_write_time(table, ec);
   if (ec)
      return false;
   const uint64_t size = fs::is_regular_file(table, ec) ? static_cast<uint64_t>(fs::file_size(table, ec)) : 0;
   return mtime == e.mtime && size == e.size;
}

Status AuditCache::Request(const fs::path& table)
{
   std::lock_guard lock(m_mutex);
   if (const auto it = m_entries.find(table); it != m_entries.end() && Fresh(table, it->second))
      return it->second.report.status;
   if (!m_queued.contains(table) && m_running != table)
   {
      m_queue.push_back(table);
      m_queued.insert(table);
      m_cv.notify_one();
   }
   return Status::Checking;
}

void AuditCache::Recheck(const fs::path& table)
{
   {
      std::lock_guard lock(m_mutex);
      m_entries.erase(table);
      if (!m_queued.contains(table))
      {
         m_queue.push_front(table);
         m_queued.insert(table);
      }
   }
   m_cv.notify_one();
}

void AuditCache::SetFilter(std::function<Report(Report)> filter)
{
   {
      std::lock_guard lock(m_mutex);
      m_filter = std::move(filter);
   }
   NotifyFilterChanged();
}

std::optional<Report> AuditCache::Get(const fs::path& table) const
{
   Report report;
   std::function<Report(Report)> filter;
   {
      std::lock_guard lock(m_mutex);
      const auto it = m_entries.find(table);
      if (it == m_entries.end() || !Fresh(table, it->second))
         return std::nullopt;
      report = it->second.report;
      filter = m_filter;
   }
   if (filter)
      report = filter(std::move(report)); // Outside the lock: the filter may take its own
   return report;
}

Status AuditCache::StatusOf(const fs::path& table) const
{
   Report report;
   std::function<Report(Report)> filter;
   {
      std::lock_guard lock(m_mutex);
      const auto it = m_entries.find(table);
      if (it == m_entries.end() || !Fresh(table, it->second))
      {
         if (m_queued.contains(table) || m_running == table)
            return Status::Checking;
         return Status::Unknown;
      }
      if (!m_filter || it->second.report.findings.empty())
         return it->second.report.status;
      report = it->second.report;
      filter = m_filter;
   }
   return filter(std::move(report)).status;
}

size_t AuditCache::Pending() const
{
   std::lock_guard lock(m_mutex);
   return m_queue.size() + (m_running ? 1 : 0);
}

void AuditCache::Clear()
{
   std::lock_guard lock(m_mutex);
   m_entries.clear();
}

void AuditCache::WaitIdle()
{
   std::unique_lock lock(m_mutex);
   m_idleCv.wait(lock, [&]() { return m_queue.empty() && !m_running; });
}

void AuditCache::Worker()
{
   std::unique_lock lock(m_mutex);
   while (true)
   {
      m_cv.wait(lock, [&]() { return m_stop || !m_queue.empty(); });
      if (m_stop)
         return;
      const fs::path table = m_queue.front();
      m_queue.pop_front();
      m_queued.erase(table);
      m_running = table;
      lock.unlock();
      std::error_code ec;
      auto mtime = fs::last_write_time(table, ec);
      uint64_t size = fs::is_regular_file(table, ec) ? static_cast<uint64_t>(fs::file_size(table, ec)) : 0;
      if (!fs::exists(table, ec))
      {
         mtime = fs::last_write_time(table.parent_path(), ec);
         size = kMissingTable;
      }
      Report report;
      try
      {
         report = m_job(table);
      }
      catch (...)
      {
         report.tablePath = table;
         report.status = Status::Unknown;
      }
      lock.lock();
      Entry e;
      e.report = std::move(report);
      e.mtime = mtime;
      e.size = size;
      e.valid = true;
      m_entries[table] = std::move(e);
      m_running.reset();
      m_completed.fetch_add(1);
      if (m_queue.empty())
         m_idleCv.notify_all();
   }
}

}
