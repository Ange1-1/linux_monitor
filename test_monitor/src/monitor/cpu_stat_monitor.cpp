#include "monitor/cpu_stat_monitor.h"
#include "monitor/monitor_structs.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstring>
#include "monitor_info.grpc.pb.h"
#include "monitor_info.pb.h"

namespace monitor {
void CpuStatMonitor::UpdateOnce(monitor::proto::MonitorInfo* monitor_info) {
    int fd = open("/dev/cpu_stat_monitor", O_RDONLY);
     if (fd < 0) {
        std::cout<< "Failed to open /dev/cpu_stat_monitor"<<std::endl;
        return;
    } 

    size_t stat_count = 128; // 假设最多128个CPU
    size_t stat_size = sizeof(struct cpu_stat) * stat_count;
    size_t map_len = ((stat_size + getpagesize() - 1) / getpagesize()) * getpagesize();
    void* addr = mmap(nullptr, map_len, PROT_READ, MAP_SHARED, fd, 0);
    if (addr == MAP_FAILED) {
        close(fd);
        std::cout<< "/dev/cpu_stat_monitor mmap failed errno="<< errno <<" "<< strerror(errno) <<std::endl;
        return;
    }

    struct cpu_stat* stats = static_cast<struct cpu_stat*>(addr);
    for (size_t i = 0; i < stat_count; ++i) {
        if (stats[i].cpu_name[0] == '\0') break;
        auto it = cpu_stat_map_.find(stats[i].cpu_name);
        if (it != cpu_stat_map_.end()) {
          struct cpu_stat old = it->second;
          auto cpu_stat_msg = monitor_info->add_cpu_stat();
          // 转换为浮点数并除以1000
          float new_cpu_total_time = (stats[i].user + stats[i].system +
                                     stats[i].idle + stats[i].nice +
                                     stats[i].io_wait + stats[i].irq +
                                     stats[i].soft_irq + stats[i].steal) / 1000.0f;
          float old_cpu_total_time = (old.user + old.system + old.idle + old.nice +
                                     old.io_wait + old.irq + old.soft_irq +
                                     old.steal) / 1000.0f;
          float new_cpu_busy_time = (stats[i].user + stats[i].system +
                                  stats[i].nice + stats[i].irq +
                                  stats[i].soft_irq + stats[i].steal) / 1000.0f;
          float old_cpu_busy_time = (old.user + old.system + old.nice + old.irq +
                                  old.soft_irq + old.steal) / 1000.0f;

          float delta_total = new_cpu_total_time - old_cpu_total_time;
          if (delta_total <= 0.0f) delta_total = 1.0f; // 防止除零
          float cpu_percent = (new_cpu_busy_time - old_cpu_busy_time) /
                              delta_total * 100.00f;
          float cpu_user_percent = ((stats[i].user - old.user) / 1000.0f) /
                                   delta_total * 100.00f;
          float cpu_system_percent = ((stats[i].system - old.system) / 1000.0f) /
                                     delta_total * 100.00f;
          float cpu_nice_percent = ((stats[i].nice - old.nice) / 1000.0f) /
                                   delta_total * 100.00f;
          float cpu_idle_percent = ((stats[i].idle - old.idle) / 1000.0f) /
                                   delta_total * 100.00f;
          float cpu_io_wait_percent = ((stats[i].io_wait - old.io_wait) / 1000.0f) /
                                      delta_total * 100.00f;
          float cpu_irq_percent = ((stats[i].irq - old.irq) / 1000.0f) /
                                  delta_total * 100.00f;
          float cpu_soft_irq_percent = ((stats[i].soft_irq - old.soft_irq) / 1000.0f) /
                                       delta_total * 100.00f;
          float cpu_steal_percent = ((stats[i].steal - old.steal) / 1000.0f) /
                                     delta_total * 100.00f;
          float cpu_guest_percent = ((stats[i].guest - old.guest) / 1000.0f) /
                                     delta_total * 100.00f;
          float cpu_guest_nice_percent = ((stats[i].guest_nice - old.guest_nice) / 1000.0f) /
                                          delta_total * 100.00f;
                    auto clamp_pct = [](float v){
                        if (v < 0.0f) return 0.0f;
                        if (v > 100.0f) return 100.0f;
                        return v;
                    };
                    cpu_stat_msg->set_cpu_name(stats[i].cpu_name);
                    cpu_stat_msg->set_cpu_percent(clamp_pct(cpu_percent));
                    cpu_stat_msg->set_usr_percent(clamp_pct(cpu_user_percent));
                    cpu_stat_msg->set_system_percent(clamp_pct(cpu_system_percent));
                    cpu_stat_msg->set_nice_percent(clamp_pct(cpu_nice_percent));
                    cpu_stat_msg->set_idle_percent(clamp_pct(cpu_idle_percent));
                    cpu_stat_msg->set_io_wait_percent(clamp_pct(cpu_io_wait_percent));
                    cpu_stat_msg->set_irq_percent(clamp_pct(cpu_irq_percent));
                    cpu_stat_msg->set_soft_irq_percent(clamp_pct(cpu_soft_irq_percent));
                    cpu_stat_msg->set_steal_percent(clamp_pct(cpu_steal_percent));
                    cpu_stat_msg->set_guest_percent(clamp_pct(cpu_guest_percent));
                    cpu_stat_msg->set_guest_nice_percent(clamp_pct(cpu_guest_nice_percent));
        }
        cpu_stat_map_[stats[i].cpu_name] = stats[i];
    }

    munmap(addr, map_len);
    close(fd);
    return;
}
}  // namespace monitor