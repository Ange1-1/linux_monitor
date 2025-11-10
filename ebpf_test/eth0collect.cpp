// BCC + C++: 统计指定网卡（默认 eth0）的每秒收发/包数/错误/丢包速率
// 实现：使用 tracepoint 挂载 net:net_dev_queue / net:net_dev_xmit (TX) 与
//       net:netif_receive_skb / net:netif_receive_skb_list_entry (RX)
// 以及 skb:kfree_skb 统计丢包；
// eBPF 侧通过 skb->dev->ifindex / skb->skb_iif 过滤接口并累计字节/包/错误；
// 用户态每秒读取并清零，打印速率。

#include <bcc/BPF.h>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <unistd.h>
#include <net/if.h>

static volatile bool running = true;

static void handle_sigint(int) { running = false; }

// 生成嵌入式 eBPF 程序文本，按给定网卡名进行字符串替换
static std::string build_bpf_text() {
	// BPF_ARRAY stats: key 0 保存聚合统计
	// BPF_ARRAY ifidx_cfg: key 0 存放要匹配的 ifindex（用户态设定）
	// BPF_ARRAY cfg_flags: key 0 保存配置位（bit0: tx_rc_available）
	std::string text = R"EBPF(
#include <uapi/linux/ptrace.h>
#include <uapi/linux/bpf.h>
#include <linux/skbuff.h>
#include <linux/netdevice.h>

BPF_ARRAY(cfg_flags, u32, 1);
BPF_ARRAY(ifidx_cfg, u32, 1);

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

BPF_ARRAY(stats, struct netstats_t, 1);

static __always_inline int match_ifindex(struct sk_buff *skb) {
	u32 k0 = 0;
	u32 *want = ifidx_cfg.lookup(&k0);
	if (!want) return 0;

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
	return ifindex == (int)(*want);
}

static __always_inline struct netstats_t* get_stats() {
	u32 k0 = 0;
	return stats.lookup(&k0);
}

// TX via tracepoint: net:net_dev_queue
TRACEPOINT_PROBE(net, net_dev_queue) {
	struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
	if (!skb) return 0;
	if (!match_ifindex(skb)) return 0;
	unsigned int len = 0;
#ifdef bpf_probe_read_kernel
	bpf_probe_read_kernel(&len, sizeof(len), &skb->len);
#else
	bpf_probe_read(&len, sizeof(len), &skb->len);
#endif
	struct netstats_t *s = get_stats();
	if (s) {
		__sync_fetch_and_add(&s->snd_bytes, (u64)len);
		__sync_fetch_and_add(&s->snd_packets, (u64)1);
	}
	return 0;
}

// TX fallback: net:net_dev_xmit
TRACEPOINT_PROBE(net, net_dev_xmit) {
	struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
	if (!skb) return 0;
	if (!match_ifindex(skb)) return 0;
	unsigned int len = 0;
#ifdef bpf_probe_read_kernel
	bpf_probe_read_kernel(&len, sizeof(len), &skb->len);
#else
	bpf_probe_read(&len, sizeof(len), &skb->len);
#endif
	struct netstats_t *s = get_stats();
	if (s) {
		__sync_fetch_and_add(&s->snd_bytes, (u64)len);
		__sync_fetch_and_add(&s->snd_packets, (u64)1);
		// 统计发送错误/丢包：依据 args->rc（非 0 为错误；最低位 1 通常为 DROP）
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

// RX via tracepoint: net:netif_receive_skb
TRACEPOINT_PROBE(net, netif_receive_skb) {
	struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
	if (!skb) return 0;
	if (!match_ifindex(skb)) return 0;
	unsigned int len = 0;
#ifdef bpf_probe_read_kernel
	bpf_probe_read_kernel(&len, sizeof(len), &skb->len);
#else
	bpf_probe_read(&len, sizeof(len), &skb->len);
#endif
	struct netstats_t *s = get_stats();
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
	if (!match_ifindex(skb)) return 0;
	unsigned int len = 0;
#ifdef bpf_probe_read_kernel
	bpf_probe_read_kernel(&len, sizeof(len), &skb->len);
#else
	bpf_probe_read(&len, sizeof(len), &skb->len);
#endif
	struct netstats_t *s = get_stats();
	if (s) {
		__sync_fetch_and_add(&s->rcv_bytes, (u64)len);
		__sync_fetch_and_add(&s->rcv_packets, (u64)1);
	}
	return 0;
}

// 丢包统计：通过 skb:kfree_skb。使用 skb->skb_iif 判断入方向；
// 若 tx_rc_available=1，则仅统计入方向丢包，避免与 net_dev_xmit 重复计数。
TRACEPOINT_PROBE(skb, kfree_skb) {
	struct sk_buff *skb = (struct sk_buff *)args->skbaddr;
	if (!skb) return 0;

	u32 k0 = 0; u32 *want = ifidx_cfg.lookup(&k0);
	if (!want) return 0;

	struct netstats_t *s = get_stats();
	if (!s) return 0;

	// 读取 skb_iif（入接口索引）
	int skb_iif = 0;
#ifdef bpf_probe_read_kernel
	bpf_probe_read_kernel(&skb_iif, sizeof(skb_iif), &skb->skb_iif);
#else
	bpf_probe_read(&skb_iif, sizeof(skb_iif), &skb->skb_iif);
#endif

	// 读取 dev ifindex（出接口索引）
	struct net_device *dev = NULL;
#ifdef bpf_probe_read_kernel
	bpf_probe_read_kernel(&dev, sizeof(dev), &skb->dev);
#else
	bpf_probe_read(&dev, sizeof(dev), &skb->dev);
#endif
	int dev_ifindex = 0;
	if (dev) {
#ifdef bpf_probe_read_kernel
		bpf_probe_read_kernel(&dev_ifindex, sizeof(dev_ifindex), &dev->ifindex);
#else
		bpf_probe_read(&dev_ifindex, sizeof(dev_ifindex), &dev->ifindex);
#endif
	}

	u32 *flags = cfg_flags.lookup(&k0);
	u32 tx_rc_available = flags ? (*flags & 1) : 0;

	if (skb_iif == (int)(*want)) {
		// 入方向丢包
		__sync_fetch_and_add(&s->drop_in, (u64)1);
		__sync_fetch_and_add(&s->err_in, (u64)1);
	} else if (!tx_rc_available && dev_ifindex == (int)(*want)) {
		// 出方向丢包（仅当 xmit rc 不可用时，避免重复计数）
		__sync_fetch_and_add(&s->drop_out, (u64)1);
		__sync_fetch_and_add(&s->err_out, (u64)1);
	}
	return 0;
}
)EBPF";
	return text;
}


int main(int argc, char **argv) {
	std::ios::sync_with_stdio(false);

		std::string ifname = "eth0"; // 默认 eth0
	if (argc > 1 && argv[1] && argv[1][0] != '\0') ifname = argv[1];

		std::string bpf_prog = build_bpf_text();

	ebpf::BPF bpf;
	auto status = bpf.init(bpf_prog);
	if (status.code() != 0) {
		std::cerr << "BPF init failed: " << status.msg() << std::endl;
		return 1;
	}

		// 根据接口名解析 ifindex，写入配置 map
		unsigned int ifindex = if_nametoindex(ifname.c_str());
		if (ifindex == 0) {
			std::cerr << "if_nametoindex failed for " << ifname << std::endl;
			return 1;
		}

				// 附加 tracepoint（优先 net:net_dev_xmit，以便获取 rc）
				bool tx_attached_xmit = false;
				auto attach_tx = [&](const std::string &tp, const std::string &fn) {
					if (tx_attached_xmit) return;
					auto s = bpf.attach_tracepoint(tp, fn);
					if (s.code() == 0) tx_attached_xmit = true; else {
						std::cerr << "attach tracepoint " << tp << " failed: " << s.msg() << std::endl;
					}
				};
				attach_tx("net:net_dev_xmit", "tracepoint__net__net_dev_xmit");
				if (!tx_attached_xmit) {
					// 回退到 net_dev_queue（但将无法统计 err_out/drop_out）
					auto s2 = bpf.attach_tracepoint("net:net_dev_queue", "tracepoint__net__net_dev_queue");
					if (s2.code() != 0) {
						std::cerr << "no TX tracepoint attached (net_dev_xmit/queue not available): " << s2.msg() << std::endl;
						return 1;
					}
				}

			bool rx_attached = false;
			auto attach_rx_tp = [&](const std::string &tp, const std::string &fn) {
				if (rx_attached) return;
				auto s = bpf.attach_tracepoint(tp, fn);
				if (s.code() == 0) rx_attached = true; else {
					std::cerr << "attach tracepoint " << tp << " failed: " << s.msg() << std::endl;
				}
			};
			attach_rx_tp("net:netif_receive_skb", "tracepoint__net__netif_receive_skb");
			attach_rx_tp("net:netif_receive_skb_list_entry", "tracepoint__net__netif_receive_skb_list_entry");
			if (!rx_attached) {
				std::cerr << "no RX tracepoint attached (netif_receive_skb/* not available)" << std::endl;
				return 1;
			}

			// 附加 skb:kfree_skb 用于统计丢包
			auto s_kfree = bpf.attach_tracepoint("skb:kfree_skb", "tracepoint__skb__kfree_skb");
			if (s_kfree.code() != 0) {
				std::cerr << "attach tracepoint skb:kfree_skb failed: " << s_kfree.msg() << std::endl;
			}

		// 获取配置表并设置 ifindex / flags
		auto stats_tbl = bpf.get_array_table<uint64_t>("stats"); // 仅用于存在性检查
		auto ifcfg = bpf.get_array_table<uint32_t>("ifidx_cfg");
		auto cfg = bpf.get_array_table<uint32_t>("cfg_flags");
		uint32_t k0 = 0;
		uint32_t ifidx32 = static_cast<uint32_t>(ifindex);
		ifcfg.update_value(k0, ifidx32);
		uint32_t flags = 0;
		if (tx_attached_xmit) flags |= 1; // bit0: tx_rc_available
		cfg.update_value(k0, flags);

	// 捕获 Ctrl-C
	std::signal(SIGINT, handle_sigint);
	std::signal(SIGTERM, handle_sigint);

			std::cout << "Monitoring interface: " << ifname << " (ifindex=" << ifindex << ")"
								<< " via tracepoints (bytes/s). Press Ctrl-C to stop.\n";
	std::cout << std::left
	          << std::setw(8)  << "sec"
	          << std::setw(14) << "rx_Bps"
	          << std::setw(12) << "rx_pps"
	          << std::setw(14) << "tx_Bps"
	          << std::setw(12) << "tx_pps"
	          << std::setw(10) << "err_in"
	          << std::setw(10) << "err_out"
	          << std::setw(10) << "drop_in"
	          << std::setw(10) << "drop_out"
	          << "\n";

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

	// 先清零聚合，保证第一秒输出为增量
	{
	  auto st = bpf.get_array_table<NetStatsVal>("stats");
	  NetStatsVal zero{};
	  uint32_t k = 0;
	  st.update_value(k, zero);
	}

	size_t sec = 0;
	while (running) {
		std::this_thread::sleep_for(std::chrono::seconds(1));

		// 读取并清零，实现每秒速率
		{
		  auto st = bpf.get_array_table<NetStatsVal>("stats");
		  NetStatsVal cur{};
		  uint32_t k = 0;
		  st.get_value(k, cur);
		  // 清零以便下一秒累积
		  NetStatsVal zero{};
		  st.update_value(k, zero);


		  std::cout << std::left
		            << std::setw(8)  << (++sec)
		            << std::setw(14) << cur.rcv_bytes
		            << std::setw(12) << cur.rcv_packets
		            << std::setw(14) << cur.snd_bytes
		            << std::setw(12) << cur.snd_packets
		            << std::setw(10) << cur.err_in
		            << std::setw(10) << cur.err_out
		            << std::setw(10) << cur.drop_in
		            << std::setw(10) << cur.drop_out
		            << std::endl;
		}
	}

	return 0;
}