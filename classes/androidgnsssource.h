#ifndef ANDROIDGNSSSOURCE_H
#define ANDROIDGNSSSOURCE_H

#include <QObject>
#include <QScopedPointer>
#include "pgnparser.h"

class QGeoPositionInfo;
class QGeoPositionInfoSource;

class AndroidGnssSource : public QObject
{
    Q_OBJECT
public:
    explicit AndroidGnssSource(QObject *parent = nullptr);
    ~AndroidGnssSource() override;

    bool hasSource() const;

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();

signals:
    void positionReady(const PGNParser::ParsedData &data);

private slots:
    void onPositionUpdated(const QGeoPositionInfo &info);
    void onSourceError(int error);

private:
    QGeoPositionInfoSource *m_source = nullptr;
};

#endif // ANDROIDGNSSSOURCE_H
