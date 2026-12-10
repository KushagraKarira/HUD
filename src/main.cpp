#include <gtk/gtk.h>
#include <curl/curl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <iomanip>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "sys_telemetry.hpp"

namespace {

struct AppState;
using DirectivePair = std::pair<AppState*, size_t>;
using ThemePair = std::pair<AppState*, std::string>;

struct AppState {
  GtkWidget* window = nullptr;
  GtkWidget* root_box = nullptr;

  // Topbar
  GtkWidget* op_label = nullptr;
  GtkWidget* node_label = nullptr;
  GtkWidget* uptime_label = nullptr;
  GtkWidget* pwr_label = nullptr;
  GtkWidget* clock_label = nullptr;
  bool use_24h = true;

  // Left Column: Core + Monitors + Net/Processes
  GtkWidget* emblem_area = nullptr;
  GtkWidget* cpu_val = nullptr;
  GtkWidget* cpu_bar = nullptr;
  GtkWidget* mem_val = nullptr;
  GtkWidget* mem_bar = nullptr;
  GtkWidget* disk_val = nullptr;
  GtkWidget* disk_bar = nullptr;
  GtkWidget* temp_val = nullptr;
  GtkWidget* load_val = nullptr;

  GtkWidget* net_if_val = nullptr;
  GtkWidget* net_rx_val = nullptr;
  GtkWidget* net_tx_val = nullptr;
  GtkWidget* net_sock_val = nullptr;
  GtkWidget* spark_area = nullptr;
  GtkWidget* proc_list_box = nullptr;

  // Center Column: Omni + Directives + Real Shell + Log
  GtkWidget* omni_entry = nullptr;
  GtkWidget* directive_entry = nullptr;
  GtkWidget* directive_list = nullptr;
  GtkWidget* shell_view = nullptr;
  GtkWidget* shell_entry = nullptr;
  GtkWidget* event_log_view = nullptr;

  // Right Column: Chrono + Scratchpad + Live Intel Feed (libcurl)
  GtkWidget* timer_label = nullptr;
  GtkWidget* timer_btn = nullptr;
  int timer_total_sec = 25 * 60;
  int timer_rem_sec = 25 * 60;
  bool timer_running = false;

  GtkWidget* scratch_view = nullptr;
  GtkWidget* note_stats_label = nullptr;
  int active_note_slot = 0;
  std::string notes[3];

  GtkWidget* weather_label = nullptr;
  GtkWidget* feed_list_box = nullptr;

  seele::TelemetryCollector collector;
  std::deque<double> cpu_history;
  std::string current_theme = "theme-red";
  std::vector<std::pair<std::string, bool>> directives;
};

static size_t curl_write_cb(void* contents, size_t size, size_t nmemb, void* userp) {
  auto* s = static_cast<std::string*>(userp);
  s->append(static_cast<char*>(contents), size * nmemb);
  return size * nmemb;
}

static std::string http_get(const std::string& url) {
  CURL* curl = curl_easy_init();
  if (!curl) return {};
  std::string buf;
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buf);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  CURLcode res = curl_easy_perform(curl);
  curl_easy_cleanup(curl);
  return res == CURLE_OK ? buf : std::string{};
}

static void append_log(GtkWidget* textview, const std::string& msg) {
  if (!textview) return;
  GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(textview));
  GtkTextIter end;
  gtk_text_buffer_get_end_iter(buf, &end);
  std::time_t now = std::time(nullptr);
  std::tm* tm_now = std::localtime(&now);
  char ts[16];
  std::strftime(ts, sizeof(ts), "%H:%M:%S", tm_now);
  std::string line = "[" + std::string(ts) + "] " + msg + "\n";
  gtk_text_buffer_insert(buf, &end, line.c_str(), -1);
  GtkTextMark* mark = gtk_text_buffer_get_insert(buf);
  gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(textview), mark);
}

static void draw_seele_emblem(GtkDrawingArea*, cairo_t* cr, int width, int height, gpointer data) {
  auto* st = static_cast<AppState*>(data);
  cairo_set_source_rgb(cr, 0.02, 0.0, 0.01);
  cairo_paint(cr);

  double r = 1.0, g = 0.12, b = 0.18;
  if (st->current_theme == "theme-amb") { r = 1.0; g = 0.69; b = 0.0; }
  else if (st->current_theme == "theme-cya") { r = 0.0; g = 0.90; b = 1.0; }
  else if (st->current_theme == "theme-emr") { r = 0.06; g = 1.0; b = 0.53; }

  double s = std::min(width, height) * 0.86;
  double ox = (width - s) * 0.5;
  double oy = (height - s) * 0.5;
  cairo_translate(cr, ox, oy);
  cairo_scale(cr, s / 100.0, s / 100.0);

  cairo_set_source_rgb(cr, r, g, b);
  cairo_set_line_width(cr, 2.2);

  // Inverted SEELE triangle + center divider
  cairo_move_to(cr, 6, 8);
  cairo_line_to(cr, 94, 8);
  cairo_line_to(cr, 50, 92);
  cairo_close_path(cr);
  cairo_stroke(cr);

  cairo_move_to(cr, 50, 8);
  cairo_line_to(cr, 50, 92);
  cairo_stroke(cr);

  // 7 symbolic eyes (3 left, 4 right)
  auto draw_eye = [&](double cx, double cy) {
    cairo_save(cr);
    cairo_move_to(cr, cx - 15, cy);
    cairo_curve_to(cr, cx - 6, cy - 8, cx + 6, cy - 8, cx + 15, cy);
    cairo_curve_to(cr, cx + 6, cy + 8, cx - 6, cy + 8, cx - 15, cy);
    cairo_set_source_rgb(cr, 0.02, 0.0, 0.01);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_stroke(cr);
    cairo_arc(cr, cx, cy, 4.0, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_restore(cr);
  };

  draw_eye(26, 22);
  draw_eye(26, 42);
  draw_eye(26, 62);
  draw_eye(74, 22);
  draw_eye(74, 42);
  draw_eye(74, 62);
  draw_eye(74, 82);
}

static void draw_sparkline(GtkDrawingArea*, cairo_t* cr, int width, int height, gpointer data) {
  auto* st = static_cast<AppState*>(data);
  cairo_set_source_rgb(cr, 0.02, 0.0, 0.01);
  cairo_paint(cr);

  // Grid line
  cairo_set_source_rgba(cr, 1.0, 0.2, 0.2, 0.15);
  cairo_set_line_width(cr, 1.0);
  cairo_move_to(cr, 0, height * 0.5);
  cairo_line_to(cr, width, height * 0.5);
  cairo_stroke(cr);

  if (st->cpu_history.size() < 2) return;
  cairo_set_source_rgb(cr, 1.0, 0.15, 0.2);
  cairo_set_line_width(cr, 1.6);
  size_t n = st->cpu_history.size();
  for (size_t i = 0; i < n; ++i) {
    double x = (static_cast<double>(i) / (n - 1)) * width;
    double y = height - (std::clamp(st->cpu_history[i], 0.0, 100.0) / 100.0) * (height - 4) - 2;
    if (i == 0) cairo_move_to(cr, x, y);
    else cairo_line_to(cr, x, y);
  }
  cairo_stroke(cr);
}

static std::string config_path() {
  const char* cfg = g_get_user_config_dir();
  std::string dir = std::string(cfg) + "/seele-hud";
  g_mkdir_with_parents(dir.c_str(), 0700);
  return dir + "/state.ini";
}

static void save_state(AppState* st) {
  GKeyFile* kf = g_key_file_new();
  g_key_file_set_string(kf, "ui", "theme", st->current_theme.c_str());
  for (int i = 0; i < 3; ++i) {
    std::string key = "note_" + std::to_string(i);
    g_key_file_set_string(kf, "notes", key.c_str(), st->notes[i].c_str());
  }
  g_key_file_set_integer(kf, "directives", "count", static_cast<int>(st->directives.size()));
  for (size_t i = 0; i < st->directives.size(); ++i) {
    std::string tk = "t_" + std::to_string(i);
    std::string dk = "d_" + std::to_string(i);
    g_key_file_set_string(kf, "directives", tk.c_str(), st->directives[i].first.c_str());
    g_key_file_set_boolean(kf, "directives", dk.c_str(), st->directives[i].second);
  }
  g_key_file_save_to_file(kf, config_path().c_str(), nullptr);
  g_key_file_free(kf);
}

static void load_state(AppState* st) {
  GKeyFile* kf = g_key_file_new();
  if (g_key_file_load_from_file(kf, config_path().c_str(), G_KEY_FILE_NONE, nullptr)) {
    if (char* th = g_key_file_get_string(kf, "ui", "theme", nullptr)) {
      st->current_theme = th;
      g_free(th);
    }
    for (int i = 0; i < 3; ++i) {
      std::string key = "note_" + std::to_string(i);
      if (char* n = g_key_file_get_string(kf, "notes", key.c_str(), nullptr)) {
        st->notes[i] = n;
        g_free(n);
      }
    }
    int cnt = g_key_file_get_integer(kf, "directives", "count", nullptr);
    for (int i = 0; i < cnt; ++i) {
      std::string tk = "t_" + std::to_string(i);
      char* txt = g_key_file_get_string(kf, "directives", tk.c_str(), nullptr);
      gboolean done = g_key_file_get_boolean(kf, "directives", ("d_" + std::to_string(i)).c_str(), nullptr);
      if (txt) {
        st->directives.emplace_back(txt, done != FALSE);
        g_free(txt);
      }
    }
  }
  g_key_file_free(kf);
  if (st->directives.empty()) {
    st->directives = {
      {"Audit systemd units & listening sockets", false},
      {"Verify disk space & thermal headroom", false},
      {"Review top RSS memory processes", false},
      {"Run 25-minute deep focus sprint", false}
    };
  }
  if (st->notes[0].empty()) {
    st->notes[0] = "// LOCAL VAULT [N1]\n> F11: Fullscreen | /: Search\n> State saved in ~/.config/seele-hud/";
  }
}

static void rebuild_directives(AppState* st) {
  while (GtkWidget* child = gtk_widget_get_first_child(st->directive_list)) {
    gtk_box_remove(GTK_BOX(st->directive_list), child);
  }
  for (size_t i = 0; i < st->directives.size(); ++i) {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget* chk = gtk_check_button_new_with_label(st->directives[i].first.c_str());
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk), st->directives[i].second);
    gtk_widget_set_hexpand(chk, TRUE);
    g_signal_connect(chk, "toggled", G_CALLBACK(+[](GtkCheckButton* b, gpointer ud) {
      auto* pair = static_cast<DirectivePair*>(ud);
      pair->first->directives[pair->second].second = gtk_check_button_get_active(b);
      save_state(pair->first);
    }), new DirectivePair(st, i));

    GtkWidget* del = gtk_button_new_with_label("X");
    gtk_widget_add_css_class(del, "hud-btn");
    g_signal_connect(del, "clicked", G_CALLBACK(+[](GtkButton*, gpointer ud) {
      auto* pair = static_cast<DirectivePair*>(ud);
      auto* s = pair->first;
      if (pair->second < s->directives.size()) {
        s->directives.erase(s->directives.begin() + static_cast<long>(pair->second));
        save_state(s);
        rebuild_directives(s);
      }
    }), new DirectivePair(st, i));

    gtk_box_append(GTK_BOX(row), chk);
    gtk_box_append(GTK_BOX(row), del);
    gtk_box_append(GTK_BOX(st->directive_list), row);
  }
}

static gboolean on_telemetry_tick(gpointer user_data) {
  auto* st = static_cast<AppState*>(user_data);
  auto snap = st->collector.sample();

  std::ostringstream oss;
  oss << std::fixed << std::setprecision(1);

  oss.str(""); oss << snap.cpu_percent << "% (" << snap.cpu_cores << "C)";
  gtk_label_set_text(GTK_LABEL(st->cpu_val), oss.str().c_str());
  gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(st->cpu_bar), snap.cpu_percent / 100.0);

  oss.str(""); oss << snap.mem_used_gb << "/" << snap.mem_total_gb << " GB (" << snap.mem_percent << "%)";
  gtk_label_set_text(GTK_LABEL(st->mem_val), oss.str().c_str());
  gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(st->mem_bar), snap.mem_percent / 100.0);

  oss.str(""); oss << snap.disk_used_gb << "/" << snap.disk_total_gb << " GB (" << snap.disk_percent << "%)";
  gtk_label_set_text(GTK_LABEL(st->disk_val), oss.str().c_str());
  gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(st->disk_bar), snap.disk_percent / 100.0);

  oss.str("");
  if (snap.temp_celsius > 0.1) oss << snap.temp_celsius << "°C";
  else oss << "N/A";
  gtk_label_set_text(GTK_LABEL(st->temp_val), oss.str().c_str());
  gtk_label_set_text(GTK_LABEL(st->load_val), ("LOAD: " + snap.load_avg).c_str());

  gtk_label_set_text(GTK_LABEL(st->node_label), ("NODE: " + snap.hostname + " // " + snap.kernel).c_str());
  gtk_label_set_text(GTK_LABEL(st->uptime_label), ("UP: " + snap.uptime_str).c_str());
  gtk_label_set_text(GTK_LABEL(st->pwr_label), ("PWR: " + snap.power_status + " " + std::to_string(snap.battery_percent) + "%").c_str());

  std::time_t now = std::time(nullptr);
  std::tm* lt = std::localtime(&now);
  char cbuf[64];
  std::strftime(cbuf, sizeof(cbuf), st->use_24h ? "%H:%M:%S | %a %d %b %Y" : "%I:%M:%S %p | %a %d %b", lt);
  gtk_label_set_text(GTK_LABEL(st->clock_label), cbuf);

  gtk_label_set_text(GTK_LABEL(st->net_if_val), ("IFACE: " + snap.net.iface).c_str());
  oss.str(""); oss << "RX: " << snap.net.rx_kbps << " KB/s";
  gtk_label_set_text(GTK_LABEL(st->net_rx_val), oss.str().c_str());
  oss.str(""); oss << "TX: " << snap.net.tx_kbps << " KB/s";
  gtk_label_set_text(GTK_LABEL(st->net_tx_val), oss.str().c_str());
  gtk_label_set_text(GTK_LABEL(st->net_sock_val),
    ("TCP EST:" + std::to_string(snap.net.tcp_established) + " LST:" + std::to_string(snap.net.tcp_listening)).c_str());

  st->cpu_history.push_back(snap.cpu_percent);
  if (st->cpu_history.size() > 48) st->cpu_history.pop_front();
  gtk_widget_queue_draw(st->spark_area);

  // Update top processes
  while (GtkWidget* child = gtk_widget_get_first_child(st->proc_list_box)) {
    gtk_box_remove(GTK_BOX(st->proc_list_box), child);
  }
  for (const auto& p : snap.top_processes) {
    char pbuf[128];
    std::snprintf(pbuf, sizeof(pbuf), "%6d  %-18.18s  %6.1f MB", p.pid, p.name.c_str(), p.rss_mb);
    GtkWidget* lbl = gtk_label_new(pbuf);
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    gtk_box_append(GTK_BOX(st->proc_list_box), lbl);
  }

  // Timer tick
  if (st->timer_running && st->timer_rem_sec > 0) {
    st->timer_rem_sec--;
    if (st->timer_rem_sec == 0) {
      st->timer_running = false;
      gtk_button_set_label(GTK_BUTTON(st->timer_btn), "START");
      append_log(st->event_log_view, "FOCUS SPRINT COMPLETE");
      g_spawn_command_line_async("notify-send 'SEELE HUD' 'Focus sprint complete!'", nullptr);
    }
  }
  char tbuf[16];
  std::snprintf(tbuf, sizeof(tbuf), "%02d:%02d", st->timer_rem_sec / 60, st->timer_rem_sec % 60);
  gtk_label_set_text(GTK_LABEL(st->timer_label), tbuf);

  return G_SOURCE_CONTINUE;
}

static void fetch_live_apis_async(AppState* st) {
  std::thread([st]() {
    std::string meteo = http_get("https://api.open-meteo.com/v1/forecast?latitude=35.6762&longitude=139.6503&current=temperature_2m,wind_speed_10m");
    std::string hn = http_get("https://hacker-news.firebaseio.com/v0/topstories.json");
    struct ApiPayload {
      AppState* st;
      std::string weather_summary;
      std::vector<std::string> stories;
    };
    auto* payload = new ApiPayload{st, "ATMOS: ONLINE (CACHED)", {}};
    if (!meteo.empty()) {
      auto pos = meteo.find("\"temperature_2m\":");
      if (pos != std::string::npos) {
        std::string sub = meteo.substr(pos + 17, 6);
        payload->weather_summary = "ATMOS: " + sub.substr(0, sub.find_first_of(",}")) + "°C (OPEN-METEO)";
      }
    }
    if (!hn.empty()) {
      // Parse first 8 story IDs and fetch titles
      std::string clean;
      for (char c : hn) if (std::isdigit(c) || c == ',') clean += c;
      std::istringstream iss(clean);
      std::string tok;
      int count = 0;
      while (std::getline(iss, tok, ',') && count < 8) {
        if (tok.empty()) continue;
        std::string item = http_get("https://hacker-news.firebaseio.com/v0/item/" + tok + ".json");
        auto tpos = item.find("\"title\":\"");
        if (tpos != std::string::npos) {
          tpos += 9;
          auto tend = item.find('"', tpos);
          if (tend != std::string::npos) {
            payload->stories.push_back(std::to_string(++count) + ". " + item.substr(tpos, tend - tpos));
          }
        }
      }
    }
    if (payload->stories.empty()) {
      payload->stories = {
        "1. Native GTK4 + C++20 /proc telemetry active",
        "2. Offline fallback: connect network for live HN feed",
        "3. Real shell execution enabled in TTY0"
      };
    }

    g_idle_add(+[](gpointer data) -> gboolean {
      auto* p = static_cast<ApiPayload*>(data);
      gtk_label_set_text(GTK_LABEL(p->st->weather_label), p->weather_summary.c_str());
      while (GtkWidget* child = gtk_widget_get_first_child(p->st->feed_list_box)) {
        gtk_box_remove(GTK_BOX(p->st->feed_list_box), child);
      }
      for (const auto& s : p->stories) {
        GtkWidget* lbl = gtk_label_new(s.c_str());
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
        gtk_box_append(GTK_BOX(p->st->feed_list_box), lbl);
      }
      append_log(p->st->event_log_view, "LIVE API SYNC COMPLETE");
      delete p;
      return G_SOURCE_REMOVE;
    }, payload);
  }).detach();
}

static GtkWidget* make_panel(const char* title, GtkWidget** out_body, bool expand_v) {
  GtkWidget* frame = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_add_css_class(frame, "hud-panel");
  gtk_widget_set_vexpand(frame, expand_v);

  GtkWidget* hdr = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(hdr), 0.0f);
  gtk_widget_add_css_class(hdr, "hud-header");
  gtk_box_append(GTK_BOX(frame), hdr);

  GtkWidget* body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_widget_set_margin_start(body, 6);
  gtk_widget_set_margin_end(body, 6);
  gtk_widget_set_margin_top(body, 4);
  gtk_widget_set_margin_bottom(body, 4);
  gtk_widget_set_vexpand(body, expand_v);
  gtk_box_append(GTK_BOX(frame), body);
  *out_body = body;
  return frame;
}

static void apply_theme(AppState* st, const std::string& cls) {
  gtk_widget_remove_css_class(st->root_box, st->current_theme.c_str());
  st->current_theme = cls;
  gtk_widget_add_css_class(st->root_box, st->current_theme.c_str());
  gtk_widget_queue_draw(st->emblem_area);
  save_state(st);
}

static void on_activate(GtkApplication* app, gpointer user_data) {
  auto* st = static_cast<AppState*>(user_data);
  load_state(st);

  // Load CSS
  GtkCssProvider* css = gtk_css_provider_new();
  std::string css_path = std::string(SEELE_ASSET_DIR) + "/seele.css";
  if (g_file_test(css_path.c_str(), G_FILE_TEST_EXISTS)) {
    gtk_css_provider_load_from_path(css, css_path.c_str());
  } else {
    gtk_css_provider_load_from_path(css, "assets/seele.css");
  }
  gtk_style_context_add_provider_for_display(
    gdk_display_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

  st->window = gtk_application_window_new(app);
  gtk_window_set_title(GTK_WINDOW(st->window), "SEELE // COMMAND HUD (GTK4)");
  gtk_window_set_default_size(GTK_WINDOW(st->window), 1440, 900);
  gtk_widget_add_css_class(st->window, "seele-window");

  st->root_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_widget_add_css_class(st->root_box, st->current_theme.c_str());
  gtk_window_set_child(GTK_WINDOW(st->window), st->root_box);

  // TOPBAR
  GtkWidget* topbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_add_css_class(topbar, "hud-topbar");
  st->op_label = gtk_label_new("SEELE // NATIVE HUD");
  gtk_widget_add_css_class(st->op_label, "text-accent");
  st->node_label = gtk_label_new("NODE: LOCALHOST");
  gtk_widget_add_css_class(st->node_label, "hud-badge");
  st->uptime_label = gtk_label_new("UP: 00:00:00");
  gtk_widget_add_css_class(st->uptime_label, "hud-badge");
  st->pwr_label = gtk_label_new("PWR: AC 100%");
  gtk_widget_add_css_class(st->pwr_label, "hud-badge");
  st->clock_label = gtk_label_new("--:--:--");
  gtk_widget_add_css_class(st->clock_label, "hud-badge");
  gtk_widget_set_hexpand(st->clock_label, TRUE);
  gtk_label_set_xalign(GTK_LABEL(st->clock_label), 1.0f);

  gtk_box_append(GTK_BOX(topbar), st->op_label);
  gtk_box_append(GTK_BOX(topbar), st->node_label);
  gtk_box_append(GTK_BOX(topbar), st->uptime_label);
  gtk_box_append(GTK_BOX(topbar), st->pwr_label);
  gtk_box_append(GTK_BOX(topbar), st->clock_label);

  auto add_theme_btn = [&](const char* lbl, const char* cls) {
    GtkWidget* b = gtk_button_new_with_label(lbl);
    gtk_widget_add_css_class(b, "hud-btn");
    g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkButton*, gpointer ud) {
      auto* pair = static_cast<ThemePair*>(ud);
      apply_theme(pair->first, pair->second);
    }), new ThemePair(st, cls));
    gtk_box_append(GTK_BOX(topbar), b);
  };
  add_theme_btn("RED", "theme-red");
  add_theme_btn("AMB", "theme-amb");
  add_theme_btn("CYA", "theme-cya");
  add_theme_btn("EMR", "theme-emr");
  gtk_box_append(GTK_BOX(st->root_box), topbar);

  // MAIN 3-COLUMN GRID
  GtkWidget* cols = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_vexpand(cols, TRUE);
  gtk_widget_set_margin_start(cols, 6);
  gtk_widget_set_margin_end(cols, 6);
  gtk_widget_set_margin_bottom(cols, 6);
  gtk_box_append(GTK_BOX(st->root_box), cols);

  // LEFT COLUMN
  GtkWidget* col_left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_size_request(col_left, 320, -1);
  gtk_box_append(GTK_BOX(cols), col_left);

  GtkWidget* core_body = nullptr;
  gtk_box_append(GTK_BOX(col_left), make_panel("SYS // HARDWARE CORE", &core_body, FALSE));
  GtkWidget* core_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  st->emblem_area = gtk_drawing_area_new();
  gtk_widget_set_size_request(st->emblem_area, 72, 72);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(st->emblem_area), draw_seele_emblem, st, nullptr);
  gtk_box_append(GTK_BOX(core_row), st->emblem_area);

  GtkWidget* bars = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_hexpand(bars, TRUE);
  st->cpu_val = gtk_label_new("CPU: --%"); gtk_label_set_xalign(GTK_LABEL(st->cpu_val), 0.0f);
  st->cpu_bar = gtk_progress_bar_new(); gtk_widget_add_css_class(st->cpu_bar, "hud-bar");
  st->mem_val = gtk_label_new("MEM: --"); gtk_label_set_xalign(GTK_LABEL(st->mem_val), 0.0f);
  st->mem_bar = gtk_progress_bar_new(); gtk_widget_add_css_class(st->mem_bar, "hud-bar");
  st->disk_val = gtk_label_new("DISK: --"); gtk_label_set_xalign(GTK_LABEL(st->disk_val), 0.0f);
  st->disk_bar = gtk_progress_bar_new(); gtk_widget_add_css_class(st->disk_bar, "hud-bar");
  gtk_box_append(GTK_BOX(bars), st->cpu_val); gtk_box_append(GTK_BOX(bars), st->cpu_bar);
  gtk_box_append(GTK_BOX(bars), st->mem_val); gtk_box_append(GTK_BOX(bars), st->mem_bar);
  gtk_box_append(GTK_BOX(bars), st->disk_val); gtk_box_append(GTK_BOX(bars), st->disk_bar);
  gtk_box_append(GTK_BOX(core_row), bars);
  gtk_box_append(GTK_BOX(core_body), core_row);

  GtkWidget* therm_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  st->temp_val = gtk_label_new("TEMP: --°C");
  st->load_val = gtk_label_new("LOAD: --");
  gtk_box_append(GTK_BOX(therm_row), st->temp_val);
  gtk_box_append(GTK_BOX(therm_row), st->load_val);
  gtk_box_append(GTK_BOX(core_body), therm_row);

  GtkWidget* net_body = nullptr;
  gtk_box_append(GTK_BOX(col_left), make_panel("NET // LIVE INTERFACE & SOCKETS", &net_body, FALSE));
  st->net_if_val = gtk_label_new("IFACE: --"); gtk_label_set_xalign(GTK_LABEL(st->net_if_val), 0.0f);
  st->net_rx_val = gtk_label_new("RX: 0 KB/s"); gtk_label_set_xalign(GTK_LABEL(st->net_rx_val), 0.0f);
  st->net_tx_val = gtk_label_new("TX: 0 KB/s"); gtk_label_set_xalign(GTK_LABEL(st->net_tx_val), 0.0f);
  st->net_sock_val = gtk_label_new("TCP EST:0 LST:0"); gtk_label_set_xalign(GTK_LABEL(st->net_sock_val), 0.0f);
  st->spark_area = gtk_drawing_area_new();
  gtk_widget_set_size_request(st->spark_area, -1, 44);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(st->spark_area), draw_sparkline, st, nullptr);
  gtk_box_append(GTK_BOX(net_body), st->net_if_val);
  gtk_box_append(GTK_BOX(net_body), st->net_rx_val);
  gtk_box_append(GTK_BOX(net_body), st->net_tx_val);
  gtk_box_append(GTK_BOX(net_body), st->net_sock_val);
  gtk_box_append(GTK_BOX(net_body), st->spark_area);

  GtkWidget* proc_body = nullptr;
  gtk_box_append(GTK_BOX(col_left), make_panel("PROC // TOP MEMORY PROCESSES", &proc_body, TRUE));
  st->proc_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_box_append(GTK_BOX(proc_body), st->proc_list_box);

  // CENTER COLUMN
  GtkWidget* col_mid = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_hexpand(col_mid, TRUE);
  gtk_box_append(GTK_BOX(cols), col_mid);

  GtkWidget* omni_body = nullptr;
  gtk_box_append(GTK_BOX(col_mid), make_panel("OMNI // LAUNCHER & WEB SEARCH", &omni_body, FALSE));
  st->omni_entry = gtk_entry_new();
  gtk_widget_add_css_class(st->omni_entry, "hud-entry");
  gtk_entry_set_placeholder_text(GTK_ENTRY(st->omni_entry), "Enter URL, search query, or !shell_cmd...");
  g_signal_connect(st->omni_entry, "activate", G_CALLBACK(+[](GtkEntry* e, gpointer ud) {
    auto* s = static_cast<AppState*>(ud);
    std::string txt = gtk_editable_get_text(GTK_EDITABLE(e));
    if (txt.empty()) return;
    if (txt[0] == '!') {
      g_spawn_command_line_async(txt.substr(1).c_str(), nullptr);
      append_log(s->event_log_view, "SPAWNED: " + txt.substr(1));
    } else {
      std::string url = (txt.rfind("http", 0) == 0) ? txt : ("https://www.google.com/search?q=" + txt);
      std::string cmd = "xdg-open '" + url + "'";
      g_spawn_command_line_async(cmd.c_str(), nullptr);
      append_log(s->event_log_view, "OPENED: " + url);
    }
    gtk_editable_set_text(GTK_EDITABLE(e), "");
  }), st);
  gtk_box_append(GTK_BOX(omni_body), st->omni_entry);

  GtkWidget* split_mid = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_vexpand(split_mid, TRUE);
  gtk_box_append(GTK_BOX(col_mid), split_mid);

  // Directives
  GtkWidget* dir_body = nullptr;
  GtkWidget* dir_panel = make_panel("DIRECTIVES // PERSISTENT QUEUE", &dir_body, TRUE);
  gtk_widget_set_hexpand(dir_panel, TRUE);
  st->directive_entry = gtk_entry_new();
  gtk_widget_add_css_class(st->directive_entry, "hud-entry");
  gtk_entry_set_placeholder_text(GTK_ENTRY(st->directive_entry), "Add directive & press Enter...");
  g_signal_connect(st->directive_entry, "activate", G_CALLBACK(+[](GtkEntry* e, gpointer ud) {
    auto* s = static_cast<AppState*>(ud);
    std::string txt = gtk_editable_get_text(GTK_EDITABLE(e));
    if (txt.empty()) return;
    s->directives.insert(s->directives.begin(), {txt, false});
    save_state(s);
    rebuild_directives(s);
    gtk_editable_set_text(GTK_EDITABLE(e), "");
  }), st);
  gtk_box_append(GTK_BOX(dir_body), st->directive_entry);
  GtkWidget* dir_scroll = gtk_scrolled_window_new();
  gtk_widget_set_vexpand(dir_scroll, TRUE);
  st->directive_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(dir_scroll), st->directive_list);
  gtk_box_append(GTK_BOX(dir_body), dir_scroll);
  rebuild_directives(st);
  gtk_box_append(GTK_BOX(split_mid), dir_panel);

  // Real Native Shell
  GtkWidget* sh_body = nullptr;
  GtkWidget* sh_panel = make_panel("SEELE SHELL // NATIVE SH", &sh_body, TRUE);
  gtk_widget_set_hexpand(sh_panel, TRUE);
  GtkWidget* sh_scroll = gtk_scrolled_window_new();
  gtk_widget_set_vexpand(sh_scroll, TRUE);
  st->shell_view = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(st->shell_view), FALSE);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(st->shell_view), GTK_WRAP_WORD_CHAR);
  gtk_widget_add_css_class(st->shell_view, "hud-textview");
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sh_scroll), st->shell_view);
  gtk_box_append(GTK_BOX(sh_body), sh_scroll);

  st->shell_entry = gtk_entry_new();
  gtk_widget_add_css_class(st->shell_entry, "hud-entry");
  gtk_entry_set_placeholder_text(GTK_ENTRY(st->shell_entry), "$ run any Linux command (e.g. uname -a, ss -tuln)...");
  g_signal_connect(st->shell_entry, "activate", G_CALLBACK(+[](GtkEntry* e, gpointer ud) {
    auto* s = static_cast<AppState*>(ud);
    std::string cmd = gtk_editable_get_text(GTK_EDITABLE(e));
    if (cmd.empty()) return;
    gtk_editable_set_text(GTK_EDITABLE(e), "");
    GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->shell_view));
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buf, &end);
    gtk_text_buffer_insert(buf, &end, ("$ " + cmd + "\n").c_str(), -1);
    std::thread([s, cmd]() {
      std::string out = seele::TelemetryCollector::run_shell_capture(cmd);
      struct ShellRes { AppState* st; std::string out; };
      g_idle_add(+[](gpointer d) -> gboolean {
        auto* r = static_cast<ShellRes*>(d);
        GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(r->st->shell_view));
        GtkTextIter it;
        gtk_text_buffer_get_end_iter(b, &it);
        gtk_text_buffer_insert(b, &it, (r->out + "\n").c_str(), -1);
        delete r;
        return G_SOURCE_REMOVE;
      }, new ShellRes{s, out});
    }).detach();
  }), st);
  gtk_box_append(GTK_BOX(sh_body), st->shell_entry);
  gtk_box_append(GTK_BOX(split_mid), sh_panel);

  // Event Log
  GtkWidget* log_body = nullptr;
  gtk_box_append(GTK_BOX(col_mid), make_panel("KERNEL // EVENT STREAM", &log_body, FALSE));
  GtkWidget* log_scroll = gtk_scrolled_window_new();
  gtk_widget_set_size_request(log_scroll, -1, 64);
  st->event_log_view = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(st->event_log_view), FALSE);
  gtk_widget_add_css_class(st->event_log_view, "hud-textview");
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(log_scroll), st->event_log_view);
  gtk_box_append(GTK_BOX(log_body), log_scroll);

  // RIGHT COLUMN
  GtkWidget* col_right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_size_request(col_right, 320, -1);
  gtk_box_append(GTK_BOX(cols), col_right);

  GtkWidget* chr_body = nullptr;
  gtk_box_append(GTK_BOX(col_right), make_panel("CHRONO // FOCUS TIMER", &chr_body, FALSE));
  GtkWidget* chr_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  st->timer_label = gtk_label_new("25:00");
  gtk_widget_add_css_class(st->timer_label, "text-accent");
  st->timer_btn = gtk_button_new_with_label("START");
  gtk_widget_add_css_class(st->timer_btn, "hud-btn");
  GtkWidget* rst_btn = gtk_button_new_with_label("RESET");
  gtk_widget_add_css_class(rst_btn, "hud-btn");
  g_signal_connect(st->timer_btn, "clicked", G_CALLBACK(+[](GtkButton* b, gpointer ud) {
    auto* s = static_cast<AppState*>(ud);
    s->timer_running = !s->timer_running;
    gtk_button_set_label(b, s->timer_running ? "PAUSE" : "START");
  }), st);
  g_signal_connect(rst_btn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer ud) {
    auto* s = static_cast<AppState*>(ud);
    s->timer_running = false;
    s->timer_rem_sec = s->timer_total_sec;
    gtk_button_set_label(GTK_BUTTON(s->timer_btn), "START");
  }), st);
  gtk_box_append(GTK_BOX(chr_row), st->timer_label);
  gtk_box_append(GTK_BOX(chr_row), st->timer_btn);
  gtk_box_append(GTK_BOX(chr_row), rst_btn);
  gtk_box_append(GTK_BOX(chr_body), chr_row);

  GtkWidget* scr_body = nullptr;
  gtk_box_append(GTK_BOX(col_right), make_panel("SCRATCHPAD // LOCAL VAULT", &scr_body, FALSE));
  GtkWidget* scr_scroll = gtk_scrolled_window_new();
  gtk_widget_set_size_request(scr_scroll, -1, 80);
  st->scratch_view = gtk_text_view_new();
  gtk_widget_add_css_class(st->scratch_view, "hud-textview");
  GtkTextBuffer* sbuf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(st->scratch_view));
  gtk_text_buffer_set_text(sbuf, st->notes[0].c_str(), -1);
  g_signal_connect(sbuf, "changed", G_CALLBACK(+[](GtkTextBuffer* b, gpointer ud) {
    auto* s = static_cast<AppState*>(ud);
    GtkTextIter a;
    GtkTextIter z;
    gtk_text_buffer_get_bounds(b, &a, &z);
    char* t = gtk_text_buffer_get_text(b, &a, &z, FALSE);
    s->notes[s->active_note_slot] = t;
    g_free(t);
    save_state(s);
  }), st);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scr_scroll), st->scratch_view);
  gtk_box_append(GTK_BOX(scr_body), scr_scroll);

  GtkWidget* feed_body = nullptr;
  gtk_box_append(GTK_BOX(col_right), make_panel("INTEL // ATMOS & LIVE FEED", &feed_body, TRUE));
  st->weather_label = gtk_label_new("ATMOS: SYNCING...");
  gtk_label_set_xalign(GTK_LABEL(st->weather_label), 0.0f);
  gtk_box_append(GTK_BOX(feed_body), st->weather_label);
  st->feed_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
  gtk_box_append(GTK_BOX(feed_body), st->feed_list_box);

  // Keyboard shortcuts (F11 fullscreen, / omni)
  GtkEventController* key_ctrl = gtk_event_controller_key_new();
  g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType, gpointer ud) -> gboolean {
    auto* s = static_cast<AppState*>(ud);
    if (keyval == GDK_KEY_F11) {
      if (gtk_window_is_fullscreen(GTK_WINDOW(s->window))) gtk_window_unfullscreen(GTK_WINDOW(s->window));
      else gtk_window_fullscreen(GTK_WINDOW(s->window));
      return TRUE;
    }
    if (keyval == GDK_KEY_slash && !gtk_widget_has_focus(s->omni_entry) && !gtk_widget_has_focus(s->shell_entry)) {
      gtk_widget_grab_focus(s->omni_entry);
      return TRUE;
    }
    return FALSE;
  }), st);
  gtk_widget_add_controller(st->window, key_ctrl);

  append_log(st->event_log_view, "SEELE GTK4 // NATIVE TELEMETRY ONLINE");
  on_telemetry_tick(st);
  g_timeout_add_seconds(1, on_telemetry_tick, st);
  fetch_live_apis_async(st);

  gtk_window_present(GTK_WINDOW(st->window));
}

} // namespace

int main(int argc, char** argv) {
  curl_global_init(CURL_GLOBAL_DEFAULT);
  AppState state;
  GtkApplication* app = gtk_application_new("org.seele.hud", G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app, "activate", G_CALLBACK(on_activate), &state);
  int status = g_application_run(G_APPLICATION(app), argc, argv);
  g_object_unref(app);
  curl_global_cleanup();
  return status;
}
