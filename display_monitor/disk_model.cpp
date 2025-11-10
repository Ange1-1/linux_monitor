 #include "disk_model.h"

 namespace monitor {

 DiskModel::DiskModel(QObject* parent) : MonitorInterModel(parent) {
	 header_ << tr("name")
					 << tr("read_Bps")
					 << tr("write_Bps")
					 << tr("read_iops")
					 << tr("write_iops")
					 << tr("read_lat_ms")
					 << tr("write_lat_ms")
					 << tr("util_percent");
 }

 int DiskModel::rowCount(const QModelIndex& parent) const { return monitor_data_.size(); }
 int DiskModel::columnCount(const QModelIndex& parent) const { return COLUMN_MAX; }

 QVariant DiskModel::headerData(int section, Qt::Orientation orientation, int role) const {
	 if (role == Qt::DisplayRole && orientation == Qt::Horizontal) {
		 return header_[section];
	 }
	 return MonitorInterModel::headerData(section, orientation, role);
 }

 QVariant DiskModel::data(const QModelIndex& index, int role) const {
	 if (index.column() < 0 || index.column() >= COLUMN_MAX) return QVariant();
	 if (role == Qt::DisplayRole) {
		 if (index.row() < monitor_data_.size()) return monitor_data_[index.row()][index.column()];
	 }
	 return QVariant();
 }

 void DiskModel::UpdateMonitorInfo(const monitor::proto::MonitorInfo& monitor_info) {
	 beginResetModel();
	 monitor_data_.clear();
	 for (int i = 0; i < monitor_info.disk_info_size(); ++i) {
		 monitor_data_.push_back(InsertOneDisk(monitor_info.disk_info(i)));
	 }
	 endResetModel();
 }

 std::vector<QVariant> DiskModel::InsertOneDisk(const monitor::proto::DiskInfo& disk) {
	 std::vector<QVariant> row;
	 for (int c = NAME; c < COLUMN_MAX; ++c) {
		 switch (c) {
			 case NAME:
				 row.push_back(QString::fromStdString(disk.name()));
				 break;
			 case READ_BPS:
				 row.push_back(QVariant(disk.read_bytes_per_sec()));
				 break;
			 case WRITE_BPS:
				 row.push_back(QVariant(disk.write_bytes_per_sec()));
				 break;
			 case READ_IOPS:
				 row.push_back(QVariant(disk.read_iops()));
				 break;
			 case WRITE_IOPS:
				 row.push_back(QVariant(disk.write_iops()));
				 break;
			 case READ_LAT_MS:
				 row.push_back(QVariant(disk.avg_read_latency_ms()));
				 break;
			 case WRITE_LAT_MS:
				 row.push_back(QVariant(disk.avg_write_latency_ms()));
				 break;
			 case UTIL_PCT:
				 row.push_back(QVariant(disk.util_percent()));
				 break;
			 default:
				 break;
		 }
	 }
	 return row;
 }

 }  // namespace monitor
