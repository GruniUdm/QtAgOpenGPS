#include "androidgnsssource.h"
#include <QGeoPositionInfo>
#include <QGeoPositionInfoSource>
#include <QGeoCoordinate>

AndroidGnssSource::AndroidGnssSource(QObject *parent)
    : QObject(parent)
    , m_source(QGeoPositionInfoSource::createDefaultSource(this))
{
    if (!m_source) {
        qWarning() << "AndroidGnssSource: no default positioning source available";
        return;
    }
    qInfo() << "AndroidGnssSource: source created -" << m_source->sourceName();
    connect(m_source, &QGeoPositionInfoSource::positionUpdated,
            this, &AndroidGnssSource::onPositionUpdated);
    connect(m_source, &QGeoPositionInfoSource::errorOccurred,
            this, &AndroidGnssSource::onSourceError);
}

AndroidGnssSource::~AndroidGnssSource() { stop(); }

bool AndroidGnssSource::hasSource() const { return m_source != nullptr; }

void AndroidGnssSource::start()
{
    if (!m_source) return;
    m_source->setUpdateInterval(100); // 10 Hz
    m_source->setPreferredPositioningMethods(QGeoPositionInfoSource::SatellitePositioningMethods);
    m_source->startUpdates();
    qInfo() << "AndroidGnssSource: started (updateInterval = 100 ms)";
}

void AndroidGnssSource::stop()
{
    if (!m_source) return;
    m_source->stopUpdates();
    qInfo() << "AndroidGnssSource: stopped";
}

void AndroidGnssSource::onPositionUpdated(const QGeoPositionInfo &info)
{
    if (!info.isValid()) return;

    const QGeoCoordinate &c = info.coordinate();
    if (!c.isValid() || c.latitude() == 0.0 || c.longitude() == 0.0) return;

    PGNParser::ParsedData data;
    data.isValid = true;
    data.sourceType = "NMEA";
    data.sentenceType = "GGA";
    data.originalSentence = QString("AndroidGNSS,%1,%2,%3")
                                    .arg(c.latitude(), 0, 'f', 8)
                                    .arg(c.longitude(), 0, 'f', 8)
                                    .arg(c.altitude(), 0, 'f', 3);

    data.latitude   = c.latitude();
    data.longitude  = c.longitude();
    data.altitude   = c.altitude();
    data.satellites = 12; // Tell the pipeline the fix is usable (matches sim)
    data.quality    = 1;  // 1 = GPS fix
    data.hdop       = 1.0;

    if (info.attribute(QGeoPositionInfo::GroundSpeed) > 0.0) {
        data.speed = info.attribute(QGeoPositionInfo::GroundSpeed) * 3.6; // m/s -> km/h
    } else {
        data.speed = 0.0;
    }

    // Bearing attribute is true bearing in degrees (measured clockwise from north).
    // Only report it if we have a meaningful value; FormGPS clears heading when it is 0.
    double bearing = info.hasAttribute(QGeoPositionInfo::Direction)
                         ? info.attribute(QGeoPositionInfo::Direction)
                         : -1.0;
    data.heading = (bearing >= 0.0) ? bearing : 0.0;

    emit positionReady(data);
}

void AndroidGnssSource::onSourceError(int error)
{
    qWarning() << "AndroidGnssSource: source error" << error;
}
