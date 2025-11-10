 #pragma once

 #include <QAbstractTableModel>
 #include <vector>
 #include "monitor_inter.h"

 #include "monitor_info.grpc.pb.h"
 #include "monitor_info.pb.h"

 namespace monitor {

 // 展示 DiskInfo 的表格模型，仅包含已经在采集端填充的字段。
 class DiskModel : public MonitorInterModel {
	 Q_OBJECT
	public:
	 explicit DiskModel(QObject* parent = nullptr);
	 ~DiskModel() override {}

	 int rowCount(const QModelIndex& parent = QModelIndex()) const override;
	 int columnCount(const QModelIndex& parent = QModelIndex()) const override;
	 QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	 QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

	 void UpdateMonitorInfo(const monitor::proto::MonitorInfo& monitor_info);

	signals:
	 void dataChanged(const QModelIndex& topLeft, const QModelIndex& bottomRight,
										const QVector<int>& roles);

	private:
	 std::vector<QVariant> InsertOneDisk(const monitor::proto::DiskInfo& disk);

	 std::vector<std::vector<QVariant>> monitor_data_;
	 QStringList header_;

	 enum DiskCols {
		 NAME = 0,
		 READ_BPS,      // read_bytes_per_sec
		 WRITE_BPS,     // write_bytes_per_sec
		 READ_IOPS,     // read_iops
		 WRITE_IOPS,    // write_iops
		 READ_LAT_MS,   // avg_read_latency_ms
		 WRITE_LAT_MS,  // avg_write_latency_ms
		 UTIL_PCT,      // util_percent
		 COLUMN_MAX
	 };
 };

 }  // namespace monitor
