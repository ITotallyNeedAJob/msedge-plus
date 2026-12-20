// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "edgehtml/content_process.h"
#include "edgehtml/form.h"
#include "edgehtml/page.h"
#include "edgehtml/page_script.h"

namespace edgehtml {

// Explicit URLs and existing file paths win; bare domain names use HTTPS.
// This never silently sends search terms to a remote service.
std::string normalize_browser_address(const std::string& address);

struct BrowserOptions {
  bool allow_remote_assets = false;
  // A single explicit local file, not a permission carried across navigation.
  std::string trusted_script_file;
  bool isolate_remote = false;  // Desktop enables this; unavailable isolation fails closed.
  std::string experimental_script_origin; // Explicit opt-in, bound to this tab's HTTP(S) origin.
  // Tabs may share an in-memory session jar; a private jar is created if null.
  std::shared_ptr<CookieJar> cookie_jar;
  // The document's Content-Security-Policy, if known; form submissions check
  // form-action against it (CFormElement::DoSubmit 0x1801AB474).
  const ContentSecurityPolicy* csp = nullptr;
};

class BrowserTab {
 public:
  explicit BrowserTab(BrowserOptions options = {});

  bool navigate(const std::string& address);
  bool back();
  bool forward();
  bool reload();
  bool can_back() const;
  bool can_forward() const;
  void resize(int width, int height);
  void set_remote_assets(bool enabled);
  bool click(float x, float y);
  bool tick(PageScript::Clock::time_point now = PageScript::Clock::now());
  bool remote_timer_ready(PageScript::Clock::time_point now) const {
    return remote_timer_due_ && now >= *remote_timer_due_;
  }

  const std::string& url() const { return url_; }
  const std::string& error() const { return error_; }
  std::string script_error() const;
  const Node* document() const { return document_.get(); }
  bool isolated() const { return isolated_document_ != nullptr; }
  bool isolated_scripts() const { return remote_script_ != nullptr; }
  std::string title() const;
  const PageResult& frame() const { return frame_; }
  std::size_t frame_revision() const { return frame_revision_; }
  float fragment_offset() const;
  void set_scroll_offset(float offset);
  float scroll_offset() const;
  ResourceFetcher& fetcher() { return fetcher_; }

 private:
  bool load(const std::string& url, const std::string& method = "GET",
            const std::string& body = {}, bool force_revalidation = false,
            const std::string& content_type = {});
  bool submit_form(const FormSubmission& submission);
  void repaint();
  bool render_isolated(const NetResponse& document);
  void apply_content_frame(ContentFrame&& frame);
  void apply_script_update(RemoteScriptUpdate&& update);

  struct HistoryEntry {
    std::string url;
    std::optional<float> scroll;
  };

  BrowserOptions options_;
  PageOptions view_;
  ResourceFetcher fetcher_;
  std::string trusted_url_;
  std::string url_;
  std::string error_;
  std::vector<HistoryEntry> history_;
  std::size_t history_index_ = 0;
  std::unique_ptr<Node> document_;
  std::unique_ptr<PageScript> script_;
  std::unique_ptr<NetResponse> isolated_document_;
  std::unique_ptr<RemoteScriptSession> remote_script_;
  std::optional<PageScript::Clock::time_point> remote_timer_due_;
  ContentFrame isolated_metadata_;
  PageResult frame_;
  std::size_t frame_revision_ = 0;
};

}  // namespace edgehtml
