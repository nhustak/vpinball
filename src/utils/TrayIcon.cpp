// license:GPLv3+

#include "TrayIcon.h"

#include "ForkVersionDisplay.h"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstring>

namespace VPX
{
namespace
{

constexpr wchar_t kTrayWndClassName[] = L"VPX_SystemTray_MsgWnd";
constexpr UINT kTrayIconId = 1u;
constexpr UINT kWmTrayIcon = WM_APP + 1u;

// IDI_VPINBALL from src/ui/win/resource.h (kept literal so TrayIcon.cpp stays decoupled from MFC/Win32++ headers)
constexpr WORD kIdiVpinball = 218u;

enum TrayMenuCommand : UINT
{
   kCmdHeader = 1000,
   kCmdBringToFront = 1001,
   kCmdCopyVersion = 1002,
   kCmdExit = 1003,
};

std::wstring Utf8ToWide(const std::string& utf8)
{
   if (utf8.empty())
      return {};
   const int required = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
   if (required <= 0)
      return {};
   std::wstring wide(static_cast<std::size_t>(required), L'\0');
   MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), required);
   return wide;
}

void CopyWideTextToClipboard(HWND owner, const std::wstring& text)
{
   if (text.empty())
      return;
   if (!OpenClipboard(owner))
      return;

   EmptyClipboard();
   const std::size_t byteSize = (text.size() + 1) * sizeof(wchar_t);
   HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, byteSize);
   if (hMem != nullptr)
   {
      void* const dst = GlobalLock(hMem);
      if (dst != nullptr)
      {
         std::memcpy(dst, text.c_str(), byteSize);
         GlobalUnlock(hMem);
         if (SetClipboardData(CF_UNICODETEXT, hMem) != nullptr)
            hMem = nullptr; // Ownership transferred to Windows clipboard
      }
      if (hMem != nullptr)
         GlobalFree(hMem);
   }
   CloseClipboard();
}

} // namespace

struct TrayIcon::Impl
{
   HWND hwnd = nullptr;
   HICON icon = nullptr;
   bool ownsIcon = false;
   bool iconAdded = false;
   UINT wmTaskbarCreated = 0;
   NOTIFYICONDATAW nid {};
   Callbacks callbacks;
   std::string shortVersion;
   std::string tooltip;
   std::string menuHeader;

   bool AddOrUpdateNotifyIcon(bool add)
   {
      if (hwnd == nullptr)
         return false;

      nid.cbSize = sizeof(NOTIFYICONDATAW);
      nid.hWnd = hwnd;
      nid.uID = kTrayIconId;
      nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
      nid.uCallbackMessage = kWmTrayIcon;
      nid.hIcon = icon;

      const std::wstring wideTip = Utf8ToWide(tooltip);
      constexpr std::size_t maxChars = (sizeof(nid.szTip) / sizeof(nid.szTip[0])) - 1;
      const std::size_t copyLen = std::min(wideTip.size(), maxChars);
      std::wmemset(nid.szTip, L'\0', maxChars + 1);
      if (copyLen > 0)
         std::wmemcpy(nid.szTip, wideTip.data(), copyLen);

      if (Shell_NotifyIconW(add ? NIM_ADD : NIM_MODIFY, &nid))
      {
         iconAdded = true;
         return true;
      }
      return false;
   }

   void ShowContextMenu()
   {
      HMENU menu = CreatePopupMenu();
      if (menu == nullptr)
         return;

      const std::wstring headerText = Utf8ToWide(menuHeader);
      AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, kCmdHeader, headerText.c_str());
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(menu, MF_STRING, kCmdBringToFront, L"Bring to Front");
      AppendMenuW(menu, MF_STRING, kCmdCopyVersion, L"Copy Version");
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(menu, MF_STRING, kCmdExit, L"Exit");

      POINT pt {};
      GetCursorPos(&pt);

      // Required by Windows so clicking outside the popup menu dismisses it cleanly.
      SetForegroundWindow(hwnd);
      const UINT cmd = static_cast<UINT>(TrackPopupMenu(
         menu,
         TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
         pt.x,
         pt.y,
         0,
         hwnd,
         nullptr));
      PostMessageW(hwnd, WM_NULL, 0, 0);
      DestroyMenu(menu);

      switch (cmd)
      {
      case kCmdBringToFront:
         if (callbacks.onBringToFront)
            callbacks.onBringToFront();
         break;
      case kCmdCopyVersion:
         CopyWideTextToClipboard(hwnd, Utf8ToWide(shortVersion));
         break;
      case kCmdExit:
         if (callbacks.onExit)
            callbacks.onExit();
         break;
      default:
         break;
      }
   }

   static LRESULT CALLBACK WndProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
   {
      Impl* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(wnd, GWLP_USERDATA));
      if (msg == WM_NCCREATE)
      {
         const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
         self = static_cast<Impl*>(cs->lpCreateParams);
         SetWindowLongPtrW(wnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
         return DefWindowProcW(wnd, msg, wParam, lParam);
      }

      if (self != nullptr)
      {
         if (msg == kWmTrayIcon)
         {
            const UINT eventMsg = LOWORD(static_cast<DWORD>(lParam));
            if (eventMsg == WM_RBUTTONUP || eventMsg == WM_CONTEXTMENU)
            {
               self->ShowContextMenu();
               return 0;
            }
            if (eventMsg == WM_LBUTTONDBLCLK)
            {
               if (self->callbacks.onBringToFront)
                  self->callbacks.onBringToFront();
               return 0;
            }
         }
         else if (self->wmTaskbarCreated != 0 && msg == self->wmTaskbarCreated)
         {
            self->AddOrUpdateNotifyIcon(true);
            return 0;
         }
      }

      return DefWindowProcW(wnd, msg, wParam, lParam);
   }
};

TrayIcon::TrayIcon() = default;

TrayIcon::~TrayIcon()
{
   Destroy();
}

bool TrayIcon::Create(Callbacks callbacks, bool unattendedMode)
{
   if (unattendedMode)
      return false;

   Destroy();

   auto impl = std::make_unique<Impl>();
   impl->callbacks = std::move(callbacks);
   impl->shortVersion = GetForkVersionShort();
   impl->tooltip = GetTrayTooltip();
   impl->menuHeader = GetTrayMenuHeader();
   impl->wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

   const HINSTANCE hInstance = GetModuleHandleW(nullptr);

   WNDCLASSEXW wc {};
   wc.cbSize = sizeof(WNDCLASSEXW);
   wc.lpfnWndProc = &Impl::WndProc;
   wc.hInstance = hInstance;
   wc.lpszClassName = kTrayWndClassName;
   if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
      return false;

   // Message-only window avoids interfering with SDL/BGFX windows and event loops.
   impl->hwnd = CreateWindowExW(
      0,
      kTrayWndClassName,
      L"VPX Tray Helper",
      0,
      0,
      0,
      0,
      0,
      HWND_MESSAGE,
      nullptr,
      hInstance,
      impl.get());
   if (impl->hwnd == nullptr)
      return false;

   const int iconW = GetSystemMetrics(SM_CXSMICON);
   const int iconH = GetSystemMetrics(SM_CYSMICON);
   impl->icon = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(kIdiVpinball), IMAGE_ICON, iconW, iconH, LR_DEFAULTCOLOR));
   if (impl->icon == nullptr)
      impl->icon = static_cast<HICON>(LoadImageW(hInstance, L"IDI_VPINBALL", IMAGE_ICON, iconW, iconH, LR_DEFAULTCOLOR));

   if (impl->icon != nullptr)
   {
      impl->ownsIcon = true;
   }
   else
   {
      impl->icon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512)); // IDI_APPLICATION (wide form; this TU is not built with UNICODE)
      impl->ownsIcon = false;
   }

   if (!impl->AddOrUpdateNotifyIcon(true))
   {
      DestroyWindow(impl->hwnd);
      impl->hwnd = nullptr;
      if (impl->ownsIcon && impl->icon != nullptr)
         DestroyIcon(impl->icon);
      return false;
   }

   m_impl = std::move(impl);
   return true;
}

void TrayIcon::UpdateVersionStrings(const std::string& shortVersion, const std::string& tooltip, const std::string& menuHeader)
{
   if (!m_impl)
      return;
   m_impl->shortVersion = shortVersion;
   m_impl->tooltip = tooltip;
   m_impl->menuHeader = menuHeader;
   if (m_impl->iconAdded)
      m_impl->AddOrUpdateNotifyIcon(false);
}

void TrayIcon::Destroy()
{
   if (!m_impl)
      return;

   if (m_impl->iconAdded)
   {
      Shell_NotifyIconW(NIM_DELETE, &m_impl->nid);
      m_impl->iconAdded = false;
   }
   if (m_impl->hwnd != nullptr)
   {
      SetWindowLongPtrW(m_impl->hwnd, GWLP_USERDATA, 0);
      DestroyWindow(m_impl->hwnd);
      m_impl->hwnd = nullptr;
   }
   if (m_impl->ownsIcon && m_impl->icon != nullptr)
   {
      DestroyIcon(m_impl->icon);
      m_impl->icon = nullptr;
      m_impl->ownsIcon = false;
   }

   m_impl.reset();
}

bool TrayIcon::IsActive() const
{
   return m_impl != nullptr && m_impl->iconAdded;
}

} // namespace VPX

#else // !_WIN32

namespace VPX
{

struct TrayIcon::Impl {};

TrayIcon::TrayIcon() = default;
TrayIcon::~TrayIcon() = default;

bool TrayIcon::Create(Callbacks /*callbacks*/, bool /*unattendedMode*/)
{
   return false;
}

void TrayIcon::UpdateVersionStrings(const std::string& /*shortVersion*/, const std::string& /*tooltip*/, const std::string& /*menuHeader*/)
{
}

void TrayIcon::Destroy()
{
}

bool TrayIcon::IsActive() const
{
   return false;
}

} // namespace VPX

#endif // _WIN32
