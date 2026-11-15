// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Vehicle brands: the names, the config icons and the 3D textures that
// belong to them.
//
// Mirrors AgOpenGPS 6.8.5:
//   SourceCode/AgOpenGPS.Core/Models/Vehicle/BrandEnums.cs  - the brand enums
//   SourceCode/GPS/Classes/Brands.cs                        - brand -> bitmap
//   SourceCode/GPS/ResourcesBrands/Brands/                   - the png files

#ifndef VEHICLEBRANDS_H
#define VEHICLEBRANDS_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QQmlEngine>
#include <QJSEngine>

class VehicleBrands : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(VehicleBrands)
    QML_SINGLETON

public:
    // Vehicle kinds. Same values as SettingsManager::vehicle_vehicleType
    enum Kind
    {
        Tractor = 0,
        Harvester = 1,
        Articulated = 2
    };
    Q_ENUM(Kind)

    // C++ singleton access
    static VehicleBrands *instance();
    static VehicleBrands *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);

    // ===== QML interface =====

    // Brand names offered for the given vehicle kind, in display order.
    Q_INVOKABLE QStringList brands(int kind) const;

    // Normalizes a brand name to the spelling used in the settings.
    // Unknown brands fall back to the AgOpenGPS brand.
    Q_INVOKABLE QString canonicalBrand(const QString &brand, int kind) const;

    // Path of the config icon, relative to the images/ folder.
    // Example: "Config/Brand/Case.png"
    Q_INVOKABLE QString iconRelativePath(const QString &brand) const;

    // Path of the vehicle texture, relative to the images/ folder.
    // Example: "Config/Tractor/z_TractorCase.png"
    Q_INVOKABLE QString textureRelativePath(int kind, const QString &brand) const;

    // Path of the rear part of an articulated vehicle, relative to the
    // images/ folder.
    // Example: "Config/4WD/z_4WDRearCase.png"

    // ===== C++ interface =====

    // Full resource path of a path relative to the images/ folder.
    // Example: ":/AOG/images/Config/Brand/Case.png"
    static QString imageResourcePath(const QString &relativePath);
    static QString resourcePath(const QString &relativePath);

    // Full resource paths for the given brand
    static QString articulatedFrontResourcePath(const QString &brand);
    static QString articulatedRearResourcePath(const QString &brand);

    // The brand currently selected for the given vehicle kind.

private:
    explicit VehicleBrands(QObject *parent = nullptr);
    ~VehicleBrands() override = default;

    static VehicleBrands *s_instance;
};

#endif // VEHICLEBRANDS_H
