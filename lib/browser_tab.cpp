// SPDX-License-Identifier: MIT
#include "edgehtml/browser_tab.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string_view>
#include <utility>

#include "edgehtml/csp.h"
#include "edgehtml/detail/layout_hit.h"
#include "edgehtml/html_parser.h"

namespace edgehtml {
namespace {

bool node_offset(const LayoutBox& box, const Node& node, float& y) {
  if (box.node == &node && box.border_box.h > 0) {
    y = box.border_box.y;
    return true;
  }
  for (const auto& line : box.lines) for (const auto& f : line.fragments) {
    for (auto* n = f.node; n && n != box.node; n = n->parent()) {
      if (n == &node) { y = f.y; return true; }
    }
  }
  for (const auto& child : box.children) if (node_offset(*child, node, y)) return true;
  return false;
}

bool node_border_box(const LayoutBox& box, const Node& node, Rect& out) {
  if (box.node == &node && box.border_box.w > 0 && box.border_box.h > 0) {
    out = box.border_box;
    return true;
  }
  for (const auto& child : box.children)
    if (node_border_box(*child, node, out)) return true;
  return false;
}

std::string local_file_url(const std::string& path) {
  if (path.empty() || path.find('\0') != std::string::npos) return {};
  std::error_code ec;
  const auto canonical = std::filesystem::canonical(std::filesystem::u8path(path), ec);
  if (ec || !std::filesystem::is_regular_file(canonical, ec)) return {};
  auto base = base_directory_to_file_url(canonical.parent_path().u8string());
  if (base.empty()) return {};
  constexpr char hex[] = "0123456789ABCDEF";
  for (unsigned char c : canonical.filename().u8string()) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '~') {
      base += static_cast<char>(c);
    } else {
      base += '%'; base += hex[c >> 4]; base += hex[c & 15];
    }
  }
  return base;
}

FormSubmission form_submission_from_action(const ContentFormAction& action) {
  FormSubmission submission;
  submission.valid = true;
  submission.method = action.method;
  submission.url = action.url;
  submission.body = action.body;
  submission.content_type = action.content_type;
  return submission;
}

bool form_action_at(const ContentFrame& frame, float x, float y,
                    FormSubmission& submission) {
  for (const auto& action : frame.forms) {
    if (x >= action.left && x < action.right && y >= action.top && y < action.bottom) {
      submission = form_submission_from_action(action);
      return true;
    }
  }
  return false;
}

std::string without_fragment(const std::string& url) {
  return url.substr(0, url.find('#'));
}

}  // namespace

std::string normalize_browser_address(const std::string& input) {
  const auto first = input.find_first_not_of(" \t\n\r");
  if (first == std::string::npos || input.size() > 8192 ||
      input.find('\0') != std::string::npos) return {};
  const auto last = input.find_last_not_of(" \t\n\r");
  const auto address = input.substr(first, last - first + 1);
  if (address == "about:blank") return address;
  auto parsed = parse_url(address);
  if (is_http_or_https_url(address)) return parsed.to_string();
  if (parsed.scheme == "file") {
    if ((!parsed.host.empty() && parsed.host != "localhost") ||
        !parsed.userinfo.empty() || !parsed.port.empty()) return {};
    auto canonical = local_file_url(file_url_to_path(address));
    if (canonical.empty()) return {};
    if (parsed.has_query) canonical += "?" + parsed.query;
    if (parsed.has_fragment) canonical += "#" + parsed.fragment;
    return canonical;
  }
  if (auto local = local_file_url(address); !local.empty()) return local;
  if (address.find_first_of(" \\\t\r\n") != std::string::npos ||
      address.find("://") != std::string::npos) return {};
  auto candidate = parse_url("https://" + address);
  if (candidate.host.empty() || !candidate.userinfo.empty()) return {};
  const auto& host = candidate.host;
  const bool ipv6 = host.front() == '[' && host.back() == ']' && host.find(':') != std::string::npos;
  if (!ipv6) {
    if (host != "localhost" && host.find('.') == std::string::npos) return {};
    if (host.front() == '.' || host.find("..") != std::string::npos) return {};
    for (unsigned char c : host) {
      if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '-')) return {};
    }
  }
  if (!candidate.port.empty()) {
    unsigned port = 0;
    for (char c : candidate.port) {
      if (c < '0' || c > '9') return {};
      port = port * 10 + static_cast<unsigned>(c - '0');
      if (port > 65535) return {};
    }
    if (!port) return {};
  }
  return candidate.to_string();
}

BrowserTab::BrowserTab(BrowserOptions options) : options_(std::move(options)) {
  if (!options_.cookie_jar) options_.cookie_jar = std::make_shared<CookieJar>();
  fetcher_.set_cookie_jar(options_.cookie_jar);
  if (!options_.trusted_script_file.empty()) {
    const auto parsed = parse_url(options_.trusted_script_file);
    if (parsed.scheme == "file" && (parsed.host.empty() || parsed.host == "localhost"))
      trusted_url_ = local_file_url(file_url_to_path(options_.trusted_script_file));
    else if (parsed.scheme.empty())
      trusted_url_ = local_file_url(options_.trusted_script_file);
  }
  view_.viewport_width = 900;
  view_.viewport_height = 600;
  view_.full_page = view_.truncate_full_page = true;
  navigate("about:blank");
}

bool BrowserTab::load(const std::string& target, const std::string& method,
                      const std::string& body, bool force_revalidation,
                      const std::string& content_type) {
  error_.clear();
  const bool post = method == "POST";
  if (target.empty()) {
    error_ = "Enter an HTTP(S) URL or the path to a local HTML file.";
    return false;
  }
  if (!post && !url_.empty() && target != url_ &&
      without_fragment(target) == without_fragment(url_)) {
    url_ = target;
    return true;
  }
  const bool remote = is_http_or_https_url(target);
  const bool local = parse_url(target).scheme == "file";
  if (!remote && !local && target != "about:blank") {
    error_ = "Unsupported navigation address.";
    return false;
  }
  if (post && !remote) {
    error_ = "Form POST navigation requires an HTTP(S) target.";
    return false;
  }
  u16string html;
  std::string final_url = target;
  if (target == "about:blank") {
    html = u"<!doctype html><title>MSEdge+</title><h1>MSEdge+</h1>"
           u"<p>Enter an HTTP(S) URL or local HTML path in the address bar.</p>";
  } else {
    NetRequestOptions request;
    request.method = method;
    request.body = body;
    if (post)
      request.headers.push_back(HttpHeader{
          "Content-Type", content_type.empty()
                              ? "application/x-www-form-urlencoded"
                              : content_type});
    request.allow_file = local;
    request.allow_network = remote;
    request.use_cache = method == "GET";
    request.force_revalidation = force_revalidation;
    request.max_bytes = 8u * 1024u * 1024u;
    request.connect_timeout_ms = 3000;
    request.timeout_ms = 5000;
    auto response = fetcher_.fetch(without_fragment(target), request);
    if (!response.ok || (remote && !is_http_or_https_url(response.final_url))) {
      error_ = response.error.empty() ? "Could not load document." : response.error;
      return false;
    }
    final_url = response.final_url;
    const auto hash = target.find('#');
    if (hash != std::string::npos && final_url.find('#') == std::string::npos)
      final_url += target.substr(hash);
    if (remote && options_.isolate_remote) {
      auto input = std::make_unique<NetResponse>(std::move(response));
      if (!options_.experimental_script_origin.empty() &&
          http_origin_key(input->final_url) == options_.experimental_script_origin) {
        auto session = std::make_unique<RemoteScriptSession>(fetcher_);
        RemoteScriptUpdate update;
        if (!session->start(*input, static_cast<int>(view_.viewport_width),
                            static_cast<int>(view_.viewport_height), options_.allow_remote_assets,
                            update, error_)) return false;
        remote_script_ = std::move(session);
        apply_script_update(std::move(update));
      } else {
        if (!render_isolated(*input)) return false;
        remote_script_.reset();
        remote_timer_due_.reset();
      }
      script_.reset();
      document_.reset();
      isolated_document_ = std::move(input);
      url_ = std::move(final_url);
      view_.allow_network = options_.allow_remote_assets;
      return true;
    }
    html = decode_text_payload(response.body, response.content_type);
  }
  HtmlParseOptions parse_options;
#ifdef EDGEHTML_HAVE_CHAKRA
  parse_options.scripting_enabled = local && !trusted_url_.empty() &&
                                    without_fragment(final_url) == trusted_url_;
#else
  parse_options.scripting_enabled = false;
  if (local && without_fragment(final_url) == trusted_url_)
    error_ = "This build does not include ChakraCore.";
#endif
  HtmlParser parser;
  auto doc = parser.parse(html, parse_options);
  frame_ = {};
  isolated_document_.reset();
  remote_script_.reset();
  remote_timer_due_.reset();
  isolated_metadata_ = {};
  script_.reset();
  document_ = std::move(doc);
  url_ = std::move(final_url);
  view_.document_url = url_;
  view_.allow_network = remote && options_.allow_remote_assets;
  if (parse_options.scripting_enabled) {
    try {
      script_ = std::make_unique<PageScript>(*document_);
      if (options_.cookie_jar) {
        auto jar = options_.cookie_jar;
        const std::string document_url = url_;
        script_->set_cookie_access(
            [jar, document_url] { return jar->script_cookie_header(document_url); },
            [jar, document_url](std::string_view value) {
              jar->set_script_cookie(document_url, std::string(value));
            });
      }
      script_->run_inline_scripts();
      script_->take_dirty();
    } catch (const std::exception& ex) {
      error_ = ex.what();
    }
  }
  repaint();
  return true;
}

bool BrowserTab::submit_form(const FormSubmission& submission) {
  if (!validate_form_submission(submission, url_, &error_)) return false;
  if (!load(submission.url, submission.method, submission.body, false,
            submission.content_type))
    return false;
  if (!history_.empty()) history_.resize(history_index_ + 1);
  history_.push_back({url_, std::nullopt});
  history_index_ = history_.size() - 1;
  return true;
}

bool BrowserTab::navigate(const std::string& address) {
  const auto previous = url_;
  if (!load(normalize_browser_address(address))) return false;
  if (!history_.empty() && previous == url_) return true;
  if (!history_.empty()) history_.resize(history_index_ + 1);
  history_.push_back({url_, std::nullopt});
  history_index_ = history_.size() - 1;
  return true;
}

bool BrowserTab::can_back() const { return history_index_ > 0; }
bool BrowserTab::can_forward() const { return history_index_ + 1 < history_.size(); }

bool BrowserTab::back() {
  if (!can_back() || !load(history_[history_index_ - 1].url)) return false;
  --history_index_;
  return true;
}

bool BrowserTab::forward() {
  if (!can_forward() || !load(history_[history_index_ + 1].url)) return false;
  ++history_index_;
  return true;
}

bool BrowserTab::reload() {
  return !url_.empty() && load(url_, "GET", {}, true);
}

bool BrowserTab::render_isolated(const NetResponse& document) {
  ContentFrame snapshot;
  if (!render_remote_content(document, fetcher_, static_cast<int>(view_.viewport_width),
                             static_cast<int>(view_.viewport_height), options_.allow_remote_assets,
                             snapshot, error_)) return false;
  apply_content_frame(std::move(snapshot));
  return true;
}

void BrowserTab::apply_content_frame(ContentFrame&& snapshot) {
  frame_ = {};
  frame_.width = static_cast<int>(snapshot.width);
  frame_.height = static_cast<int>(snapshot.height);
  frame_.content_height = static_cast<float>(snapshot.content_height);
  frame_.pixels = std::move(snapshot.pixels);
  isolated_metadata_ = std::move(snapshot);
  ++frame_revision_;
}

void BrowserTab::apply_script_update(RemoteScriptUpdate&& update) {
  if (update.frame) apply_content_frame(std::move(*update.frame));
  if (update.next_timer_ms)
    remote_timer_due_ = PageScript::Clock::now() + std::chrono::milliseconds(*update.next_timer_ms);
  else
    remote_timer_due_.reset();
}

void BrowserTab::repaint() {
  if (remote_script_) {
    RemoteScriptUpdate update;
    if (remote_script_->resize(static_cast<int>(view_.viewport_width), static_cast<int>(view_.viewport_height),
                               options_.allow_remote_assets, update, error_)) apply_script_update(std::move(update));
    else remote_timer_due_.reset();
  } else if (isolated_document_) {
    render_isolated(*isolated_document_);
  } else if (document_) {
    frame_ = paint_document(*document_, view_, fetcher_);
    ++frame_revision_;
  }
}

void BrowserTab::resize(int width, int height) {
  width = std::clamp(width, 1, 4096);
  height = std::clamp(height, 1, 4096);
  if (width == view_.viewport_width && height == view_.viewport_height) return;
  view_.viewport_width = static_cast<float>(width);
  view_.viewport_height = static_cast<float>(height);
  repaint();
}

void BrowserTab::set_remote_assets(bool enabled) {
  options_.allow_remote_assets = enabled;
  const bool load = enabled && is_http_or_https_url(url_);
  if (view_.allow_network == load) return;
  view_.allow_network = load;
  repaint();
}

bool BrowserTab::click(float x, float y) {
  if (isolated()) {
    if (!(x >= 0 && x < frame_.width && y >= 0 && y < frame_.height)) return false;
    std::string destination;
    for (auto it = isolated_metadata_.links.rbegin(); it != isolated_metadata_.links.rend(); ++it) {
      if (x >= it->left && x < it->right && y >= it->top && y < it->bottom) {
        if (!http_origin_key(it->url).empty()) destination = it->url;
        break;
      }
    }
    std::optional<FormSubmission> metadata_form;
    FormSubmission candidate;
    if (form_action_at(isolated_metadata_, x, y, candidate))
      metadata_form = std::move(candidate);
    if (remote_script_) {
      RemoteScriptUpdate update;
      if (!remote_script_->click(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), update, error_)) {
        remote_timer_due_.reset();
        return true;
      }
      const bool prevented = update.default_prevented;
      std::optional<FormSubmission> fresh = std::move(update.form_submission);
      if (prevented) {
        destination.clear();
        fresh.reset();
      } else if (fresh) {
        destination.clear();
      }
      apply_script_update(std::move(update));
      if (prevented) return true;
      // Scripted helpers compute a fresh submission after click handlers, so
      // pre-click metadata is never used even if a handler changed the DOM.
      if (fresh) {
        submit_form(*fresh);
        return true;
      }
      if (destination.empty()) return true;
      navigate(destination);
      return true;
    }
    if (metadata_form) {
      submit_form(*metadata_form);
      return true;
    }
    // Navigation is only a validated link from the clicked frame, never a script IPC command.
    if (destination.empty()) return false;
    navigate(destination);
    return true;
  }
  if (!frame_.layout_root) return false;
  const Node* element = detail::hit_element(*frame_.layout_root, x, y);
  if (!element) return false;
  const bool prevented = script_ && script_->dispatch_click(*element);
  const bool dirty = script_ && script_->take_dirty();
  if (!prevented) {
    if (const Node* submit = find_submit_control(*document_, element)) {
      if (const Node* form = form_owner(*submit, *document_)) {
        int image_x = 0, image_y = 0;
        const auto* type_attr = submit->get_attribute(u"type");
        u16string type = type_attr ? *type_attr : u16string{};
        for (auto& c : type) if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c - u'A' + u'a');
        if (submit->tag_name == u"input" && type == u"image") {
          Rect box{};
          if (node_border_box(*frame_.layout_root, *submit, box)) {
            image_x = static_cast<int>(std::floor(x - box.x));
            image_y = static_cast<int>(std::floor(y - box.y));
          }
        }
        if (!form_validation_passes(*document_, *form, submit)) {
          if (dirty) repaint();
          return true;
        }
        // CFormElement::DoSubmit: CElement::Fire_onsubmit; a canceled
        // submit event stops the submission.
        if (script_ && script_->dispatch_submit(*form)) {
          if (dirty) repaint();
          return true;
        }
        const auto* before = document_.get();
        const auto submission = build_form_submission(*document_, *form, submit, url_,
                                                      image_x, image_y);
        bool navigated = false;
        if (!submission.valid) {
          error_ = submission.error.empty() ? "Invalid form submission" : submission.error;
        } else if (options_.csp != nullptr &&
                   !options_.csp->allows(CspResource::FormAction,
                                         submission.url)) {
          // CMarkup::CheckPolicyOnMarkupContext, directive 0x4000.
          error_ = "Blocked by Content Security Policy: form-action";
        } else {
          navigated = submit_form(submission);
        }
        if (dirty && (!navigated || before == document_.get())) repaint();
        return true;  // The UI also needs to display a submission error.
      }
    }
  }
  if (!prevented) for (auto* node = element; node; node = node->parent()) {
    if (!node->is_element() || node->ns != Namespace::HTML || node->tag_name != u"a") continue;
    const auto* href = node->get_attribute(u"href");
    if (!href) continue;
    const auto destination = resolve_url(url_, utf16_to_utf8(*href));
    if (is_http_or_https_url(destination) ||
        (parse_url(url_).scheme == "file" && parse_url(destination).scheme == "file")) {
      const auto* before = document_.get();
      const bool navigated = navigate(destination);
      if (dirty && (!navigated || before == document_.get())) repaint();
      return true;  // The UI also needs to display a navigation error.
    }
    break;
  }
  if (dirty) repaint();
  return dirty;
}

bool BrowserTab::tick(PageScript::Clock::time_point now) {
  if (remote_script_ && remote_timer_due_ && now >= *remote_timer_due_) {
    RemoteScriptUpdate update;
    if (!remote_script_->tick(update, error_)) {
      remote_timer_due_.reset();
      return true;
    }
    const bool changed = update.frame.has_value();
    apply_script_update(std::move(update));
    return changed;
  }
  if (!script_) return false;
  script_->run_due_timers(now);
  if (!script_->take_dirty()) return false;
  repaint();
  return true;
}

std::string BrowserTab::script_error() const { return script_ ? script_->last_error() : ""; }

std::string BrowserTab::title() const {
  if (url_ == "about:blank") return "New Tab";
  if (isolated() && !isolated_metadata_.title.empty()) return isolated_metadata_.title;
  if (const auto* node = document_ ? document_->query_selector(u"title") : nullptr) {
    auto name = utf16_to_utf8(node->text_content().substr(0, 100));
    if (!name.empty()) return name;
  }
  auto host = parse_url(url_).host;
  return host.empty() ? "Local file" : host;
}

void BrowserTab::set_scroll_offset(float offset) {
  if (!history_.empty() && std::isfinite(offset)) {
    const float limit = std::max(0.0f, frame_.height - view_.viewport_height);
    history_[history_index_].scroll = std::clamp(offset, 0.0f, limit);
  }
}

float BrowserTab::scroll_offset() const {
  const float limit = std::max(0.0f, frame_.height - view_.viewport_height);
  if (!history_.empty() && history_[history_index_].scroll)
    return std::clamp(*history_[history_index_].scroll, 0.0f, limit);
  const float offset = fragment_offset();
  return std::isfinite(offset) ? std::clamp(offset, 0.0f, limit) : 0.0f;
}

float BrowserTab::fragment_offset() const {
  const auto fragment = parse_url(url_).fragment;
  if (isolated() && !fragment.empty()) {
    const auto id = percent_decode(fragment);
    for (const auto& anchor : isolated_metadata_.anchors) if (anchor.id == id)
      return static_cast<float>(anchor.y);
  }
  float y = 0;
  if (!fragment.empty() && document_ && frame_.layout_root) {
    const auto* n = document_->get_element_by_id(utf8_to_utf16(percent_decode(fragment)));
    if (n) node_offset(*frame_.layout_root, *n, y);
  }
  return y;
}

}  // namespace edgehtml
