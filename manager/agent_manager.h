#pragma once
#include <vector>
#include <string>
#include <unordered_map>
#include <memory>
#include <thread>
#include <mutex>
#include <chrono>
#include "rpc_client.h"
#include "monitor_info.pb.h"

namespace manager {

struct AgentScore {
    monitor::proto::MonitorInfo info;
    double score;
    std::chrono::system_clock::time_point timestamp;
};

class AgentManager {
public:
    AgentManager(const std::vector<std::string>& agent_addrs);
    ~AgentManager();
    void Start();
private:
    void FetchAndScoreLoop();
    double CalcScore(const monitor::proto::MonitorInfo& info);
    void WriteToMysql(const std::string& server_name, const AgentScore& agent_score,
    float mem_used_percent_rate, float total_rate, float free_rate, float avail_rate,
    float send_rate_rate, float rcv_rate_rate,
    float cpu_percent_rate, float usr_percent_rate, float system_percent_rate, float nice_percent_rate, float idle_percent_rate,
    float io_wait_percent_rate, float irq_percent_rate, float soft_irq_percent_rate, 
    float load_avg_1_rate, float load_avg_3_rate, float load_avg_15_rate);

    std::vector<std::string> agent_addrs_;
    std::vector<std::unique_ptr<monitor::RpcClient>> rpc_clients_;
    std::unordered_map<std::string, AgentScore> agent_scores_;
    std::mutex mtx_;
    bool running_;
    std::unique_ptr<std::thread> thread_;
};

} // namespace manager
