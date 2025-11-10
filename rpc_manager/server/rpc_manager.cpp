#include "rpc_manager.h"

#include <iostream>

namespace monitor {
GrpcManagerImpl::GrpcManagerImpl() {}

GrpcManagerImpl::~GrpcManagerImpl() {}
::grpc::Status GrpcManagerImpl::SetMonitorInfo(
    ::grpc::ServerContext* context,
    const ::monitor::proto::MonitorInfo* request,
    ::google::protobuf::Empty* response) {
  std::lock_guard<std::mutex> lock(mtx_);
  std::string username = request->name();
  monitor_infos_map_[username] = *request;
  // std::cout << "jinru" << request->soft_irq_size() << std::endl;
  //   for (int i = 0; i < request->soft_irq_size(); i++) {
  //     std::cout << request->soft_irq(i).cpu() << " " <<
  //     request->soft_irq(i).hi()
  //               << " " << request->soft_irq(i).timer() << " "
  //               << request->soft_irq(i).net_tx() << " "
  //               << request->soft_irq(i).net_rx() << " "
  //               << request->soft_irq(i).block() << " "
  //               << request->soft_irq(i).irq_poll() << std::endl;
  //   }
  std::cout<<" recieve Monitor Info OK "<<std::endl;
  return grpc::Status::OK;
}
::grpc::Status GrpcManagerImpl::GetMonitorInfo(
    ::grpc::ServerContext* context, const ::google::protobuf::Empty* request,
    ::monitor::proto::MonitorInfo* response) {
  // 管理端可通过用户名参数指定获取哪个agent的数据，这里简单返回全部第一个
  std::lock_guard<std::mutex> lock(mtx_);
  if (!monitor_infos_map_.empty()) {
    *response = monitor_infos_map_.begin()->second;
  }
  return grpc::Status::OK;
}

}  // namespace monitor