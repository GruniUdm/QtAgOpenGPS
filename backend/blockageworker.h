#ifndef BLOCKAGEWORKER_H
#define BLOCKAGEWORKER_H

#include <QObject>
#include <QThread>
#include <QTimer>
#include <QElapsedTimer>
#include <cstring>
#include <cmath>
#include <atomic>
#include "settingsmanager.h"
#include "pgnparser.h"
#include "blockagemodel.h"

// Снимок статистики по рядам, считается в потоке воркера раз в ~1 с
struct BlockageStats {
    QVector<BlockageModel::Row> rows;
    bool moving = false;   // false: скорость 0 или не задана ширина ряда, остальные поля не заполнены
    double speed = 0;      // км/ч
    double rowWidth = 0;   // м
    double avg = 0;
    double median = 0;
    double stdDev = 0;
    double cv = 0;         // коэффициент вариации, %
    int min1 = 0;
    int min2 = 0;
    int max = 0;
    int min1_i = 0;
    int min2_i = 0;
    int max_i = 0;
    int blocked = 0;       // рядов ниже seed_blockCountMin
    int highRows = 0;      // рядов не ниже seed_blockCountMax
};
Q_DECLARE_METATYPE(BlockageStats)

class BlockageWorker : public QObject
{
    Q_OBJECT

public:
    explicit BlockageWorker(QObject *parent = nullptr);
    ~BlockageWorker() override;

    void setSpeed(double speed) { m_currentSpeed = speed; }
    void setThread(QThread *thread) { moveToThread(thread); }

    void onBlockageDataReady(const PGNParser::ParsedData &data);
    // данные тестового генератора Blockage; принимаются и при ignoreModule
    void onTestDataReady(const PGNParser::ParsedData &data);
    // в тестовом режиме пакеты реального модуля не смешиваются с тестовыми
    void setIgnoreModule(bool ignore) { m_ignoreModule = ignore; }
    void processStatistics();

signals:
    void statisticsReady(const BlockageStats &stats);

private:
    int blockageSecCount1[16] = {0};
    int blockageSecCount2[16] = {0};
    int blockageSecCount3[16] = {0};
    int blockageSecCount4[16] = {0};

    int iteration[4] = {0, 0, 0, 0};
    QElapsedTimer lastUpdate;
    QTimer updateTimer;
    double m_currentSpeed = 0;
    std::atomic<bool> m_ignoreModule{false};
    void processData(const PGNParser::ParsedData &data);
};

#endif // BLOCKAGEWORKER_H