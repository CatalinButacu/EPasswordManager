#include <epm/app/entry_model.hpp>

#include <utility>

using epm::app::EntryModel;
using epm::app::EntryRow;

// ---------------------------------------------------------------------------------------------------------------------

auto EntryModel::rowCount(const QModelIndex& parent) const -> int
{
  if (parent.isValid())
  {
    return 0;
  }
  return static_cast<int>(rows_.size());
}

// ---------------------------------------------------------------------------------------------------------------------

auto EntryModel::data(const QModelIndex& index, int role) const -> QVariant
{
  if (!index.isValid())
  {
    return {};
  }

  const EntryRow& row = rows_.at(index.row());
  switch (role)
  {
    case TitleRole:
      return row.title;
    case UsernameRole:
      return row.username;
    case UrlRole:
      return row.url;
    default:
      return {};
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto EntryModel::roleNames() const -> QHash<int, QByteArray>
{
  return {{TitleRole, "title"}, {UsernameRole, "username"}, {UrlRole, "url"}};
}

// ---------------------------------------------------------------------------------------------------------------------

auto EntryModel::reset(QList<EntryRow> rows) -> void
{
  beginResetModel();
  rows_ = std::move(rows);
  endResetModel();
}

// ---------------------------------------------------------------------------------------------------------------------

auto EntryModel::vaultIndex(int row) const -> int
{
  if (row < 0)
  {
    return -1;
  }
  if (row >= rows_.size())
  {
    return -1;
  }
  return rows_.at(row).index;
}

// ---------------------------------------------------------------------------------------------------------------------
