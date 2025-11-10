#include "monitor/net_monitor.h"

#include <dirent.h>
#include <net/if.h>
#include <sys/resource.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include <bcc/BPF.h>

#include "monitor_info.grpc.pb.h"
#include "monitor_info.pb.h"

namespace monitor {

// C++ 侧的结构体，必须与 eBPF 中的 net_stats 严格对应

struct NetStatsVal {
  uint64_t rcv_bytes;
  uint64_t rcv_packets;
  uint64_t snd_bytes;
  uint64_t snd_packets;
  uint64_t err_in;
  uint64_t err_out;
  uint64_t drop_in;
  uint64_t drop_out;
};

struct NetStat {
  std::string name;
  NetStatsVal stats;
};

// eBPF C代码（基于 tracepoint，按 ifindex 统计所有网卡）
const std::string kNetEbpfProgram = R"EBPF(
#include <uapi/linux/ptrace.h>
#include <uapi/linux/bpf.h>
#include <linux/skbuff.h>
#include <linux/netdevice.h>

BPF_ARRAY(cfg_flags, u32, 1); // bit0: tx rc available

struct netstats_t {
  u64 rcv_bytes;
  u64 rcv_packets;
  u64 snd_bytes;
  u64 snd_packets;
  u64 err_in;
  u64 err_out;
  u64 drop_in;
  u64 drop_out;
};

BPF_HASH(stats, u32, struct netstats_t);

static __always_inline int get_dev_ifindex(struct sk_buff *skb) {
  struct net_device *dev = NULL;
#ifdef bpf_probe_read_kernel
  bpf_probe_read_kernel(&dev, sizeof(dev), &skb->dev);
#else
  bpf_probe_read(&dev, sizeof(dev), &skb->dev);
#endif
  if (!dev) return 0;
  int ifindex = 0;
#ifdef bpf_probe_read_kernel
  bpf_probe_read_kernel(&ifindex, sizeof(ifindex), &dev->ifindex);
#else
  bpf_probe_read(&ifindex, sizeof(ifindex), &dev->ifindex);
#endif
  return ifindex;
}

static __always_inline unsigned int get_len(struct sk_buff *skb) {
  unsigned int len = 0;
#ifdef bpf_probe_read_kernel
  bpf_probe_read_kernel(&len, sizeof(len), &skb->len);
#else
  bpf_probe_read(&len, sizeof(len), &skb->len);
#endif
  return len;
}

static __always_inline struct netstats_t* get_or_init(u32 ifindex) {
  struct netstats_t zero = {};
  return stats.lookup_or_try_init(&ifindex, &zero);
}

// TX via tracepoint: net:net_dev_queue (fallback when rc unavailable)
TRACEPOINT_PROBE(net, net_dev_queue) {
  struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
  if (!skb) return 0;
  u32 ifindex = (u32)get_dev_ifindex(skb);
  if (!ifindex) return 0;
  unsigned int len = get_len(skb);
  struct netstats_t *s = get_or_init(ifindex);
  if (s) {
    __sync_fetch_and_add(&s->snd_bytes, (u64)len);
    __sync_fetch_and_add(&s->snd_packets, (u64)1);
  }
  return 0;
}

// TX preferred: net:net_dev_xmit (has rc)
TRACEPOINT_PROBE(net, net_dev_xmit) {
  struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
  if (!skb) return 0;
  u32 ifindex = (u32)get_dev_ifindex(skb);
  if (!ifindex) return 0;
  unsigned int len = get_len(skb);
  struct netstats_t *s = get_or_init(ifindex);
  if (s) {
    __sync_fetch_and_add(&s->snd_bytes, (u64)len);
    __sync_fetch_and_add(&s->snd_packets, (u64)1);
    int rc = 0;
    bpf_probe_read(&rc, sizeof(rc), &args->rc);
    if (rc) {
      __sync_fetch_and_add(&s->err_out, (u64)1);
      if ((rc & 1) != 0) {
        __sync_fetch_and_add(&s->drop_out, (u64)1);
      }
    }
  }
  return 0;
}

// RX: net:netif_receive_skb
TRACEPOINT_PROBE(net, netif_receive_skb) {
  struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
  if (!skb) return 0;
  u32 ifindex = (u32)get_dev_ifindex(skb);
  if (!ifindex) return 0;
  unsigned int len = get_len(skb);
  struct netstats_t *s = get_or_init(ifindex);
  if (s) {
    __sync_fetch_and_add(&s->rcv_bytes, (u64)len);
    __sync_fetch_and_add(&s->rcv_packets, (u64)1);
  }
  return 0;
}

// RX fallback: net:netif_receive_skb_list_entry
TRACEPOINT_PROBE(net, netif_receive_skb_list_entry) {
  struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
  if (!skb) return 0;
  u32 ifindex = (u32)get_dev_ifindex(skb);
  if (!ifindex) return 0;
  unsigned int len = get_len(skb);
  struct netstats_t *s = get_or_init(ifindex);
  if (s) {
    __sync_fetch_and_add(&s->rcv_bytes, (u64)len);
    __sync_fetch_and_add(&s->rcv_packets, (u64)1);
  }
  return 0;
}

// Drops via skb:kfree_skb
TRACEPOINT_PROBE(skb, kfree_skb) {
  struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
  if (!skb) return 0;

  u32 k0 = 0; u32 *flags = cfg_flags.lookup(&k0);
  u32 tx_rc_available = flags ? (*flags & 1) : 0;

  int skb_iif = 0;
#ifdef bpf_probe_read_kernel
  bpf_probe_read_kernel(&skb_iif, sizeof(skb_iif), &skb->skb_iif);
#else
  bpf_probe_read(&skb_iif, sizeof(skb_iif), &skb->skb_iif);
#endif

  u32 in_if = (u32)skb_iif;
  if (in_if) {
    struct netstats_t *sin = get_or_init(in_if);
    if (sin) {
      __sync_fetch_and_add(&sin->drop_in, (u64)1);
      __sync_fetch_and_add(&sin->err_in, (u64)1);
    }
  } else if (!tx_rc_available) {
    u32 out_if = (u32)get_dev_ifindex(skb);
    if (out_if) {
      struct netstats_t *sout = get_or_init(out_if);
      if (sout) {
        __sync_fetch_and_add(&sout->drop_out, (u64)1);
        __sync_fetch_and_add(&sout->err_out, (u64)1);
      }
    }
  }
  return 0;}
)EBPF";

// 单例BPF对象和加载标志w
static ebpf::BPF* g_bpf = nullptr;
static std::once_flag g_bpf_init_flag;

// 加载eBPF程序并挂载到所有网卡
static void load_ebpf_program() {
  struct rlimit rlim = {RLIM_INFINITY, RLIM_INFINITY};
  setrlimit(RLIMIT_MEMLOCK, &rlim);

  g_bpf = new ebpf::BPF();
  auto res = g_bpf->init(kNetEbpfProgram);
  if (res.code() != 0) {
    // 初始化失败，可以增加日志
    delete g_bpf;
    g_bpf = nullptr;
    return;
  }

  // 绑定 tracepoints
  bool tx_attached_xmit = false;
  auto attach_tp = [&](const std::string& tp, const std::string& fn) -> bool {
    auto s = g_bpf->attach_tracepoint(tp, fn);
    return s.code() == 0;
  };

  tx_attached_xmit =
      attach_tp("net:net_dev_xmit", "tracepoint__net__net_dev_xmit");
  if (!tx_attached_xmit) {
    // 回退到 net_dev_queue（无法统计 err_out/drop_out）
    attach_tp("net:net_dev_queue", "tracepoint__net__net_dev_queue");
  }

  bool rx_ok = false;
  rx_ok |=
      attach_tp("net:netif_receive_skb", "tracepoint__net__netif_receive_skb");
  rx_ok |= attach_tp("net:netif_receive_skb_list_entry",
                     "tracepoint__net__netif_receive_skb_list_entry");
  (void)rx_ok;  // 若都失败，依旧继续，仅统计 TX 和 drops

  attach_tp("skb:kfree_skb", "tracepoint__skb__kfree_skb");

  // 设置 cfg_flags bit0
  auto cfg = g_bpf->get_array_table<uint32_t>("cfg_flags");
  uint32_t k0 = 0;
  uint32_t flags = 0;
  if (tx_attached_xmit) flags |= 1;
  cfg.update_value(k0, flags);
}

// eBPF采集实现：通过bcc读取eBPF map
static std::vector<NetStat> ebpf_get_net_stats() {
  std::call_once(g_bpf_init_flag, load_ebpf_program);

  std::vector<NetStat> stats;
  if (!g_bpf) return stats;

  try {
    auto table = g_bpf->get_hash_table<uint32_t, NetStatsVal>("stats");
    auto offline_table = table.get_table_offline();

    for (const auto& it : offline_table) {
      uint32_t ifindex = it.first;
      char ifname[IF_NAMESIZE] = {0};
      if_indextoname(ifindex, ifname);
      if (ifname[0] == '\0') continue;
      std::string name = ifname;
      // std::cout<< "getname from index, name:"<< name <<"
      // index:"<<ifindex<<std::endl; 过滤不关心的接口
      if (name == "lo" || name.rfind("veth", 0) == 0 ||
          name.rfind("docker", 0) == 0 || name.rfind("br-", 0) == 0 ||
          name.rfind("virbr", 0) == 0) {
        continue;
      }
      stats.push_back({name, it.second});
    }
    // //调试信息
    // std::cout<<"stats size:"<< stats.size() <<std::endl;
    // for(auto s : stats){
    //     std::cout<<"name:"<<s.name
    //     <<" rcv_bytes:"<<s.stats.rcv_bytes
    //     <<" rcv_packets:"<<s.stats.rcv_packets
    //     <<" snd_bytes:"<<s.stats.snd_bytes
    //     <<" snd_packets:"<<s.stats.snd_packets
    //     <<" err_in:"<<s.stats.err_in
    //     <<" err_out:"<<s.stats.err_out
    //     <<" drop_in:"<<s.stats.drop_in
    //     <<" drop_out:"<<s.stats.drop_out
    //     <<std::endl;
    // }
  } catch (const std::exception& e) {
    return stats;  // 安静失败
  }
  return stats;
}

void NetMonitor::UpdateOnce(monitor::proto::MonitorInfo* monitor_info) {
  auto now = std::chrono::steady_clock::now();
  auto stats = ebpf_get_net_stats();

  for (const auto& stat : stats) {
    auto it = last_net_info_.find(stat.name);
    double rcv_bytes_rate = 0, rcv_packets_rate = 0, snd_bytes_rate = 0,
           snd_packets_rate = 0;
    double err_in_rate = 0, err_out_rate = 0, drop_in_rate = 0,
           drop_out_rate = 0;

    if (it != last_net_info_.end()) {
      const NetInfo& last = it->second;
      // dt为秒数的浮点表示形式
      double dt = std::chrono::duration<double>(now - last.timepoint).count();
      if (dt > 0) {
        rcv_bytes_rate = (stat.stats.rcv_bytes - last.rcv_bytes) / dt;
        rcv_packets_rate = (stat.stats.rcv_packets - last.rcv_packets) / dt;
        snd_bytes_rate = (stat.stats.snd_bytes - last.snd_bytes) / dt;
        snd_packets_rate = (stat.stats.snd_packets - last.snd_packets) / dt;
        err_in_rate = (stat.stats.err_in - last.err_in) / dt;
        err_out_rate = (stat.stats.err_out - last.err_out) / dt;
        drop_in_rate = (stat.stats.drop_in - last.drop_in) / dt;
        drop_out_rate = (stat.stats.drop_out - last.drop_out) / dt;
      }
    }

    auto net_info = monitor_info->add_net_info();
 
    net_info->set_name(stat.name);
    net_info->set_rcv_bytes_per_sec(rcv_bytes_rate);
    net_info->set_rcv_packets_per_sec(rcv_packets_rate);
    net_info->set_snd_bytes_per_sec(snd_bytes_rate);
    net_info->set_snd_packets_per_sec(snd_packets_rate);
    net_info->set_err_in_per_sec(err_in_rate);
    net_info->set_err_out_per_sec(err_out_rate);
    net_info->set_drop_in_per_sec(drop_in_rate);
    net_info->set_drop_out_per_sec(drop_out_rate);

    last_net_info_[stat.name] = {stat.name,
                                 stat.stats.rcv_bytes,
                                 stat.stats.rcv_packets,
                                 stat.stats.snd_bytes,
                                 stat.stats.snd_packets,
                                 stat.stats.err_in,
                                 stat.stats.err_out,
                                 stat.stats.drop_in,
                                 stat.stats.drop_out,
                                 now};
  }
}

}  // namespace monitor