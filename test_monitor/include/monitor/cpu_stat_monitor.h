#pragma once

#include <string>
#include <unordered_map>
#include "monitor/monitor_structs.h"
#include "monitor/monitor_inter.h"
#include "monitor_info.grpc.pb.h"
#include "monitor_info.pb.h"

namespace monitor {
class CpuStatMonitor : public MonitorInter {

 public:
  CpuStatMonitor() {}
  void UpdateOnce(monitor::proto::MonitorInfo* monitor_info);
  void Stop() override {}

 private:
  std::unordered_map<std::string, struct cpu_stat> cpu_stat_map_;
};

}  // namespace monitor
