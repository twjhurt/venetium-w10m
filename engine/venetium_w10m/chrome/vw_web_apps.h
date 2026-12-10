// Copyright 2026 The Venetium-W10M Authors. GPL-3.0 (see LICENSE).
//
// Installed apps (PWAs) on the phone's Start screen. Every app is pinned as
// it is installed: the shell makes a secondary tile of the app's icon and
// name, and a tap on the tile opens the app again
// (venetium_w10m_launch_app). A phone has no other place for installed apps
// to be found. The window's menu can pin the app the same way by hand.

#ifndef VENETIUM_W10M_CHROME_VW_WEB_APPS_H_
#define VENETIUM_W10M_CHROME_VW_WEB_APPS_H_

#include <string>

#include "base/functional/callback_forward.h"
#include "base/files/file_path.h"

class Browser;
class Profile;

namespace venetium_w10m::web_apps {

// The app of |browser|'s window: its icon written for the shell, then the
// shell's pin_app event. UI thread.
void PinToStart(Browser* browser);

// Pins every app installed from now on into |profile|: the same tile the
// window's menu would make, made as the install finishes. UI thread; lives
// with the profile.
void Watch(Profile* profile);

// Opens the installed app |app_id| in its window, once the apps are known.
// UI thread.
void Launch(const std::string& app_id);

// Opens the shell's file picker for a file to install (the extensions page's
// "Load from file"), answering |done| on the UI thread with the picked file's
// path, an empty one when the pick is canceled. UI thread.
void PickExtensionFileForInstall(
    base::OnceCallback<void(const base::FilePath&)> done);

}  // namespace venetium_w10m::web_apps

#endif  // VENETIUM_W10M_CHROME_VW_WEB_APPS_H_
