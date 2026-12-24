#include <epm/app/entry_model.hpp>

#include <utility>

using epm::app::EntryModel;
using epm::app::EntryRow;

auto EntryModel::rowCount(const QModelIndex& parent) const -> int
{
  if (parent.isValid())
  {
    return 0;
  }
  return static_cast<int>(rows_.size());
}

// -------------------------------------------------------------------------------------------------

auto EntryModel::data(const QModelIndex& index, int role) const -> QVariant
{
  const auto rowNumber = index.row();
  const bool valid = index.isValid();
  if (!valid || rowNumber >= rows_.size())
  {
    return {};
  }

  const EntryRow& row = rows_.at(rowNumber);
  switch (role)
  {
    case TitleRole:
      return row.title;
    case UsernameRole:
      return row.username;
    case UrlRole:
      return row.url;

    case EntryIdRole:
      return row.entryId;

    default:
      return {};
  }
}

// -------------------------------------------------------------------------------------------------

auto EntryModel::roleNames() const -> QHash<int, QByteArray>
{
  return {{TitleRole, "title"}, {UsernameRole, "username"}, {UrlRole, "url"},
          {EntryIdRole, "entryId"}};
}

// -------------------------------------------------------------------------------------------------

auto EntryModel::reset(QList<EntryRow> rows) -> void
{
  beginResetModel();
  rows_ = std::move(rows);
  endResetModel();
}

