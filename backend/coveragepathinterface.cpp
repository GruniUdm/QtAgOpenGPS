// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#include <QCoreApplication>
#include "coveragepathinterface.h"

CoveragePathInterface *CoveragePathInterface::s_instance = nullptr;
QMutex CoveragePathInterface::s_mutex;
bool CoveragePathInterface::s_cpp_created = false;

CoveragePathInterface::CoveragePathInterface(QObject *parent)
    : QObject{parent}
{
    m_boundaryLineModel = new FenceLineModel(this);
}

CoveragePathInterface *CoveragePathInterface::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new CoveragePathInterface();
        s_cpp_created = true;
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

CoveragePathInterface *CoveragePathInterface::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if (!s_instance) {
        s_instance = new CoveragePathInterface();
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}
