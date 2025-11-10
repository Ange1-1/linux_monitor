#pragma once

#include <string>
#include <unordered_map>
#include <chrono>  // 修改: 使用标准库替代 Boost
#include "monitor/monitor_structs.h"
#include "monitor/monitor_inter.h"
#include "monitor_info.grpc.pb.h"
#include "monitor_info.pb.h"

namespace monitor {
class CpuSoftIrqMonitor : public MonitorInter {


 public:
  CpuSoftIrqMonitor() {}
  void UpdateOnce(monitor::proto::MonitorInfo* monitor_info);
  void Stop() override {}

 private:
  std::unordered_map<std::string, struct softirq_stat> cpu_softirqs_;
};

}  // namespace monitor