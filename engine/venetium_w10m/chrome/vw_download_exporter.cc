// Copyright 2026 The Venetium-W10M Authors. GPL-3.0 (see LICENSE).

#include "venetium_w10m/chrome/vw_download_exporter.h"

#include <string>

#include "base/files/file_path.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/browser_process.h"
#include "components/download/public/common/download_danger_type.h"
#include "components/download/public/common/download_interrupt_reasons.h"
#include "venetium_w10m/browser/vw_engine.h"
#include "venetium_w10m/common/vw_log.h"

namespace venetium_w10m {

std::map<int32_t, raw_ptr<download::DownloadItem>>
    VwDownloadExporter::confirming_;

namespace {

// The phone's menu labels' way: the interface's language follows the
// application locale -- Chinese, or English for everything else. The
// resolved locale from the browser process, so what the user picked in
// chrome://settings wins over the system UI language (as W10mUi says).
const char16_t* W10mUi(const char16_t* en, const char16_t* zh) {
  const std::string& locale = g_browser_process->GetApplicationLocale();
  return locale.rfind("zh", 0) == 0 ? zh : en;
}

}  // namespace

// static
void VwDownloadExporter::Watch(content::DownloadManager* manager) {
  if (manager) {
    new VwDownloadExporter(manager);
  }
}

VwDownloadExporter::VwDownloadExporter(content::DownloadManager* manager)
    : manager_(manager) {
  manager_->AddObserver(this);
}

VwDownloadExporter::~VwDownloadExporter() {
  for (auto& [item, said] : watched_) {
    item->RemoveObserver(this);
  }
  if (manager_) {
    manager_->RemoveObserver(this);
  }
}

void VwDownloadExporter::OnDownloadCreated(content::DownloadManager* manager,
                                           download::DownloadItem* item) {
  if (item->GetState() != download::DownloadItem::IN_PROGRESS) {
    return;
  }
  item->AddObserver(this);
  watched_[item] = Said();
  NoteF("download: started from %s (%s)",
        std::string(item->GetURL().host()).c_str(),
        item->GetMimeType().c_str());
  // The user decides first -- except when the user has already decided:
  // "save as" (the page's save menu, the context menu's save link) names a
  // place and says go in one act, and asking again would be the browser
  // doubting its own user. The context menu's save link and its save image
  // arrive through two different doors -- the link is tagged CONTEXT_MENU
  // where the menu runs, the image (and the page's download fallback) goes
  // through SaveFrameWithHeaders, which tags WEB_CONTENTS_API -- but in this
  // build nothing a page can do reaches either door: only the menu, Ctrl+S
  // and the PDF viewer call them. Everything else -- a tapped link, a page's
  // script, a redirect -- arrives FROM_RENDERER or by navigation, and waits,
  // paused, for the answer.
  const int32_t id = static_cast<int32_t>(item->GetId());
  const venetium_w10m_events events = VwEngine::Get()->events();
  const download::DownloadSource source = item->GetDownloadSource();
  const bool save_as = item->IsSavePackageDownload() ||
                       source == download::DownloadSource::CONTEXT_MENU ||
                       source == download::DownloadSource::WEB_CONTENTS_API;
  if (events.download_confirm && !save_as) {
    item->Pause();
    confirming_[id] = item;
    NoteF("download: %d asks before it goes", id);
    const std::u16string title =
        W10mUi(u"Download this file?", u"要下载此文件吗？");
    const std::u16string download_text = W10mUi(u"Download", u"下载");
    const std::u16string cancel_text = W10mUi(u"Cancel", u"取消");
    const std::u16string copy_text = W10mUi(u"Copy link", u"拷贝链接");
    const std::u16string copied_text = W10mUi(u"Link copied", u"链接已拷贝");
    const std::u16string started_text =
        W10mUi(u"Download started", u"已开始下载");
    const std::u16string cancelled_text =
        W10mUi(u"Download cancelled", u"已取消下载");
    // GetSuggestedFilename() is already UTF-8. The interface texts are
    // UTF-16: UTF16ToUTF8 encodes the Chinese buttons properly -- a plain
    // byte copy would truncate every character into noise.
    const std::string name_utf8 = item->GetSuggestedFilename();
    const std::string url_utf8 = item->GetURL().spec();
    auto utf8 = [](const std::u16string& text) {
      std::string out;
      base::UTF16ToUTF8(text.c_str(), text.size(), &out);
      return out;
    };
    events.download_confirm(
        id, name_utf8.c_str(), url_utf8.c_str(), utf8(title).c_str(),
        utf8(download_text).c_str(), utf8(cancel_text).c_str(),
        utf8(copy_text).c_str(), utf8(copied_text).c_str(),
        utf8(started_text).c_str(), utf8(cancelled_text).c_str());
  } else {
    // The user chose this download, or an older shell: go on as before,
    // without asking.
    NoteF("download: %d goes without asking", id);
  }
  TellActive();
}

void VwDownloadExporter::Decide(int32_t id, int32_t download) {
  // On the browser UI thread (venetium_w10m_capi.cc posts it here).
  const auto it = confirming_.find(id);
  if (it == confirming_.end()) {
    NoteF("download: %d answered, but it is gone", id);
    return;
  }
  download::DownloadItem* item = it->second;
  confirming_.erase(it);
  if (download) {
    NoteF("download: %d the user lets go", id);
    item->Resume(true);
  } else {
    NoteF("download: %d the user gives it up", id);
    item->Cancel(true);
  }
}

void VwDownloadExporter::TellActive() {
  int active = 0;
  for (const auto& [item, said] : watched_) {
    if (item->GetState() == download::DownloadItem::IN_PROGRESS &&
        !item->IsPaused()) {
      ++active;
    }
  }
  if (active == told_active_) {
    return;
  }
  told_active_ = active;
  NoteF("download: %d going", active);
  const venetium_w10m_events events = VwEngine::Get()->events();
  if (events.downloads_active) {
    events.downloads_active(active);
  }
}

void VwDownloadExporter::ManagerGoingDown(content::DownloadManager* manager) {
  manager_->RemoveObserver(this);
  manager_ = nullptr;
  // The items die with the manager; no answer may touch them afterwards.
  confirming_.clear();
  delete this;
}

void VwDownloadExporter::OnDownloadUpdated(download::DownloadItem* item) {
  Follow(item);
  TellActive();
}

void VwDownloadExporter::Follow(download::DownloadItem* item) {
  Said& said = watched_[item];
  if (!said.target && !item->GetTargetFilePath().empty()) {
    said.target = true;
    NoteF("download: going to %s",
          item->GetTargetFilePath().AsUTF8Unsafe().c_str());
    // The phone has no downloads button in the toolbar: the shell says it
    // started. Not for the history's downloads, loaded at start; and not
    // while the user has not decided yet (the item is paused).
    const venetium_w10m_events events = VwEngine::Get()->events();
    if (events.download_started &&
        item->GetState() == download::DownloadItem::IN_PROGRESS &&
        !item->IsPaused()) {
      events.download_started(
          item->GetTargetFilePath().BaseName().AsUTF8Unsafe().c_str());
    }
  }
  const int danger = static_cast<int>(item->GetDangerType());
  if (danger != said.danger) {
    said.danger = danger;
    if (item->IsDangerous()) {
      NoteF("download: held as dangerous (%s), waiting to be kept",
            download::GetDownloadDangerTypeString(item->GetDangerType()));
    }
  }
  switch (item->GetState()) {
    case download::DownloadItem::IN_PROGRESS:
      return;
    case download::DownloadItem::INTERRUPTED: {  // may be resumed
      const int reason = static_cast<int>(item->GetLastReason());
      if (reason != said.interrupt_reason) {
        said.interrupt_reason = reason;
        NoteF("download: interrupted, %s (%lld of %lld bytes)",
              download::DownloadInterruptReasonToString(item->GetLastReason())
                  .c_str(),
              static_cast<long long>(item->GetReceivedBytes()),
              static_cast<long long>(item->GetTotalBytes()));
      }
      return;
    }
    case download::DownloadItem::CANCELLED:
      Note("download: cancelled");
      break;
    case download::DownloadItem::COMPLETE: {
      const base::FilePath path = item->GetTargetFilePath();
      const std::string utf8 = path.AsUTF8Unsafe();
      NoteF("download: %s finished (%lld bytes)", utf8.c_str(),
            static_cast<long long>(item->GetReceivedBytes()));
      const venetium_w10m_events events = VwEngine::Get()->events();
      if (events.download_done && !path.empty()) {
        events.download_done(utf8.c_str(), item->GetMimeType().c_str());
      }
      break;
    }
    case download::DownloadItem::MAX_DOWNLOAD_STATE:
      return;
  }
  item->RemoveObserver(this);
  watched_.erase(item);
}

void VwDownloadExporter::OnDownloadDestroyed(download::DownloadItem* item) {
  item->RemoveObserver(this);
  watched_.erase(item);
  // An answer would come to a dead item: no longer of this world.
  for (auto it = confirming_.begin(); it != confirming_.end(); ++it) {
    if (it->second == item) {
      confirming_.erase(it);
      break;
    }
  }
  TellActive();
}

}  // namespace venetium_w10m
