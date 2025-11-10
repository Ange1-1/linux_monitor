// Base model minimal implementation
#include "monitor_inter.h"

namespace monitor {

QVariant MonitorInterModel::data(const QModelIndex &index, int role) const {
  Q_UNUSED(index);
  Q_UNUSED(role);
  return QVariant();
}

QVariant MonitorInterModel::headerData(int section, Qt::Orientation orientation,
                                       int role) const {
  Q_UNUSED(section);
  Q_UNUSED(orientation);
  Q_UNUSED(role);
  return QVariant();
}

}  // namespace monitor