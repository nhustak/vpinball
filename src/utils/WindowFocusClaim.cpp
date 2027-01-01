// license:GPLv3+

#include "utils/WindowFocusClaim.h"

#ifdef _WIN32
   #ifndef WIN32_LEAN_AND_MEAN
      #define WIN32_LEAN_AND_MEAN
   #endif
   #ifndef NOMINMAX
      #define NOMINMAX
   #endif
   #include <windows.h>
#endif

namespace VPX::WindowFocusClaim
{

void StartupClaim::Begin(const uint64_t nowMs)
{
   if (m_started)
      return;
   m_started = true;
   m_startMs = nowMs;
}

bool StartupClaim::AttemptDue(const uint64_t nowMs) const
{
   if (!m_started || m_finished || m_attempts >= kRetryCount)
      return false;
   if (nowMs < m_startMs)
      return true;
   return nowMs - m_startMs >= kRetryDelaysMs[m_attempts];
}

void StartupClaim::OnAttempt(const uint64_t /*nowMs*/, const bool foregroundNow)
{
   if (!m_started || m_finished)
      return;
   m_attempts++;
   if (foregroundNow)
   {
      m_succeeded = true;
      m_finished = true;
   }
   else if (m_attempts >= kRetryCount)
      m_finished = true;
}

bool ShouldShowNoFocusNotice(const NoticeInput& in)
{
   if (!in.frontend || !in.startupOver || !in.windowVisible || in.windowMinimized || in.foregroundIsVpx)
      return false;
   return in.notForegroundForMs >= kNoticeDelayMs;
}

const char* NoFocusNoticeTitle() { return "VPX doesn't have keyboard focus"; }
const char* NoFocusNoticeText() { return "Click this window to use the keys and cabinet buttons"; }

std::string AttemptLogLine(const int attempt, const bool foregroundNow, const std::string& foregroundDescription)
{
   std::string s = "Keyboard focus: startup attempt " + std::to_string(attempt) + (foregroundNow ? " succeeded, the playfield is the foreground window" : " did not get the foreground");
   if (!foregroundNow && !foregroundDescription.empty())
      s += "; foreground is " + foregroundDescription;
   return s;
}

std::string StartupResultLogLine(const bool succeeded, const int attempts, const std::string& foregroundDescription)
{
   std::string s = succeeded ? "Keyboard focus: playfield has the foreground after " : "Keyboard focus: playfield did NOT get the foreground after ";
   s += std::to_string(attempts) + (attempts == 1 ? " attempt" : " attempts");
   if (!succeeded && !foregroundDescription.empty())
      s += "; foreground is " + foregroundDescription;
   return s;
}

#ifdef _WIN32

namespace
{
std::string NarrowAscii(const std::wstring& w)
{
   std::string s;
   for (const wchar_t c : w)
      s += (c >= 32 && c < 127) ? static_cast<char>(c) : '?';
   return s;
}
}

bool IsForeground(void* const hwnd)
{
   return hwnd != nullptr && GetForegroundWindow() == static_cast<HWND>(hwnd);
}

bool ForegroundBelongsToThisProcess()
{
   const HWND fg = GetForegroundWindow();
   if (fg == nullptr)
      return false;
   DWORD pid = 0;
   GetWindowThreadProcessId(fg, &pid);
   return pid == GetCurrentProcessId();
}

std::string DescribeForegroundWindow()
{
   const HWND fg = GetForegroundWindow();
   if (fg == nullptr)
      return "none";
   wchar_t title[256] = {};
   GetWindowTextW(fg, title, 255);
   DWORD pid = 0;
   GetWindowThreadProcessId(fg, &pid);
   std::string exe = "?";
   if (const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); h != nullptr)
   {
      wchar_t path[MAX_PATH] = {};
      DWORD len = MAX_PATH;
      if (QueryFullProcessImageNameW(h, 0, path, &len))
      {
         std::wstring p(path);
         const size_t slash = p.find_last_of(L"\\/");
         if (slash != std::wstring::npos)
            p = p.substr(slash + 1);
         exe = NarrowAscii(p);
      }
      CloseHandle(h);
   }
   return "'" + NarrowAscii(title) + "' (" + exe + ", pid " + std::to_string(pid) + ")";
}

bool ClaimForeground(void* const hwndPtr)
{
   const HWND hwnd = static_cast<HWND>(hwndPtr);
   if (hwnd == nullptr)
      return false;
   if (GetForegroundWindow() == hwnd)
   {
      if (GetFocus() != hwnd)
         SetFocus(hwnd);
      return true;
   }

   if (IsIconic(hwnd))
      ShowWindow(hwnd, SW_RESTORE);

   const HWND fg = GetForegroundWindow();
   const DWORD fgThread = fg != nullptr ? GetWindowThreadProcessId(fg, nullptr) : 0;
   const DWORD thisThread = GetCurrentThreadId();
   const bool attach = fgThread != 0 && fgThread != thisThread && AttachThreadInput(thisThread, fgThread, TRUE) != FALSE;

   const bool wasTopmost = (GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
   BringWindowToTop(hwnd);
   if (!wasTopmost)
      SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
   SetForegroundWindow(hwnd);
   SetActiveWindow(hwnd);
   SetFocus(hwnd);
   if (!wasTopmost)
      SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

   if (attach)
      AttachThreadInput(thisThread, fgThread, FALSE);

   return GetForegroundWindow() == hwnd;
}

#endif

}
