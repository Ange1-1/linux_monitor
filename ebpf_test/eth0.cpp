// BCC + C++: 统计指定网卡（默认 eth0）的每秒收发字节速率
// 实现：使用 tracepoint 挂载 net:net_dev_queue / net:net_dev_xmit (TX) 与
//       net:netif_receive_skb / net:netif_receive_skb_list_entry (RX)
// eBPF 侧通过 args->skbaddr 读取 skb->dev->ifindex 进行过滤并累计字节；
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
	// BPF_ARRAY cntrs: 0=RX bytes, 1=TX bytes
	// BPF_ARRAY ifidx_cfg: key 0 存放要匹配的 ifindex（用户态设定）
	std::string text = R"EBPF(
#include <uapi/linux/ptrace.h>
#include <uapi/linux/bpf.h>
#include <linux/skbuff.h>
#include <linux/netdevice.h>

BPF_ARRAY(cntrs, u64, 2);
BPF_ARRAY(ifidx_cfg, u32, 1);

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

static __always_inline void add_bytes(u32 which, unsigned int len) {
	u64 *v = cntrs.lookup(&which);
	if (v) __sync_fetch_and_add(v, (u64)len);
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
	u32 k_tx = 1;
	add_bytes(k_tx, len);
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
	u32 k_tx = 1;
	add_bytes(k_tx, len);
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
	u32 k_rx = 0;
	add_bytes(k_rx, len);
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
	u32 k_rx = 0;
	add_bytes(k_rx, len);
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

			// 附加 tracepoint（带回退）
			bool tx_attached = false;
			auto attach_tp = [&](const std::string &tp, const std::string &fn) {
				if (tx_attached) return;
				auto s = bpf.attach_tracepoint(tp, fn);
				if (s.code() == 0) tx_attached = true; else {
					std::cerr << "attach tracepoint " << tp << " failed: " << s.msg() << std::endl;
				}
			};
			attach_tp("net:net_dev_queue", "tracepoint__net__net_dev_queue");
			attach_tp("net:net_dev_xmit", "tracepoint__net__net_dev_xmit");
			if (!tx_attached) {
				std::cerr << "no TX tracepoint attached (net_dev_queue/xmit not available)" << std::endl;
				return 1;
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

		// 获取数组表并设置 ifindex
		auto counters = bpf.get_array_table<uint64_t>("cntrs");
		auto ifcfg = bpf.get_array_table<uint32_t>("ifidx_cfg");
		uint32_t k0 = 0;
		uint32_t ifidx32 = static_cast<uint32_t>(ifindex);
		ifcfg.update_value(k0, ifidx32);

	// 捕获 Ctrl-C
	std::signal(SIGINT, handle_sigint);
	std::signal(SIGTERM, handle_sigint);

			std::cout << "Monitoring interface: " << ifname << " (ifindex=" << ifindex << ")"
								<< " via tracepoints (bytes/s). Press Ctrl-C to stop.\n";
	std::cout << std::left << std::setw(12) << "interval" << std::setw(16) << "rx_Bps"
						<< std::setw(16) << "tx_Bps" << "| " << std::setw(12) << "rx_Mbps"
						<< std::setw(12) << "tx_Mbps" << "\n";

	uint64_t rx_bytes = 0, tx_bytes = 0;
	uint32_t k_rx = 0, k_tx = 1;

	// 先清零，保证第一秒是增量
	counters.update_value(k_rx, rx_bytes);
	counters.update_value(k_tx, tx_bytes);

	size_t sec = 0;
	while (running) {
		std::this_thread::sleep_for(std::chrono::seconds(1));

		// 读取并清零，实现每秒速率
		rx_bytes = 0;
		tx_bytes = 0;
		counters.get_value(k_rx, rx_bytes);
		counters.get_value(k_tx, tx_bytes);
		// 重置计数器为 0
		uint64_t zero = 0;
		counters.update_value(k_rx, zero);
		counters.update_value(k_tx, zero);

		double rx_mbps = (rx_bytes * 8.0) / 1e6; // 近似 Mbps（10^6）
		double tx_mbps = (tx_bytes * 8.0) / 1e6;

		std::cout << std::left << std::setw(12) << (++sec)
							<< std::setw(16) << rx_bytes << std::setw(16) << tx_bytes << "| "
							<< std::setw(12) << std::fixed << std::setprecision(3) << rx_mbps
							<< std::setw(12) << std::fixed << std::setprecision(3) << tx_mbps
							<< std::endl;
	}

	return 0;
}