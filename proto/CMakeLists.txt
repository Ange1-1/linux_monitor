find_package(protobuf CONFIG REQUIRED)
find_package(gRPC CONFIG REQUIRED)
find_package(c-ares CONFIG)
# find_package(Threads)

#
# Protobuf/Grpc source files
#
set(PROTO_FILES
    monitor_info.proto
    cpu_load.proto
    cpu_softirq.proto
    cpu_stat.proto
    mem_info.proto
    net_info.proto
    disk_info.proto
)

#
# Add Library target with protobuf sources
#
add_library(monitor_proto ${PROTO_FILES})    # 生成 monitor_proto 静态库
target_link_libraries(monitor_proto
    PUBLIC
        protobuf::libprotobuf   # Protobuf 核心库
        gRPC::grpc            # gRPC 核心库
        gRPC::grpc++          # gRPC++ 接口
)
target_include_directories(monitor_proto PUBLIC
${PROTOBUF_INCLUDE_DIRS}       # Protobuf 头文件路径
${CMAKE_CURRENT_BINARY_DIR})     # 生成的代码路径（build/proto/）

#
# Compile protobuf and grpc files in mointor proto target to cpp
#
get_target_property(grpc_cpp_plugin_location gRPC::grpc_cpp_plugin LOCATION)    # 获取 gRPC 插件路径
protobuf_generate(TARGET monitor_proto LANGUAGE cpp)   # 生成 Protobuf 序列化代码
# 生成 gRPC 服务代码
protobuf_generate(TARGET monitor_proto LANGUAGE grpc GENERATE_EXTENSIONS .grpc.pb.h .grpc.pb.cc PLUGIN "protoc-gen-grpc=${grpc_cpp_plugin_location}")
