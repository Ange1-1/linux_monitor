obj-m += monitor/cpu_load_monitor_kmod.o
obj-m += monitor/cpu_softirq_monitor_kmod.o
obj-m += monitor/cpu_stat_monitor_kmod.o

all:
	make -C /lib/modules/6.6.87.2-microsoft-standard-WSL2/build M=/home/ange1/work/test_monitor/src modules

clean:
	make -C /lib/modules/6.6.87.2-microsoft-standard-WSL2/build M=/home/ange1/work/test_monitor/src clean