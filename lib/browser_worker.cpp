// SPDX-License-Identifier: MIT
#include "edgehtml/browser_worker.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

namespace edgehtml {

struct BrowserWorker::Impl {
  enum class Kind { Navigate, Back, Forward, Reload, Click, Resize, Assets };
  struct Work {
    explicit Work(Kind operation) : kind(operation) {}
    Kind kind;
    std::string address;
    float x = 0;
    float y = 0;
    std::size_t frame_revision = 0;
    int width = 0;
    int height = 0;
    bool enabled = false;
  };

  std::mutex mutex;
  std::condition_variable changed;
  std::deque<Work> queue;
  bool closing = false;
  bool working = false;
  bool stopped = false;
  std::atomic<bool> cancelled{false};
  std::shared_ptr<const BrowserPresentation> pending;
  std::thread thread;

  Impl(BrowserOptions options, ResourceFetcher::TransportFn transport) {
    thread = std::thread([this, options = std::move(options), transport = std::move(transport)]() mutable {
      try {
        run(std::move(options), std::move(transport));
      } catch (const std::exception& ex) {
        auto frame = std::make_shared<BrowserPresentation>();
        frame->status = std::string("Tab error: ") + ex.what();
        std::lock_guard<std::mutex> lock(mutex);
        pending = std::move(frame);
        working = false;
        closing = true;
        queue.clear();
        changed.notify_all();
      }
    });
  }

  ~Impl() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      closing = true;
      cancelled.store(true, std::memory_order_relaxed);
    }
    changed.notify_all();
    thread.join();
  }

  void post(Work work) {
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (closing) return;
      if (work.kind == Kind::Resize || work.kind == Kind::Assets || work.kind == Kind::Navigate) {
        queue.erase(std::remove_if(queue.begin(), queue.end(), [&](const Work& item) {
          return work.kind == item.kind;
        }), queue.end());
      }
      if (queue.size() >= 32) return;
      if (work.kind == Kind::Navigate && working)
        cancelled.store(true, std::memory_order_relaxed);
      queue.push_back(std::move(work));
    }
    changed.notify_all();
  }

  void stop() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (closing || (!working && queue.empty())) return;
      queue.clear();
      stopped = true;
      cancelled.store(true, std::memory_order_relaxed);
    }
    changed.notify_all();
  }

  void run(BrowserOptions options, ResourceFetcher::TransportFn transport) {
    BrowserTab tab(std::move(options));
    tab.fetcher().set_transport(std::move(transport));
    tab.fetcher().set_cancel_check([this] { return cancelled.load(std::memory_order_relaxed); });
    BrowserPresentation view;
    std::string override_status;
    auto publish = [&] {
      const auto& frame = tab.frame();
      if (!view.pixels || view.frame_revision != tab.frame_revision()) {
        view.pixels = std::make_shared<const std::vector<std::uint32_t>>(frame.pixels);
        view.width = frame.width;
        view.height = frame.height;
        view.frame_revision = tab.frame_revision();
      }
      view.url = tab.url();
      const auto* doc = tab.document();
      const auto* title = doc ? doc->query_selector(u"title") : nullptr;
      view.title = view.url == "about:blank" ? "New Tab" :
                   title ? utf16_to_utf8(title->text_content().substr(0, 100)) : parse_url(view.url).host;
      if (view.title.empty()) view.title = "Local file";
      view.status = override_status;
      if (view.status.empty()) view.status = tab.error();
      if (view.status.empty()) view.status = frame.error;
      if (view.status.empty() && !tab.script_error().empty()) view.status = "Script: " + tab.script_error();
      if (view.status.empty() && frame.content_height > frame.height)
        view.status = "Showing the first 4096 pixels.";
      view.can_back = tab.can_back();
      view.can_forward = tab.can_forward();
      view.fragment_offset = tab.fragment_offset();
      auto snapshot = std::make_shared<const BrowserPresentation>(view);
      {
        std::lock_guard<std::mutex> lock(mutex);
        pending = std::move(snapshot);
      }
      changed.notify_all();
    };
    publish();
    for (;;) {
      std::optional<Work> work;
      bool report_stop = false;
      {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait_for(lock, std::chrono::milliseconds(20), [this] {
          return closing || stopped || !queue.empty();
        });
        if (closing) break;
        report_stop = std::exchange(stopped, false);
        cancelled.store(false, std::memory_order_relaxed);
        if (!queue.empty()) {
          work = std::move(queue.front());
          queue.pop_front();
          working = true;
        }
      }
      if (!work) {
        if (report_stop) override_status = "Loading stopped";
        const auto last_error = tab.script_error();
        if (tab.tick() || report_stop || last_error != tab.script_error()) publish();
        continue;
      }
      bool scroll = false;
      switch (work->kind) {
        case Kind::Navigate: override_status.clear(); scroll = tab.navigate(work->address); break;
        case Kind::Back: override_status.clear(); scroll = tab.back(); break;
        case Kind::Forward: override_status.clear(); scroll = tab.forward(); break;
        case Kind::Reload: override_status.clear(); tab.reload(); break;
        case Kind::Click: {
          override_status.clear();
          const auto old_url = tab.url();
          if (work->frame_revision == tab.frame_revision()) tab.click(work->x, work->y);
          scroll = old_url != tab.url();
          break;
        }
        case Kind::Resize: tab.resize(work->width, work->height); break;
        case Kind::Assets: override_status.clear(); tab.set_remote_assets(work->enabled); break;
      }
      {
        std::lock_guard<std::mutex> lock(mutex);
        report_stop = report_stop || std::exchange(stopped, false);
        working = false;
      }
      if (report_stop) override_status = "Loading stopped";
      if (scroll) ++view.scroll_revision;
      publish();
    }
  }
};

BrowserWorker::BrowserWorker(BrowserOptions options, ResourceFetcher::TransportFn transport)
    : impl_(std::make_unique<Impl>(std::move(options), std::move(transport))) {}
BrowserWorker::~BrowserWorker() = default;

void BrowserWorker::navigate(std::string address) {
  Impl::Work work(Impl::Kind::Navigate);
  work.address = std::move(address);
  impl_->post(std::move(work));
}
void BrowserWorker::back() { impl_->post(Impl::Work(Impl::Kind::Back)); }
void BrowserWorker::forward() { impl_->post(Impl::Work(Impl::Kind::Forward)); }
void BrowserWorker::reload() { impl_->post(Impl::Work(Impl::Kind::Reload)); }
void BrowserWorker::stop() { impl_->stop(); }
void BrowserWorker::click(float x, float y, std::size_t revision) {
  Impl::Work work(Impl::Kind::Click);
  work.x = x; work.y = y; work.frame_revision = revision;
  impl_->post(std::move(work));
}
void BrowserWorker::resize(int width, int height) {
  Impl::Work work(Impl::Kind::Resize);
  work.width = width; work.height = height;
  impl_->post(std::move(work));
}
void BrowserWorker::set_remote_assets(bool enabled) {
  Impl::Work work(Impl::Kind::Assets);
  work.enabled = enabled;
  impl_->post(std::move(work));
}

bool BrowserWorker::loading() const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->working || !impl_->queue.empty();
}

std::shared_ptr<const BrowserPresentation> BrowserWorker::take_update(std::chrono::milliseconds timeout) {
  std::unique_lock<std::mutex> lock(impl_->mutex);
  if (timeout.count() > 0) impl_->changed.wait_for(lock, timeout, [this] {
    return impl_->pending || impl_->closing;
  });
  return std::exchange(impl_->pending, {});
}

}  // namespace edgehtml
