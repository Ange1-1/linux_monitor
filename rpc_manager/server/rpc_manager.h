#pragma once

#include <grpcpp/support/status.h>

#include <unordered_map>
#include "monitor_info.grpc.pb.h"
#include "monitor_info.pb.h"

namespace monitor {
  //创建服务实现类的实例
class GrpcManagerImpl : public monitor::proto::GrpcManager::Service {
 public:
  GrpcManagerImpl();

  virtual ~GrpcManagerImpl();

  ::grpc::Status SetMonitorInfo(::grpc::ServerContext* context,
                                const ::monitor::proto::MonitorInfo* request,
                                ::google::protobuf::Empty* response);
  ::grpc::Status GetMonitorInfo(::grpc::ServerContext* context,
                                const ::google::protobuf::Empty* request,
                                ::monitor::proto::MonitorInfo* response);
//用于存储最新的监控数据
 private:
  // monitor::proto::MonitorInfo monitor_infos_;
  std::unordered_map<std::string, monitor::proto::MonitorInfo> monitor_infos_map_;
  std::mutex mtx_;
};

}  // namespace monitor
