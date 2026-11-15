#include <QCoreApplication>
#include "traminterface.h"
#include "tramproperties.h"
#include "settingsmanager.h"
#include "ctram.h"

TramInterface *TramInterface::s_instance = nullptr;
QMutex TramInterface::s_mutex;
bool TramInterface::s_cpp_created = false;

TramInterface::TramInterface(QObject *parent)
    : QObject{parent}
{
    m_boundaryLineModel = new FenceLineModel(this);
    m_tramLineModel = new FenceLineModel(this);
    m_guidanceLineModel = new FenceLineModel(this);
    m_previewLineModel = new FenceLineModel(this);
    m_properties = new TramProperties(this);
    m_properties->set_alpha(SettingsManager::instance()->tram_alpha());
}

void TramInterface::updateTramProperties(const CTram &tram)
{
    // Tram lines (one polyline per tram path)
    // displayMode 1 all, 2 lines only, 3 boundary tram only
    const bool showLines = tram.displayMode == 1 || tram.displayMode == 2;
    const bool showBnd = tram.displayMode == 1 || tram.displayMode == 3;

    TramLineList lines;
    lines.reserve(tram.tramList.count());
    for (const auto &line : tram.tramList) {
        if (!showLines)
            break;
        QVector<QVector3D> pts;
        pts.reserve(line.isNull() ? 0 : line->count());
        if (!line.isNull()) {
            for (const Vec2 &pt : *line)
                pts.append(QVector3D(static_cast<float>(pt.easting),
                                     static_cast<float>(pt.northing), 0.0f));
        }
        lines.append(pts);
    }
    m_properties->set_tramLines(lines);

    // Tram boundary rings
    QVector<QVector3D> bndOuter;
    bndOuter.reserve(tram.tramBndOuterArr.count());
    if (showBnd) {
        for (const Vec2 &pt : tram.tramBndOuterArr)
            bndOuter.append(QVector3D(static_cast<float>(pt.easting),
                                      static_cast<float>(pt.northing), 0.0f));
    }
    m_properties->set_tramBndOuter(bndOuter);

    QVector<QVector3D> bndInner;
    bndInner.reserve(tram.tramBndInnerArr.count());
    if (showBnd) {
        for (const Vec2 &pt : tram.tramBndInnerArr)
            bndInner.append(QVector3D(static_cast<float>(pt.easting),
                                      static_cast<float>(pt.northing), 0.0f));
    }
    m_properties->set_tramBndInner(bndInner);

    // displayMode != 0 means the 3D view should show the trams.  When the
    // tram feature is switched off in settings (feature_isTramOn) the tram
    // lines must not be drawn, even if a stale displayMode is left behind.
    const bool showTrams =
        tram.displayMode != 0 && SettingsManager::instance()->feature_isTramOn();
    m_properties->set_visible(showTrams);
    m_properties->set_alpha(SettingsManager::instance()->tram_alpha());
}

TramInterface *TramInterface::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new TramInterface();
        s_cpp_created = true;
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                         delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

TramInterface *TramInterface::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if(!s_instance) {
        s_instance = new TramInterface();
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}
