// Copyright 2026 The Venetium-W10M Authors. GPL-3.0 (see LICENSE).
//
// Web-modal dialogs on the phone. Chrome shows some dialogs -- the page
// info's certificate viewer among them -- through a per-WebContents dialog
// manager (web_modal::WebContentsModalDialogManager). Desktop Chrome
// installs that manager for every tab it makes (tab_helpers); the shell
// makes its WebContents bare, so the first page to open such a dialog
// reached a null manager and the process died (the CHECK that would have
// blamed the missing dialog host never ran: the null dereference before it
// came first). The manager, its delegate and the host the dialogs are
// positioned against live here.

#ifndef VENETIUM_W10M_BROWSER_VW_WEB_MODAL_DIALOGS_H_
#define VENETIUM_W10M_BROWSER_VW_WEB_MODAL_DIALOGS_H_

namespace aura {
class Window;
}

namespace content {
class WebContents;
}

namespace venetium_w10m {

// Installs the web-modal dialog support on |web_contents| (idempotent: a
// WebContents coming from Chrome's own interface already carries the
// manager, its delegate is replaced with the shell's) and teaches the
// shared host where dialogs go: over |root|, centered.
void InstallWebModalDialogs(content::WebContents* web_contents,
                            aura::Window* root);

}  // namespace venetium_w10m

#endif  // VENETIUM_W10M_BROWSER_VW_WEB_MODAL_DIALOGS_H_
