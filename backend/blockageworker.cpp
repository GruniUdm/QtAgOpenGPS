#include "blockageworker.h"
#include "agioservice.h"
#include <cmath>
#include <algorithm>

BlockageWorker::BlockageWorker(QObject *parent)
    : QObject(parent)
{
    lastUpdate.restart();
    updateTimer.setInterval(1000);
    connect(&updateTimer, &QTimer::timeout, this, &BlockageWorker::processStatistics);
    updateTimer.start();
}

BlockageWorker::~BlockageWorker()
{
    updateTimer.stop();
}

void BlockageWorker::onBlockageDataReady(const PGNParser::ParsedData &data)
{
    if (m_ignoreModule) return;
    processData(data);
}

void BlockageWorker::onTestDataReady(const PGNParser::ParsedData &data)
{
    processData(data);
}

void BlockageWorker::processData(const PGNParser::ParsedData &data)
{
    if (!data.isValid) return;
    if (data.pgnNumber != 244) return;

    int i = data.blockagesection[1];
    int sectionType = data.blockagesection[0];
    int value = data.blockagesection[2];

    if (i >= 0) {
        switch (sectionType) {
        case 0:
            if (i < 16) blockageSecCount1[i] = value;
            iteration[sectionType] = 0;
            break;
        case 1:
            if (i < 16) blockageSecCount2[i] = value;
            iteration[sectionType] = 0;
            break;
        case 2:
            if (i < 16) blockageSecCount3[i] = value;
            iteration[sectionType] = 0;
            break;
        case 3:
            if (i < 16) blockageSecCount4[i] = value;
            iteration[sectionType] = 0;
            break;
        }
    }

    if (lastUpdate.elapsed() >= 1000) {
        lastUpdate.restart();
        processStatistics();

        for (int j = 0; j < 4; j++) {
            iteration[j]++;
        }

        if (iteration[0] > 5) {
            memset(blockageSecCount1, 0, sizeof(blockageSecCount1));
            iteration[0] = 99;
        }
        if (iteration[1] > 5) {
            memset(blockageSecCount2, 0, sizeof(blockageSecCount2));
            iteration[1] = 99;
        }
        if (iteration[2] > 5) {
            memset(blockageSecCount3, 0, sizeof(blockageSecCount3));
            iteration[2] = 99;
        }
        if (iteration[3] > 5) {
            memset(blockageSecCount4, 0, sizeof(blockageSecCount4));
            iteration[3] = 99;
        }
    }
}

void BlockageWorker::processStatistics()
{
    int k = 0;
    int numRows1 = SettingsManager::instance()->seed_blockRow1();
    int numRows2 = SettingsManager::instance()->seed_blockRow2();
    int numRows3 = SettingsManager::instance()->seed_blockRow3();
    int numRows4 = SettingsManager::instance()->seed_blockRow4();
    int numRows = SettingsManager::instance()->seed_numRows();
    int blockCountMin = SettingsManager::instance()->seed_blockCountMin();
    int blockCountMax = SettingsManager::instance()->seed_blockCountMax();
    double toolWidth = SettingsManager::instance()->vehicle_toolWidth();
    double rowwidth = (toolWidth != 0 && numRows != 0) ? toolWidth / numRows : 0;

    BlockageStats stats;
    stats.speed = m_currentSpeed;
    stats.rowWidth = rowwidth;

    if (m_currentSpeed == 0 || rowwidth == 0) {
        // стоим: сообщаем об этом, последние значения в UI остаются
        emit statisticsReady(stats);
        return;
    }
    stats.moving = true;

    QVector<BlockageModel::Row> &rowCount = stats.rows;
    rowCount.reserve(numRows);
    for (int i = 0; i < numRows; i++) {
        rowCount.append({i, 0});
    }

    for (int i = 0; i < numRows1 && i < 16 && k < numRows; i++)
        rowCount[k++].count = static_cast<int>(std::floor(blockageSecCount1[i] * 7.2 / rowwidth / m_currentSpeed));
    for (int i = 0; i < numRows2 && i < 16 && k < numRows; i++)
        rowCount[k++].count = static_cast<int>(std::floor(blockageSecCount2[i] * 7.2 / rowwidth / m_currentSpeed));
    for (int i = 0; i < numRows3 && i < 16 && k < numRows; i++)
        rowCount[k++].count = static_cast<int>(std::floor(blockageSecCount3[i] * 7.2 / rowwidth / m_currentSpeed));
    for (int i = 0; i < numRows4 && i < 16 && k < numRows; i++)
        rowCount[k++].count = static_cast<int>(std::floor(blockageSecCount4[i] * 7.2 / rowwidth / m_currentSpeed));

    double sum = 0;
    for (int i = 0; i < numRows; i++) sum += rowCount[i].count;
    stats.avg = sum / numRows;

    double sq = 0;
    for (int i = 0; i < numRows; i++) {
        double d = rowCount[i].count - stats.avg;
        sq += d * d;
    }
    stats.stdDev = std::sqrt(sq / numRows);
    stats.cv = stats.avg > 0 ? stats.stdDev / stats.avg * 100.0 : 0;

    QVector<int> sorted;
    sorted.reserve(numRows);
    for (int i = 0; i < numRows; i++) sorted.append(rowCount[i].count);
    std::sort(sorted.begin(), sorted.end());
    stats.median = (numRows % 2) ? sorted[numRows / 2]
                                 : (sorted[numRows / 2 - 1] + sorted[numRows / 2]) / 2.0;

    for (int i = 0; i < numRows; ++i) {
        if (rowCount[i].count > stats.max) {
            stats.max = rowCount[i].count;
            stats.max_i = i;
        }
    }

    stats.min1 = 65535;
    for (int i = 0; i < numRows; ++i) {
        if (rowCount[i].count < stats.min1) {
            stats.min1 = rowCount[i].count;
            stats.min1_i = i;
        }
    }

    if (numRows < 2) {
        // второго минимума нет: дублируем первый, чтобы в UI не уходило 65535
        stats.min2 = stats.min1;
        stats.min2_i = stats.min1_i;
    } else {
        stats.min2 = 65535;
        for (int i = 0; i < numRows; i++) {
            if (rowCount[i].count < stats.min2 && stats.min1_i != i) {
                stats.min2 = rowCount[i].count;
                stats.min2_i = i;
            }
        }
    }

    for (int i = 0; i < numRows; i++) {
        BlockageModel::Row &r = rowCount[i];
        r.deviation = stats.avg > 0 ? (r.count - stats.avg) / stats.avg * 100.0 : 0;
        if (r.count < blockCountMin) {
            r.state = 1;
            stats.blocked++;
        } else if (r.count >= blockCountMax) {
            r.state = 2;
            stats.highRows++;
        }
    }

    emit statisticsReady(stats);
}
