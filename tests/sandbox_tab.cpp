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
}  // namespace

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) return 2;
  try {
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
