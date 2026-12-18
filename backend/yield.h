#ifndef YIELD_H
#define YIELD_H

#include <QObject>
#include <QVariant>
#include <QVariantList>
#include <QColor>
#include <QVector>
#include <QElapsedTimer>
#include <QMutex>
#include <QQmlEngine>
#include <QDateTime>
#include <QSet>
#include <QHash>
#include <QVector3D>
#include <cmath>
#include <climits>
#include "simpleproperty.h"
#include "pgnparser.h"
#include "areagrid.h"
#include "fieldstore.h"
#include "cpatches.h"

struct YieldColorStop {
    double value;
    QColor color;
};

struct YieldDrawCmd {
    int type; // 0=section, 1=zone
    int index; // sectionIndex for type=0, zoneIndex for type=1
    int startSection, endSection; // for zones
    QVector3D left, right;
    QColor color;
};

// One 4 Hz geometry/speed snapshot taken while a PGN 223 packet arrives.
// Used both to integrate the covered area over the grain-cut window and to
// fetch the exact section geometry at the moment of cutting.
struct WindowSample {
    qint64 ts = 0;
    double speedKph = 0.0;
    double activeWidthM = 0.0;
    QVector<YieldDrawCmd> cmds;
};

struct YieldRecord {
    int pulseCount;
    double periodMs;
    double lowTimeMs;
    double speedKph;
    qint64 captureMs;
    double yieldCenHa;
    double patchAreaM2;
    double massKg;
    // Legacy txt fields: the store path no longer uses these records.
    QVector<YieldDrawCmd> cmds;
};

// One delay-corrected measurement window. Coverage chunks are cut at these
// boundaries so every patch carries the yield of exactly one window.
struct YieldWindow {
    int pulseCount = 0;
    qint64 captureMs = 0;   // end of window (after sensor delay)
    qint64 cutStartMs = 0;  // captureMs - periodMs
    double periodMs = 0;
    double speedKph = 0;
    double yieldCenHa = 0;
    double areaM2 = 0;
    int delayMs = 0;
    bool valid = false;
};

// Last left/right edges seen for one section (type 0) or zone (type 1), used
// to join consecutive cross-sections into a swept quad.
struct YieldStripChain {
    QVector3D left, right;
    bool has = false;
};

class Yield : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    QMutex mutex;

protected:
    explicit Yield(QObject *parent = nullptr);
    ~Yield() override;

    Yield(const Yield &) = delete;
    Yield &operator=(const Yield &) = delete;

    static Yield *s_instance;
    static QMutex s_mutex;
    static bool s_cpp_created;

public:
    static Yield *instance();
    static Yield *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);

    SIMPLE_BINDABLE_PROPERTY(double, massFlow)
    SIMPLE_BINDABLE_PROPERTY(double, yieldCenHa)
    SIMPLE_BINDABLE_PROPERTY(double, totalYield)
    SIMPLE_BINDABLE_PROPERTY(double, totalAreaHa)
    SIMPLE_BINDABLE_PROPERTY(double, moisture)
    SIMPLE_BINDABLE_PROPERTY(double, patchLowTimeMs)
    SIMPLE_BINDABLE_PROPERTY(int, loadDirty)
    SIMPLE_BINDABLE_PROPERTY(int, calStatus)
    // Worked area as measured by the yield layer itself (1 m cell grid in
    // field coordinates), so area/overlap stay available when the normal
    // section patches are not drawn. appliedAreaHa counts a cell once,
    // overlapAreaHa counts the extra passes over it.
    SIMPLE_BINDABLE_PROPERTY(double, appliedAreaHa)
    SIMPLE_BINDABLE_PROPERTY(double, overlapAreaHa)
    SIMPLE_BINDABLE_PROPERTY(double, overlapPercent)

    Q_PROPERTY(bool calibrationActive READ calibrationActive NOTIFY calibrationActiveChanged)
    Q_PROPERTY(bool calibrationPaused READ calibrationPaused NOTIFY calibrationPausedChanged)
    Q_PROPERTY(double calibrationAccumLowTime READ calibrationAccumLowTime NOTIFY calibrationAccumLowTimeChanged)

    bool calibrationActive() const { return m_calibrationActive; }
    bool calibrationPaused() const { return m_calibrationPaused; }
    double calibrationAccumLowTime() const { return m_calibrationAccumLowTime; }

    // PGN 224 command constants (command byte bitfields)
    enum CalCmd {
        CMD_DIRTY = 0x00,
        CMD_CLEAN = 0x01,
        CMD_BOTH = 0x02,
        CMD_MANUAL = 0x04,
        CMD_START = 0x08,
        CMD_SAVE = 0x10,
        CMD_CANCEL = 0x18,
        CMD_RESET = 0x20,
        CMD_SET = 0x28     // set manual baseline with value bytes 6-7
    };
    Q_ENUM(CalCmd)

    // calStatus nibble values
    enum CalStat {
        CAL_IDLE = 0,
        CAL_AUTO = 1,
        CAL_MANUAL = 2,
        CAL_DONE = 3,
        CAL_CANCELLED = 4
    };
    Q_ENUM(CalStat)

    Q_INVOKABLE QColor colorForYield(double yieldCenHa) const;
    Q_INVOKABLE void startCalibration();
    Q_INVOKABLE void cancelCalibration();
    Q_INVOKABLE void pauseCalibration();
    Q_INVOKABLE void resumeCalibration();
    Q_INVOKABLE void finishCalibration(double actualHarvestedKg);
    Q_INVOKABLE void sendYieldCalCmd(int cmd, int manualValue = 0);

    // Active crop: index 0..3 into the per-crop settings arrays (confCropN /
    // cropNameN). Persisted via yield_currentCrop. Sensor factor and test weight
    // are read from the active crop's array slot.
    Q_PROPERTY(int currentCropIndex READ currentCropIndex WRITE setCurrentCropIndex
               NOTIFY currentCropIndexChanged)
    int currentCropIndex() const { return m_currentCropIndex; }
    Q_INVOKABLE void setCurrentCropIndex(int index);

    Q_INVOKABLE int activeSensorFactor() const;
    Q_INVOKABLE int activeTestWeight() const;

    // Below this speed (km/h) the machine is effectively stopped: GPS speed is
    // unreliable noise and no meaningful area is covered. Yield/flow are treated
    // as 0 and no records are created/persisted. Applied to the average speed of
    // the grain-cut window, not to the instantaneous fix speed.
    static constexpr double MIN_YIELD_SPEED_KPH = 1.0;

    // Persistence
    void saveYieldData(const QString &fieldDir);
    void loadYieldData(const QString &fieldDir);
    // Phase 1: GeoPackage-backed persistence
    void loadYieldDataFromStore(int jobId);
    // Same, when the caller already loaded the job's patches (field open
    // needs them for the coverage layer too, so they are decoded only once).
    // Takes the list by value so yield patches can be moved in without copying
    // their strips.
    void loadYieldDataFromStore(int jobId, QList<PatchRec> patches);
    void recalculateAll();
    // Cut coverage chunks at measurement-window boundaries and attach yield.
    QList<PatchRec> buildYieldPatches(const QVector<PatchChunk> &chunks) const;
    // Session/loaded yield patches used for the overlay, totals and dock.
    void addStoredPatches(const QList<PatchRec> &patches);
    void setStoreMode(bool on) { m_storeMode = on; }
    QColor patchColor(const PatchRec &p) const;
    QColor sectionColor(int colorIndex, const QColor &fallback = QColor()) const;
    void clearRecords();
    void deleteYieldData(const QString &fieldDir);

    int currentPulseCount() const { return m_currentPulseCount; }
    int lastRecordedPulseCount() const { return m_lastRecordedPulseCount; }

    // Autosave support: true when new records were added since the last save to disk
    bool yieldDataDirty() const { return m_savedRecordCount != m_records.size(); }

    // Diagnostics for gap / CAN-UDP packet-loss investigation
    void writeDiagnostics(const QString &msg);
    int yieldFrames() const { return m_yieldFrames; }

signals:
    void calibrationActiveChanged();
    void calibrationPausedChanged();
    void calibrationAccumLowTimeChanged();
    void currentCropIndexChanged();

public slots:
    void onYieldDataReady(const PGNParser::ParsedData &data);
    Q_INVOKABLE QVariantList getYieldPolygonsGeo();

private:
    void processCount(int pulseCount, double periodMs, double lowTimeMs, qint64 nowMs);
    void pushWindowSample(qint64 ts, double speedKph, double activeWidthM,
                          const QVector<YieldDrawCmd> &cmds);
    // Integrates speed x width over the window that ends at cutTimeMs and
    // starts at cutStartMs (see yieldwindow::cutStartMs for how the start is
    // chosen). The nominal period sets the shortest window still worth
    // measuring.
    bool windowStateForCut(qint64 cutStartMs, qint64 cutTimeMs, double periodMs,
                           double &avgSpeedKph, double &patchAreaM2, int &cutSampleIndex) const;
    void drawPatch(const QVector<YieldDrawCmd> &cmds, double yieldCenHa,
                   qint64 cutStartMs, qint64 captureMs);
    void loadColorStops();
    QVector<int> confCrop(int index) const;
    void setActiveConfCrop(const QVector<int> &cfg);

    // ---- worked-area grid (see areagrid.h) ----
    // Each swept quad is added to the grid as it is drawn, so applied area and
    // overlap come from the yield layer itself and stay correct when the
    // normal section patches are not drawn.
    void gridAddQuad(const QVector3D &prevLeft, const QVector3D &prevRight,
                     const QVector3D &left, const QVector3D &right);
    void gridJoin(YieldStripChain &chain, const QVector3D &left, const QVector3D &right);
    void gridClear();
    void gridPublish();
    void gridResetChains();
    AreaGrid m_grid;
    QHash<int, YieldStripChain> m_gridChainSection;
    QHash<int, YieldStripChain> m_gridChainZone;

    QVector<YieldColorStop> m_colorStops;
    double m_effectiveWidth = 0.0;
    int m_lastProcessedPulseCount = -1;
    int m_currentPulseCount = -1;
    int m_lastRecordedPulseCount = -1;
    double m_currentPeriodMs = 0.0;
    double m_currentLowTimeMs = 0.0;
    double m_currentSpeedKph = 0.0;

    // Calibration state
    bool m_calibrationActive = false;
    bool m_calibrationPaused = false;
    double m_calibrationAccumLowTime = 0.0;

    // Active crop index (0..3), initialized from persisted setting
    int m_currentCropIndex = 0;

    // Persistence
    QVector<YieldRecord> m_records;   // legacy txt fields only
    int m_savedRecordCount = -1;
    bool m_storeMode = false;
    QList<PatchRec> m_patches;        // yield-bearing patches of the active job
    QVector<YieldWindow> m_windows;   // recent delay-corrected windows
    // End of the last recorded window and its flow counter. The next window
    // starts here when the counts are consecutive, so arrival jitter cannot
    // leave an uncoloured band between two measurements.
    qint64 m_lastWindowCaptureMs = 0;
    int m_lastWindowPulseCount = -1;

    // Diagnostics
    int m_yieldFrames = 0;              // total PGN 223 packets received (incl. repeats)
    int m_zeroSpeedCounts = 0;          // consecutive counts skipped because speed<=0

    // Ring buffer of 4 Hz geometry/speed snapshots for delay-corrected area math.
    // 512 entries at 4 Hz covers 128 s, far beyond the max 60 s yield delay.
    static constexpr int WINDOW_BUFFER_CAPACITY = 512;
    WindowSample m_window[WINDOW_BUFFER_CAPACITY];
    int m_windowHead = 0;
    int m_windowCount = 0;

    // Set of sections drawn at the last patch, to flush pending layer strips
    // when the covered section set changes (avoid connecting quads across gaps).
    QSet<int> m_lastDrawnSections;

    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_massFlow, 0.0, &Yield::massFlowChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_yieldCenHa, 0.0, &Yield::yieldCenHaChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_totalYield, 0.0, &Yield::totalYieldChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_totalAreaHa, 0.0, &Yield::totalAreaHaChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_moisture, 0.0, &Yield::moistureChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_patchLowTimeMs, 0.0, &Yield::patchLowTimeMsChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_appliedAreaHa, 0.0, &Yield::appliedAreaHaChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_overlapAreaHa, 0.0, &Yield::overlapAreaHaChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, double, m_overlapPercent, 0.0, &Yield::overlapPercentChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, int, m_loadDirty, 0, &Yield::loadDirtyChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(Yield, int, m_calStatus, 0, &Yield::calStatusChanged)
};

#endif // YIELD_H
