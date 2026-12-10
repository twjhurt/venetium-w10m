// Copyright 2026 The Venetium-W10M Authors. GPL-3.0 (see LICENSE).

#include "venetium_w10m/chrome/vw_web_apps.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/web_applications/app_browser_controller.h"
#include "chrome/browser/web_applications/web_app_command_scheduler.h"
#include "chrome/browser/web_applications/web_app_icon_manager.h"
#include "chrome/browser/web_applications/web_app_install_manager.h"
#include "chrome/browser/web_applications/web_app_install_manager_observer.h"
#include "chrome/browser/web_applications/web_app_provider.h"
#include "chrome/browser/web_applications/web_app_registrar.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/codec/png_codec.h"
#include "venetium_w10m/browser/vw_browser.h"
#include "venetium_w10m/browser/vw_engine.h"
#include "venetium_w10m/common/vw_log.h"

namespace venetium_w10m::web_apps {

namespace {

// A medium tile's logo at scale 200 (its 150 view pixels).
constexpr int kTileIconSize = 300;

// The icon as a PNG file the shell copies for its tile; on a thread that
// may block. An empty path when it could not be written.
base::FilePath WriteIcon(base::FilePath path, SkBitmap bitmap) {
  std::optional<std::vector<uint8_t>> png =
      gfx::PNGCodec::EncodeBGRASkBitmap(bitmap,
                                        /*discard_transparency=*/false);
  if (!png || !base::CreateDirectory(path.DirName()) ||
      !base::WriteFile(path, *png)) {
    return base::FilePath();
  }
  return path;
}

void TellShell(std::string app_id, std::string name, base::FilePath icon) {
  NoteF("apps: %s (%s) to Start, icon %s", app_id.c_str(), name.c_str(),
        icon.empty() ? "none" : "written");
  const venetium_w10m_events events = VwEngine::Get()->events();
  if (events.pin_app) {
    events.pin_app(app_id.c_str(), name.c_str(),
                   icon.AsUTF8Unsafe().c_str());
  }
}

void IconRead(std::string app_id,
              std::string name,
              base::FilePath path,
              web_app::OrderedSizeToBitmap icons) {
  if (icons.empty()) {
    TellShell(std::move(app_id), std::move(name), base::FilePath());
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&WriteIcon, std::move(path), icons.begin()->second),
      base::BindOnce(&TellShell, app_id, name));
}

void LaunchWhenReady(std::string app_id) {
  Profile* profile = ProfileManager::GetLastUsedProfileIfLoaded();
  web_app::WebAppProvider* provider =
      profile ? web_app::WebAppProvider::GetForWebApps(profile) : nullptr;
  if (!provider) {
    NoteF("apps: no apps to open %s from", app_id.c_str());
    return;
  }
  if (!provider->registrar_unsafe().GetAppById(app_id)) {
    NoteF("apps: %s is not installed (any more)", app_id.c_str());
    return;
  }
  NoteF("apps: opening %s from its tile", app_id.c_str());
  provider->scheduler().LaunchApp(app_id, /*url=*/std::nullopt,
                                  base::DoNothing());
}

// The installed app |app_id|: its icon written for the shell, then the
// shell's pin_app event (the icon is the tile's, the name its text). UI
// thread.
void PinInstalledApp(const webapps::AppId& app_id, Profile* profile) {
  web_app::WebAppProvider* provider =
      web_app::WebAppProvider::GetForWebApps(profile);
  if (!provider) {
    return;
  }
  const std::string name =
      provider->registrar_unsafe().GetAppShortName(app_id);
  const base::FilePath path = profile->GetPath()
                                  .AppendASCII("w10m-tiles")
                                  .AppendASCII(app_id + ".png");
  provider->icon_manager().ReadIconAndResize(
      app_id, web_app::IconPurpose::ANY, kTileIconSize,
      base::BindOnce(&IconRead, app_id, name, path));
}

}  // namespace

void PinToStart(Browser* browser) {
  web_app::AppBrowserController* controller = browser->app_controller();
  if (!controller) {
    return;
  }
  PinInstalledApp(controller->app_id(), browser->profile());
}

// Pins every app as it is installed: the tile the window's menu would make,
// made as the install finishes, so a phone's apps are all on Start. Lives
// with the profile: Watch pins it on, OnProfileWillBeDestroyed takes it off.
class AutoPinner : public web_app::WebAppInstallManagerObserver,
                   public ProfileObserver {
 public:
  static void Watch(Profile* profile) {
    // The profile owns it (AddObserver); it takes itself off when the
    // profile goes down.
    profile->AddObserver(new AutoPinner(profile));
  }

  AutoPinner(const AutoPinner&) = delete;
  AutoPinner& operator=(const AutoPinner&) = delete;

 private:
  explicit AutoPinner(Profile* profile) : profile_(profile) {
    if (auto* provider = web_app::WebAppProvider::GetForWebApps(profile)) {
      provider->install_manager().AddObserver(this);
    }
  }

  ~AutoPinner() override = default;

  // web_app::WebAppInstallManagerObserver:
  void OnWebAppInstalled(const webapps::AppId& app_id) override {
    PinInstalledApp(app_id, profile_);
  }

  // The app is gone: its tile goes too.
  void OnWebAppUninstalled(
      const webapps::AppId& app_id,
      webapps::WebappUninstallSource) override {
    const venetium_w10m_events events = VwEngine::Get()->events();
    if (events.unpin_app) {
      events.unpin_app(app_id.c_str());
    }
  }

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override {
    web_app::WebAppProvider::GetForWebApps(profile_)
        ->install_manager()
        .RemoveObserver(this);
    profile_->RemoveObserver(this);
    delete this;
  }

  raw_ptr<Profile> profile_;
};

void Watch(Profile* profile) {
  AutoPinner::Watch(profile);
}

void Launch(const std::string& app_id) {
  Profile* profile = ProfileManager::GetLastUsedProfileIfLoaded();
  web_app::WebAppProvider* provider =
      profile ? web_app::WebAppProvider::GetForWebApps(profile) : nullptr;
  if (!provider) {
    NoteF("apps: no profile yet to open %s from", app_id.c_str());
    return;
  }
  // At start the apps are known a little after the browser's window.
  provider->on_registry_ready().Post(
      FROM_HERE, base::BindOnce(&LaunchWhenReady, app_id));
}

void PickExtensionFileForInstall(
    base::OnceCallback<void(const base::FilePath&)> done) {
  VwBrowser* browser = VwEngine::Get()->browser();
  if (!browser) {
    std::move(done).Run(base::FilePath());
    return;
  }
  browser->dialogs()->PickFiles(
      false, base::BindOnce(
                 [](base::OnceCallback<void(const base::FilePath&)> done,
                    const std::vector<base::FilePath>& paths) {
                   std::move(done).Run(
                       paths.empty() ? base::FilePath() : paths.front());
                 },
                 std::move(done)));
}

}  // namespace venetium_w10m::web_apps
