#include "rpc_client.h"

//实现了 RpcClient 类的具体逻辑，包括与 gRPC 服务的通信。
namespace monitor {
RpcClient::RpcClient(const std::string& server_address) {
  //创建 gRPC 通道并初始化 Stub 对象
  auto channel =
      grpc::CreateChannel(server_address, grpc::InsecureChannelCredentials());//通信通道，设置通信不加密
  stub_ptr_ = monitor::proto::GrpcManager::NewStub(channel);
}
RpcClient::~RpcClient() {} //空的析构函数，因为stub_ptr_是智能指针，会自动释放资源

//创建 ClientContext 和 Empty 响应对象
void RpcClient::SetMonitorInfo(const monitor::proto::MonitorInfo& monito_info) {
  ::grpc::ClientContext context; //ClientContex用于管理一个 gRPC 调用的生命周期和状态。对客户端做一些设置，这里没做任何这只
  ::google::protobuf::Empty response;

  //调用 gRPC 接口 将 MonitorInfo 数据发送到服务器。
  ::grpc::Status status =
      stub_ptr_->SetMonitorInfo(&context, monito_info, &response);
  if (status.ok()) {
  } else {
    // 输出错误信息
    std::cout << status.error_details() << std::endl;
    std::cout << "status.error_message: " << status.error_message()
              << std::endl;
    std::cout << "falied to connect !!!" << std::endl;
  }
}

//调用此方法向服务端请求数据
void RpcClient::GetMonitorInfo(monitor::proto::MonitorInfo* monito_info) {
  ::grpc::ClientContext context;
  ::google::protobuf::Empty request;

  // 调用 gRPC 接口
  ::grpc::Status status =
      stub_ptr_->GetMonitorInfo(&context, request, monito_info);
  if (status.ok()) {
  } else {
    // 输出错误信息
    std::cout << status.error_details() << std::endl;
    std::cout << "status.error_message: " << status.error_message()
              << std::endl;
    std::cout << "falied to connect !!!" << std::endl;
  }
}
}  // namespace monitor
