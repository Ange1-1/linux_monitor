#pragma once

#include <string>
#include "rpc_client.h"
#include "monitor_info.grpc.pb.h"
#include "monitor_info.pb.h"

int main(int argc, char* argv[]) {
  // Setup request

  monitor::proto::MonitorInfo monitor_info;

  //添加软中断信息
  auto soft_irq = monitor_info.add_soft_irq();
  soft_irq->set_cpu("cpu1");
  auto soft_irq2 = monitor_info.add_soft_irq();
  soft_irq2->set_cpu("cpu2");

  //创建RpcClient对象并调用SetMonitorInfo方法，将构造好的 MonitorInfo 数据发送到服务器。
  monitor::RpcClient rpc_client;
  rpc_client.SetMonitorInfo(monitor_info);

  return 0;
}