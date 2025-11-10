#include "agent_manager.h"

#include <ctime>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>

#include <mysql/mysql.h>  // 需要安装mysql开发包

namespace manager {

namespace {
const char* MYSQL_HOST = "172.25.80.1";
const char* MYSQL_USER = "ange1";
const char* MYSQL_PASS = "410.";
const char* MYSQL_DB = "monitor_db";
}  // namespace

struct MemDetailSample {
  float total = 0.0f;
  float free = 0.0f;
  float avail = 0.0f;
  float buffers = 0.0f;
  float cached = 0.0f;
  float swap_cached = 0.0f;
  float active = 0.0f;
  float inactive = 0.0f;
  float active_anon = 0.0f;
  float inactive_anon = 0.0f;
  float active_file = 0.0f;
  float inactive_file = 0.0f;
  float dirty = 0.0f;
  float writeback = 0.0f;
  float anon_pages = 0.0f;
  float mapped = 0.0f;
  float kreclaimable = 0.0f;
  float sreclaimable = 0.0f;
  float sunreclaim = 0.0f;
};

AgentManager::AgentManager(const std::vector<std::string>& agent_addrs)
    : agent_addrs_(agent_addrs), running_(true) {
  for (const auto& addr : agent_addrs_) {
    rpc_clients_.emplace_back(std::make_unique<monitor::RpcClient>(addr));
  }
}

AgentManager::~AgentManager() {
  running_ = false;
  if (thread_ && thread_->joinable()) thread_->join();
}

void AgentManager::Start() {
  thread_ =
      std::make_unique<std::thread>(&AgentManager::FetchAndScoreLoop, this);
}

struct NetSample {
  double last_in_bytes = 0;
  double last_out_bytes = 0;
  std::chrono::system_clock::time_point last_time;
};
std::map<std::string, NetSample> net_samples;

struct TrendSample {
  double cpu_percent = 0;
  double load_avg_1 = 0;
  double mem_used_percent = 0;
  double net_in_rate = 0;
  double net_out_rate = 0;
  std::chrono::system_clock::time_point last_time;
};
std::map<std::string, TrendSample> trend_samples;  // key: server_name

struct PerfSample {
  // 所有主表关键指标
  float cpu_percent = 0, usr_percent = 0, system_percent = 0, nice_percent = 0,
        idle_percent = 0;
  float io_wait_percent = 0, irq_percent = 0, soft_irq_percent = 0;
  float steal_percent = 0, guest_percent = 0, guest_nice_percent = 0;
  float load_avg_1 = 0, load_avg_3 = 0, load_avg_15 = 0;
  float mem_used_percent = 0, mem_total = 0, mem_free = 0, mem_avail = 0;
  float mem_swap_used = 0, mem_swap_total = 0, mem_commit = 0,
        mem_commit_limit = 0;
  float net_in_rate = 0, net_out_rate = 0, net_in_peak = 0, net_out_peak = 0;
  float net_in_drop_rate = 0, net_out_drop_rate = 0;
  float score = 0;
};
std::map<std::string, PerfSample> last_perf_samples;  // key: server_name

void AgentManager::FetchAndScoreLoop() {
  while (running_) {
    for (size_t i = 0; i < rpc_clients_.size(); ++i) {
      monitor::proto::MonitorInfo info;
      rpc_clients_[i]->GetMonitorInfo(&info);
      std::string server_name = info.name();
      double score = CalcScore(info);
      auto now = std::chrono::system_clock::now();
      // 网络速率（直接使用 agent 上报的 B/s）-> 转 MiB/s 便于展示
      double net_in_rate = 0, net_out_rate = 0;
      if (info.net_info_size() > 0) {
        net_in_rate = info.net_info(0).rcv_bytes_per_sec() / (1024.0 * 1024.0);
        net_out_rate = info.net_info(0).snd_bytes_per_sec() / (1024.0 * 1024.0);
      }

      // 当前采样
      PerfSample curr;
      if (info.cpu_stat_size() > 0) {
        const auto& cpu = info.cpu_stat(0);
        curr.cpu_percent = cpu.cpu_percent();
        curr.usr_percent = cpu.usr_percent();
        curr.system_percent = cpu.system_percent();
        curr.nice_percent = cpu.nice_percent();
        curr.idle_percent = cpu.idle_percent();
        curr.io_wait_percent = cpu.io_wait_percent();
        curr.irq_percent = cpu.irq_percent();
        curr.soft_irq_percent = cpu.soft_irq_percent();
        curr.steal_percent = cpu.steal_percent();
        curr.guest_percent = cpu.guest_percent();
        curr.guest_nice_percent = cpu.guest_nice_percent();
      }
      if (info.has_cpu_load()) {
        curr.load_avg_1 = info.cpu_load().load_avg_1();
        curr.load_avg_3 = info.cpu_load().load_avg_3();
        curr.load_avg_15 = info.cpu_load().load_avg_15();
      }
      if (info.has_mem_info()) {
        const auto& mem = info.mem_info();
        curr.mem_used_percent = mem.used_percent();
        curr.mem_total = mem.total_mib();
        curr.mem_free = mem.free_mib();
        curr.mem_avail = mem.avail_mib();
        curr.mem_swap_used = mem.swap_used_mib();
        curr.mem_swap_total = mem.swap_total_mib();
        curr.mem_commit = mem.commit_mib();
        curr.mem_commit_limit = mem.commit_limit_mib();
      }
      curr.net_in_rate = net_in_rate;
      curr.net_out_rate = net_out_rate;
      curr.net_in_peak = 0;  // 可根据历史最大值实现
      curr.net_out_peak = 0;
      curr.net_in_drop_rate = 0;
      curr.net_out_drop_rate = 0;
      curr.score = score;

      // 变化率计算（仅主表字段）
      PerfSample last = last_perf_samples[server_name];
      auto rate = [](float now, float last) -> float {
        if (last == 0) return 0;
        return (now - last) / last;
      };
      // 只为主表字段计算变化率
      float cpu_percent_rate = rate(curr.cpu_percent, last.cpu_percent);
      float usr_percent_rate = rate(curr.usr_percent, last.usr_percent);
      float system_percent_rate =
          rate(curr.system_percent, last.system_percent);
      float nice_percent_rate = rate(curr.nice_percent, last.nice_percent);
      float idle_percent_rate = rate(curr.idle_percent, last.idle_percent);
      float io_wait_percent_rate =
          rate(curr.io_wait_percent, last.io_wait_percent);
      float irq_percent_rate = rate(curr.irq_percent, last.irq_percent);
      float soft_irq_percent_rate =
          rate(curr.soft_irq_percent, last.soft_irq_percent);
      float steal_percent_rate = rate(curr.steal_percent, last.steal_percent);
      float guest_percent_rate = rate(curr.guest_percent, last.guest_percent);
      float guest_nice_percent_rate =
          rate(curr.guest_nice_percent, last.guest_nice_percent);
      float load_avg_1_rate = rate(curr.load_avg_1, last.load_avg_1);
      float load_avg_3_rate = rate(curr.load_avg_3, last.load_avg_3);
      float load_avg_15_rate = rate(curr.load_avg_15, last.load_avg_15);
      float mem_used_percent_rate =
          rate(curr.mem_used_percent, last.mem_used_percent);
      float mem_total_rate = rate(curr.mem_total, last.mem_total);
      float mem_free_rate = rate(curr.mem_free, last.mem_free);
      float mem_avail_rate = rate(curr.mem_avail, last.mem_avail);
      float mem_swap_used_rate = rate(curr.mem_swap_used, last.mem_swap_used);
      float mem_swap_total_rate =
          rate(curr.mem_swap_total, last.mem_swap_total);
      float mem_commit_rate = rate(curr.mem_commit, last.mem_commit);
      float mem_commit_limit_rate =
          rate(curr.mem_commit_limit, last.mem_commit_limit);
      float net_in_rate_rate = rate(curr.net_in_rate, last.net_in_rate);
      float net_out_rate_rate = rate(curr.net_out_rate, last.net_out_rate);
      float net_in_peak_rate = rate(curr.net_in_peak, last.net_in_peak);
      float net_out_peak_rate = rate(curr.net_out_peak, last.net_out_peak);
      float net_in_drop_rate_rate =
          rate(curr.net_in_drop_rate, last.net_in_drop_rate);
      float net_out_drop_rate_rate =
          rate(curr.net_out_drop_rate, last.net_out_drop_rate);
      float score_rate = rate(curr.score, last.score);

      last_perf_samples[server_name] = curr;

      std::lock_guard<std::mutex> lock(mtx_);
      agent_scores_[server_name] = AgentScore{info, score, now};

      WriteToMysql(server_name, agent_scores_[server_name],
                   mem_used_percent_rate,
                   mem_total_rate,  // 对应 total_rate
                   mem_free_rate,   // 对应 free_rate
                   mem_avail_rate,  // 对应 avail_rate
                   net_in_rate,     // 对应 send_rate_rate
                   net_out_rate,    // 对应 rcv_rate_rate
                   cpu_percent_rate, usr_percent_rate, system_percent_rate,
                   nice_percent_rate, idle_percent_rate, io_wait_percent_rate,
                   irq_percent_rate, soft_irq_percent_rate, load_avg_1_rate,
                   load_avg_3_rate, load_avg_15_rate);
    }
    std::this_thread::sleep_for(std::chrono::seconds(10));
  }
}

// 简单评分函数，可根据业务调整权重
double AgentManager::CalcScore(const monitor::proto::MonitorInfo& info) {
  // 权重
  const double cpu_weight = 0.4;
  const double load_weight = 0.3;
  const double mem_weight = 0.2;
  const double net_recv_weight = 0.05;
  const double net_send_weight = 0.05;

  // 指标
  double cpu_percent = 0;
  double load_avg_1 = 0;
  double mem_percent = 0;
  double net_recv_rate = 0;
  double net_send_rate = 0;
  int cpu_cores = 1;  // 默认1核，避免除0

  // CPU整体使用率
  if (info.cpu_stat_size() > 0) {
    cpu_percent = info.cpu_stat(0).cpu_percent();
    cpu_cores = info.cpu_stat_size();
  }
  // 1分钟负载
  if (info.has_cpu_load()) {
    load_avg_1 = info.cpu_load().load_avg_1();
  }
  // 内存使用率
  if (info.has_mem_info()) {
    mem_percent = info.mem_info().used_percent();
  }
  // 网络速率（假设net_info第一个为主网卡，实际可遍历所有网卡求和/取最大），单位：B/s
  if (info.net_info_size() > 0) {
    net_recv_rate = info.net_info(0).rcv_bytes_per_sec();
    net_send_rate = info.net_info(0).snd_bytes_per_sec();
    // 实际项目应存储上一次采样值和时间，计算速率（本示例假设已是速率）
  }

  // 归一化（反向归一化，越小越好，分数越高）
  double cpu_score = 1.0 - cpu_percent / 100.0;
  if (cpu_score < 0) cpu_score = 0;
  double load_score = 1.0 - (load_avg_1 / cpu_cores);
  if (load_score < 0) load_score = 0;
  double mem_score = 1.0 - mem_percent / 100.0;
  if (mem_score < 0) mem_score = 0;
  // 假设最大带宽为1Gbps=125000000B/s
  const double max_bandwidth = 125000000.0;
  double net_recv_score = 1.0 - net_recv_rate / max_bandwidth;
  if (net_recv_score < 0) net_recv_score = 0;
  double net_send_score = 1.0 - net_send_rate / max_bandwidth;
  if (net_send_score < 0) net_send_score = 0;

  // 加权求和
  double score = cpu_score * cpu_weight + load_score * load_weight +
                 mem_score * mem_weight + net_recv_score * net_recv_weight +
                 net_send_score * net_send_weight;

  // 转为百分制
  score *= 100.0;
  if (score < 0) score = 0;
  if (score > 100) score = 100;
  return score;
}

void AgentManager::WriteToMysql(
    const std::string& server_name, const AgentScore& agent_score,
    float mem_used_percent_rate, float total_rate, float free_rate,
    float avail_rate, float send_rate_rate, float rcv_rate_rate,
    float cpu_percent_rate, float usr_percent_rate, float system_percent_rate,
    float nice_percent_rate, float idle_percent_rate,
    float io_wait_percent_rate, float irq_percent_rate,
    float soft_irq_percent_rate, float load_avg_1_rate, float load_avg_3_rate,
    float load_avg_15_rate) {
  // 连接数据库
  MYSQL* conn = mysql_init(NULL);
  if (!conn) {
    std::cerr << "mysql_init failed\n";
    return;
  }

  if (!mysql_real_connect(conn, MYSQL_HOST, MYSQL_USER, MYSQL_PASS, MYSQL_DB, 0,
                          NULL, 0)) {
    std::cerr << "mysql_real_connect failed: " << mysql_error(conn) << "\n";
    mysql_close(conn);
    return;
  }

  // 时间戳转字符串
  std::time_t t = std::chrono::system_clock::to_time_t(agent_score.timestamp);
  std::tm tm_time;
  localtime_r(&t, &tm_time);

  char time_buf[32];
  std::strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", &tm_time);

  //! 系统总表插入
  float total = 0, free = 0, avail = 0, send_rate = 0, rcv_rate = 0,
        score = agent_score.score;
  float cpu_percent = 0, usr_percent = 0, system_percent = 0, nice_percent = 0,
        idle_percent = 0;
  float io_wait_percent = 0, irq_percent = 0, soft_irq_percent = 0;
  float load_avg_1 = 0, load_avg_3 = 0, load_avg_15 = 0, mem_used_percent = 0;

  if (agent_score.info.has_mem_info()) {
    const auto& mem = agent_score.info.mem_info();
    total = mem.total_mib();
    free = mem.free_mib();
    avail = mem.avail_mib();
    mem_used_percent = mem.used_percent();
  }
  if (agent_score.info.net_info_size() > 0) {
    send_rate = agent_score.info.net_info(0).snd_bytes_per_sec();
    rcv_rate = agent_score.info.net_info(0).rcv_bytes_per_sec();
  }
  if (agent_score.info.cpu_stat_size() > 0) {
    const auto& cpu = agent_score.info.cpu_stat(0);
    cpu_percent = cpu.cpu_percent();
    usr_percent = cpu.usr_percent();
    system_percent = cpu.system_percent();
    nice_percent = cpu.nice_percent();
    idle_percent = cpu.idle_percent();
    io_wait_percent = cpu.io_wait_percent();
    irq_percent = cpu.irq_percent();
    soft_irq_percent = cpu.soft_irq_percent();
  }
  if (agent_score.info.has_cpu_load()) {
    load_avg_1 = agent_score.info.cpu_load().load_avg_1();
    load_avg_3 = agent_score.info.cpu_load().load_avg_3();
    load_avg_15 = agent_score.info.cpu_load().load_avg_15();
  }

  // 系统总表插入 - 列与 schema 对齐
  std::ostringstream oss;
  // 注意：schema 使用 load_avg_5，这里暂以 proto 的 load_avg_3 赋值
  float load_avg_5 = load_avg_3;
  oss << "INSERT INTO server_performance "
      << "(server_name, sample_unix_sec, sample_interval_sec, cpu_percent, "
         "load_avg_1, load_avg_5, load_avg_15, "
      << "mem_used_percent, mem_total_mib, mem_free_mib, mem_avail_mib, "
         "net_rcv_bytes_per_sec, net_snd_bytes_per_sec, score, record_time) "
         "VALUES ('"
      << server_name << "'," << agent_score.info.sample_unix_sec() << ","
      << agent_score.info.sample_interval_sec() << "," << cpu_percent << ","
      << load_avg_1 << "," << load_avg_5 << "," << load_avg_15 << ","
      << mem_used_percent << "," << total << "," << free << "," << avail << ","
      << rcv_rate << "," << send_rate << "," << score << ", '" << time_buf
      << "')";

  if (mysql_query(conn, oss.str().c_str())) {
    std::cerr << "INSERT for server_performance failed: " << mysql_error(conn)
              << std::endl;
    std::cerr << "SQL: " << oss.str() << std::endl;
  } else {
    std::cout << "server_performance insert success" << std::endl;
  }

   // std::cout << "net_info_size:" << agent_score.info.net_info_size() << std::endl;

  //! 网络详细表插入 - 使用 record_time
  for (int i = 0; i < agent_score.info.net_info_size(); ++i) {
    const auto& net = agent_score.info.net_info(i);
    std::string net_name = net.name();

    // 速率（单位：B/s、pps）
    float rcv_bytes_rate = net.rcv_bytes_per_sec();
    float rcv_packets_rate = net.rcv_packets_per_sec();
    float snd_bytes_rate = net.snd_bytes_per_sec();
    float snd_packets_rate = net.snd_packets_per_sec();

    // 上一次采样缓存
    struct NetRateSample {
      float rcv_bytes_rate = 0, rcv_packets_rate = 0, snd_bytes_rate = 0,
            snd_packets_rate = 0;
    };
    static std::map<std::string, std::map<std::string, NetRateSample>>
        last_net_rate_samples;

    NetRateSample last = last_net_rate_samples[server_name][net_name];
    auto rate = [](float now, float last) -> float {
      if (last == 0) return 0;
      return (now - last) / last;
    };

    float rcv_bytes_rate_rate = rate(rcv_bytes_rate, last.rcv_bytes_rate);
    float rcv_packets_rate_rate = rate(rcv_packets_rate, last.rcv_packets_rate);
    float snd_bytes_rate_rate = rate(snd_bytes_rate, last.snd_bytes_rate);
    float snd_packets_rate_rate = rate(snd_packets_rate, last.snd_packets_rate);

    last_net_rate_samples[server_name][net_name] = {
        rcv_bytes_rate, rcv_packets_rate, snd_bytes_rate, snd_packets_rate};

    std::ostringstream net_sql;
    net_sql << "INSERT INTO server_net_detail "
            << "(server_name, net_name, sample_unix_sec, rcv_bytes_per_sec, "
               "rcv_packets_per_sec, snd_bytes_per_sec, snd_packets_per_sec, "
            << "err_in_per_sec, err_out_per_sec, drop_in_per_sec, "
               "drop_out_per_sec, record_time) VALUES ('"
            << server_name << "','" << net_name << "',"
            << agent_score.info.sample_unix_sec() << "," << rcv_bytes_rate
            << "," << rcv_packets_rate << "," << snd_bytes_rate << ","
            << snd_packets_rate << "," << net.err_in_per_sec() << ","
            << net.err_out_per_sec() << "," << net.drop_in_per_sec() << ","
            << net.drop_out_per_sec() << ", '" << time_buf << "')";

    if (mysql_query(conn, net_sql.str().c_str())) {
      std::cerr << "MySQL insert failed: " << mysql_error(conn) << std::endl;
      std::cerr << "SQL: " << net_sql.str() << std::endl;
    } else {
      std::cout << "netinfo insert success" << std::endl;
    }
  }

  //! 内存详细表插入 - 使用 record_time
  if (agent_score.info.has_mem_info()) {
    const auto& mem = agent_score.info.mem_info();
    MemDetailSample curr;
    curr.total = mem.total_mib();
    curr.free = mem.free_mib();
    curr.avail = mem.avail_mib();
    curr.buffers = mem.buffers_mib();
    curr.cached = mem.cached_mib();
    curr.swap_cached = mem.swap_cached_mib();
    curr.active = mem.active_mib();
    curr.inactive = mem.inactive_mib();
    curr.active_anon = mem.active_anon_mib();
    curr.inactive_anon = mem.inactive_anon_mib();
    curr.active_file = mem.active_file_mib();
    curr.inactive_file = mem.inactive_file_mib();
    curr.dirty = mem.dirty_mib();
    curr.writeback = mem.writeback_mib();
    curr.anon_pages = mem.anon_pages_mib();
    curr.mapped = mem.mapped_mib();
    curr.kreclaimable = mem.kreclaimable_mib();
    curr.sreclaimable = mem.sreclaimable_mib();
    curr.sunreclaim = mem.sunreclaim_mib();

    static std::map<std::string, MemDetailSample> last_mem_detail_samples;
    MemDetailSample last = last_mem_detail_samples[server_name];

    auto rate = [](double now, double last) -> float {
      if (last == 0) return 0;
      return (now - last) / last;
    };

    float total_rate = rate(curr.total, last.total);
    float free_rate = rate(curr.free, last.free);
    float avail_rate = rate(curr.avail, last.avail);
    float buffers_rate = rate(curr.buffers, last.buffers);
    float cached_rate = rate(curr.cached, last.cached);
    float swap_cached_rate = rate(curr.swap_cached, last.swap_cached);
    float active_rate = rate(curr.active, last.active);
    float inactive_rate = rate(curr.inactive, last.inactive);
    float active_anon_rate = rate(curr.active_anon, last.active_anon);
    float inactive_anon_rate = rate(curr.inactive_anon, last.inactive_anon);
    float active_file_rate = rate(curr.active_file, last.active_file);
    float inactive_file_rate = rate(curr.inactive_file, last.inactive_file);
    float dirty_rate = rate(curr.dirty, last.dirty);
    float writeback_rate = rate(curr.writeback, last.writeback);
    float anon_pages_rate = rate(curr.anon_pages, last.anon_pages);
    float mapped_rate = rate(curr.mapped, last.mapped);
    float kreclaimable_rate = rate(curr.kreclaimable, last.kreclaimable);
    float sreclaimable_rate = rate(curr.sreclaimable, last.sreclaimable);
    float sunreclaim_rate = rate(curr.sunreclaim, last.sunreclaim);

    last_mem_detail_samples[server_name] = curr;

    std::ostringstream mem_sql;
    mem_sql << "INSERT INTO server_mem_detail "
            << "(server_name, sample_unix_sec, total_mib, free_mib, avail_mib, "
               "buffers_mib, cached_mib, swap_cached_mib, active_mib, "
               "inactive_mib, active_anon_mib, "
            << "inactive_anon_mib, active_file_mib, inactive_file_mib, "
               "dirty_mib, writeback_mib, anon_pages_mib, mapped_mib, "
               "kreclaimable_mib, sreclaimable_mib, sunreclaim_mib, "
               "used_percent, record_time) VALUES ('"
            << server_name << "'," << agent_score.info.sample_unix_sec() << ","
            << curr.total << "," << curr.free << "," << curr.avail << ","
            << curr.buffers << "," << curr.cached << "," << curr.swap_cached
            << "," << curr.active << "," << curr.inactive << ","
            << curr.active_anon << "," << curr.inactive_anon << ","
            << curr.active_file << "," << curr.inactive_file << ","
            << curr.dirty << "," << curr.writeback << "," << curr.anon_pages
            << "," << curr.mapped << "," << curr.kreclaimable << ","
            << curr.sreclaimable << "," << curr.sunreclaim << ","
            << agent_score.info.mem_info().used_percent() << ", '" << time_buf
            << "')";

    if (mysql_query(conn, mem_sql.str().c_str())) {
      std::cerr << "MySQL insert failed: " << mysql_error(conn) << std::endl;
      std::cerr << "SQL: " << mem_sql.str() << std::endl;
    } else {
      std::cout << "meminfo insert success" << std::endl;
    }
  }

  //! 软中断详细表插入 - 使用 record_time 和修复后的字段
  for (int i = 0; i < agent_score.info.soft_irq_size(); ++i) {
    const auto& irq = agent_score.info.soft_irq(i);
    std::string cpu_name = irq.cpu();

    // 累计字段（注意：proto 为 float 但这里按累计数存 BIGINT）
    int64_t hi_total = static_cast<int64_t>(irq.hi());
    int64_t timer_total = static_cast<int64_t>(irq.timer());
    int64_t net_tx_total = static_cast<int64_t>(irq.net_tx());
    int64_t net_rx_total = static_cast<int64_t>(irq.net_rx());
    int64_t block_total = static_cast<int64_t>(irq.block());
    int64_t irq_poll_total = static_cast<int64_t>(irq.irq_poll());
    int64_t tasklet_total = static_cast<int64_t>(irq.tasklet());
    int64_t sched_total = static_cast<int64_t>(irq.sched());
    int64_t hrtimer_total = static_cast<int64_t>(irq.hrtimer());
    int64_t rcu_total = static_cast<int64_t>(irq.rcu());

    // 上一次采样缓存
    struct SoftIrqRateSample {
      int64_t hi = 0, timer = 0, net_tx = 0, net_rx = 0, block = 0,
              irq_poll = 0, tasklet = 0, sched = 0, hrtimer = 0, rcu = 0;
    };
    static std::map<std::string, std::map<std::string, SoftIrqRateSample>>
        last_softirq_rate_samples;

    SoftIrqRateSample last = last_softirq_rate_samples[server_name][cpu_name];
    double interval = agent_score.info.sample_interval_sec();
    auto per_sec = [interval](int64_t now, int64_t last) -> float {
      if (interval <= 0) return 0.0f;
      if (now < last) return 0.0f;
      return float(now - last) / float(interval);
    };

    float hi_per_sec = per_sec(hi_total, last.hi);
    float timer_per_sec = per_sec(timer_total, last.timer);
    float net_tx_per_sec = per_sec(net_tx_total, last.net_tx);
    float net_rx_per_sec = per_sec(net_rx_total, last.net_rx);
    float block_per_sec = per_sec(block_total, last.block);
    float irq_poll_per_sec = per_sec(irq_poll_total, last.irq_poll);
    float tasklet_per_sec = per_sec(tasklet_total, last.tasklet);
    float sched_per_sec = per_sec(sched_total, last.sched);
    float hrtimer_per_sec = per_sec(hrtimer_total, last.hrtimer);
    float rcu_per_sec = per_sec(rcu_total, last.rcu);

    last_softirq_rate_samples[server_name][cpu_name] = {
        hi_total,       timer_total,   net_tx_total, net_rx_total,  block_total,
        irq_poll_total, tasklet_total, sched_total,  hrtimer_total, rcu_total};

    // 与 schema 对齐的 SQL 语句
    std::ostringstream irq_sql;
    irq_sql
        << "INSERT INTO server_softirq_detail "
        << "(server_name, cpu_name, sample_unix_sec, hi_total, timer_total, "
           "net_tx_total, net_rx_total, block_total, irq_poll_total, "
           "tasklet_total, sched_total, hrtimer_total, rcu_total, "
        << "hi_per_sec, timer_per_sec, net_tx_per_sec, net_rx_per_sec, "
           "block_per_sec, irq_poll_per_sec, tasklet_per_sec, sched_per_sec, "
           "hrtimer_per_sec, rcu_per_sec, record_time) VALUES ('"
        << server_name << "','" << cpu_name << "',"
        << agent_score.info.sample_unix_sec() << "," << hi_total << ","
        << timer_total << "," << net_tx_total << "," << net_rx_total << ","
        << block_total << "," << irq_poll_total << "," << tasklet_total << ","
        << sched_total << "," << hrtimer_total << "," << rcu_total << ","
        << hi_per_sec << "," << timer_per_sec << "," << net_tx_per_sec << ","
        << net_rx_per_sec << "," << block_per_sec << "," << irq_poll_per_sec
        << "," << tasklet_per_sec << "," << sched_per_sec << ","
        << hrtimer_per_sec << "," << rcu_per_sec << ", '" << time_buf << "')";

    if (mysql_query(conn, irq_sql.str().c_str())) {
      std::cerr << "MySQL insert failed: " << mysql_error(conn) << std::endl;
      std::cerr << "SQL: " << irq_sql.str() << std::endl;
    } else {
      std::cout << "softirq insert success" << std::endl;
    }
  }

  //! 磁盘详细表插入 - 使用 record_time 和修复后的字段
  for (int i = 0; i < agent_score.info.disk_info_size(); ++i) {
    const auto& disk = agent_score.info.disk_info(i);
    std::string disk_name = disk.name();

    // 上一次采样缓存
    struct DiskRateSample {
      double read_bytes_per_sec = 0, write_bytes_per_sec = 0;
      double read_iops = 0, write_iops = 0;
      double avg_read_latency_ms = 0, avg_write_latency_ms = 0;
      double util_percent = 0;
    };
    static std::map<std::string, std::map<std::string, DiskRateSample>>
        last_disk_rate_samples;

    DiskRateSample last = last_disk_rate_samples[server_name][disk_name];
    auto rate = [](double now, double last) -> double {
      if (last == 0) return 0;
      return (now - last) / last;
    };

    double read_bytes_per_sec_rate =
        rate(disk.read_bytes_per_sec(), last.read_bytes_per_sec);
    double write_bytes_per_sec_rate =
        rate(disk.write_bytes_per_sec(), last.write_bytes_per_sec);
    double read_iops_rate = rate(disk.read_iops(), last.read_iops);
    double write_iops_rate = rate(disk.write_iops(), last.write_iops);
    double avg_read_latency_ms_rate =
        rate(disk.avg_read_latency_ms(), last.avg_read_latency_ms);
    double avg_write_latency_ms_rate =
        rate(disk.avg_write_latency_ms(), last.avg_write_latency_ms);
    double util_percent_rate = rate(disk.util_percent(), last.util_percent);

    last_disk_rate_samples[server_name][disk_name] = {
        disk.read_bytes_per_sec(),  disk.write_bytes_per_sec(),
        disk.read_iops(),           disk.write_iops(),
        disk.avg_read_latency_ms(), disk.avg_write_latency_ms(),
        disk.util_percent()};

    // 修复磁盘表 SQL 语句
    std::ostringstream disk_sql;
    disk_sql
        << "INSERT INTO server_disk_detail "
        << "(server_name, disk_name, sample_unix_sec, `reads`, `writes`, "
           "sectors_read, sectors_written, read_time_ms, write_time_ms, "
           "io_in_progress, io_time_ms, weighted_io_time_ms, "
        << "read_bytes_per_sec, write_bytes_per_sec, read_kib_per_sec, "
           "write_kib_per_sec, read_iops, write_iops, avg_read_latency_ms, "
           "avg_write_latency_ms, util_percent, record_time) VALUES ('"
        << server_name << "','" << disk_name
        << "',"  // 修复：disk_name 后添加单引号和逗号
        << agent_score.info.sample_unix_sec() << "," << disk.reads() << ","
        << disk.writes() << "," << disk.sectors_read() << ","
        << disk.sectors_written() << "," << disk.read_time_ms() << ","
        << disk.write_time_ms() << "," << disk.io_in_progress() << ","
        << disk.io_time_ms() << "," << disk.weighted_io_time_ms() << ","
        << disk.read_bytes_per_sec() << "," << disk.write_bytes_per_sec() << ","
        << disk.read_kib_per_sec() << "," << disk.write_kib_per_sec() << ","
        << disk.read_iops() << "," << disk.write_iops() << ","
        << disk.avg_read_latency_ms() << "," << disk.avg_write_latency_ms()
        << "," << disk.util_percent() << ", '" << time_buf << "')";

    if (mysql_query(conn, disk_sql.str().c_str())) {
      std::cerr << "MySQL insert failed: " << mysql_error(conn) << std::endl;
      std::cerr << "SQL: " << disk_sql.str() << std::endl;
    } else {
      std::cout << "disk insert success" << std::endl;
    }
  }

  mysql_close(conn);
}

}  // namespace manager