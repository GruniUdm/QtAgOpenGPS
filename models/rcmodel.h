#ifndef RCMODEL_H
#define RCMODEL_H

#include <QAbstractListModel>
#include <QVector>

class RCModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        SetRateRole,
        SmoothRateRole,
        ActualRateRole,
        QuantityRole,
        PWMRole,
        ActualPWMRole,
        IsActiveRole,
        TargetUPMPerMinRole,
        AppliedUPMPerMinRole
    };
    Q_ENUM(Roles)

    struct Product {
        int id; // индекс продукта (0-3)
        QString name;
        double setRate;
        double smoothRate;
        double actualRate;
        double quantity;
        int pwm;
        int actualPwm = 0;
        bool isActive;
        double targetUPM = 0;
        double appliedUPM = 0;
    };

    explicit RCModel(QObject *parent = nullptr);

    // QAbstractListModel interface
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Методы для доступа по индексу
    Q_INVOKABLE QVariantMap get(int index) const;

    // Data management
    void addProduct(const Product &product);
    void clear();

    // Методы изменения данных по индексу
    void updateSmoothRate(int index, double newRate);
    void updateActualRate(int index, double newRate);
    void updateQuantity(int index, double newRate);
    void updatePWM(int index, int pwm);
    void updateActualPWM(int index, int pwm);
    void updateSetRate(int index, double newRate);
    void updateName(int index, const QString &name);
    void updateIsActive(int index, bool isActive);
    void updateTargetUPM(int index, double upm);
    void updateAppliedUPM(int index, double upm);

    // Utility
    int count() const { return m_products.count(); }
    bool isValidIndex(int index) const { return index >= 0 && index < m_products.count(); }

signals:
    void countChanged();
    void productRateChanged(int index, double newSetRate);
    void smoothRateChanged(int index, double newRate);
    void actualRateChanged(int index, double newRate);
    void productActiveChanged(int index, bool isActive);
    void pwmChanged(int index, int pwm);
    void actualPWMChanged(int index, int pwm);
    void quantityChanged(int index, double newRate);
    void targetUPMChanged(int index, double upm);
    void appliedUPMChanged(int index, double upm);

private:
    QVector<Product> m_products;
};

#endif // RCMODEL_H
