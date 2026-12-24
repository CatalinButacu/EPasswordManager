#ifndef EPM_APP_AUTO_TYPE_HPP
#define EPM_APP_AUTO_TYPE_HPP

#include <epm/app/session.hpp>

#include <QAbstractNativeEventFilter>
#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QWindow>

namespace epm::app
{
  inline constexpr int auto_type_hotkey_id = 0x4550;

  [[nodiscard]] auto type_credentials(quintptr window, const QString& username,
                                      const QString& password) -> bool;

  class AutoType : public QObject, public QAbstractNativeEventFilter
  {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT);
    Q_PROPERTY(QString targetTitle READ targetTitle NOTIFY targetChanged);

  public:
    explicit AutoType(Session& session, QObject* parent = nullptr);
    ~AutoType() override;
    AutoType(const AutoType&) = delete;
    AutoType(AutoType&&) = delete;
    auto operator=(const AutoType&) -> AutoType& = delete;
    auto operator=(AutoType&&) -> AutoType& = delete;

    auto setWindow(QWindow* window) -> void;
    [[nodiscard]] auto available() const -> bool;
    [[nodiscard]] auto targetTitle() const -> QString;
    auto nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
        -> bool override;

    Q_INVOKABLE QVariantList candidates(const QString& search) const;
    Q_INVOKABLE bool fill(int vaultIndex);

  signals:
    void requested();
    void targetChanged();

  private:
    Session& session_;
    QPointer<QWindow> window_;
    QString targetTitle_;
    quintptr target_ = 0;
    bool registered_ = false;
  };
}

#endif
