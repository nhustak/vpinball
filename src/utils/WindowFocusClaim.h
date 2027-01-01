// license:GPLv3+

#pragma once

// Keyboard focus of the playfield / frontend window at startup, and the "no keyboard focus" notice.
//
// Windows only lets a process put its window in the foreground when it was started by the foreground process (a
// desktop shortcut or the Start menu, started by Explorer while it is in front) or was itself given the right to.
// A launcher that runs in the background, such as the Stream Deck software (StreamDeck.exe --runinbk), starts VPX
// without that right: the window is shown but never activated, so keyboard input and the cabinet controller
// (SDL drops joystick input while the application is in the background) go nowhere, and keys look dead.
//
// So after the window is shown, VPX checks whether it really is the foreground window and, if not, claims the
// foreground with the sanctioned techniques (attach to the foreground thread's input, raise, SetForegroundWindow,
// SetFocus, a brief topmost toggle), retrying on a fixed schedule for a few seconds. Every attempt is logged.
// While VPX is not in the foreground afterwards, the frontend draws an obvious centered notice.
//
// The schedule and the notice decision are pure logic (unit tested); the Win32 calls are in ClaimForeground.

#include <cstdint>
#include <string>

namespace VPX::WindowFocusClaim
{

// Retry schedule after the window is first shown (ms). The last entry ends the startup claiming.
inline constexpr uint64_t kRetryDelaysMs[] = { 0, 150, 400, 800, 1500, 2500, 4000, 6000 };
inline constexpr int kRetryCount = static_cast<int>(sizeof(kRetryDelaysMs) / sizeof(kRetryDelaysMs[0]));

// Tracks the startup claiming of one window.
class StartupClaim final
{
public:
   // Call once when the window is shown. Does nothing when called again.
   void Begin(uint64_t nowMs);
   bool Started() const { return m_started; }
   bool Finished() const { return m_finished; }
   int Attempts() const { return m_attempts; }
   bool Succeeded() const { return m_succeeded; }

   // True when the next scheduled attempt is due (and claiming is not finished).
   bool AttemptDue(uint64_t nowMs) const;
   // Record the result of an attempt. Claiming finishes on success or after the last scheduled attempt.
   void OnAttempt(uint64_t nowMs, bool foregroundNow);

private:
   bool m_started = false;
   bool m_finished = false;
   bool m_succeeded = false;
   int m_attempts = 0;
   uint64_t m_startMs = 0;
};

// Whether the "no keyboard focus" notice is drawn.
// - only in the frontend (the collection screen), never during a table, the editor or unattended runs
// - only once the startup claiming is over, so it never flashes while VPX is still claiming the foreground
// - only when the window is visible and not minimized
// - not when the foreground window belongs to VPX itself (update prompt, a dialog, an output window)
// - only after the state held for kNoticeDelayMs, so a brief switch does not flash it
inline constexpr uint64_t kNoticeDelayMs = 700;

struct NoticeInput
{
   bool frontend = false;
   bool startupOver = false;
   bool windowVisible = true;
   bool windowMinimized = false;
   bool foregroundIsVpx = true;
   uint64_t notForegroundForMs = 0;
};

bool ShouldShowNoFocusNotice(const NoticeInput& in);

const char* NoFocusNoticeTitle();
const char* NoFocusNoticeText();

// Log lines (kept here so the tests pin their wording)
std::string AttemptLogLine(int attempt, bool foregroundNow, const std::string& foregroundDescription);
std::string StartupResultLogLine(bool succeeded, int attempts, const std::string& foregroundDescription);

#ifdef _WIN32
// True when hwnd is the foreground window.
bool IsForeground(void* hwnd);
// True when the foreground window belongs to this process.
bool ForegroundBelongsToThisProcess();
// "title" (process.exe, pid N) of the foreground window, for the log.
std::string DescribeForegroundWindow();
// Try to make hwnd the foreground window and give it keyboard focus. Returns true when it is the foreground afterwards.
bool ClaimForeground(void* hwnd);
#endif

}
