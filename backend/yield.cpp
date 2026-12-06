#include "yield.h"
#include "agioservice.h"
#include "backend/backend.h"
#include "backend/fieldstore.h"
#include "settingsmanager.h"
#include "layerservice.h"
#include "cvehicle.h"
#include "cpgn.h"
#include "formgps.h"
#include "cnmea.h"
#include <QCoreApplication>
#include <QMutexLocker>
#include <QLoggingCategory>
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <QDir>
#include <QStandardPaths>

Q_LOGGING_CATEGORY(yield_log, "backend.yield")

void Yield::writeDiagnostics(const QString &msg)
{
    QString dirPath;
#ifdef __ANDROID__
    dirPath = "/storage/emulated/0/Documents/" + QCoreApplication::applicationName();
#else
    dirPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
              + "/" + QCoreApplication::applicationName();
#endif

    QDir().mkpath(dirPath);
    QFile file(dirPath + "/YieldDiagnostics.txt");
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&file);
        out << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz")
            << " " << msg << "\n";
    }
}

Yield *Yield::s_instance = nullptr;
QMutex Yield::s_mutex;
bool Yield::s_cpp_created = false;

Yield::Yield(QObject *parent)
    : QObject{parent}
{
    // Create yield overlay layer
    m_yieldLayerId = LayerService::instance()->createLayer("Yield");
    // Yield layer always 100% visible
    LayerService::instance()->setLayerAlpha(m_yieldLayerId, 1.0);
    // Draw yield above the coverage (sections) layer
    LayerService::instance()->setLayerZOrder(m_yieldLayerId, 10);

    QObject::connect(AgIOService::instance(), &AgIOService::yieldDataReady,
            this, &Yield::onYieldDataReady, Qt::QueuedConnection);

    m_currentCropIndex = qBound(0, SettingsManager::instance()->yield_currentCrop(), 3);

    for (int i = 0; i < 4; ++i) {
        switch (i) {
        case 0:
            QObject::connect(SettingsManager::instance(), &SettingsManager::yield_confCrop0Changed,
                    this, [this]() { m_effectiveWidth = 0.0; recalculateAll(); });
            break;
        case 1:
            QObject::connect(SettingsManager::instance(), &SettingsManager::yield_confCrop1Changed,
                    this, [this]() { m_effectiveWidth = 0.0; recalculateAll(); });
            break;
        case 2:
            QObject::connect(SettingsManager::instance(), &SettingsManager::yield_confCrop2Changed,
                    this, [this]() { m_effectiveWidth = 0.0; recalculateAll(); });
            break;
        case 3:
            QObject::connect(SettingsManager::instance(), &SettingsManager::yield_confCrop3Changed,
                    this, [this]() { m_effectiveWidth = 0.0; recalculateAll(); });
            break;
        }
    }
    QObject::connect(SettingsManager::instance(), &SettingsManager::yield_currentCropChanged,
            this, [this]() {
        int idx = qBound(0, SettingsManager::instance()->yield_currentCrop(), 3);
        if (idx != m_currentCropIndex) {
            m_currentCropIndex = idx;
            emit currentCropIndexChanged();
            recalculateAll();
        }
    });
    QObject::connect(SettingsManager::instance(), &SettingsManager::yield_colorStopsChanged,
            this, [this]() { loadColorStops(); recalculateAll(); });
    QObject::connect(SettingsManager::instance(), &SettingsManager::yield_isOnChanged,
            this, [this]() {
        bool on = SettingsManager::instance()->yield_isOn();
        if (!on) {
            // Reset so re-enabling yield doesn't report a false count gap, and
            // clear the delay window/pending strips from the previous session.
            m_lastProcessedPulseCount = -1;
            m_zeroSpeedCounts = 0;
            m_windowCount = 0;
            m_windowHead = 0;
            m_lastDrawnSections.clear();
            LayerService::instance()->flushPendingSections(m_yieldLayerId);
        }
        //writeDiagnostics(QStringLiteral("yield_isOn = %1").arg(on ? "true" : "false"));
        LayerService::instance()->setLayerVisible(m_yieldLayerId, on);
    });

    loadColorStops();

    // Initial visibility
    LayerService::instance()->setLayerVisible(m_yieldLayerId,
        SettingsManager::instance()->yield_isOn());
}

Yield::~Yield() = default;

Yield *Yield::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new Yield();
        qDebug(yield_log) << "Yield singleton created by C++ code.";
        s_cpp_created = true;
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

Yield *Yield::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new Yield();
        qDebug(yield_log) << "Yield singleton created by QML engine.";
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }
    return s_instance;
}

void Yield::loadColorStops() {
    m_colorStops.clear();
    QString stopsStr = SettingsManager::instance()->yield_colorStops();
    const QStringList parts = stopsStr.split(',', Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QStringList kv = part.split(':', Qt::SkipEmptyParts);
        if (kv.size() == 2) {
            bool okVal = false, okColor = false;
            double val = kv[0].toDouble(&okVal);
            int argb = kv[1].toInt(&okColor);
            if (okVal && okColor) {
                YieldColorStop stop;
                stop.value = val;
                stop.color = QColor::fromRgba(static_cast<unsigned>(argb));
                m_colorStops.append(stop);
            }
        }
    }

    std::sort(m_colorStops.begin(), m_colorStops.end(),
              [](const YieldColorStop &a, const YieldColorStop &b) {
                  return a.value < b.value;
              });
}

QColor Yield::colorForYield(double yieldCenHa) const {
    if (m_colorStops.isEmpty())
        return QColor(0, 200, 0, 180);

    if (yieldCenHa <= m_colorStops.first().value)
        return m_colorStops.first().color;

    if (yieldCenHa >= m_colorStops.last().value)
        return m_colorStops.last().color;

    for (int i = 0; i < m_colorStops.size() - 1; ++i) {
        const YieldColorStop &lo = m_colorStops[i];
        const YieldColorStop &hi = m_colorStops[i + 1];
        if (yieldCenHa >= lo.value && yieldCenHa < hi.value)
            return hi.color;
    }
    return m_colorStops.last().color;
}

void Yield::setCurrentCropIndex(int index)
{
    index = qBound(0, index, 3);
    if (index == m_currentCropIndex)
        return;
    m_currentCropIndex = index;
    SettingsManager::instance()->setYield_currentCrop(index);
    emit currentCropIndexChanged();
    recalculateAll();
}

int Yield::activeSensorFactor() const
{
    const QVector<int> cfg = confCrop(m_currentCropIndex);
    return cfg.size() > 0 ? cfg[0] : 1;
}

int Yield::activeTestWeight() const
{
    const QVector<int> cfg = confCrop(m_currentCropIndex);
    return cfg.size() > 1 ? cfg[1] : 750;
}

QVector<int> Yield::confCrop(int index) const
{
    SettingsManager *sm = SettingsManager::instance();
    switch (index) {
    case 0: return sm->yield_confCrop0();
    case 1: return sm->yield_confCrop1();
    case 2: return sm->yield_confCrop2();
    case 3: return sm->yield_confCrop3();
    default: return QVector<int>();
    }
}

void Yield::setActiveConfCrop(const QVector<int> &cfg)
{
    SettingsManager *sm = SettingsManager::instance();
    switch (m_currentCropIndex) {
    case 0: sm->setYield_confCrop0(cfg); break;
    case 1: sm->setYield_confCrop1(cfg); break;
    case 2: sm->setYield_confCrop2(cfg); break;
    case 3: sm->setYield_confCrop3(cfg); break;
    default: break;
    }
}

void Yield::onYieldDataReady(const PGNParser::ParsedData &data) {
    // Always update calStatus/loadDirty (even when yield display is off)
    set_calStatus(data.yieldCalStatus);
    set_loadDirty(qBound(0, data.yieldLoadDirty, 100));
    qCDebug(yield_log) << "onYieldDataReady: calStatus=0x"
                       << Qt::hex << data.yieldCalStatus << Qt::dec
                       << "loadDirty=" << data.yieldLoadDirty;

    m_yieldFrames++;  // every PGN 223 packet received (incl. 8x repeats per 2 s count)

    if (!SettingsManager::instance()->yield_isOn())
        return;

    Backend *be = Backend::instance();
    if (!be)
        return;

    int pulseCount = data.yieldPulseCount;
    double periodMs = data.yieldPeriodMs;
    double lowTimeMs = data.yieldLowTimeMs;

    if (periodMs <= 0.0)
        return;

    double speedKph = be->fixFrame().speedKph;
    if (speedKph <= 0.0)
        speedKph = CVehicle::instance()->avgSpeed();

    // Snapshot the current tool geometry + speed into the 4 Hz ring buffer on
    // EVERY packet (the module repeats the same count ~8x at 250 ms), so the
    // buffer stays dense enough to look up the exact state at the cut moment.
    QVector<YieldDrawCmd> cmds;
    double activeWidthM = 0.0;
    if (FormGPS *fp = FormGPS::instance()) {
        CTool &tool = fp->tool;
        for (int j = 0; j < tool.triStrip.count(); ++j) {
            if (!tool.triStrip[j].isDrawing)
                continue;
            const int startSection = tool.triStrip[j].currentStartSectionNum;
            const int endSection = tool.triStrip[j].currentEndSectionNum;
            YieldDrawCmd cmd;
            if (endSection > startSection) {
                cmd.type = 1;
                cmd.index = j;
                cmd.startSection = startSection;
                cmd.endSection = endSection;
                cmd.left = tool.section[startSection].leftPoint;
                cmd.right = tool.section[endSection].rightPoint;
            } else {
                cmd.type = 0;
                cmd.index = startSection;
                cmd.startSection = 0;
                cmd.endSection = 0;
                cmd.left = tool.section[startSection].leftPoint;
                cmd.right = tool.section[startSection].rightPoint;
            }
            activeWidthM += (cmd.right - cmd.left).length();
            cmds.append(cmd);
        }
    }
    pushWindowSample(QDateTime::currentMSecsSinceEpoch(), speedKph, activeWidthM, cmds);

    // De-dup: same ID = same measurement re-broadcast via UDP
    if (pulseCount == m_lastProcessedPulseCount)
        return;

    // Diagnostics: detect missed pulse counts (lost CAN/UDP frames).
    // The module repeats the same count ~8x (250 ms) and increments it every 2 s,
    // so a skip > 1 means whole 2-second counts never arrived. If speed is ~0 the
    // skip is expected (records intentionally not stored while stopped/no GPS).
    if (m_lastProcessedPulseCount >= 0) {
        int diff = pulseCount - m_lastProcessedPulseCount;
        if (pulseCount < m_lastProcessedPulseCount)   // 16-bit wrap-around
            diff = pulseCount + 65536 - m_lastProcessedPulseCount;

        if (diff > 1) {
            int lostCounts = diff - 1;
            // A gap is a real hole in the coverage: never sweep a quad across it.
            gridResetChains();
            QString msg = QStringLiteral("count gap: %1 count(s) (~%2 s) skipped: %3 -> %4, speed=%5 km/h, frames=%6")
                              .arg(lostCounts)
                              .arg(lostCounts * 2.0, 0, 'f', 1)
                              .arg(m_lastProcessedPulseCount)
                              .arg(pulseCount)
                              .arg(speedKph, 0, 'f', 1)
                              .arg(m_yieldFrames);
            if (speedKph < MIN_YIELD_SPEED_KPH) {
                m_zeroSpeedCounts += lostCounts;
                qCWarning(yield_log).noquote() << msg << "(likely stopped, not CAN loss)";
            } else {
                m_zeroSpeedCounts = 0;
                qCWarning(yield_log).noquote() << msg << "(likely CAN/UDP packet loss)";
            }
            writeDiagnostics(msg);
        } else {
            m_zeroSpeedCounts = 0;
        }
    }
    m_lastProcessedPulseCount = pulseCount;

    // Diagnostics: log the processed sequence to file (1 line per 2 s count)
    QString recLine = QStringLiteral("count=%1 period=%2ms low=%3ms speed=%4 km/h load=%5% calStatus=0x%6")
                          .arg(pulseCount)
                          .arg(periodMs, 0, 'f', 0)
                          .arg(lowTimeMs, 0, 'f', 0)
                          .arg(speedKph, 0, 'f', 1)
                          .arg(data.yieldLoadDirty)
                          .arg(data.yieldCalStatus, 2, 16, QLatin1Char('0'));
    //writeDiagnostics(recLine);

    qCDebug(yield_log) << "onYieldDataReady: pulseCount=" << pulseCount
                       << "periodMs=" << periodMs
                       << "lowTimeMs=" << lowTimeMs
                       << "loadDirty=" << data.yieldLoadDirty
                       << "speedKph=" << speedKph;

    processCount(pulseCount, periodMs, lowTimeMs, QDateTime::currentMSecsSinceEpoch());
}

void Yield::pushWindowSample(qint64 ts, double speedKph, double activeWidthM,
                             const QVector<YieldDrawCmd> &cmds)
{
    m_window[m_windowHead].ts = ts;
    m_window[m_windowHead].speedKph = speedKph;
    m_window[m_windowHead].activeWidthM = activeWidthM;
    m_window[m_windowHead].cmds = cmds;
    m_windowHead = (m_windowHead + 1) % WINDOW_BUFFER_CAPACITY;
    if (m_windowCount < WINDOW_BUFFER_CAPACITY)
        m_windowCount++;
}

bool Yield::windowStateForCut(qint64 cutTimeMs, double periodMs,
                              double &avgSpeedKph, double &patchAreaM2, int &cutSampleIndex) const
{
    if (m_windowCount == 0)
        return false;

    const qint64 cutStartMs = cutTimeMs - static_cast<qint64>(periodMs);

    double area = 0.0;
    double speedSum = 0.0;
    int speedCount = 0;
    qint64 coveredMs = 0;
    qint64 prevTs = LLONG_MIN;
    int bestIdx = -1;
    qint64 bestDiff = LLONG_MAX;
    double lastWinSpeed = 0.0;
    double lastWinWidth = 0.0;
    qint64 lastWinTs = LLONG_MIN;

    const int oldest = (m_windowHead - m_windowCount + WINDOW_BUFFER_CAPACITY) % WINDOW_BUFFER_CAPACITY;
    for (int n = 0; n < m_windowCount; ++n) {
        const int idx = (oldest + n) % WINDOW_BUFFER_CAPACITY;
        const WindowSample &s = m_window[idx];

        const qint64 diff = qAbs(s.ts - cutTimeMs);
        if (diff < bestDiff) {
            bestDiff = diff;
            bestIdx = idx;
        }

        if (s.ts > cutTimeMs)
            break;   // samples are time-ordered: anything newer is past the cut moment

        if (s.ts >= cutStartMs) {
            speedSum += s.speedKph;
            speedCount++;
            if (prevTs != LLONG_MIN) {
                const qint64 segStartMs = qMax(prevTs, cutStartMs);
                if (s.ts > segStartMs) {
                    area += (s.speedKph / 3.6) * s.activeWidthM * (s.ts - segStartMs) / 1000.0;
                    coveredMs += s.ts - segStartMs;
                }
            }
            lastWinSpeed = s.speedKph;
            lastWinWidth = s.activeWidthM;
            lastWinTs = s.ts;
        }
        prevTs = s.ts;
    }

    // Integrate the tail from the last in-window sample up to the cut moment.
    if (lastWinTs != LLONG_MIN && lastWinTs < cutTimeMs) {
        area += (lastWinSpeed / 3.6) * lastWinWidth * (cutTimeMs - lastWinTs) / 1000.0;
        coveredMs += cutTimeMs - lastWinTs;
    }

    if (bestIdx < 0 || coveredMs < periodMs / 2.0)
        return false;

    cutSampleIndex = bestIdx;
    avgSpeedKph = speedCount > 0 ? speedSum / speedCount : m_window[bestIdx].speedKph;
    patchAreaM2 = area;
    return true;
}

void Yield::processCount(int pulseCount, double periodMs, double lowTimeMs, qint64 nowMs)
{
    // Physical time grain travels from the header to the flow sensor. The count
    // read at T corresponds to grain cut at (T - delay).
    const int delayMs = SettingsManager::instance()->yield_delayTime() * 1000;
    const qint64 cutTimeMs = nowMs - delayMs;

    double avgSpeedKph = 0.0;
    double patchAreaM2 = 0.0;
    int cutIdx = -1;
    if (!windowStateForCut(cutTimeMs, periodMs, avgSpeedKph, patchAreaM2, cutIdx)) {
        // Not enough samples around the cut window (startup, data gaps) - drop count.
        // Nothing was swept, so the next accepted measurement must not extend a
        // quad back to the strip before this gap.
        gridResetChains();
        set_massFlow(0.0);
        set_yieldCenHa(0.0);
        return;
    }

    m_currentPulseCount = pulseCount;
    m_currentPeriodMs = periodMs;
    m_currentLowTimeMs = lowTimeMs;
    m_currentSpeedKph = avgSpeedKph;

    // Gate on the average speed over the cut window, not the instantaneous fix.
    if (avgSpeedKph < MIN_YIELD_SPEED_KPH) {
        // Machine stood still: no ground swept, so break the strips here too.
        gridResetChains();
        set_massFlow(0.0);
        set_yieldCenHa(0.0);
        return;
    }

    const double periodSec = periodMs / 1000.0;
    const double lowTimeSec = lowTimeMs / 1000.0;
    const double sensorFactor = activeSensorFactor();
    const double testWeight = activeTestWeight();

    const double patchVolumeL = lowTimeSec * sensorFactor;
    const double patchMassKg = patchVolumeL * testWeight / 1000.0;
    const double massFlowKgS = patchMassKg / periodSec;
    const double yieldCenHa = patchAreaM2 > 0.0 ? (patchMassKg / patchAreaM2) * 100.0 : 0.0;

    // Accumulate total yield (centners). Only covered area counts: with no
    // section drawing the window area is 0 and the mass contributes nothing.
    const double patchCentners = patchAreaM2 > 0.0 ? patchMassKg / 100.0 : 0.0;
    set_totalYield(m_totalYield + patchCentners);

    // Accumulate covered area (hectares) for the field average yield.
    if (patchAreaM2 > 0.0)
        set_totalAreaHa(m_totalAreaHa + patchAreaM2 / 10000.0);

    // Calibration: accumulate lowTime (seconds of sensor coverage).
    // Paused while waiting for the actual harvested weight of the full bunker,
    // so the factor isn't skewed by grain cut after the bunker was full.
    if (m_calibrationActive && !m_calibrationPaused) {
        m_calibrationAccumLowTime += lowTimeSec;
        emit calibrationAccumLowTimeChanged();
    }

    set_patchLowTimeMs(lowTimeMs);
    set_massFlow(massFlowKgS);
    set_yieldCenHa(yieldCenHa);

    // Draw the patch immediately with the geometry at the cut moment.
    drawPatch(m_window[cutIdx].cmds, yieldCenHa);

    YieldRecord rec;
    rec.pulseCount = pulseCount;
    rec.periodMs = periodMs;
    rec.lowTimeMs = lowTimeMs;
    rec.speedKph = avgSpeedKph;
    rec.captureMs = cutTimeMs;
    rec.yieldCenHa = yieldCenHa;
    rec.patchAreaM2 = patchAreaM2;
    rec.massKg = patchMassKg;
    rec.cmds = m_window[cutIdx].cmds;
    m_records.append(rec);
    m_lastRecordedPulseCount = pulseCount;

    qCDebug(yield_log) << "processCount: patchArea=" << patchAreaM2
                       << "patchMass=" << patchMassKg
                       << "yieldCenHa=" << yieldCenHa
                       << "avgSpeed=" << avgSpeedKph
                       << "width=" << m_window[cutIdx].activeWidthM
                       << "delayMs=" << delayMs;
}

void Yield::gridClear()
{
    m_grid.clear();
    gridResetChains();
    gridPublish();
}

void Yield::gridResetChains()
{
    m_gridChainSection.clear();
    m_gridChainZone.clear();
}

void Yield::gridAddQuad(const QVector3D &prevLeft, const QVector3D &prevRight,
                        const QVector3D &left, const QVector3D &right)
{
    m_grid.addQuad(prevLeft.x(), prevLeft.y(), prevRight.x(), prevRight.y(),
                   right.x(), right.y(), left.x(), left.y());
}

void Yield::gridJoin(YieldStripChain &chain, const QVector3D &left, const QVector3D &right)
{
    if (chain.has)
        gridAddQuad(chain.left, chain.right, left, right);
    chain.left = left;
    chain.right = right;
    chain.has = true;
}

void Yield::gridPublish()
{
    set_appliedAreaHa(m_grid.uniqueAreaM2() / 10000.0);
    set_overlapAreaHa(m_grid.overlapAreaM2() / 10000.0);
    set_overlapPercent(m_grid.overlapPercent());
}

void Yield::drawPatch(const QVector<YieldDrawCmd> &cmds, double yieldCenHa)
{
    // One measurement is one pass over the ground: quads swept now are counted
    // against ground covered by earlier measurements.
    m_grid.beginPass();

    QSet<int> active;
    for (const YieldDrawCmd &cmd : cmds) {
        if (cmd.type == 1) {
            for (int s = cmd.startSection; s <= cmd.endSection; ++s)
                active.insert(s);
        } else {
            active.insert(cmd.index);
        }
    }

    if (active != m_lastDrawnSections) {
        // The covered section set changed (or became empty): flush pending layer
        // strips so re-entry never connects quads across a gap.
        LayerService::instance()->flushPendingSections(m_yieldLayerId);
        m_lastDrawnSections = active;
        gridResetChains();
    }

    if (cmds.isEmpty())
        return;

    QColor color = colorForYield(yieldCenHa);
    color.setAlpha(255);

    for (const YieldDrawCmd &cmd : cmds) {
        if (cmd.type == 1) {
            LayerService::instance()->addZoneVertices(
                cmd.index, cmd.startSection, cmd.endSection,
                cmd.left, cmd.right, color, m_yieldLayerId);
            gridJoin(m_gridChainZone[cmd.index], cmd.left, cmd.right);
        } else {
            LayerService::instance()->addSectionVertices(
                cmd.index, cmd.left, cmd.right, color, m_yieldLayerId);
            gridJoin(m_gridChainSection[cmd.index], cmd.left, cmd.right);
        }
    }
    gridPublish();
}

void Yield::startCalibration() {
    m_calibrationActive = true;
    m_calibrationPaused = false;
    m_calibrationAccumLowTime = 0.0;
    set_massFlow(0.0);
    set_yieldCenHa(0.0);
    set_totalYield(0.0);
    emit calibrationActiveChanged();
    emit calibrationPausedChanged();
    emit calibrationAccumLowTimeChanged();
    qCDebug(yield_log) << "Calibration started";
}

void Yield::pauseCalibration() {
    if (!m_calibrationActive || m_calibrationPaused)
        return;
    m_calibrationPaused = true;
    emit calibrationPausedChanged();
    qCDebug(yield_log) << "Calibration paused";
    //writeDiagnostics(QStringLiteral("calibration paused"));
}

void Yield::resumeCalibration() {
    if (!m_calibrationActive || !m_calibrationPaused)
        return;
    m_calibrationPaused = false;
    emit calibrationPausedChanged();
    qCDebug(yield_log) << "Calibration resumed";
    //writeDiagnostics(QStringLiteral("calibration resumed"));
}

void Yield::cancelCalibration() {
    m_calibrationActive = false;
    m_calibrationPaused = false;
    m_calibrationAccumLowTime = 0.0;
    emit calibrationActiveChanged();
    emit calibrationPausedChanged();
    emit calibrationAccumLowTimeChanged();
    qCDebug(yield_log) << "Calibration cancelled";
}

void Yield::finishCalibration(double actualHarvestedKg) {
    m_calibrationActive = false;
    m_calibrationPaused = false;
    SettingsManager *sm = SettingsManager::instance();
    double binLiters = sm->yield_binCapacity();

    if (binLiters > 0.0 && m_calibrationAccumLowTime > 0.0) {
        // sensorFactor = binLiters / totalLowTime_s  (L per second of sensor coverage)
        double sensorFactor = binLiters / m_calibrationAccumLowTime;
        QVector<int> cfg = confCrop(m_currentCropIndex);
        if (cfg.size() < 2) cfg = QVector<int>({1, 750});
        cfg[0] = qMax(1, qRound(sensorFactor));
        setActiveConfCrop(cfg);
    }

    if (actualHarvestedKg > 0.0 && binLiters > 0.0) {
        double newTestWeight = actualHarvestedKg / binLiters * 1000.0;
        newTestWeight = qBound(200.0, newTestWeight, 900.0);
        QVector<int> cfg = confCrop(m_currentCropIndex);
        if (cfg.size() < 2) cfg = QVector<int>({1, 750});
        cfg[1] = qRound(newTestWeight);
        setActiveConfCrop(cfg);
    }

    qCDebug(yield_log) << "Calibration finished: actualHarvestedKg=" << actualHarvestedKg
                       << "accumLowTime=" << m_calibrationAccumLowTime
                       << "binLiters=" << binLiters;
    m_calibrationAccumLowTime = 0.0;
    emit calibrationActiveChanged();
    emit calibrationPausedChanged();
    emit calibrationAccumLowTimeChanged();
}

void Yield::saveYieldData(const QString &fieldDir)
{
    if (m_records.isEmpty()) {
        qCDebug(yield_log) << "saveYieldData: no records to save";
        return;
    }

    QString dirPath;
#ifdef __ANDROID__
    dirPath = "/storage/emulated/0/Documents/" + QCoreApplication::applicationName() + "/Fields/" + fieldDir;
#else
    dirPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
              + "/" + QCoreApplication::applicationName() + "/Fields/" + fieldDir;
#endif

    QString filePath = dirPath + "/YieldData.txt";
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning(yield_log) << "saveYieldData: cannot open" << filePath;
        return;
    }

    QTextStream out(&file);
    out.setLocale(QLocale::C);
    out.setRealNumberPrecision(6);

    out << "$YieldData\n";
    out << m_records.size() << "\n";

    for (const YieldRecord &rec : m_records) {
        out << rec.pulseCount << ","
            << rec.periodMs << ","
            << rec.lowTimeMs << ","
            << rec.speedKph << ","
            << rec.captureMs << ","
            << rec.yieldCenHa << ","
            << rec.patchAreaM2 << ","
            << rec.cmds.size() << "\n";
        for (const YieldDrawCmd &cmd : rec.cmds) {
            out << cmd.type << ","
                << cmd.index << ","
                << cmd.startSection << ","
                << cmd.endSection << ","
                << cmd.left.x() << "," << cmd.left.y() << "," << cmd.left.z() << ","
                << cmd.right.x() << "," << cmd.right.y() << "," << cmd.right.z() << ","
                << cmd.color.rgba() << "\n";
        }
    }

    out.flush();
    if (!file.commit()) {
        qWarning(yield_log) << "saveYieldData: cannot commit" << filePath;
        return;
    }
    m_savedRecordCount = m_records.size();
    qCDebug(yield_log) << "saveYieldData saved" << m_records.size() << "records to" << filePath;
    //writeDiagnostics(QStringLiteral("saveYieldData: %1 records -> %2").arg(m_records.size()).arg(filePath));
}

void Yield::loadYieldData(const QString &fieldDir)
{
    m_records.clear();
    m_lastRecordedPulseCount = -1;
    m_windowCount = 0;
    m_windowHead = 0;
    m_lastDrawnSections.clear();

    QString dirPath;
#ifdef __ANDROID__
    dirPath = "/storage/emulated/0/Documents/" + QCoreApplication::applicationName() + "/Fields/" + fieldDir;
#else
    dirPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
              + "/" + QCoreApplication::applicationName() + "/Fields/" + fieldDir;
#endif

    QString filePath = dirPath + "/YieldData.txt";
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return; // Not an error - first time opening this field

    QTextStream in(&file);
    in.setLocale(QLocale::C);

    QString header = in.readLine();
    if (header != "$YieldData") {
        file.close();
        return;
    }

    bool ok = false;
    int count = in.readLine().toInt(&ok);
    if (!ok || count <= 0) {
        file.close();
        return;
    }

    m_records.reserve(count);

    for (int i = 0; i < count && !in.atEnd(); ++i) {
        YieldRecord rec;
        QString line = in.readLine();
        const QStringList parts = line.split(',');
        if (parts.size() < 7) {
            qWarning(yield_log) << "loadYieldData: short record line" << i;
            continue;
        }

        rec.pulseCount = parts[0].toInt();
        rec.periodMs = parts[1].toDouble();
        rec.lowTimeMs = parts[2].toDouble();
        rec.speedKph = parts[3].toDouble();
        rec.captureMs = parts[4].toLongLong();
        rec.yieldCenHa = parts[5].toDouble();

        // New format has patchAreaM2 before the command count; old format (7
        // fields) has only the command count at index 6 → patchAreaM2 = 0 and
        // recalculateAll falls back to the static effective-width formula.
        if (parts.size() >= 8) {
            rec.patchAreaM2 = parts[6].toDouble();
        }
        int cmdCount = parts.size() >= 8 ? parts[7].toInt() : parts[6].toInt();
        rec.cmds.reserve(cmdCount);

        for (int j = 0; j < cmdCount && !in.atEnd(); ++j) {
            QString cmdLine = in.readLine();
            const QStringList cmdParts = cmdLine.split(',');
            if (cmdParts.size() < 11) {
                qWarning(yield_log) << "loadYieldData: short cmd line" << i << j;
                continue;
            }
            YieldDrawCmd cmd;
            cmd.type = cmdParts[0].toInt();
            cmd.index = cmdParts[1].toInt();
            cmd.startSection = cmdParts[2].toInt();
            cmd.endSection = cmdParts[3].toInt();
            cmd.left = QVector3D(cmdParts[4].toDouble(), cmdParts[5].toDouble(), cmdParts[6].toDouble());
            cmd.right = QVector3D(cmdParts[7].toDouble(), cmdParts[8].toDouble(), cmdParts[9].toDouble());
            cmd.color = QColor::fromRgba(static_cast<unsigned>(cmdParts[10].toUInt()));
            rec.cmds.append(cmd);
        }

        m_records.append(rec);
    }

    file.close();
    qCDebug(yield_log) << "loadYieldData loaded" << m_records.size() << "records from" << filePath;

    if (!m_records.isEmpty())
        m_lastRecordedPulseCount = m_records.last().pulseCount;
    m_savedRecordCount = m_records.size();
    //writeDiagnostics(QStringLiteral("loadYieldData: %1 records <- %2").arg(m_records.size()).arg(filePath));
}

void Yield::loadYieldDataFromStore(int jobId)
{
    m_records.clear();
    m_lastRecordedPulseCount = -1;
    m_windowCount = 0;
    m_windowHead = 0;
    m_lastDrawnSections.clear();

    const QList<YieldRecordRec> recs = FieldStore::instance()->loadYieldRecords(jobId);
    m_records.reserve(recs.size());
    for (const YieldRecordRec &r : recs) {
        YieldRecord rec;
        rec.pulseCount = r.pulseCount;
        rec.periodMs = r.periodMs;
        rec.lowTimeMs = r.lowTimeMs;
        rec.speedKph = r.speedKph;
        rec.captureMs = r.captureMs;
        rec.yieldCenHa = r.yieldCenHa;
        rec.patchAreaM2 = r.patchAreaM2;
        rec.massKg = r.massKg;
        rec.cmds.reserve(r.strips.size());
        for (const YieldStripRec &c : r.strips) {
            YieldDrawCmd cmd;
            cmd.type = c.type;
            cmd.index = c.index;
            cmd.startSection = c.startSection;
            cmd.endSection = c.endSection;
            cmd.left = QVector3D(c.lx, c.ly, 0);
            cmd.right = QVector3D(c.rx, c.ry, 0);
            rec.cmds.append(cmd);
        }
        m_records.append(rec);
    }
    if (!m_records.isEmpty())
        m_lastRecordedPulseCount = m_records.last().pulseCount;
    m_savedRecordCount = m_records.size();
}

void Yield::saveYieldDataToStore(int jobId)
{
    if (m_records.isEmpty())
        return;
    // m_savedRecordCount is -1 after clearRecords(); clamp so we never index
    // m_records with a negative value (crash on closing a freshly created field)
    const int start = qMax(0, m_savedRecordCount);
    if (m_records.size() <= start)
        return;
    QList<YieldRecordRec> recs;
    recs.reserve(m_records.size() - start);
    for (int i = start; i < m_records.size(); i++) {
        const YieldRecord &r = m_records[i];
        YieldRecordRec rec;
        rec.pulseCount = r.pulseCount;
        rec.periodMs = r.periodMs;
        rec.lowTimeMs = r.lowTimeMs;
        rec.speedKph = r.speedKph;
        rec.captureMs = r.captureMs;
        rec.yieldCenHa = r.yieldCenHa;
        rec.patchAreaM2 = r.patchAreaM2;
        rec.massKg = r.massKg;
        rec.strips.reserve(r.cmds.size());
        for (const YieldDrawCmd &c : r.cmds) {
            YieldStripRec strip;
            strip.type = c.type;
            strip.index = c.index;
            strip.startSection = c.startSection;
            strip.endSection = c.endSection;
            strip.lx = c.left.x(); strip.ly = c.left.y();
            strip.rx = c.right.x(); strip.ry = c.right.y();
            rec.strips.append(strip);
        }
        recs.append(rec);
    }
    if (FieldStore::instance()->appendYieldRecords(jobId, recs))
        m_savedRecordCount = m_records.size();
}

void Yield::recalculateAll()
{
    // Reset the grid before the empty check: loading a field without yield
    // records must leave no area behind from the previously open field.
    LayerService::instance()->clearLayer(m_yieldLayerId);
    LayerService::instance()->flushPendingSections(m_yieldLayerId);
    gridClear();

    if (m_records.isEmpty())
        return;

    double periodSec, lowTimeSec, patchAreaM2, patchVolumeL, patchMassKg, yieldCenHa;
    double total = 0.0;
    double sensorFactor = activeSensorFactor();
    double testWeight = activeTestWeight();
    double effectiveWidth = m_effectiveWidth;

    if (effectiveWidth <= 0.0) {
        SettingsManager *sm = SettingsManager::instance();
        double toolWidth = sm->vehicle_toolWidth();
        double overlap = sm->vehicle_toolOverlap();
        effectiveWidth = toolWidth - overlap;
        if (effectiveWidth <= 0.0) effectiveWidth = 1.0;
    }

    // Track previous left/right per section/zone for creating quads
    struct PrevLR { QVector3D left, right; bool has = false; };
    QHash<int, PrevLR> prevBySection;
    QHash<int, PrevLR> prevByZone;

    QVector<CoverageTriangle> triangles;
    triangles.reserve(m_records.size() * 4);

    int lastValidPulseCount = -1;
    double totalAreaHa = 0.0;

    for (int i = 0; i < m_records.size(); ++i) {
        const YieldRecord &rec = m_records[i];

        // each stored measurement was one pass over the ground
        m_grid.beginPass();

        periodSec = rec.periodMs / 1000.0;
        lowTimeSec = rec.lowTimeMs / 1000.0;

        if (periodSec <= 0.0 || rec.speedKph < MIN_YIELD_SPEED_KPH) {
            // Standstill/near-zero speed: not a real covered patch. Exclude from
            // both the map and the total (a stored yieldCenHa may be inflated).
            for (const YieldDrawCmd &cmd : rec.cmds) {
                if (cmd.type == 1)
                    prevByZone[cmd.index].has = false;
                else
                    prevBySection[cmd.index].has = false;
            }
            gridResetChains();
            continue;
        }

        // Gap in pulseCount → physical gap (no data recorded between these two records)
        if (lastValidPulseCount >= 0 &&
            (rec.pulseCount - lastValidPulseCount > 2 || rec.pulseCount < lastValidPulseCount)) {
            for (const YieldDrawCmd &cmd : rec.cmds) {
                if (cmd.type == 1)
                    prevByZone[cmd.index].has = false;
                else
                    prevBySection[cmd.index].has = false;
            }
            gridResetChains();
        }
        lastValidPulseCount = rec.pulseCount;

        // Patch area was integrated live over the delay-corrected cut window. Old
        // records (patchAreaM2 == 0) fall back to the static effective-width formula.
        patchAreaM2 = rec.patchAreaM2;
        if (patchAreaM2 <= 0.0) {
            double speedMs = rec.speedKph / 3.6;
            patchAreaM2 = speedMs * effectiveWidth * periodSec;
        }

        // Mass normally comes from the flow sensor: lowTime * factor * testWeight.
        // A record imported from an external yield map has no flow reading, only
        // a measured mass, so use the stored value when the sensor path is empty.
        if (rec.massKg > 0.0) {
            patchMassKg = rec.massKg;
        } else {
            patchVolumeL = lowTimeSec * sensorFactor;
            patchMassKg = patchVolumeL * testWeight / 1000.0;
        }

        // Total must match the live accumulation exactly: mass only counts when
        // covered area exists.
        double patchCentners = patchAreaM2 > 0.0 ? patchMassKg / 100.0 : 0.0;
        total += patchCentners;

        if (patchAreaM2 > 0.0)
            totalAreaHa += patchAreaM2 / 10000.0;

        yieldCenHa = rec.yieldCenHa;
        if (yieldCenHa <= 0.0 && patchAreaM2 > 0.0)
            yieldCenHa = (patchMassKg / patchAreaM2) * 100.0;

        QColor color = colorForYield(yieldCenHa);
        color.setAlpha(255);

        for (const YieldDrawCmd &cmd : rec.cmds) {
            if (cmd.type == 1) {
                PrevLR &prev = prevByZone[cmd.index];
                if (prev.has) {
                    triangles.append(CoverageTriangle(prev.left, prev.right, cmd.left, color));
                    triangles.append(CoverageTriangle(cmd.left, prev.right, cmd.right, color));
                }
                prev.left = cmd.left;
                prev.right = cmd.right;
                prev.has = true;
                gridJoin(m_gridChainZone[cmd.index], cmd.left, cmd.right);
            } else {
                PrevLR &prev = prevBySection[cmd.index];
                if (prev.has) {
                    triangles.append(CoverageTriangle(prev.left, prev.right, cmd.left, color));
                    triangles.append(CoverageTriangle(cmd.left, prev.right, cmd.right, color));
                }
                prev.left = cmd.left;
                prev.right = cmd.right;
                prev.has = true;
                gridJoin(m_gridChainSection[cmd.index], cmd.left, cmd.right);
            }
        }
    }

    LayerService::instance()->addTriangles(m_yieldLayerId, triangles);
    gridPublish();
    set_totalYield(total);
    set_totalAreaHa(totalAreaHa);

    qCDebug(yield_log) << "recalculateAll: drew" << triangles.size()
                       << "triangles from" << m_records.size()
                       << "records, totalYield=" << total
                       << "totalAreaHa=" << totalAreaHa
                       << "applied=" << appliedAreaHa()
                       << "overlap=" << overlapAreaHa();
}

void Yield::clearRecords()
{
    m_records.clear();
    m_savedRecordCount = -1;
    m_lastRecordedPulseCount = -1;
    m_lastProcessedPulseCount = -1;
    m_yieldFrames = 0;
    m_zeroSpeedCounts = 0;
    m_currentPulseCount = -1;
    m_currentPeriodMs = 0.0;
    m_currentLowTimeMs = 0.0;
    m_currentSpeedKph = 0.0;
    m_windowCount = 0;
    m_windowHead = 0;
    m_lastDrawnSections.clear();
    LayerService::instance()->clearLayer(m_yieldLayerId);
    LayerService::instance()->flushPendingSections(m_yieldLayerId);
    gridClear();
    set_totalYield(0.0);
    set_totalAreaHa(0.0);
    set_yieldCenHa(0.0);
    set_massFlow(0.0);
    set_patchLowTimeMs(0.0);
    //writeDiagnostics(QStringLiteral("clearRecords"));
    qCDebug(yield_log) << "clearRecords: yield records cleared";
}

void Yield::sendYieldCalCmd(int cmd, int manualValue)
{
    int hasValue = (cmd & 0x38) == CMD_SET ? 1 : 0;
    CPGN_E0 p_224(hasValue);
    p_224.pgn[CPGN_E0::Command] = static_cast<char>(cmd);
    p_224.pgn[CPGN_E0::ValueLo] = manualValue & 0xFF;
    p_224.pgn[CPGN_E0::ValueHi] = (manualValue >> 8) & 0xFF;
    p_224.MakeCRC();
    AgIOService::instance()->sendToYieldModule(p_224.pgn);

    qCDebug(yield_log) << "sendYieldCalCmd: cmd=" << cmd
                       << "value=" << manualValue
                       << "pgn=" << p_224.pgn.toHex();
}

void Yield::deleteYieldData(const QString &fieldDir)
{
    QString dirPath;
#ifdef __ANDROID__
    dirPath = "/storage/emulated/0/Documents/" + QCoreApplication::applicationName() + "/Fields/" + fieldDir;
#else
    dirPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
              + "/" + QCoreApplication::applicationName() + "/Fields/" + fieldDir;
#endif
    QString filePath = dirPath + "/YieldData.txt";
    if (QFile::exists(filePath)) {
        QFile::remove(filePath);
        qCDebug(yield_log) << "deleteYieldData: removed" << filePath;
    }
}

QVariantList Yield::getYieldPolygonsGeo()
{
    QVariantList result;
    QMutexLocker locker(&mutex);
    CNMEA *pn = nullptr;
    if (Backend::instance()) pn = Backend::instance()->pn();
    if (!pn) return result;

    // Return each point as a map, not a nested QVariantList: QML flattens
    // nested lists when converting a QVariantList to a JS sequence, which made
    // the polygon paths empty.
    auto toGeo = [pn](const QVector3D &v) -> QVariantMap {
        double lat = 0.0, lon = 0.0;
        pn->ConvertLocalToWGS84(v.y(), v.x(), lat, lon);
        QVariantMap point;
        point["lat"] = lat;
        point["lon"] = lon;
        return point;
    };

    // Connect consecutive left/right section edges so each polygon is the
    // actual swept strip between two samples, not an invisible sliver.
    struct PrevLR { QVector3D left, right; bool has = false; };
    QHash<int, PrevLR> prevBySection;
    QHash<int, PrevLR> prevByZone;
    int lastValidPulseCount = -1;

    auto resetPrev = [&](const YieldRecord &rec) {
        for (const YieldDrawCmd &cmd : rec.cmds) {
            if (cmd.type == 1)
                prevByZone[cmd.index].has = false;
            else
                prevBySection[cmd.index].has = false;
        }
    };

    for (const YieldRecord &rec : m_records) {
        if (rec.cmds.isEmpty()) continue;

        const double periodSec = rec.periodMs / 1000.0;
        if (periodSec <= 0.0 || rec.speedKph < MIN_YIELD_SPEED_KPH) {
            resetPrev(rec);
            continue;
        }

        if (lastValidPulseCount >= 0 &&
            (rec.pulseCount - lastValidPulseCount > 2 || rec.pulseCount < lastValidPulseCount)) {
            resetPrev(rec);
        }
        lastValidPulseCount = rec.pulseCount;

        QColor color = colorForYield(rec.yieldCenHa);
        color.setAlpha(200);
        const QString colorStr = QString("#%1%2%3")
            .arg(QString::number(color.red(), 16).rightJustified(2, '0'))
            .arg(QString::number(color.green(), 16).rightJustified(2, '0'))
            .arg(QString::number(color.blue(), 16).rightJustified(2, '0'));

        for (const YieldDrawCmd &cmd : rec.cmds) {
            PrevLR &prev = cmd.type == 1 ? prevByZone[cmd.index]
                                         : prevBySection[cmd.index];
            if (prev.has) {
                QVariantList points;
                points << toGeo(prev.left);
                points << toGeo(prev.right);
                points << toGeo(cmd.right);
                points << toGeo(cmd.left);
                points << toGeo(prev.left);
                QVariantMap poly;
                poly["points"] = points;
                poly["color"] = colorStr;
                poly["yield"] = rec.yieldCenHa;
                result << poly;
            }
            prev.left = cmd.left;
            prev.right = cmd.right;
            prev.has = true;
        }
    }

    qCDebug(yield_log) << "getYieldPolygonsGeo:" << result.size()
                       << "polygons from" << m_records.size() << "records";
    return result;
}



