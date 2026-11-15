// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Vehicle brands: the names, the config icons and the 3D textures that
// belong to them.

#include "vehiclebrands.h"
#include "settingsmanager.h"

#include <QMutex>
#include <QQmlEngine>
#include <QJSEngine>

#ifdef LOCAL_QML
#define BRAND_IMAGE_PREFIX "local:/images"
#else
#define BRAND_IMAGE_PREFIX ":/AOG/images"
#endif

namespace
{

// One row per brand. A null texture file name means the brand is not
// available for that kind of vehicle.
//
// The order of the rows is the order the brands are shown in for every
// kind of vehicle.
struct BrandEntry
{
    const char *name;
    const char *icon;
    const char *tractor;
    const char *harvester;
    const char *articulatedFront;
    const char *articulatedRear;
};

const BrandEntry s_brands[] = {
    { "AgOpenGPS",  "AoG.png",         "z_TractorAoG.png",      "z_HarvesterAoG.png",      "z_4WDFrontAoG.png",      "z_4WDRearAoG.png"      },
    { "Case",       "Case.png",        "z_TractorCase.png",     "z_HarvesterCase.png",     "z_4WDFrontCase.png",     "z_4WDRearCase.png"     },
    { "Challenger", "Challenger.png",  nullptr,                 nullptr,                  "z_4WDFrontChallenger.png", "z_4WDRearChallenger.png" },
    { "Claas",      "Claas.png",       "z_TractorClaas.png",    "z_HarvesterClaas.png",    nullptr,                 nullptr                 },
    { "Deutz",      "Deutz.png",       "z_TractorDeutz.png",    nullptr,                  nullptr,                 nullptr                 },
    { "Fendt",      "Fendt.png",       "z_TractorFendt.png",    nullptr,                  nullptr,                 nullptr                 },
    { "JohnDeere",  "JohnDeere.png",   "z_TractorJDeere.png",   "z_HarvesterJD.png",       "z_4WDFrontJDeere.png",  "z_4WDRearJDeere.png"  },
    { "Kubota",     "Kubota.png",      "z_TractorKubota.png",   nullptr,                  nullptr,                 nullptr                 },
    { "Massey",     "Massey.png",      "z_TractorMassey.png",   nullptr,                  nullptr,                 nullptr                 },
    { "NewHolland", "NewHolland.png",  "z_TractorNH.png",       "z_HarvesterNH.png",       "z_4WDFrontNH.png",       "z_4WDRearNH.png"       },
    { "Same",       "Same.png",        "z_TractorSame.png",     nullptr,                  nullptr,                 nullptr                 },
    { "Steyr",      "Steyr.png",       "z_TractorSteyr.png",    nullptr,                  nullptr,                 nullptr                 },
    { "Ursus",      "Ursus.png",       "z_TractorUrsus.png",    nullptr,                  nullptr,                 nullptr                 },
    { "Valtra",     "Valtra.png",      "z_TractorValtra.png",   nullptr,                  nullptr,                 nullptr                 },
    { "JCB",        "JCB.png",         "z_TractorJCB.png",      nullptr,                  nullptr,                 nullptr                 },
    { "Holder",     "Holder.png",      nullptr,                 nullptr,                  "z_4WDFrontHolder.png",  "z_4WDRearHolder.png"   },
    { "MTZ",        "MTZ.png",        "z_TractorMTZ.png",      nullptr,                  nullptr,                 nullptr                 },
};

constexpr int s_brandCount = int(sizeof(s_brands) / sizeof(s_brands[0]));

const char *textureFileName(const BrandEntry &entry, int kind)
{
    switch (kind)
    {
    case VehicleBrands::Tractor:    return entry.tractor;
    case VehicleBrands::Harvester:  return entry.harvester;
    case VehicleBrands::Articulated: return entry.articulatedFront;
    default: break;
    }
    return nullptr;
}

const BrandEntry *findBrand(const QString &brand)
{
    for (int i = 0; i < s_brandCount; i++)
    {
        if (brand.compare(QString::fromLatin1(s_brands[i].name), Qt::CaseInsensitive) == 0)
            return &s_brands[i];
    }
    return nullptr;
}

const BrandEntry *defaultBrand()
{
    return &s_brands[0]; // AgOpenGPS
}

QString relativeTexturePath(const BrandEntry &entry, int kind)
{
    const char *fileName = textureFileName(entry, kind);
    if (!fileName)
        return QString();

    switch (kind)
    {
    case VehicleBrands::Tractor:    return QStringLiteral("Config/Tractor/") + QString::fromLatin1(fileName);
    case VehicleBrands::Harvester:  return QStringLiteral("Config/Harvester/") + QString::fromLatin1(fileName);
    case VehicleBrands::Articulated: return QStringLiteral("Config/4WD/") + QString::fromLatin1(fileName);
    default: break;
    }
    return QString();
}

} // namespace

VehicleBrands *VehicleBrands::s_instance = nullptr;

VehicleBrands *VehicleBrands::instance()
{
    if (!s_instance)
    {
        s_instance = new VehicleBrands();
    }
    return s_instance;
}

VehicleBrands *VehicleBrands::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine)
{
    Q_UNUSED(qmlEngine)
    Q_UNUSED(jsEngine)

    if (!s_instance)
    {
        s_instance = new VehicleBrands();
    }
    return s_instance;
}

VehicleBrands::VehicleBrands(QObject *parent)
    : QObject(parent)
{
}

QStringList VehicleBrands::brands(int kind) const
{
    QStringList result;

    for (int i = 0; i < s_brandCount; i++)
    {
        const BrandEntry &entry = s_brands[i];
        if (textureFileName(entry, kind))
        {
            result.append(QString::fromLatin1(entry.name));
        }
    }

    return result;
}

QString VehicleBrands::canonicalBrand(const QString &brand, int kind) const
{
    const BrandEntry *entry = findBrand(brand);
    if (entry && textureFileName(*entry, kind))
    {
        return QString::fromLatin1(entry->name);
    }

    return QString::fromLatin1(defaultBrand()->name);
}

QString VehicleBrands::iconRelativePath(const QString &brand) const
{
    const BrandEntry *entry = findBrand(brand);
    if (!entry)
        entry = defaultBrand();

    return QStringLiteral("Config/Brand/") + QString::fromLatin1(entry->icon);
}

QString VehicleBrands::textureRelativePath(int kind, const QString &brand) const
{
    const BrandEntry *entry = findBrand(canonicalBrand(brand, kind));
    if (!entry)
        entry = defaultBrand();

    return relativeTexturePath(*entry, kind);
}

QString VehicleBrands::resourcePath(const QString &relativePath)
{
    return imageResourcePath(relativePath);
}

QString VehicleBrands::imageResourcePath(const QString &relativePath)
{
    return QStringLiteral(BRAND_IMAGE_PREFIX) + QLatin1Char('/') + relativePath;
}

QString VehicleBrands::articulatedFrontResourcePath(const QString &brand)
{
    const BrandEntry *entry = findBrand(instance()->canonicalBrand(brand, Articulated));
    if (!entry)
        entry = defaultBrand();

    const char *fileName = entry->articulatedFront;
    if (!fileName)
    {
        entry = defaultBrand();
        fileName = entry->articulatedFront;
    }

    return resourcePath(QStringLiteral("Config/4WD/") + QString::fromLatin1(fileName));
}

QString VehicleBrands::articulatedRearResourcePath(const QString &brand)
{
    const BrandEntry *entry = findBrand(instance()->canonicalBrand(brand, Articulated));
    if (!entry)
        entry = defaultBrand();

    const char *fileName = entry->articulatedRear;
    if (!fileName)
    {
        entry = defaultBrand();
        fileName = entry->articulatedRear;
    }

    return resourcePath(QStringLiteral("Config/4WD/") + QString::fromLatin1(fileName));
}

