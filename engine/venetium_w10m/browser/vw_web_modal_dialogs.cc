// Copyright 2026 The Venetium-W10M Authors. GPL-3.0 (see LICENSE).

#include "venetium_w10m/browser/vw_web_modal_dialogs.h"

#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/observer_list.h"
#include "components/web_modal/web_contents_modal_dialog_host.h"
#include "components/web_modal/web_contents_modal_dialog_manager.h"
#include "components/web_modal/web_contents_modal_dialog_manager_delegate.h"
#include "content/public/browser/web_contents.h"
#include "ui/aura/window.h"

namespace venetium_w10m {

namespace {

// Where web-modal dialogs live: over the shell's root window, centered. A
// dialog the root cannot show whole is kept within it by the clamps in
// constrained_window_views (patch 0096) and aura Window::SetBounds (patch
// 0104); the content below the dialog's frame scrolls (the certificate
// viewer's own HTML does that by itself).
class VwWebModalDialogHost : public web_modal::WebContentsModalDialogHost {
 public:
  void SetRoot(aura::Window* root) { root_ = root; }

  // web_modal::ModalDialogHost:
  gfx::NativeView GetHostView() const override { return root_; }

  gfx::Point GetDialogPosition(const gfx::Size& size) override {
    if (!root_) {
      return gfx::Point();
    }
    const gfx::Rect bounds = root_->bounds();
    return gfx::Point((bounds.width() - size.width()) / 2,
                      (bounds.height() - size.height()) / 2);
  }

  // web_modal::WebContentsModalDialogHost: a dialog may not draw outside the
  // root; the clamps in constrained_window_views (patch 0096) and aura
  // Window::SetBounds (patch 0104) hold it in anyway, this is the same room.
  gfx::Size GetMaximumDialogSize() override {
    return root_ ? root_->bounds().size() : gfx::Size();
  }

  void AddObserver(web_modal::ModalDialogHostObserver* observer) override {
    observers_.AddObserver(observer);
  }

  void RemoveObserver(web_modal::ModalDialogHostObserver* observer) override {
    observers_.RemoveObserver(observer);
  }

 private:
  // The host lives as long as the process does, so nobody is told
  // OnHostDestroying: there is nothing a dialog would want to undo before
  // its own process ends.
  raw_ptr<aura::Window> root_ = nullptr;
  base::ObserverList<web_modal::ModalDialogHostObserver> observers_;
};

// SetWebContentsBlocked's empty default and IsWebContentsVisible's true
// default are the phone's behaviour already: a shown dialog blocks the page
// through IgnoreInputEvents, and every tab is visible to its own dialogs.
class VwWebModalDialogDelegate
    : public web_modal::WebContentsModalDialogManagerDelegate {
 public:
  web_modal::WebContentsModalDialogHost* GetWebContentsModalDialogHost(
      content::WebContents* web_contents) override {
    return &host_;
  }

  VwWebModalDialogHost* host() { return &host_; }

 private:
  VwWebModalDialogHost host_;
};

VwWebModalDialogDelegate* Dialogs() {
  static base::NoDestructor<VwWebModalDialogDelegate> dialogs;
  return dialogs.get();
}

}  // namespace

void InstallWebModalDialogs(content::WebContents* web_contents,
                            aura::Window* root) {
  if (root) {
    Dialogs()->host()->SetRoot(root);
  }
  auto* manager =
      web_modal::WebContentsModalDialogManager::FromWebContents(web_contents);
  if (!manager) {
    web_modal::WebContentsModalDialogManager::CreateForWebContents(
        web_contents);
    manager =
        web_modal::WebContentsModalDialogManager::FromWebContents(
            web_contents);
  }
  manager->SetDelegate(Dialogs());
}

}  // namespace venetium_w10m
