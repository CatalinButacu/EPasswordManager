#ifndef EPM_APP_ENTRY_MODEL_HPP
#define EPM_APP_ENTRY_MODEL_HPP

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QModelIndex>
#include <QString>
#include <QVariant>

namespace epm::app
{
  struct EntryRow
  {
    QString title;
    QString username;
    QString url;
    int index = -1;
  };

  class EntryModel : public QAbstractListModel
  {
    Q_OBJECT

  public:
    enum Role
    {
      TitleRole = Qt::UserRole + 1,
      UsernameRole,
      UrlRole,
    };

    using QAbstractListModel::QAbstractListModel;

    [[nodiscard]] auto rowCount(const QModelIndex& parent = {}) const -> int override;
    [[nodiscard]] auto data(const QModelIndex& index, int role) const -> QVariant override;
    [[nodiscard]] auto roleNames() const -> QHash<int, QByteArray> override;

    auto reset(QList<EntryRow> rows) -> void;
    [[nodiscard]] auto vaultIndex(int row) const -> int;

  private:
    QList<EntryRow> rows_;
  };
}

#endif
