// license:GPLv3+

#pragma once

#include <functional>
#include <memory>
#include <string>

namespace VPX
{

// Lightweight Windows system tray icon with hover tooltip and right-click context menu.
// Automatically skipped in unattended mode and implemented as a clean no-op stub on non-Windows platforms.
class TrayIcon final
{
public:
   struct Callbacks
   {
      std::function<void()> onBringToFront;
      std::function<void()> onExit;
   };

   TrayIcon();
   ~TrayIcon();

   TrayIcon(const TrayIcon&) = delete;
   TrayIcon& operator=(const TrayIcon&) = delete;

   // Creates the system tray icon using the compiled fork version strings.
   // Returns false (no-op) when unattendedMode is true or on non-Windows platforms.
   bool Create(Callbacks callbacks, bool unattendedMode);

   // Updates the hover tooltip and menu header if the tray icon is active.
   void UpdateVersionStrings(const std::string& shortVersion, const std::string& tooltip, const std::string& menuHeader);

   // Removes the tray icon and destroys the hidden message-only window. Safe to call multiple times.
   void Destroy();

   bool IsActive() const;

private:
   struct Impl;
   std::unique_ptr<Impl> m_impl;
};

} // namespace VPX
