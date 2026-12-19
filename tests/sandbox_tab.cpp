// SPDX-License-Identifier: MIT
// Drive the same asynchronous tab used by GTK against a loopback server.
#include "edgehtml/browser_worker.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace std::chrono_literals;

namespace {
void require(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

std::shared_ptr<const edgehtml::BrowserPresentation> update(edgehtml::BrowserWorker& tab) {
  auto frame = tab.take_update(16s);
  require(static_cast<bool>(frame), "tab update timed out");
  if (frame->status != "Isolated static page" && !frame->status.empty())
    std::cerr << "tab status: " << frame->status << '\n';
  return frame;
}
void script_tab(const std::string& url, const std::string& other_origin) {
  // The same page must start with scripts off unless this specific origin is selected.
  {
    edgehtml::BrowserOptions options;
    options.isolate_remote = true;
    edgehtml::BrowserWorker tab(options);
    update(tab);
    tab.navigate(url);
    const auto frame = update(tab);
    require(frame->title == "Scripts off" && frame->status == "Isolated static page",
            "remote scripts ran without opt-in");
  }

  edgehtml::BrowserOptions options;
  options.isolate_remote = true;
  options.experimental_script_origin = edgehtml::http_origin_key(url);
  require(!options.experimental_script_origin.empty(), "test origin resolution failed");
  edgehtml::BrowserWorker tab(options);
  update(tab);
  tab.resize(320, 200);
  update(tab);
  tab.navigate(url);
  const auto start = update(tab);
  require(start->status == "Isolated experimental scripts" &&
          start->title == "Script ready iso=1",
          "isolated inline script did not run or document.cookie did not round-trip");
  require(start->pixels && (*start->pixels)[100 * start->width + 100] == 0xff003300u &&
          (*start->pixels)[124 * start->width + 124] == 0xff0000aa,
          "initial isolated script did not write a visible DOM style or appended element");
  tab.click(12, 12, start->frame_revision);
  const auto clicked = update(tab);
  require(clicked->url == start->url && clicked->title == "Clicked" &&
          clicked->frame_revision > start->frame_revision && clicked->pixels &&
          (*clicked->pixels)[100 * clicked->width + 100] == 0xff000088u,
          "isolated click did not cancel navigation and repaint");
  const auto timed = update(tab);
  require(timed->title == "Timer after click" && timed->frame_revision > clicked->frame_revision &&
          timed->pixels && (*timed->pixels)[100 * timed->width + 100] == 0xff880000u,
          "timer did not observe previous click state and repaint the same DOM");

  const auto began = std::chrono::steady_clock::now();
  tab.click(12, 44, timed->frame_revision);
  const auto stopped = update(tab);
  require(stopped->status.find("exceeded its deadline") != std::string::npos &&
          stopped->url == timed->url && stopped->frame_revision == timed->frame_revision &&
          std::chrono::steady_clock::now() - began < 5s,
          "non-responsive isolated script was not stopped while retaining the checked frame");
  tab.reload();
  require(update(tab)->title == "Script ready iso=1",
          "reload did not replace the stopped script process or lost the cookie");
  const auto script_origin = edgehtml::http_origin_key(url);
  tab.navigate(script_origin + "/csp-script");
  const auto csp_frame = update(tab);
  require(csp_frame->title == "nonce ran external fetch blocked",
          ("CSP did not block inline scripts and connect-src fetch while allowing the "
           "external script (title=" + csp_frame->title + ")").c_str());
  tab.navigate(script_origin + "/cors-script");
  const auto cors_frame = update(tab);
  require(cors_frame->title == "ok denied",
          ("CORS did not allow the ACAO response and deny the plain one (title=" +
           cors_frame->title + " url=" + cors_frame->url +
           " status=" + cors_frame->status + ")").c_str());
  tab.navigate(other_origin);
  const auto unselected = update(tab);
  require(unselected->title == "Scripts off" && unselected->status == "Isolated static page",
          "script opt-in carried over to a different origin");
  std::cout << "Opt-in isolated scripts: click/timer DOM updates, validated replacement frames, "
               "deadline termination, reload, and origin-scoped permission passed.\n";
}
void external_script_tab(const std::string& url) {
  edgehtml::BrowserOptions options;
  options.isolate_remote = true;
  {
    edgehtml::BrowserWorker tab(options);
    update(tab);
    tab.navigate(url);
    auto frame = update(tab);
    require(frame->title == "External scripts off" && frame->status == "Isolated static page",
            "external script activated without permission");
  }
  // Web assets remains off: script opt-in is an independent capability.
  options.experimental_script_origin = edgehtml::http_origin_key(url);
  edgehtml::BrowserWorker tab(options);
  update(tab);
  tab.resize(320, 200);
  update(tab);
  tab.navigate(url);
  const auto before = update(tab);
  require(before->status == "Isolated experimental scripts" && before->title == "Ready IFXD",
          "classic script order, deferred execution, or DOMContentLoaded did not match");
  require(before->pixels && (*before->pixels)[100 * before->width + 100] == 0xff003300u,
          "external script did not produce the expected frame");
  tab.click(12, 12, before->frame_revision);
  const auto clicked = update(tab);
  require(clicked->url == before->url && clicked->title == "Clicked IFXD" &&
          clicked->frame_revision > before->frame_revision && clicked->pixels &&
          (*clicked->pixels)[100 * clicked->width + 100] == 0xff000088u,
          "external click handler did not cancel navigation and repaint");
  std::cout << "External classic scripts: default-off, inline/external order, defer before "
               "DOMContentLoaded, and isolated click repaint passed.\n";
}
void module_tab(const std::string& url) {
  edgehtml::BrowserOptions options;
  options.isolate_remote = true;
  options.experimental_script_origin = edgehtml::http_origin_key(url);
  edgehtml::BrowserWorker tab(options);
  update(tab);
  tab.resize(320, 200);
  update(tab);
  tab.navigate(url);
  const auto before = update(tab);
  require(before->status == "Isolated experimental scripts" && before->title == "Ready IMT 42",
          "module graph, one-time evaluation, nomodule, or startup ordering failed");
  require(before->pixels && (*before->pixels)[100 * before->width + 100] == 0xff003300u,
          "initial module page did not paint");
  tab.click(12, 12, before->frame_revision);
  const auto after = update(tab);
  require(after->url == before->url && after->frame_revision > before->frame_revision &&
          after->title == "Promise IMT 42" && after->pixels &&
          (*after->pixels)[100 * after->width + 100] == 0xff440088u,
          "module's Promise job did not repaint inside the isolated tab");
  std::cout << "QuickJS-NG module graph: nested same-origin imports, one-time evaluation, "
               "classic/module startup order, and Promise-driven DOM repaint passed.\n";
}
void fetch_tab(const std::string& url) {
  {
    edgehtml::BrowserOptions options;
    options.isolate_remote = true;
    edgehtml::BrowserWorker tab(options);
    update(tab);
    tab.navigate(url);
    const auto frame = update(tab);
    require(frame->title == "Fetch off" && frame->status == "Isolated static page",
            "script fetch activated without origin opt-in");
  }
  edgehtml::BrowserOptions options;
  options.isolate_remote = true;
  options.experimental_script_origin = edgehtml::http_origin_key(url);
  require(!options.experimental_script_origin.empty(), "test origin resolution failed");
  edgehtml::BrowserWorker tab(options);
  update(tab);
  tab.resize(320, 200);
  update(tab);
  tab.navigate(url);
  const auto start = update(tab);
  require(start->status == "Isolated experimental scripts" &&
          start->title == "F:json-42|text-ok|missing-no-404-missing|redirect-denied|cross-denied|post-denied",
          "same-origin fetch response handling or promise jobs failed");
  require(start->pixels && (*start->pixels)[100 * start->width + 100] == 0xff000088u,
          "fetch promise did not repaint the isolated document");
  tab.click(10, 10, start->frame_revision);
  const auto after = update(tab);
  require(after->url == start->url && after->frame_revision > start->frame_revision &&
          after->title == "Clicked after-fetch" && after->pixels &&
          (*after->pixels)[100 * after->width + 100] == 0xff880000u,
          "fetch inside an isolated click handler did not repaint");
  std::cout << "Isolated same-origin fetch: JSON/text/404, UTF-8, relative URLs, "
               "Promise rejection, and click-handler repaint passed.\n";
}
void form_static_tab(const std::string& url) {
  edgehtml::BrowserOptions options;
  options.isolate_remote = true;
  edgehtml::BrowserWorker tab(options);
  update(tab);
  tab.resize(360, 240);
  update(tab);
  tab.navigate(url);
  const auto start = update(tab);
  require(start->status == "Isolated static page" && start->title == "Form isolated" &&
          start->height >= 128,
          "isolated static form page did not render");
  tab.click(10, 16, start->frame_revision);
  const auto multi = update(tab);
  require(multi->title == "Multipart OK" &&
          multi->url.find("/sub/form-multipart") != std::string::npos,
          ("static isolated multipart form did not submit a valid body (title=" +
           multi->title + " url=" + multi->url + " status=" + multi->status + ")").c_str());
  tab.back();
  const auto back0 = update(tab);
  require(back0->title == "Form isolated", "Back from multipart result failed");
  tab.click(10, 48, back0->frame_revision);
  const auto got = update(tab);
  require(got->title == "Form got" &&
          got->url.find("/sub/form-result?q=hello+world&c=1") != std::string::npos,
          "static isolated GET form did not navigate with encoded controls");
  tab.back();
  const auto back1 = update(tab);
  require(back1->title == "Form isolated", "Back from GET form result failed");
  tab.click(10, 80, back1->frame_revision);
  const auto posted = update(tab);
  require(posted->title == "Form posted" &&
          posted->url.find("/sub/form-post") != std::string::npos,
          "static isolated POST form did not navigate");
  tab.back();
  const auto back2 = update(tab);
  require(back2->title == "Form isolated", "Back from POST form result failed");
  tab.click(10, 112, back2->frame_revision);
  const auto bad = update(tab);
  require(bad->url == back2->url && bad->status.find("Cross-origin") != std::string::npos,
          "static isolated cross-origin form was not rejected");
  std::cout << "Static isolated forms: same-origin multipart/GET/POST encoding, Back "
               "navigation, and cross-origin rejection passed.\n";
}

void form_script_tab(const std::string& url) {
  edgehtml::BrowserOptions options;
  options.isolate_remote = true;
  options.experimental_script_origin = edgehtml::http_origin_key(url);
  require(!options.experimental_script_origin.empty(), "form test origin resolution failed");
  edgehtml::BrowserWorker tab(options);
  update(tab);
  tab.resize(360, 240);
  update(tab);
  tab.navigate(url);
  const auto start = update(tab);
  require(start->status == "Isolated experimental scripts" && start->title == "Form script" &&
          start->pixels && (*start->pixels)[100 * start->width + 100] == 0xff003300u,
          "isolated scripted form page did not initialize");
  tab.click(10, 16, start->frame_revision);
  const auto posted = update(tab);
  require(posted->title == "Form posted" &&
          posted->url.find("/sub/form-post") != std::string::npos,
          "isolated scripted POST form did not submit");
  tab.back();
  const auto back = update(tab);
  require(back->title == "Form script", "Back from scripted form result failed");
  tab.click(10, 48, back->frame_revision);
  const auto prevented = update(tab);
  require(prevented->url == back->url && prevented->title == "Prevented" &&
          prevented->pixels && (*prevented->pixels)[100 * prevented->width + 100] == 0xff880000u,
          "preventDefault on a form submit button did not cancel submission and repaint");
  tab.click(10, 80, prevented->frame_revision);
  const auto blocked = update(tab);
  require(blocked->url == prevented->url,
          "isolated cross-origin scripted form escaped origin validation");
  std::cout << "Scripted isolated forms: click-handler value mutation, bounded POST wire "
               "submission, preventDefault cancellation, and origin rejection passed.\n";
}

void cookie_tab(const std::string& base_url, const std::string& other_origin) {
  auto jar = std::make_shared<edgehtml::CookieJar>();
  edgehtml::BrowserOptions options;
  options.cookie_jar = jar;
  options.isolate_remote = true;
  edgehtml::BrowserWorker tab(options);
  update(tab);
  tab.resize(320, 200);
  update(tab);
  tab.navigate(base_url + "/cookie-login");
  const auto login = update(tab);
  require(login->title == "Cookie login", "cookie login page failed");
  tab.navigate(base_url + "/cookie-whoami");
  const auto who = update(tab);
  require(who->title == "Cookie sid=abc",
          "host/path/secure/domain cookie rules failed on real HTTP navigation");
  tab.navigate(base_url + "/cookie-redirect");
  const auto redirected = update(tab);
  require(redirected->url.find("/cookie-whoami?from=redirect") != std::string::npos &&
          redirected->title == "Cookie sid=abc; hop=1",
          "Set-Cookie on a redirect was not processed per hop");
  edgehtml::BrowserWorker shared_tab(options);
  update(shared_tab);
  shared_tab.resize(320, 200);
  update(shared_tab);
  shared_tab.navigate(base_url + "/cookie-whoami");
  const auto shared = update(shared_tab);
  require(shared->title == "Cookie sid=abc; hop=1",
          "shared cookie jar was not visible to another tab");
  tab.navigate(base_url + "/cookie-form");
  const auto form = update(tab);
  require(form->title == "Cookie form", "cookie form page failed");
  tab.click(10, 16, form->frame_revision);
  const auto posted = update(tab);
  require(posted->title == "CookiePosted sid=abc; hop=1 body=q=hi",
          "native form POST did not carry session cookies");
  tab.navigate(base_url + "/cookie-form");
  const auto form2 = update(tab);
  require(form2->title == "Cookie form", "second cookie form page failed");
  tab.click(10, 48, form2->frame_revision);
  const auto login_posted = update(tab);
  require(login_posted->url.find("/cookie-whoami?from=post") != std::string::npos &&
          login_posted->title == "Cookie sid=abc; hop=1; posted=1",
          "303 login redirect did not convert POST to GET with updated cookies");
  tab.navigate(base_url + "/cookie-cross-redirect");
  const auto cross = update(tab);
  require(cross->url.find(other_origin + "/cookie-cross-seen") == 0 &&
          cross->title == "CrossCookie[]",
          "session cookies leaked across a cross-origin redirect");
  tab.navigate(base_url + "/cookie-whoami");
  const auto final_who = update(tab);
  require(final_who->title == "Cookie sid=abc; hop=1; posted=1; cross=1",
          "cross-origin cookie was stored for the wrong host");
  require(jar->cookie_header(other_origin + "/") == "foreign=1" &&
          jar->cookie_header(base_url + "/") ==
              "sid=abc; hop=1; posted=1; cross=1",
          "cookie host isolation or cross-origin response ingestion failed");
  std::cout << "Session cookies: login, path/host/secure filtering, redirect Set-Cookie, "
               "shared tab jar, form POST delivery, and cross-origin isolation passed.\n";
}

void font_tab(const std::string& url) {
  edgehtml::BrowserOptions options;
  options.isolate_remote = true;
  edgehtml::BrowserWorker tab(options);
  update(tab);
  tab.resize(360, 160);
  update(tab);
  tab.navigate(url);
  const auto frame = update(tab);
  require(frame->status == "Isolated static page" && frame->title == "Outline font" &&
          frame->pixels && frame->width == 360,
          "isolated font test frame did not render");
  // The 5x7 fallback paints only the exact foreground/background colors.
  // FreeType coverage produces intermediate blends between #112233 and white.
  unsigned antialiased = 0;
  for (const auto pixel : *frame->pixels)
    if (pixel != 0xffffffffu && pixel != 0xff112233u) ++antialiased;
  require(antialiased > 100,
          "isolated remote tab fell back to the bitmap font instead of installed fonts");
  std::cout << "Isolated remote tab rendered installed outline fonts with FreeType coverage.\n";
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2 || argc > 4) return 2;
  try {
    if (argc == 3 && std::string_view(argv[2]) == "--fonts") {
      font_tab(argv[1]);
      return 0;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--modules") {
      module_tab(argv[1]);
      return 0;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--external-scripts") {
      external_script_tab(argv[1]);
      return 0;
    }
    if (argc == 4 && std::string_view(argv[2]) == "--scripts") {
      script_tab(argv[1], argv[3]);
      return 0;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--fetch") {
      fetch_tab(argv[1]);
      return 0;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--forms-static") {
      form_static_tab(argv[1]);
      return 0;
    }
    if (argc == 4 && std::string_view(argv[2]) == "--cookies") {
      cookie_tab(argv[1], argv[3]);
      return 0;
    }
    if (argc == 3 && std::string_view(argv[2]) == "--forms-script") {
      form_script_tab(argv[1]);
      return 0;
    }
    if (argc > 3) return 2;
    edgehtml::BrowserOptions options;
    options.isolate_remote = true;
    edgehtml::BrowserWorker tab(options);
    require(update(tab)->title == "New Tab", "blank tab unavailable");
    tab.resize(320, 200);
    require(update(tab)->width == 320, "viewport resize failed");
    tab.navigate(argv[1]);
    const auto start = update(tab);
    if (argc == 3) {
      require(start->url == "about:blank" && start->title == "New Tab" &&
              start->status.find("sandbox unavailable") != std::string::npos && !start->can_back,
              "sandbox failure replaced the blank document or committed history");
      std::cout << "Desktop tab failed closed when the content helper was missing.\n";
      return 0;
    }
    require(start->url.find("/sub/tab-start") != std::string::npos, "final URL not adopted");
    require(start->title == "Isolated start" && start->status == "Isolated static page",
            "remote frame did not come from the sandbox");
    require(start->pixels && start->width == 320 && start->height > 800 &&
            start->pixels->size() == static_cast<std::size_t>(start->width) * start->height,
            "bad frame or scroll extent");
    require((*start->pixels)[100 * start->width + 100] == 0xff003300u,
            "same-origin CSS was fetched even though Web assets is off");

    tab.click(5, 65, start->frame_revision);  // file:// link is never returned to GTK.
    const auto blocked = update(tab);
    require(blocked->url == start->url, "non-HTTP link escaped");
    tab.click(5, 10, start->frame_revision);  // same-document anchor.
    const auto jump = update(tab);
    require(jump->url == start->url + "#target" && jump->scroll_offset > 600 &&
            jump->frame_revision == start->frame_revision, "fragment scroll did not reuse frame");

    const float saved = jump->scroll_offset + 6;
    tab.remember_scroll(saved, jump->frame_revision, jump->scroll_revision);
    tab.click(5, jump->scroll_offset + 35, jump->frame_revision);
    const auto next = update(tab);
    require(next->url.find("/sub/tab-next") != std::string::npos && next->title == "Isolated next",
            "click did not follow the rendered link");
    require(next->scroll_offset == 0 && next->can_back, "new page did not reset scroll");

    tab.click(5, 10, start->frame_revision);  // stale input cannot act on a new frame.
    require(update(tab)->url == next->url, "stale click navigated");
    tab.back();
    const auto restored = update(tab);
    require(restored->url == jump->url && restored->can_forward &&
            std::abs(restored->scroll_offset - saved) < 0.5f, "Back did not restore scroll and fragment");
    tab.back();
    const auto original = update(tab);
    require(original->url == start->url && original->scroll_offset == 0 &&
            original->frame_revision == restored->frame_revision, "same-document Back rendered again");
    tab.forward();
    const auto again = update(tab);
    require(again->url == jump->url && std::abs(again->scroll_offset - saved) < 0.5f,
            "Forward did not restore fragment and scroll");
    tab.forward();
    const auto forwarded = update(tab);
    require(forwarded->url == next->url, "Forward failed to restore followed link");
    tab.resize(360, 210);
    const auto resized = update(tab);
    require(resized->url == next->url && resized->width == 360 && resized->height == 210 &&
            resized->frame_revision > forwarded->frame_revision && !resized->can_forward,
            "Resize did not reflow the isolated document in place");
    tab.back();
    const auto before_assets = update(tab);
    tab.set_remote_assets(true);
    const auto assets = update(tab);
    require(assets->url == before_assets->url && assets->scroll_offset == before_assets->scroll_offset &&
            assets->pixels && (*assets->pixels)[100 * assets->width + 100] == 0xff0000ffu,
            "Web assets toggle did not broker CSS without changing navigation or scroll");
    std::cout << "Desktop tab worker: isolated pixels/title/links, fragment jump, stale click rejection, "
                 "and Back/Forward scroll restoration passed.\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
