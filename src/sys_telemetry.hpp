#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace seele {

struct ProcessInfo {
  int pid = 0;
  std::string name;
  double rss_mb = 0.0;
};

struct NetStats {
  std::string iface = "eth0";
  double rx_kbps = 0.0;
  double tx_kbps = 0.0;
  int tcp_established = 0;
  int tcp_listening = 0;
};

struct SystemSnapshot {
  double cpu_percent = 0.0;
  std::vector<double> core_percents;
  double mem_used_gb = 0.0;
  double mem_total_gb = 0.0;
  double mem_percent = 0.0;
  double swap_used_gb = 0.0;
  double swap_total_gb = 0.0;
  double disk_used_gb = 0.0;
  double disk_total_gb = 0.0;
  double disk_percent = 0.0;
  double temp_celsius = 0.0;
  int battery_percent = 100;
  std::string power_status = "AC";
  std::string uptime_str = "00:00:00";
  std::string load_avg = "0.00 0.00 0.00";
  std::string hostname = "localhost";
  std::string kernel = "Linux";
  int cpu_cores = 1;
  NetStats net;
  std::vector<ProcessInfo> top_processes;
};

class TelemetryCollector {
public:
  TelemetryCollector();
  SystemSnapshot sample();
  static std::string run_shell_capture(const std::string& cmd, int max_bytes = 16384);
  static bool check_systemd_unit(const std::string& unit);

private:
  struct CpuTimes {
    uint64_t user = 0, nice = 0, system = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
    uint64_t total() const { return user + nice + system + idle + iowait + irq + softirq + steal; }
    uint64_t active() const { return total() - idle - iowait; }
  };

  std::vector<CpuTimes> prev_cpus_;
  uint64_t prev_rx_bytes_ = 0;
  uint64_t prev_tx_bytes_ = 0;
  double prev_sample_ts_ = 0.0;

  std::vector<CpuTimes> read_proc_stat();
  void read_meminfo(SystemSnapshot& out);
  void read_uptime_and_load(SystemSnapshot& out);
  void read_thermal(SystemSnapshot& out);
  void read_power(SystemSnapshot& out);
  void read_disk(SystemSnapshot& out);
  void read_net(SystemSnapshot& out, double dt_sec);
  void read_processes(SystemSnapshot& out);
};

} // namespace seele
