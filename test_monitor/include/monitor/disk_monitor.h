#pragma once
#include "monitor_info.pb.h"

namespace monitor {
void DiskMonitorUpdateOnce(monitor::proto::MonitorInfo* monitor_info);
}
