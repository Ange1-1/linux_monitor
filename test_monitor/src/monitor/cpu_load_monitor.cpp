#include "monitor/cpu_load_monitor.h"
#include "monitor/monitor_structs.h"
#include "monitor_info.grpc.pb.h"
#include "monitor_info.pb.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstring>

namespace monitor {
void CpuLoadMonitor::UpdateOnce(monitor::proto::MonitorInfo* monitor_info) {
    int fd = open("/dev/cpu_load_monitor", O_RDONLY);
    if (fd < 0) {
        std::cout<< "Failed to open /dev/cpu_load_monitor"<<std::endl;
        return;
    } 

    size_t load_size = sizeof(struct cpu_load);
    size_t map_len = ((load_size + getpagesize() - 1) / getpagesize()) * getpagesize();
    void* addr = mmap(nullptr, map_len, PROT_READ, MAP_SHARED, fd, 0);
    if (addr == MAP_FAILED) {
        close(fd);
        std::cout<< "/dev/cpu_load_monitor mmap failed errno="<< errno <<" "<< strerror(errno) <<std::endl;
        return;
    }

    struct cpu_load info;
    memcpy(&info, addr, load_size);

    auto cpu_load_msg = monitor_info->mutable_cpu_load();
    cpu_load_msg->set_load_avg_1(info.load_avg_1 / 1000.0f);
    cpu_load_msg->set_load_avg_3(info.load_avg_3 / 1000.0f);
    cpu_load_msg->set_load_avg_15(info.load_avg_15 / 1000.0f);

    munmap(addr, map_len);
    close(fd);
}
}  // namespace monitor