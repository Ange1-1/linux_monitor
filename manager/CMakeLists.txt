cmake_minimum_required(VERSION 3.10)

set(SOURCES
    main.cpp
    agent_manager.cpp
)

add_executable(manager ${SOURCES})

target_include_directories(manager PUBLIC
    ${PROJECT_SOURCE_DIR}/rpc_manager
    ${PROJECT_SOURCE_DIR}/rpc_manager/client
    ${PROJECT_SOURCE_DIR}/cmake/proto
)

target_link_libraries(manager
    PUBLIC
    client
    monitor_proto
    mysqlclient
    pthread
)
