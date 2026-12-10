#include "sys_telemetry.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace seele {

namespace {
double monotonic_now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}
} // namespace

TelemetryCollector::TelemetryCollector() {
  prev_cpus_ = read_proc_stat();
  prev_sample_ts_ = monotonic_now();
}

std::vector<TelemetryCollector::CpuTimes> TelemetryCollector::read_proc_stat() {
  std::vector<CpuTimes> out;
  std::ifstream f("/proc/stat");
  std::string line;
  while (std::getline(f, line)) {
    if (line.rfind("cpu", 0) != 0) break;
    std::istringstream iss(line);
    std::string tag;
    CpuTimes t;
    iss >> tag >> t.user >> t.nice >> t.system >> t.idle >> t.iowait >> t.irq >> t.softirq >> t.steal;
    out.push_back(t);
  }
  return out;
}

void TelemetryCollector::read_meminfo(SystemSnapshot& out) {
  std::ifstream f("/proc/meminfo");
  std::string key;
  uint64_t val_kb = 0;
  std::string unit;
  uint64_t mem_total = 0, mem_avail = 0, swap_total = 0, swap_free = 0;
  while (f >> key >> val_kb) {
    std::getline(f, unit);
    if (key == "MemTotal:") mem_total = val_kb;
    else if (key == "MemAvailable:") mem_avail = val_kb;
    else if (key == "SwapTotal:") swap_total = val_kb;
    else if (key == "SwapFree:") swap_free = val_kb;
  }
  if (mem_total > 0) {
    uint64_t used = mem_total > mem_avail ? (mem_total - mem_avail) : 0;
    out.mem_total_gb = mem_total / (1024.0 * 1024.0);
    out.mem_used_gb = used / (1024.0 * 1024.0);
    out.mem_percent = (100.0 * used) / mem_total;
  }
  if (swap_total > 0) {
    uint64_t sused = swap_total > swap_free ? (swap_total - swap_free) : 0;
    out.swap_total_gb = swap_total / (1024.0 * 1024.0);
    out.swap_used_gb = sused / (1024.0 * 1024.0);
  }
}

void TelemetryCollector::read_uptime_and_load(SystemSnapshot& out) {
  std::ifstream uf("/proc/uptime");
  double up_sec = 0.0;
  if (uf >> up_sec) {
    int total = static_cast<int>(up_sec);
    int h = total / 3600;
    int m = (total % 3600) / 60;
    int s = total % 60;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", h, m, s);
    out.uptime_str = buf;
  }
  std::ifstream lf("/proc/loadavg");
  std::string l1, l2, l3;
  if (lf >> l1 >> l2 >> l3) {
    out.load_avg = l1 + " " + l2 + " " + l3;
  }
}

void TelemetryCollector::read_thermal(SystemSnapshot& out) {
  double max_c = 0.0;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator("/sys/class/thermal", ec)) {
    auto name = entry.path().filename().string();
    if (name.rfind("thermal_zone", 0) != 0) continue;
    std::ifstream tf(entry.path() / "temp");
    long millic = 0;
    if (tf >> millic && millic > 0) {
      double c = millic / 1000.0;
      if (c > max_c && c < 140.0) max_c = c;
    }
  }
  out.temp_celsius = max_c;
}

void TelemetryCollector::read_power(SystemSnapshot& out) {
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator("/sys/class/power_supply", ec)) {
    auto name = entry.path().filename().string();
    if (name.rfind("BAT", 0) != 0) continue;
    std::ifstream cf(entry.path() / "capacity");
    std::ifstream sf(entry.path() / "status");
    int cap = 100;
    std::string st = "AC";
    if (cf >> cap) out.battery_percent = std::clamp(cap, 0, 100);
    if (sf >> st) out.power_status = st;
    return;
  }
  out.battery_percent = 100;
  out.power_status = "AC";
}

void TelemetryCollector::read_disk(SystemSnapshot& out) {
  struct statvfs sv {};
  if (statvfs("/", &sv) == 0 && sv.f_blocks > 0) {
    double total = static_cast<double>(sv.f_blocks) * sv.f_frsize;
    double avail = static_cast<double>(sv.f_bavail) * sv.f_frsize;
    double used = total > avail ? (total - avail) : 0.0;
    out.disk_total_gb = total / (1024.0 * 1024.0 * 1024.0);
    out.disk_used_gb = used / (1024.0 * 1024.0 * 1024.0);
    out.disk_percent = (100.0 * used) / total;
  }
}

void TelemetryCollector::read_net(SystemSnapshot& out, double dt_sec) {
  std::ifstream f("/proc/net/dev");
  std::string line;
  std::getline(f, line);
  std::getline(f, line);
  uint64_t rx_sum = 0, tx_sum = 0;
  std::string best_if = "lo";
  while (std::getline(f, line)) {
    auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string iface = line.substr(0, colon);
    iface.erase(0, iface.find_first_not_of(" \t"));
    if (iface == "lo") continue;
    std::istringstream iss(line.substr(colon + 1));
    uint64_t rx = 0, d1, d2, d3, d4, d5, d6, d7, tx = 0;
    if (iss >> rx >> d1 >> d2 >> d3 >> d4 >> d5 >> d6 >> d7 >> tx) {
      rx_sum += rx;
      tx_sum += tx;
      if (best_if == "lo") best_if = iface;
    }
  }
  out.net.iface = best_if;
  if (dt_sec > 0.05 && prev_rx_bytes_ > 0) {
    uint64_t drx = rx_sum >= prev_rx_bytes_ ? (rx_sum - prev_rx_bytes_) : 0;
    uint64_t dtx = tx_sum >= prev_tx_bytes_ ? (tx_sum - prev_tx_bytes_) : 0;
    out.net.rx_kbps = (drx / 1024.0) / dt_sec;
    out.net.tx_kbps = (dtx / 1024.0) / dt_sec;
  }
  prev_rx_bytes_ = rx_sum;
  prev_tx_bytes_ = tx_sum;

  // Count established (01) and listening (0A) IPv4 TCP sockets
  std::ifstream tf("/proc/net/tcp");
  std::getline(tf, line);
  int est = 0, lst = 0;
  while (std::getline(tf, line)) {
    std::istringstream iss(line);
    std::string sl, local_addr, rem_addr, st;
    if (iss >> sl >> local_addr >> rem_addr >> st) {
      if (st == "01") est++;
      else if (st == "0A") lst++;
    }
  }
  out.net.tcp_established = est;
  out.net.tcp_listening = lst;
}

void TelemetryCollector::read_processes(SystemSnapshot& out) {
  long page_kb = sysconf(_SC_PAGESIZE) / 1024;
  if (page_kb <= 0) page_kb = 4;
  std::vector<ProcessInfo> procs;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator("/proc", ec)) {
    auto name = entry.path().filename().string();
    if (name.empty() || !std::all_of(name.begin(), name.end(), ::isdigit)) continue;
    int pid = std::stoi(name);
    std::ifstream cf(entry.path() / "comm");
    std::ifstream sf(entry.path() / "statm");
    std::string comm;
    uint64_t size_pages = 0, rss_pages = 0;
    if (std::getline(cf, comm) && (sf >> size_pages >> rss_pages)) {
      procs.push_back({pid, comm, (rss_pages * page_kb) / 1024.0});
    }
  }
  std::sort(procs.begin(), procs.end(), [](const ProcessInfo& a, const ProcessInfo& b) {
    return a.rss_mb > b.rss_mb;
  });
  if (procs.size() > 10) procs.resize(10);
  out.top_processes = std::move(procs);
}

SystemSnapshot TelemetryCollector::sample() {
  SystemSnapshot out;
  double now = monotonic_now();
  double dt = now - prev_sample_ts_;
  prev_sample_ts_ = now;

  char host[128] = "localhost";
  gethostname(host, sizeof(host));
  out.hostname = host;

  struct utsname u {};
  if (uname(&u) == 0) {
    out.kernel = std::string(u.sysname) + " " + u.release;
  }
  out.cpu_cores = static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN));

  auto cur_cpus = read_proc_stat();
  if (!cur_cpus.empty() && cur_cpus.size() == prev_cpus_.size()) {
    auto calc_pct = [](const CpuTimes& a, const CpuTimes& b) {
      uint64_t dt_tot = b.total() - a.total();
      uint64_t dt_act = b.active() - a.active();
      return dt_tot > 0 ? std::clamp(100.0 * dt_act / dt_tot, 0.0, 100.0) : 0.0;
    };
    out.cpu_percent = calc_pct(prev_cpus_[0], cur_cpus[0]);
    for (size_t i = 1; i < cur_cpus.size(); ++i) {
      out.core_percents.push_back(calc_pct(prev_cpus_[i], cur_cpus[i]));
    }
  }
  prev_cpus_ = std::move(cur_cpus);

  read_meminfo(out);
  read_uptime_and_load(out);
  read_thermal(out);
  read_power(out);
  read_disk(out);
  read_net(out, dt);
  read_processes(out);
  return out;
}

std::string TelemetryCollector::run_shell_capture(const std::string& cmd, int max_bytes) {
  std::string full_cmd = cmd + " 2>&1";
  FILE* pipe = popen(full_cmd.c_str(), "r");
  if (!pipe) return "ERR: failed to spawn shell";
  std::string result;
  std::array<char, 512> buf{};
  while (fgets(buf.data(), static_cast<int>(buf.size()), pipe) != nullptr) {
    result += buf.data();
    if (static_cast<int>(result.size()) >= max_bytes) {
      result += "\n[truncated]";
      break;
    }
  }
  pclose(pipe);
  return result.empty() ? "(no output)" : result;
}

bool TelemetryCollector::check_systemd_unit(const std::string& unit) {
  std::string cmd = "systemctl is-active --quiet " + unit + " 2>/dev/null";
  return std::system(cmd.c_str()) == 0;
}

} // namespace seele
