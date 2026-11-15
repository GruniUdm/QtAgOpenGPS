#include "blockage.h"
#include "agioservice.h"
#include "pgnparser.h"
#include <QCoreApplication>
#include <QMutexLocker>
#include <QDateTime>
#include <algorithm>
#include <QRandomGenerator>

Q_LOGGING_CATEGORY (blockage_log, "backend.qtagopengps")

Blockage *Blockage::s_instance = nullptr;
QMutex Blockage::s_mutex;
bool Blockage::s_cpp_created = false;

Blockage::Blockage(QObject *parent)
    : QObject{parent}
{
    m_blockageModel = new BlockageModel(this);

    qRegisterMetaType<BlockageStats>("BlockageStats");

    m_workerThread = new QThread();
    m_worker = new BlockageWorker();

    m_worker->setThread(m_workerThread);

    QObject::connect(m_workerThread, &QThread::started,
            m_worker, &BlockageWorker::processStatistics, Qt::QueuedConnection);

    QObject::connect(AgIOService::instance(), &AgIOService::blockageDataReady,
            m_worker, &BlockageWorker::onBlockageDataReady, Qt::QueuedConnection);

    QObject::connect(m_worker, &BlockageWorker::statisticsReady,
            this, &Blockage::onStatisticsReady, Qt::QueuedConnection);

    m_workerThread->start();

    m_testTimer.setInterval(250);
    connect(&m_testTimer, &QTimer::timeout, this, &Blockage::generateTestData);
    connect(this, &Blockage::testModeChanged, this, [this]() {
        m_worker->setIgnoreModule(m_testMode);
        if (m_testMode) {
            m_testTimer.start();
        } else {
            m_testTimer.stop();
            m_testDropRows.clear();
            m_testDropLeft.clear();
            setSpeed(current_speed);
        }
    });
}

Blockage::~Blockage()
{
    if (m_workerThread) {
        m_workerThread->quit();
        m_workerThread->wait();
        delete m_worker;
        delete m_workerThread;
    }
}

Blockage *Blockage::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new Blockage();
        qDebug(blockage_log) << "Blockage singleton created by C++ code.";
        s_cpp_created = true;
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

Blockage *Blockage::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if(!s_instance) {
        s_instance = new Blockage();
        qDebug(blockage_log) << "Blockage singleton created by QML engine.";
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}

void Blockage::onBlockageDataReady(const PGNParser::ParsedData &data)
{
}

void Blockage::statistics(){
}

void Blockage::setSpeed(double speed) {
    current_speed = speed;
    if (m_worker) {
        // в тестовом режиме на стоящем тракторе имитируем движение
        m_worker->setSpeed(m_testMode && speed == 0 ? 8.0 : speed);
    }
}

void Blockage::generateTestData()
{
    SettingsManager *sm = SettingsManager::instance();
    const int moduleRows[4] = {sm->seed_blockRow1(), sm->seed_blockRow2(),
                               sm->seed_blockRow3(), sm->seed_blockRow4()};
    const int numRows = sm->seed_numRows();
    const double toolWidth = sm->vehicle_toolWidth();
    if (numRows <= 0 || toolWidth <= 0) return;

    setSpeed(current_speed);
    const double speed = current_speed != 0 ? current_speed : 8.0;
    const double rowWidth = toolWidth / numRows;
    // целевая плотность посередине между порогами
    const double target = (sm->seed_blockCountMin() + sm->seed_blockCountMax()) / 2.0;
    QRandomGenerator *rnd = QRandomGenerator::global();

    // изредка "забиваем" случайный ряд на 2–8 с
    if (rnd->bounded(100) < 3) {
        m_testDropRows.append(rnd->bounded(numRows));
        m_testDropLeft.append(8 + rnd->bounded(24));
    }

    int row = 0;
    for (int module = 0; module < 4; module++) {
        for (int i = 0; i < moduleRows[module] && i < 16 && row < numRows; i++, row++) {
            double k = 1.0 + (rnd->generateDouble() - 0.5) * 0.3;
            if (row % 7 == 3) k *= 0.8;   // постоянно "слабый" ряд
            if (m_testDropRows.contains(row)) k = rnd->generateDouble() * 0.1;
            // обратная формула BlockageWorker: count = value * 7.2 / rowWidth / speed
            int value = static_cast<int>(target * k * rowWidth * speed / 7.2);

            PGNParser::ParsedData d;
            d.isValid = true;
            d.pgnNumber = 244;
            d.blockagesection[0] = module;
            d.blockagesection[1] = i;
            d.blockagesection[2] = value;
            QMetaObject::invokeMethod(m_worker, [w = m_worker, d]() { w->onTestDataReady(d); },
                                      Qt::QueuedConnection);
        }
    }

    for (int j = m_testDropLeft.count() - 1; j >= 0; j--) {
        if (--m_testDropLeft[j] <= 0) {
            m_testDropLeft.removeAt(j);
            m_testDropRows.removeAt(j);
        }
    }
}

void Blockage::onStatisticsReady(const BlockageStats &stats)
{
    m_speed = stats.speed;

    if (!stats.moving) {
        // стоим: последние значения остаются на экране, сессия не накапливается
        m_isMoving = false;
        m_lastSample.invalidate();
        emit updated();
        return;
    }

    // processStatistics вызывается и по таймеру, и по приходу данных,
    // поэтому накапливаем по реальному интервалу, а не по числу снимков
    double dt = m_lastSample.isValid() ? std::min<qint64>(m_lastSample.elapsed(), 2000) / 1000.0 : 0;
    m_lastSample.restart();
    m_isMoving = true;

    QVector<BlockageModel::Row> rows = stats.rows;
    const int n = rows.count();

    if (m_rowSum.count() != n) {
        // сменилось число рядов: по рядам начинаем заново
        m_rowSum.fill(0, n);
        m_rowBlockedSec.fill(0, n);
        m_rowLowRun.fill(0, n);
        m_rowEvents.fill(0, n);
        m_rowHistory.clear();
    }

    m_sessionSeconds = m_sessionSeconds + dt;
    if (stats.blocked > 0)
        m_sessionBlockedSeconds = m_sessionBlockedSeconds + dt;
    m_cvSum += stats.cv * dt;
    m_sessionAvgCv = m_sessionSeconds > 0 ? m_cvSum / m_sessionSeconds : stats.cv;

    // провал короче seed_blockEventDelay не считается событием
    const double eventDelay = std::max(1, SettingsManager::instance()->seed_blockEventDelay());

    double missed = 0;
    for (int i = 0; i < n; i++) {
        BlockageModel::Row &r = rows[i];
        m_rowSum[i] += r.count * dt;

        if (r.state == 1) {
            double prevRun = m_rowLowRun[i];
            m_rowLowRun[i] += dt;
            m_rowBlockedSec[i] += dt;
            // пропущенная площадь: ширина ряда × пройденный путь, км/ч → м/с
            missed += stats.rowWidth * stats.speed / 3.6 * dt;
            if (prevRun < eventDelay && m_rowLowRun[i] >= eventDelay) {
                m_rowEvents[i]++;
                m_sessionEvents = m_sessionEvents + 1;
                addEvent(i, QStringLiteral("blocked"), m_rowLowRun[i]);
            }
        } else {
            if (m_rowLowRun[i] >= eventDelay)
                addEvent(i, QStringLiteral("recovered"), m_rowLowRun[i]);
            m_rowLowRun[i] = 0;
        }

        r.sessionAvg = m_sessionSeconds > 0 ? m_rowSum[i] / m_sessionSeconds : r.count;
        r.blockedSeconds = m_rowBlockedSec[i];
        r.blockEvents = m_rowEvents[i];
    }
    m_sessionMissedArea = m_sessionMissedArea + missed;

    if (!m_lastHistory.isValid() || m_lastHistory.elapsed() >= 900) {
        m_lastHistory.restart();
        m_history.append({QDateTime::currentMSecsSinceEpoch(), stats.avg, stats.min1, stats.max,
                          stats.cv, stats.blocked, stats.speed});
        if (m_history.count() > HISTORY_SIZE)
            m_history.remove(0, m_history.count() - HISTORY_SIZE);

        QVector<int> counts;
        counts.reserve(n);
        for (const auto &r : rows) counts.append(r.count);
        m_rowHistory.append(counts);
        if (m_rowHistory.count() > ROW_HISTORY_SIZE)
            m_rowHistory.remove(0, m_rowHistory.count() - ROW_HISTORY_SIZE);
    }

    m_blockageModel->updateRows(rows);

    m_avg = stats.avg;
    m_min1 = stats.min1;
    m_min2 = stats.min2;
    m_max = stats.max;
    m_min1_i = stats.min1_i;
    m_min2_i = stats.min2_i;
    m_max_i = stats.max_i;
    m_blocked = stats.blocked;
    m_median = stats.median;
    m_stdDev = stats.stdDev;
    m_cv = stats.cv;
    m_uniformity = std::max(0.0, 100.0 - stats.cv);
    m_highRows = stats.highRows;
    m_numRows = n;

    emit updated();
}

void Blockage::addEvent(int row, const QString &type, double duration)
{
    m_events.prepend({QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")), type, row + 1, duration});
    while (m_events.count() > EVENTS_SIZE)
        m_events.removeLast();
    emit eventsChanged();
    emit blockageEvent(row, type);
}

QList<int> Blockage::rowCounts() const
{
    QList<int> list;
    for (const auto &r : m_blockageModel->rows) list.append(r.count);
    return list;
}

QList<double> Blockage::rowDeviations() const
{
    QList<double> list;
    for (const auto &r : m_blockageModel->rows) list.append(r.deviation);
    return list;
}

QList<int> Blockage::rowStates() const
{
    QList<int> list;
    for (const auto &r : m_blockageModel->rows) list.append(r.state);
    return list;
}

QList<double> Blockage::rowSessionAvg() const
{
    QList<double> list;
    for (const auto &r : m_blockageModel->rows) list.append(r.sessionAvg);
    return list;
}

QList<double> Blockage::rowBlockedSeconds() const
{
    QList<double> list;
    for (const auto &r : m_blockageModel->rows) list.append(r.blockedSeconds);
    return list;
}

QList<int> Blockage::rowBlockEvents() const
{
    QList<int> list;
    for (const auto &r : m_blockageModel->rows) list.append(r.blockEvents);
    return list;
}

QStringList Blockage::eventTimes() const
{
    QStringList list;
    for (const auto &e : m_events) list.append(e.time);
    return list;
}

QStringList Blockage::eventTypes() const
{
    QStringList list;
    for (const auto &e : m_events) list.append(e.type);
    return list;
}

QList<int> Blockage::eventRows() const
{
    QList<int> list;
    for (const auto &e : m_events) list.append(e.row);
    return list;
}

QList<double> Blockage::eventDurations() const
{
    QList<double> list;
    for (const auto &e : m_events) list.append(e.duration);
    return list;
}

QList<double> Blockage::historyFlat(int seconds) const
{
    QList<double> list;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 from = now - qint64(seconds) * 1000;
    for (const auto &h : m_history) {
        if (h.t < from) continue;
        list << (h.t - now) / 1000.0 << h.avg << h.min << h.max << h.cv << h.blocked;
    }
    return list;
}

QList<int> Blockage::rowHistoryFlat(int seconds) const
{
    QList<int> list;
    const int n = m_rowHistory.isEmpty() ? 0 : m_rowHistory.last().count();
    list.append(n);
    const int start = std::max(0, int(m_rowHistory.count()) - seconds);
    for (int i = start; i < m_rowHistory.count(); i++) {
        const auto &frame = m_rowHistory[i];
        for (int k = 0; k < n; k++)
            list.append(k < frame.count() ? frame[k] : 0);
    }
    return list;
}

QList<int> Blockage::rowTrend(int row) const
{
    QList<int> list;
    for (const auto &frame : m_rowHistory)
        list.append(row >= 0 && row < frame.count() ? frame[row] : 0);
    return list;
}

void Blockage::resetSession()
{
    m_history.clear();
    m_rowHistory.clear();
    m_rowSum.clear();
    m_rowBlockedSec.clear();
    m_rowLowRun.clear();
    m_rowEvents.clear();
    m_cvSum = 0;
    m_lastSample.invalidate();
    m_lastHistory.invalidate();

    m_sessionSeconds = 0;
    m_sessionBlockedSeconds = 0;
    m_sessionEvents = 0;
    m_sessionMissedArea = 0;
    m_sessionAvgCv = 0;

    m_events.clear();
    emit eventsChanged();
    emit updated();
}
