// SPDX-License-Identifier: MIT
#include "browser_window.h"

#include <algorithm>
#include <iostream>
#include <string>

#include "edgehtml/browser_tab.h"

#ifdef EDGEHTML_HAVE_DESKTOP
#include <gtk/gtk.h>

namespace {

struct Window {
  explicit Window(edgehtml::BrowserOptions options) : tab(std::move(options)) {}

  edgehtml::BrowserTab tab;
  GtkWidget* address = nullptr;
  GtkWidget* back = nullptr;
  GtkWidget* forward = nullptr;
  GtkWidget* page = nullptr;
  GtkWidget* status = nullptr;
  GtkWidget* scroller = nullptr;
  guint timer = 0;
  guint scroll = 0;
  guint resize_idle = 0;
  int next_width = 900;
  int next_height = 600;

  std::string current_status() const {
    if (!tab.error().empty()) return tab.error();
    if (!tab.frame().error.empty()) return tab.frame().error;
    const auto js = tab.script_error();
    if (!js.empty()) return "Script: " + js;
    if (tab.frame().content_height > tab.frame().height) return "Showing the first 4096 pixels.";
    return {};
  }

  void update_status() {
    const auto message = current_status();
    if (message != gtk_label_get_text(GTK_LABEL(status)))
      gtk_label_set_text(GTK_LABEL(status), message.c_str());
  }

  void update(bool navigation = false) {
    gtk_widget_set_sensitive(back, tab.can_back());
    gtk_widget_set_sensitive(forward, tab.can_forward());
    if (navigation) {
      gtk_entry_set_text(GTK_ENTRY(address), tab.url() == "about:blank" ? "" : tab.url().c_str());
      if (scroll) g_source_remove(scroll);
      scroll = g_idle_add(+[](gpointer self) -> gboolean {
        auto& w = *static_cast<Window*>(self);
        w.scroll = 0;
        gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(w.scroller)),
                                 w.tab.fragment_offset());
        return G_SOURCE_REMOVE;
      }, this);
    }
    gtk_widget_set_size_request(page, 1, std::max(1, tab.frame().height));
    update_status();
    gtk_widget_queue_draw(page);
  }
};

int run_desktop(const std::string& start, edgehtml::BrowserOptions options) {
  if (!gtk_init_check(nullptr, nullptr)) {
    std::cerr << "Cannot open a desktop display. Use 'msedge+ render' without one.\n";
    return 1;
  }
  const bool allow_assets = options.allow_remote_assets;
  Window w(std::move(options));
  auto* window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(window), "MSEdge+");
  gtk_window_set_default_size(GTK_WINDOW(window), 900, 640);
  gtk_window_set_icon_name(GTK_WINDOW(window), "msedge+");

  auto* column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  auto* toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_container_set_border_width(GTK_CONTAINER(toolbar), 6);
  w.back = gtk_button_new_with_label("Back");
  w.forward = gtk_button_new_with_label("Forward");
  auto* go = gtk_button_new_with_label("Go");
  auto* assets = gtk_check_button_new_with_label("Web assets");
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(assets), allow_assets);
  gtk_widget_set_tooltip_text(assets, "Allow remote pages to request images and linked CSS");
  w.address = gtk_entry_new();
  gtk_entry_set_placeholder_text(GTK_ENTRY(w.address), "HTTP(S) URL or local HTML path");
  gtk_widget_set_tooltip_text(w.address, "Enter a full URL (https://…) or a local file path");
  gtk_box_pack_start(GTK_BOX(toolbar), w.back, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(toolbar), w.forward, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(toolbar), w.address, TRUE, TRUE, 0);
  gtk_box_pack_start(GTK_BOX(toolbar), go, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(toolbar), assets, FALSE, FALSE, 0);

  w.scroller = gtk_scrolled_window_new(nullptr, nullptr);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(w.scroller), GTK_POLICY_NEVER, GTK_POLICY_ALWAYS);
  auto* viewport = gtk_viewport_new(nullptr, nullptr);
  w.page = gtk_drawing_area_new();
  gtk_widget_add_events(w.page, GDK_BUTTON_PRESS_MASK);
  gtk_container_add(GTK_CONTAINER(viewport), w.page);
  gtk_container_add(GTK_CONTAINER(w.scroller), viewport);
  w.status = gtk_label_new(nullptr);
  gtk_label_set_xalign(GTK_LABEL(w.status), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(w.status), PANGO_ELLIPSIZE_END);
  gtk_widget_set_margin_start(w.status, 8);
  gtk_widget_set_margin_end(w.status, 8);
  gtk_box_pack_start(GTK_BOX(column), toolbar, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(column), w.scroller, TRUE, TRUE, 0);
  gtk_box_pack_end(GTK_BOX(column), w.status, FALSE, FALSE, 0);
  gtk_container_add(GTK_CONTAINER(window), column);

  g_signal_connect(window, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer data) {
    auto& w = *static_cast<Window*>(data);
    if (w.timer) g_source_remove(w.timer);
    if (w.scroll) g_source_remove(w.scroll);
    if (w.resize_idle) g_source_remove(w.resize_idle);
    gtk_main_quit();
  }), &w);
  auto navigate = +[](GtkWidget*, gpointer data) {
    auto& w = *static_cast<Window*>(data);
    const std::string address = gtk_entry_get_text(GTK_ENTRY(w.address));
    w.update(w.tab.navigate(address));
  };
  g_signal_connect(w.address, "activate", G_CALLBACK(navigate), &w);
  g_signal_connect(go, "clicked", G_CALLBACK(navigate), &w);
  g_signal_connect(assets, "toggled", G_CALLBACK(+[](GtkToggleButton* button, gpointer data) {
    auto& w = *static_cast<Window*>(data);
    w.tab.set_remote_assets(gtk_toggle_button_get_active(button));
    w.update();
  }), &w);
  g_signal_connect(w.back, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
    auto& w = *static_cast<Window*>(data);
    w.update(w.tab.back());
  }), &w);
  g_signal_connect(w.forward, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
    auto& w = *static_cast<Window*>(data);
    w.update(w.tab.forward());
  }), &w);
  g_signal_connect(window, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* key,
                                                           gpointer data) -> gboolean {
    auto& w = *static_cast<Window*>(data);
    if ((key->state & GDK_CONTROL_MASK) && key->keyval == GDK_KEY_l) {
      gtk_widget_grab_focus(w.address);
      gtk_editable_select_region(GTK_EDITABLE(w.address), 0, -1);
      return TRUE;
    }
    if ((key->state & GDK_MOD1_MASK) && key->keyval == GDK_KEY_Left) {
      w.update(w.tab.back()); return TRUE;
    }
    if ((key->state & GDK_MOD1_MASK) && key->keyval == GDK_KEY_Right) {
      w.update(w.tab.forward()); return TRUE;
    }
    return FALSE;
  }), &w);
  g_signal_connect(w.page, "draw", G_CALLBACK(+[](GtkWidget*, cairo_t* cr,
                                                 gpointer data) -> gboolean {
    auto& frame = const_cast<edgehtml::PageResult&>(static_cast<Window*>(data)->tab.frame());
    if (frame.pixels.empty()) return FALSE;
    // RGB24 in Cairo is a native-endian 32-bit word with unused high byte.
    auto* surface = cairo_image_surface_create_for_data(
        reinterpret_cast<unsigned char*>(frame.pixels.data()), CAIRO_FORMAT_RGB24,
        frame.width, frame.height, frame.width * 4);
    cairo_save(cr);
    cairo_set_source_surface(cr, surface, 0, 0);
    cairo_rectangle(cr, 0, 0, frame.width, frame.height);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_surface_destroy(surface);
    return TRUE;
  }), &w);
  g_signal_connect(w.page, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* event,
                                                               gpointer data) -> gboolean {
    auto& w = *static_cast<Window*>(data);
    if (event->button != GDK_BUTTON_PRIMARY || event->type != GDK_BUTTON_PRESS) return FALSE;
    const auto old_url = w.tab.url();
    if (w.tab.click(event->x, event->y)) w.update(old_url != w.tab.url());
    else w.update_status();
    return TRUE;
  }), &w);
  g_signal_connect(viewport, "size-allocate", G_CALLBACK(+[](GtkWidget*, GtkAllocation* size,
                                                            gpointer data) {
    auto& w = *static_cast<Window*>(data);
    if (size->width == w.next_width && size->height == w.next_height) return;
    w.next_width = size->width;
    w.next_height = size->height;
    if (!w.resize_idle) w.resize_idle = g_idle_add(+[](gpointer data) -> gboolean {
      auto& w = *static_cast<Window*>(data);
      w.resize_idle = 0;
      w.tab.resize(w.next_width, w.next_height);
      w.update();
      return G_SOURCE_REMOVE;
    }, &w);
  }), &w);

  if (!start.empty()) {
    gtk_entry_set_text(GTK_ENTRY(w.address), start.c_str());
    w.update(w.tab.navigate(start));
  } else {
    w.update();
  }
  gtk_widget_show_all(window);
  gtk_widget_grab_focus(w.address);
  w.timer = g_timeout_add(16, +[](gpointer data) -> gboolean {
    auto& w = *static_cast<Window*>(data);
    if (w.tab.tick()) w.update();
    else w.update_status();
    return G_SOURCE_CONTINUE;
  }, &w);
  gtk_main();
  return 0;
}

}  // namespace
#endif

int cmd_browse(int argc, char** argv) {
  std::string start;
  bool trust = false;
  edgehtml::BrowserOptions options;
  for (int i = 2; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--network") options.allow_remote_assets = true;
    else if (arg == "--trusted-script") trust = true;
    else if (arg == "--help") {
      std::cout << "usage: msedge+ browse [--network] [--trusted-script] [URL|HTML-file]\n";
      return 0;
    } else if (!arg.empty() && arg[0] != '-' && start.empty()) start = arg;
    else {
      std::cerr << "Unexpected browse argument: " << arg << '\n';
      return 2;
    }
  }
  if (trust) {
    if (start.empty() || edgehtml::is_http_or_https_url(start)) {
      std::cerr << "--trusted-script requires a trusted local HTML file.\n";
      return 2;
    }
    options.trusted_script_file = start;
  }
#ifdef EDGEHTML_HAVE_DESKTOP
  return run_desktop(start, std::move(options));
#else
  std::cerr << "Desktop support was not built (enable EDGEHTML_WITH_DESKTOP).\n";
  return 1;
#endif
}
