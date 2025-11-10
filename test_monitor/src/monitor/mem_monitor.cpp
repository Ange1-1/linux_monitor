#include "monitor/mem_monitor.h"
#include "utils/read_file.h"

namespace monitor {
static constexpr float KBToMiB = 1024.0f;

void MemMonitor::UpdateOnce(monitor::proto::MonitorInfo* monitor_info) {
  ReadFile mem_file("/proc/meminfo");
  struct mem_info mem_info;
  std::vector<std::string> mem_datas;
  while (mem_file.ReadLine(&mem_datas)) {
    if (mem_datas[0] == "MemTotal:") {
      mem_info.total = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "MemFree:") {
      mem_info.free = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "MemAvailable:") {
      mem_info.avail = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Buffers:") {
      mem_info.buffers = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Cached:") {
      mem_info.cached = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "SwapCached:") {
      mem_info.swap_cached = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Active:") {
      mem_info.active = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Inactive:") {
      mem_info.in_active = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Active(anon):") {
      mem_info.active_anon = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Inactive(anon):") {
      mem_info.inactive_anon = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Active(file):") {
      mem_info.active_file = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Inactive(file):") {
      mem_info.inactive_file = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Dirty:") {
      mem_info.dirty = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Writeback:") {
      mem_info.writeback = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "AnonPages:") {
      mem_info.anon_pages = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "Mapped:") {
      mem_info.mapped = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "KReclaimable:") {
      mem_info.kReclaimable = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "SReclaimable:") {
      mem_info.sReclaimable = std::stoll(mem_datas[1]);
    } else if (mem_datas[0] == "SUnreclaim:") {
      mem_info.sUnreclaim = std::stoll(mem_datas[1]);
    }
    mem_datas.clear();
  }

  auto mem_detail = monitor_info->mutable_mem_info();

  mem_detail->set_used_percent((mem_info.total - mem_info.avail) * 1.0 /
                               mem_info.total * 100.0);
  mem_detail->set_total_mib(mem_info.total / KBToMiB);
  mem_detail->set_free_mib(mem_info.free / KBToMiB);
  mem_detail->set_avail_mib(mem_info.avail / KBToMiB);
  mem_detail->set_buffers_mib(mem_info.buffers / KBToMiB);
  mem_detail->set_cached_mib(mem_info.cached / KBToMiB);
  mem_detail->set_swap_cached_mib(mem_info.swap_cached / KBToMiB);
  mem_detail->set_active_mib(mem_info.active / KBToMiB);
  mem_detail->set_inactive_mib(mem_info.in_active / KBToMiB);
  mem_detail->set_active_anon_mib(mem_info.active_anon / KBToMiB);
  mem_detail->set_inactive_anon_mib(mem_info.inactive_anon / KBToMiB);
  mem_detail->set_active_file_mib(mem_info.active_file / KBToMiB);
  mem_detail->set_inactive_file_mib(mem_info.inactive_file / KBToMiB);
  mem_detail->set_dirty_mib(mem_info.dirty / KBToMiB);
  mem_detail->set_writeback_mib(mem_info.writeback / KBToMiB);
  mem_detail->set_anon_pages_mib(mem_info.anon_pages / KBToMiB);
  mem_detail->set_mapped_mib(mem_info.mapped / KBToMiB);
  mem_detail->set_kreclaimable_mib(mem_info.kReclaimable / KBToMiB);
  mem_detail->set_sreclaimable_mib(mem_info.sReclaimable / KBToMiB);
  mem_detail->set_sunreclaim_mib(mem_info.sUnreclaim / KBToMiB);

  return;
}
}  // namespace monitor
