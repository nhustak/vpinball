// license:GPLv3+

#include "UserMessageText.h"

#include <algorithm>
#include <cctype>

namespace VPX::UserMessageText
{

namespace
{
bool IsSep(char c) { return c == '\\' || c == '/'; }

bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// Start of an absolute path at i: "C:\\" / "C:/", "\\\\server", or "/" preceded by a delimiter
bool PathStartsAt(std::string_view s, size_t i)
{
   if (i + 2 < s.size() && std::isalpha(static_cast<unsigned char>(s[i])) && s[i + 1] == ':' && IsSep(s[i + 2]))
      return i == 0 || !std::isalnum(static_cast<unsigned char>(s[i - 1]));
   if (i + 2 < s.size() && s[i] == '\\' && s[i + 1] == '\\' && std::isalnum(static_cast<unsigned char>(s[i + 2])))
      return i == 0 || !IsSep(s[i - 1]);
   if (i + 1 < s.size() && s[i] == '/' && (std::isalnum(static_cast<unsigned char>(s[i + 1])) || s[i + 1] == '.'))
      return i == 0 || IsSpace(s[i - 1]) || s[i - 1] == '"' || s[i - 1] == '\'' || s[i - 1] == '(';
   return false;
}

struct Span
{
   size_t begin, end;
};

std::vector<Span> PathSpans(std::string_view s)
{
   std::vector<Span> out;
   size_t i = 0;
   while (i < s.size())
   {
      if (!PathStartsAt(s, i))
      {
         i++;
         continue;
      }
      const char open = i > 0 ? s[i - 1] : '\0';
      size_t end = i;
      if (open == '"' || open == '\'')
      {
         const size_t close = s.find(open, i);
         end = close == std::string_view::npos ? s.size() : close;
      }
      else
      {
         while (end < s.size() && !IsSpace(s[end]) && s[end] != '"' && s[end] != '\'' && s[end] != ')')
            end++;
         // A trailing sentence punctuation is not part of the path
         while (end > i + 1 && (s[end - 1] == '.' || s[end - 1] == ',' || s[end - 1] == ';' || s[end - 1] == ':'))
            end--;
      }
      out.push_back({ i, end });
      i = std::max(end, i + 1);
   }
   return out;
}

std::string Normalized(std::string_view p)
{
   std::string out;
   out.reserve(p.size());
   for (const char c : p)
      out += IsSep(c) ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
   while (out.size() > 1 && out.back() == '/')
      out.pop_back();
   return out;
}

std::string_view FileName(std::string_view path)
{
   while (!path.empty() && IsSep(path.back()))
      path.remove_suffix(1);
   const size_t sep = path.find_last_of("\\/");
   return sep == std::string_view::npos ? path : path.substr(sep + 1);
}

// Largest prefix length <= n that does not split a UTF-8 sequence
size_t Utf8Cut(std::string_view s, size_t n)
{
   if (n >= s.size())
      return s.size();
   while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
      n--;
   return n;
}

size_t Utf8Next(std::string_view s, size_t i)
{
   if (i >= s.size())
      return s.size();
   i++;
   while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80)
      i++;
   return i;
}
}

std::vector<std::string> FindPaths(std::string_view message)
{
   std::vector<std::string> out;
   for (const Span& sp : PathSpans(message))
      out.emplace_back(message.substr(sp.begin, sp.end - sp.begin));
   return out;
}

bool IsInsideFolder(std::string_view path, std::string_view folder)
{
   const std::string p = Normalized(path), f = Normalized(folder);
   if (f.empty() || p.size() <= f.size())
      return false;
   return p.starts_with(f) && (p[f.size()] == '/' || f.back() == '/');
}

bool ShouldStayInLog(std::string_view message, const std::vector<std::string>& quietFolders)
{
   const std::vector<std::string> paths = FindPaths(message);
   if (paths.empty())
      return false;
   for (const std::string& p : paths)
   {
      bool quiet = false;
      for (const std::string& f : quietFolders)
         quiet = quiet || IsInsideFolder(p, f);
      if (!quiet)
         return false;
   }
   return true;
}

std::string ForDisplay(std::string_view message, size_t maxChars)
{
   std::string replaced;
   size_t at = 0;
   for (const Span& sp : PathSpans(message))
   {
      replaced.append(message.substr(at, sp.begin - at));
      const std::string_view name = FileName(message.substr(sp.begin, sp.end - sp.begin));
      replaced.append(name.empty() ? std::string_view("(file)") : name);
      at = sp.end;
   }
   replaced.append(message.substr(at));

   std::string out;
   out.reserve(replaced.size());
   bool space = false;
   for (const char c : replaced)
   {
      if (c == '\n')
      {
         while (!out.empty() && out.back() == ' ')
            out.pop_back();
         if (!out.empty() && out.back() != '\n')
            out += '\n';
         space = false;
      }
      else if (IsSpace(c))
         space = !out.empty() && out.back() != '\n';
      else
      {
         if (space)
            out += ' ';
         space = false;
         out += c;
      }
   }
   while (!out.empty() && (out.back() == '\n' || out.back() == ' '))
      out.pop_back();
   if (maxChars >= 4 && out.size() > maxChars)
   {
      out.resize(Utf8Cut(out, maxChars - 3));
      while (!out.empty() && (out.back() == ' ' || out.back() == '\n'))
         out.pop_back();
      out += "...";
   }
   return out;
}

RecentMessages::RecentMessages(uint64_t windowMs, size_t capacity)
   : m_windowMs(windowMs)
   , m_capacity(std::max<size_t>(1, capacity))
{
}

bool RecentMessages::Admit(std::string_view message, uint64_t nowMs)
{
   std::erase_if(m_entries, [&](const Entry& e) { return nowMs < e.atMs || nowMs - e.atMs >= m_windowMs; });
   for (const Entry& e : m_entries)
      if (e.message == message)
         return false;
   m_entries.push_back({ std::string(message), nowMs });
   while (m_entries.size() > m_capacity)
      m_entries.pop_front();
   return true;
}

std::vector<std::string> Wrap(std::string_view text, float maxWidth, const std::function<float(std::string_view)>& measure, size_t maxLines)
{
   std::vector<std::string> lines;
   if (text.empty() || !measure)
      return lines;
   bool truncated = false;
   const auto push = [&](std::string line)
   {
      if (maxLines > 0 && lines.size() >= maxLines)
      {
         truncated = true;
         return false;
      }
      lines.push_back(std::move(line));
      return true;
   };
   const auto fits = [&](std::string_view s) { return measure(s) <= maxWidth; };

   size_t start = 0;
   while (start <= text.size() && !truncated)
   {
      const size_t nl = text.find('\n', start);
      const std::string_view para = text.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);
      std::string line;
      size_t i = 0;
      while (i < para.size() && !truncated)
      {
         while (i < para.size() && para[i] == ' ')
            i++;
         if (i >= para.size())
            break;
         size_t e = i;
         while (e < para.size() && para[e] != ' ')
            e++;
         std::string_view word = para.substr(i, e - i);
         i = e;
         const std::string candidate = line.empty() ? std::string(word) : line + ' ' + std::string(word);
         if (fits(candidate))
         {
            line = candidate;
            continue;
         }
         if (!line.empty())
         {
            if (!push(line))
               break;
            line.clear();
         }
         // The word alone: break it on UTF-8 boundaries while it does not fit
         while (!word.empty() && !fits(word))
         {
            size_t cut = Utf8Next(word, 0);
            for (size_t next = Utf8Next(word, cut); next <= word.size() && fits(word.substr(0, next)); next = Utf8Next(word, next))
            {
               cut = next;
               if (next == word.size())
                  break;
            }
            if (!push(std::string(word.substr(0, cut))))
               break;
            word.remove_prefix(cut);
         }
         line = std::string(word);
      }
      if (!truncated && (!line.empty() || para.empty()))
         push(line);
      if (nl == std::string_view::npos)
         break;
      start = nl + 1;
   }
   if (truncated && !lines.empty())
   {
      std::string& last = lines.back();
      while (!last.empty() && !fits(last + "..."))
         last.resize(Utf8Cut(last, last.size() - 1));
      while (!last.empty() && last.back() == ' ')
         last.pop_back();
      last += "...";
   }
   return lines;
}

float ToastFontSize(float displayW, float displayH, float baseSize)
{
   const float side = std::min(displayW, displayH);
   if (!(side > 0.f))
      return baseSize;
   return std::clamp(side * 0.022f, baseSize, std::max(baseSize, 72.f));
}

float ToastTextWidth(float displayW, float fontSize, float margin)
{
   const float available = std::max(1.f, displayW - 2.f * margin);
   return std::min(available, std::max(1.f, fontSize) * 21.f); // ~42 average characters (half an em each)
}

Box PlaceToast(float displayW, float displayH, float contentW, float contentH, float y, float margin)
{
   Box b;
   b.w = std::clamp(contentW, 0.f, std::max(0.f, displayW - 2.f * margin));
   b.x = std::max(margin, (displayW - b.w) * 0.5f);
   b.y = std::max(margin, y);
   const float bottom = displayH - margin;
   if (b.y >= bottom)
   {
      b.visible = false;
      b.h = 0.f;
      return b;
   }
   b.h = std::min(std::max(0.f, contentH), bottom - b.y);
   return b;
}

}
