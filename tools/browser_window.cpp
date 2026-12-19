// SPDX-License-Identifier: MIT
#include "browser_window.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "edgehtml/browser_worker.h"

#ifdef EDGEHTML_HAVE_DESKTOP
#include <gtk/gtk.h>

namespace {

constexpr std::size_t kMaxTabs = 8;

struct Preferences {
  bool assets = false;
  int width = 1050;
  int height = 720;

  void load() {
    auto* file = g_key_file_new();
    gchar* path = g_build_filename(g_get_user_config_dir(), "msedge+", "window.ini", nullptr);
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, nullptr)) {
      assets = g_key_file_get_boolean(file, "Window", "WebAssets", nullptr);
      const int w = g_key_file_get_integer(file, "Window", "Width", nullptr);
      const int h = g_key_file_get_integer(file, "Window", "Height", nullptr);
      if (w >= 640 && w <= 4096) width = w;
      if (h >= 400 && h <= 4096) height = h;
    }
    g_free(path);
    g_key_file_unref(file);
  }

  void save() const {
    gchar* dir = g_build_filename(g_get_user_config_dir(), "msedge+", nullptr);
    if (g_mkdir_with_parents(dir, 0700) == 0) {
      gchar* path = g_build_filename(dir, "window.ini", nullptr);
      auto* file = g_key_file_new();
      g_key_file_set_boolean(file, "Window", "WebAssets", assets);
      g_key_file_set_integer(file, "Window", "Width", width);
      g_key_file_set_integer(file, "Window", "Height", height);
      g_key_file_save_to_file(file, path, nullptr);
      g_key_file_unref(file);
      g_free(path);
    }
    g_free(dir);
  }
};

struct App;

struct Tab {
  Tab(App& app, edgehtml::BrowserOptions options)
      : app(app), assets(options.allow_remote_assets), worker(std::move(options)) {}

  App& app;
  bool assets;
  edgehtml::BrowserWorker worker;
  GtkWidget* scroller = nullptr;
  GtkWidget* page = nullptr;
  GtkWidget* title = nullptr;
  std::shared_ptr<const edgehtml::BrowserPresentation> presentation;
  guint scroll_idle = 0;
  int width = 0;
  int height = 0;
  ~Tab() { if (scroll_idle) g_source_remove(scroll_idle); }

  void initialize();
  void open(const std::string& address) {
    worker.navigate(address);
  }
  bool update();
};

GtkWidget* button(const char* icon, const char* label) {
  auto* widget = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text(widget, label);
  atk_object_set_name(gtk_widget_get_accessible(widget), label);
  return widget;
}

struct App {
  Preferences preferences;
  bool new_tab_assets = false;
  bool updating_tools = false;
  bool closing = false;
  guint clock = 0;
  GtkWidget* window = nullptr;
  GtkWidget* notebook = nullptr;
  GtkWidget* address = nullptr;
  GtkWidget* back = nullptr;
  GtkWidget* forward = nullptr;
  GtkWidget* reload = nullptr;
  GtkWidget* stop = nullptr;
  GtkWidget* assets = nullptr;
  GtkWidget* status = nullptr;
  GtkWidget* spinner = nullptr;
  GtkWidget* add = nullptr;
  std::shared_ptr<edgehtml::CookieJar> cookie_jar =
      std::make_shared<edgehtml::CookieJar>();
  std::vector<std::unique_ptr<Tab>> tabs;

  Tab* active() const {
    const auto index = gtk_notebook_get_current_page(GTK_NOTEBOOK(notebook));
    auto* child = gtk_notebook_get_nth_page(GTK_NOTEBOOK(notebook), index);
    for (const auto& tab : tabs) if (tab->scroller == child) return tab.get();
    return nullptr;
  }

  void tools(bool update_address = false) {
    if (closing) return;
    auto* tab = active();
    const auto* frame = tab ? tab->presentation.get() : nullptr;
    const bool busy = tab && tab->worker.loading();
    gtk_widget_set_sensitive(back, frame && frame->can_back && !busy);
    gtk_widget_set_sensitive(forward, frame && frame->can_forward && !busy);
    gtk_widget_set_sensitive(reload, frame && !busy);
    gtk_widget_set_sensitive(stop, busy);
    gtk_widget_set_sensitive(add, tabs.size() < kMaxTabs);
    updating_tools = true;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(assets), tab && tab->assets);
    updating_tools = false;
    if (busy) gtk_spinner_start(GTK_SPINNER(spinner));
    else gtk_spinner_stop(GTK_SPINNER(spinner));
    const auto* message = busy ? "Loading…" : frame ? frame->status.c_str() : "";
    if (std::string(message) != gtk_label_get_text(GTK_LABEL(status)))
      gtk_label_set_text(GTK_LABEL(status), message);
    if (update_address) {
      const auto* url = frame && frame->url != "about:blank" ? frame->url.c_str() : "";
      gtk_entry_set_text(GTK_ENTRY(address), url);
    }
    const auto title = frame ? frame->title + " — MSEdge+" : "MSEdge+";
    if (title != gtk_window_get_title(GTK_WINDOW(window)))
      gtk_window_set_title(GTK_WINDOW(window), title.c_str());
  }

  void new_tab(const std::string& start = {}, std::string trusted = {}, std::string script_origin = {}) {
    if (tabs.size() >= kMaxTabs) return;
    edgehtml::BrowserOptions options;
    options.allow_remote_assets = new_tab_assets;
    options.isolate_remote = true;
    options.trusted_script_file = std::move(trusted);
    options.experimental_script_origin = std::move(script_origin);
    options.cookie_jar = cookie_jar;
    auto entry = std::make_unique<Tab>(*this, std::move(options));
    auto* tab = entry.get();
    tab->initialize();
    tabs.push_back(std::move(entry));
    auto* label = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    tab->title = gtk_label_new("New Tab");
    gtk_label_set_max_width_chars(GTK_LABEL(tab->title), 21);
    gtk_label_set_ellipsize(GTK_LABEL(tab->title), PANGO_ELLIPSIZE_END);
    auto* close = button("window-close-symbolic", "Close tab (Ctrl+W)");
    gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
    gtk_box_pack_start(GTK_BOX(label), tab->title, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(label), close, FALSE, FALSE, 0);
    g_signal_connect(close, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
      auto* selected = static_cast<Tab*>(data);
      selected->app.close_tab(*selected);
    }), tab);
    gtk_widget_show_all(label);
    gtk_widget_show_all(tab->scroller);
    int index = gtk_notebook_append_page(GTK_NOTEBOOK(notebook), tab->scroller, label);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(notebook), tab->scroller, TRUE);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(notebook), index);
    if (!start.empty()) {
      gtk_entry_set_text(GTK_ENTRY(address), start.c_str());
      tab->open(start);
    } else {
      gtk_entry_set_text(GTK_ENTRY(address), "");
    }
    gtk_widget_grab_focus(address);
    tools();
  }

  void close_tab(Tab& tab) {
    if (tabs.size() == 1) {
      gtk_widget_destroy(window);
      return;
    }
    const auto index = gtk_notebook_page_num(GTK_NOTEBOOK(notebook), tab.scroller);
    gtk_notebook_remove_page(GTK_NOTEBOOK(notebook), index);
    tabs.erase(std::remove_if(tabs.begin(), tabs.end(), [&tab](const auto& t) {
      return t.get() == &tab;
    }), tabs.end());
    tools(true);
  }

  void open_file() {
    auto* chooser = gtk_file_chooser_native_new("Open HTML file", GTK_WINDOW(window),
        GTK_FILE_CHOOSER_ACTION_OPEN, "Open", "Cancel");
    auto* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, "HTML files");
    gtk_file_filter_add_pattern(filter, "*.[hH][tT][mM]");
    gtk_file_filter_add_pattern(filter, "*.[hH][tT][mM][lL]");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), filter);
    auto* all = gtk_file_filter_new();
    gtk_file_filter_set_name(all, "All files");
    gtk_file_filter_add_pattern(all, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), all);
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT) {
      gchar* file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
      if (!closing && file) if (auto* tab = active()) {
        gtk_entry_set_text(GTK_ENTRY(address), file);
        tab->open(file);
      }
      g_free(file);
    }
    g_object_unref(chooser);
  }

  bool poll() {
    bool address_changed = false;
    for (auto& tab : tabs) {
      const bool changed = tab->update();
      if (changed && tab.get() == active()) address_changed = true;
    }
    tools(address_changed);
    return !closing;
  }
};

void Tab::initialize() {
  scroller = gtk_scrolled_window_new(nullptr, nullptr);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_NEVER, GTK_POLICY_ALWAYS);
  auto* viewport = gtk_viewport_new(nullptr, nullptr);
  page = gtk_drawing_area_new();
  gtk_widget_set_can_focus(page, TRUE);
  gtk_widget_add_events(page, GDK_BUTTON_PRESS_MASK);
  gtk_container_add(GTK_CONTAINER(viewport), page);
  gtk_container_add(GTK_CONTAINER(scroller), viewport);
  g_signal_connect(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroller)),
                   "value-changed", G_CALLBACK(+[](GtkAdjustment* adjustment, gpointer data) {
    auto& tab = *static_cast<Tab*>(data);
    if (!tab.presentation || tab.scroll_idle) return;
    tab.worker.remember_scroll(gtk_adjustment_get_value(adjustment),
                               tab.presentation->frame_revision, tab.presentation->scroll_revision);
  }), this);
  g_signal_connect(viewport, "size-allocate", G_CALLBACK(+[](GtkWidget*, GtkAllocation* size, gpointer data) {
    auto& tab = *static_cast<Tab*>(data);
    if (tab.width == size->width && tab.height == size->height) return;
    tab.width = size->width;
    tab.height = size->height;
    tab.worker.resize(tab.width, tab.height);
  }), this);
  g_signal_connect(page, "draw", G_CALLBACK(+[](GtkWidget*, cairo_t* cr, gpointer data) -> gboolean {
    const auto result = static_cast<Tab*>(data)->presentation;
    if (!result || !result->pixels || result->pixels->empty()) return FALSE;
    // Cairo takes a mutable pointer for this API, but the surface is read-only here.
    auto* bytes = reinterpret_cast<unsigned char*>(const_cast<std::uint32_t*>(result->pixels->data()));
    auto* surface = cairo_image_surface_create_for_data(bytes, CAIRO_FORMAT_RGB24,
        result->width, result->height, result->width * 4);
    cairo_save(cr);
    cairo_set_source_surface(cr, surface, 0, 0);
    cairo_rectangle(cr, 0, 0, result->width, result->height);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_surface_destroy(surface);
    return TRUE;
  }), this);
  g_signal_connect(page, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* event,
                                                            gpointer data) -> gboolean {
    auto& tab = *static_cast<Tab*>(data);
    if (event->button != GDK_BUTTON_PRIMARY || event->type != GDK_BUTTON_PRESS || !tab.presentation)
      return FALSE;
    gtk_widget_grab_focus(tab.page);
    tab.worker.click(event->x, event->y, tab.presentation->frame_revision);
    return TRUE;
  }), this);
}

bool Tab::update() {
  auto next = worker.take_update();
  if (!next) return false;
  const bool navigated = (!presentation && next->url != "about:blank") ||
                         (presentation && presentation->url != next->url);
  const bool painted = !presentation || presentation->frame_revision != next->frame_revision;
  const bool scroll = next->scroll_revision && (!presentation ||
                      presentation->scroll_revision != next->scroll_revision);
  const bool title_changed = !presentation || presentation->title != next->title;
  presentation = std::move(next);
  if (title_changed) {
    gtk_label_set_text(GTK_LABEL(title), presentation->title.c_str());
    gtk_widget_set_tooltip_text(title, presentation->url.c_str());
  }
  if (painted) {
    gtk_widget_set_size_request(page, 1, std::max(1, presentation->height));
    gtk_widget_queue_draw(page);
  }
  if (scroll) {
    if (scroll_idle) g_source_remove(scroll_idle);
    scroll_idle = g_idle_add(+[](gpointer data) -> gboolean {
      auto& tab = *static_cast<Tab*>(data);
      gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(tab.scroller)),
                               tab.presentation->scroll_offset);
      tab.scroll_idle = 0;
      return G_SOURCE_REMOVE;
    }, this);
  }
  return navigated || scroll;
}

int run_desktop(const std::string& start, edgehtml::BrowserOptions options) {
  g_set_prgname("msedge+");
  gdk_set_program_class("MSEdge+");
  if (!gtk_init_check(nullptr, nullptr)) {
    std::cerr << "Cannot open a desktop display. Use 'msedge+ render' without one.\n";
    return 1;
  }
  App app;
  app.preferences.load();
  app.new_tab_assets = app.preferences.assets || options.allow_remote_assets;
  app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(app.window), "MSEdge+");
  gtk_window_set_default_size(GTK_WINDOW(app.window), app.preferences.width, app.preferences.height);
  gtk_window_set_icon_name(GTK_WINDOW(app.window), "msedge+");
  gtk_window_set_role(GTK_WINDOW(app.window), "msedge-browser");
  auto* column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  auto* toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  auto* footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_container_set_border_width(GTK_CONTAINER(toolbar), 6);
  gtk_container_set_border_width(GTK_CONTAINER(footer), 4);
  app.back = button("go-previous-symbolic", "Back (Alt+Left)");
  app.forward = button("go-next-symbolic", "Forward (Alt+Right)");
  app.reload = button("view-refresh-symbolic", "Reload (Ctrl+R)");
  app.stop = button("process-stop-symbolic", "Stop (Escape)");
  app.add = button("list-add-symbolic", "New tab (Ctrl+T)");
  auto* open = button("document-open-symbolic", "Open HTML file (Ctrl+O)");
  app.address = gtk_entry_new();
  gtk_entry_set_placeholder_text(GTK_ENTRY(app.address), "Enter a website or local HTML path");
  app.assets = gtk_check_button_new_with_label("Web assets");
  gtk_widget_set_tooltip_text(app.assets, "Allow remote images and linked stylesheets in this tab");
  for (auto* tool : {app.back, app.forward, app.reload, app.stop})
    gtk_box_pack_start(GTK_BOX(toolbar), tool, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(toolbar), app.address, TRUE, TRUE, 0);
  for (auto* tool : {app.assets, open, app.add})
    gtk_box_pack_start(GTK_BOX(toolbar), tool, FALSE, FALSE, 0);
  app.notebook = gtk_notebook_new();
  gtk_notebook_set_scrollable(GTK_NOTEBOOK(app.notebook), TRUE);
  app.status = gtk_label_new("");
  app.spinner = gtk_spinner_new();
  gtk_label_set_xalign(GTK_LABEL(app.status), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(app.status), PANGO_ELLIPSIZE_END);
  gtk_box_pack_start(GTK_BOX(footer), app.spinner, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(footer), app.status, TRUE, TRUE, 0);
  gtk_box_pack_start(GTK_BOX(column), toolbar, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(column), app.notebook, TRUE, TRUE, 0);
  gtk_box_pack_end(GTK_BOX(column), footer, FALSE, FALSE, 0);
  gtk_container_add(GTK_CONTAINER(app.window), column);

  g_signal_connect(app.window, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer data) {
    auto& app = *static_cast<App*>(data);
    app.closing = true;
    if (app.clock) g_source_remove(app.clock);
    app.preferences.save();
    for (auto& tab : app.tabs) tab->worker.stop();
    gtk_main_quit();
  }), &app);
  g_signal_connect(app.window, "configure-event", G_CALLBACK(+[](GtkWidget*, GdkEventConfigure* event,
                                                                gpointer data) -> gboolean {
    auto& preferences = static_cast<App*>(data)->preferences;
    preferences.width = event->width;
    preferences.height = event->height;
    return FALSE;
  }), &app);
  g_signal_connect_after(app.notebook, "switch-page", G_CALLBACK(+[](GtkNotebook*, GtkWidget*, guint, gpointer data) {
    static_cast<App*>(data)->tools(true);
  }), &app);
  g_signal_connect(app.address, "activate", G_CALLBACK(+[](GtkEntry* entry, gpointer data) {
    auto& app = *static_cast<App*>(data);
    if (auto* tab = app.active()) tab->open(gtk_entry_get_text(entry));
  }), &app);
  g_signal_connect(app.back, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
    if (auto* tab = static_cast<App*>(data)->active()) tab->worker.back();
  }), &app);
  g_signal_connect(app.forward, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
    if (auto* tab = static_cast<App*>(data)->active()) tab->worker.forward();
  }), &app);
  g_signal_connect(app.reload, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
    if (auto* tab = static_cast<App*>(data)->active()) tab->worker.reload();
  }), &app);
  g_signal_connect(app.stop, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
    if (auto* tab = static_cast<App*>(data)->active()) tab->worker.stop();
  }), &app);
  g_signal_connect(open, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
    static_cast<App*>(data)->open_file();
  }), &app);
  g_signal_connect(app.add, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
    static_cast<App*>(data)->new_tab();
  }), &app);
  g_signal_connect(app.assets, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer data) {
    auto& app = *static_cast<App*>(data);
    if (app.updating_tools) return;
    const bool enabled = gtk_toggle_button_get_active(b);
    app.new_tab_assets = app.preferences.assets = enabled;
    if (auto* tab = app.active()) {
      tab->assets = enabled;
      tab->worker.set_remote_assets(enabled);
    }
  }), &app);
  g_signal_connect(app.window, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* event,
                                                                gpointer data) -> gboolean {
    auto& app = *static_cast<App*>(data);
    auto* tab = app.active();
    const auto key = gdk_keyval_to_lower(event->keyval);
    if (event->state & GDK_CONTROL_MASK) {
      if (key == GDK_KEY_l) {
        gtk_widget_grab_focus(app.address);
        gtk_editable_select_region(GTK_EDITABLE(app.address), 0, -1);
      } else if (key == GDK_KEY_t) app.new_tab();
      else if (key == GDK_KEY_w && tab) app.close_tab(*tab);
      else if (key == GDK_KEY_o) app.open_file();
      else if (key == GDK_KEY_r && tab) tab->worker.reload();
      else if (key == GDK_KEY_Tab && !app.tabs.empty()) {
        const auto index = gtk_notebook_get_current_page(GTK_NOTEBOOK(app.notebook));
        const int count = static_cast<int>(app.tabs.size());
        gtk_notebook_set_current_page(GTK_NOTEBOOK(app.notebook), (index + 1) % count);
      } else return FALSE;
      return TRUE;
    }
    if (tab && key == GDK_KEY_Escape && tab->worker.loading()) { tab->worker.stop(); return TRUE; }
    if (tab && key == GDK_KEY_F5) { tab->worker.reload(); return TRUE; }
    if (tab && (event->state & GDK_MOD1_MASK)) {
      if (key == GDK_KEY_Left) { tab->worker.back(); return TRUE; }
      if (key == GDK_KEY_Right) { tab->worker.forward(); return TRUE; }
    }
    return FALSE;
  }), &app);

  gtk_widget_show_all(app.window);
  app.new_tab(start, std::move(options.trusted_script_file), std::move(options.experimental_script_origin));
  app.clock = g_timeout_add(33, +[](gpointer data) -> gboolean { return static_cast<App*>(data)->poll(); }, &app);
  gtk_main();
  return 0;
}

}  // namespace
#endif

int cmd_browse(int argc, char** argv) {
  std::string start;
  bool trust = false;
  bool experimental_scripts = false;
  bool positional = false;
  edgehtml::BrowserOptions options;
  for (int i = 2; i < argc; ++i) {
    const std::string arg = argv[i];
    if (!positional && arg == "--") positional = true;
    else if (!positional && arg == "--network") options.allow_remote_assets = true;
    else if (!positional && arg == "--trusted-script") trust = true;
    else if (!positional && arg == "--experimental-remote-js") experimental_scripts = true;
    else if (!positional && arg == "--help") {
      std::cout << "usage: msedge+ browse [--network] [--trusted-script|--experimental-remote-js] [URL|HTML-file]\n";
      return 0;
    } else if (!arg.empty() && (positional || arg[0] != '-') && start.empty()) start = arg;
    else {
      std::cerr << "Unexpected browse argument: " << arg << '\n';
      return 2;
    }
  }
  if (trust) {
    if (edgehtml::parse_url(edgehtml::normalize_browser_address(start)).scheme != "file") {
      std::cerr << "--trusted-script requires an existing trusted local HTML file.\n";
      return 2;
    }
    options.trusted_script_file = edgehtml::normalize_browser_address(start);
  }
  if (experimental_scripts) {
    options.experimental_script_origin = edgehtml::http_origin_key(edgehtml::normalize_browser_address(start));
    if (trust || options.experimental_script_origin.empty()) {
      std::cerr << "--experimental-remote-js requires an HTTP(S) start URL, not --trusted-script.\n";
      return 2;
    }
  }
#ifdef EDGEHTML_HAVE_DESKTOP
  return run_desktop(start, std::move(options));
#else
  std::cerr << "Desktop support was not built (enable EDGEHTML_WITH_DESKTOP).\n";
  return 1;
#endif
}
