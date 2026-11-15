#ifndef BLOCKAGE_H
#define BLOCKAGE_H

#include <QObject>
#include <QVariant>
#include <QVariantList>
#include <QStringList>
#include <QVector>
#include <QTimer>
#include <QElapsedTimer>
#include <QThread>
#include "settingsmanager.h"
#include "pgnparser.h"
#include "blockagemodel.h"
#include "simpleproperty.h"
#include "blockageworker.h"

#define MAX_SECTIONS 64

class PGNParser;

class Blockage : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    QMutex mutex;

protected:
    explicit Blockage(QObject *parent = nullptr);
    ~Blockage() override;

    Blockage(const Blockage &) = delete;
    Blockage &operator=(const Blockage &) = delete;

    static Blockage *s_instance;
    static QMutex s_mutex;
    static bool s_cpp_created;

public:
    static Blockage *instance();
    static Blockage *create (QQmlEngine *qmlEngine, QJSEngine *jsEngine);
    void setSpeed(double speed);

    int blockageSecCount1[16] = {0};
    int blockageSecCount2[16] = {0};
    int blockageSecCount3[16] = {0};
    int blockageSecCount4[16] = {0};
    int blockageseccount[64] = {0};
    int min=0;

    Q_PROPERTY(BlockageModel *blockageModel READ blockageModel CONSTANT)
    BlockageModel *blockageModel() const { return m_blockageModel; }
    BlockageModel *m_blockageModel;

    SIMPLE_BINDABLE_PROPERTY(double, avg)
    SIMPLE_BINDABLE_PROPERTY(int, min1)
    SIMPLE_BINDABLE_PROPERTY(int, min2)
    SIMPLE_BINDABLE_PROPERTY(int, max)
    SIMPLE_BINDABLE_PROPERTY(int, min1_i)
    SIMPLE_BINDABLE_PROPERTY(int, min2_i)
    SIMPLE_BINDABLE_PROPERTY(int, max_i)
    SIMPLE_BINDABLE_PROPERTY(int, blocked)
    SIMPLE_BINDABLE_PROPERTY(int, timeout)

    // расширенная статистика текущего снимка
    SIMPLE_BINDABLE_PROPERTY(double, median)
    SIMPLE_BINDABLE_PROPERTY(double, stdDev)
    SIMPLE_BINDABLE_PROPERTY(double, cv)
    SIMPLE_BINDABLE_PROPERTY(double, uniformity)
    SIMPLE_BINDABLE_PROPERTY(int, highRows)
    SIMPLE_BINDABLE_PROPERTY(int, numRows)
    SIMPLE_BINDABLE_PROPERTY(double, speed)
    SIMPLE_BINDABLE_PROPERTY(bool, isMoving)

    // накопители за сессию (сброс resetSession())
    SIMPLE_BINDABLE_PROPERTY(double, sessionSeconds)
    SIMPLE_BINDABLE_PROPERTY(double, sessionBlockedSeconds)
    SIMPLE_BINDABLE_PROPERTY(int, sessionEvents)
    SIMPLE_BINDABLE_PROPERTY(double, sessionMissedArea) // м²
    SIMPLE_BINDABLE_PROPERTY(double, sessionAvgCv)

    // В QML отдаём только типизированные списки: QVariantList из QVariantMap
    // вешает AOT-скомпилированный QML (Qt 6.9) при сборке мусора.

    // текущие данные по рядам (индекс = номер ряда с 0), обновляются с updated()
    Q_PROPERTY(QList<int> rowCounts READ rowCounts NOTIFY updated)
    Q_PROPERTY(QList<double> rowDeviations READ rowDeviations NOTIFY updated)
    Q_PROPERTY(QList<int> rowStates READ rowStates NOTIFY updated)
    Q_PROPERTY(QList<double> rowSessionAvg READ rowSessionAvg NOTIFY updated)
    Q_PROPERTY(QList<double> rowBlockedSeconds READ rowBlockedSeconds NOTIFY updated)
    Q_PROPERTY(QList<int> rowBlockEvents READ rowBlockEvents NOTIFY updated)
    QList<int> rowCounts() const;
    QList<double> rowDeviations() const;
    QList<int> rowStates() const;
    QList<double> rowSessionAvg() const;
    QList<double> rowBlockedSeconds() const;
    QList<int> rowBlockEvents() const;

    // журнал событий, новые первыми; списки одной длины
    Q_PROPERTY(QStringList eventTimes READ eventTimes NOTIFY eventsChanged)
    Q_PROPERTY(QStringList eventTypes READ eventTypes NOTIFY eventsChanged) // "blocked" / "recovered"
    Q_PROPERTY(QList<int> eventRows READ eventRows NOTIFY eventsChanged)    // номер ряда с 1
    Q_PROPERTY(QList<double> eventDurations READ eventDurations NOTIFY eventsChanged)
    QStringList eventTimes() const;
    QStringList eventTypes() const;
    QList<int> eventRows() const;
    QList<double> eventDurations() const;

    // история снимков за последние seconds секунд, старые первыми, плоско по HISTORY_STRIDE:
    // [секунд назад (<= 0), avg, min, max, cv, blocked, ...]
    static constexpr int HISTORY_STRIDE = 6;
    Q_INVOKABLE QList<double> historyFlat(int seconds) const;
    // плотность по рядам за последние seconds секунд, старые первыми:
    // [число рядов n, кадр0[0..n-1], кадр1[0..n-1], ...]
    Q_INVOKABLE QList<int> rowHistoryFlat(int seconds) const;
    // плотность ряда row (с 0) за последние 120 с, старые первыми
    Q_INVOKABLE QList<int> rowTrend(int row) const;
    Q_INVOKABLE void resetSession();

    // тестовый генератор PGN 244 для отладки без модуля (не сохраняется)
    SIMPLE_BINDABLE_PROPERTY(bool, testMode)

    double current_speed;

signals:
    void updated();          // пришёл новый снимок статистики (~1 Гц)
    void eventsChanged();
    void blockageEvent(int row, const QString &type);

public slots:
    void onBlockageDataReady(const PGNParser::ParsedData& data);
    void statistics();
    void onStatisticsReady(const BlockageStats &stats);

private:
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_avg, 0, &Blockage::avgChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_min1, 0, &Blockage::min1Changed)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_min2, 0, &Blockage::min2Changed)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_max, 0, &Blockage::maxChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_min1_i, 0 ,&Blockage::min1_iChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_min2_i, 0, &Blockage::min2_iChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_max_i, 0, &Blockage::max_iChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_blocked, 0, &Blockage::blockedChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_timeout, 5000, &Blockage::timeoutChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_median, 0, &Blockage::medianChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_stdDev, 0, &Blockage::stdDevChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_cv, 0, &Blockage::cvChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_uniformity, 0, &Blockage::uniformityChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_highRows, 0, &Blockage::highRowsChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_numRows, 0, &Blockage::numRowsChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_speed, 0, &Blockage::speedChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, bool, m_isMoving, false, &Blockage::isMovingChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_sessionSeconds, 0, &Blockage::sessionSecondsChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_sessionBlockedSeconds, 0, &Blockage::sessionBlockedSecondsChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, int, m_sessionEvents, 0, &Blockage::sessionEventsChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_sessionMissedArea, 0, &Blockage::sessionMissedAreaChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, double, m_sessionAvgCv, 0, &Blockage::sessionAvgCvChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Blockage, bool, m_testMode, false, &Blockage::testModeChanged)

    QTimer m_testTimer;
    QVector<int> m_testDropRows;     // ряды с имитацией забивания
    QVector<int> m_testDropLeft;     // сколько тиков ещё длится забивание
    void generateTestData();

    struct HistorySample {
        qint64 t;
        double avg;
        int min;
        int max;
        double cv;
        int blocked;
        double speed;
    };

    static constexpr int HISTORY_SIZE = 600;      // 10 минут при 1 Гц
    static constexpr int ROW_HISTORY_SIZE = 120;  // 2 минуты по рядам
    static constexpr int EVENTS_SIZE = 50;

    QVector<HistorySample> m_history;
    QVector<QVector<int>> m_rowHistory;
    QElapsedTimer m_lastSample;
    QElapsedTimer m_lastHistory;

    // по рядам за сессию
    QVector<double> m_rowSum;          // Σ count·dt
    QVector<double> m_rowBlockedSec;
    QVector<double> m_rowLowRun;       // длительность текущего провала
    QVector<int> m_rowEvents;
    double m_cvSum = 0;                // Σ cv·dt

    struct Event {
        QString time;
        QString type;
        int row;
        double duration;
    };
    QVector<Event> m_events;
    void addEvent(int row, const QString &type, double duration);

    QTimer updateTimeout;
    QElapsedTimer lastUpdate;

    QThread *m_workerThread = nullptr;
    BlockageWorker *m_worker = nullptr;
};
#endif // BLOCKAGE_H
