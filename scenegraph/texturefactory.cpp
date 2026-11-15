// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Texture factory implementation

#include "texturefactory.h"
#include "textnode.h"
#include "settingsmanager.h"
#include "vehiclebrands.h"
#include <QQuickWindow>
#include <QImage>
#include <QPainter>
#include <QFont>
#include <QFontMetricsF>
#include <QtMath>

// Resource paths must use URL format:
// - LOCAL_QML: "local:/path" for filesystem access during development
// - Normal:    ":/AOG/path" for compiled Qt resources
#ifdef LOCAL_QML
#define TEXTURE_PREFIX "local:/images/textures/"
#else
#define TEXTURE_PREFIX ":/AOG/images/textures/"
#endif

TextureFactory::TextureFactory(QQuickWindow *window)
    : m_window(window)
{
}

TextureFactory::~TextureFactory()
{
    clear();
}

QSGTexture *TextureFactory::texture(TextureId id)
{
    // Return cached texture if available
    auto it = m_textures.find(id);
    if (it != m_textures.end()) {
        return it.value();
    }

    // Load and cache the texture
    QSGTexture *tex = loadTexture(id);
    if (tex) {
        m_textures.insert(id, tex);
    }
    return tex;
}

void TextureFactory::preload()
{
    if (!m_window) return;
    texture(TextureId::Floor);
    texture(TextureId::Font);
    texture(TextureId::HydLift);
    texture(TextureId::Tractor);
    texture(TextureId::QuestionMark);
    texture(TextureId::FrontWheels);
    texture(TextureId::Tractor4WDFront);
    texture(TextureId::Tractor4WDRear);
    texture(TextureId::Harvester);
    texture(TextureId::ToolWheels);
    texture(TextureId::Tire);
}

int TextureFactory::textureWidth(TextureId id)
{
    return textureSize(id).width();
}

int TextureFactory::textureHeight(TextureId id)
{
    return textureSize(id).height();
}

QSize TextureFactory::textureSize(TextureId id)
{
    // Load texture if not already loaded (which also stores the size)
    if (!m_textureSizes.contains(id)) {
        texture(id);
    }
    return m_textureSizes.value(id, QSize(0, 0));
}

void TextureFactory::clear()
{
    for (QSGTexture *tex : std::as_const(m_textures)) {
        delete tex;
    }
    m_textures.clear();
    m_textureSizes.clear();
}

void TextureFactory::invalidateVehicleTextures()
{
    const TextureId vehicleIds[] = {
        TextureId::Tractor,
        TextureId::Harvester,
        TextureId::Tractor4WDFront,
        TextureId::Tractor4WDRear
    };

    for (TextureId id : vehicleIds) {
        if (auto it = m_textures.find(id); it != m_textures.end()) {
            delete it.value();
            m_textures.erase(it);
        }
        m_textureSizes.remove(id);
    }
}

QSGTexture *TextureFactory::loadTexture(TextureId id)
{
    if (!m_window) {
        return nullptr;
    }

    // The font glyph atlas is generated at runtime with QPainter so it can
    // include Cyrillic (the shipped Font.png only holds the ASCII range).
    QImage image;
    if (id == TextureId::Font)
        image = buildFontTexture();
    else
        image = QImage(texturePath(id));

    if (image.isNull()) {
        qWarning() << "TextureFactory: Failed to load texture:" << texturePath(id);
        return nullptr;
    }

    // Convert to RGBA format for consistent texture handling
    if (image.format() != QImage::Format_RGBA8888 &&
        image.format() != QImage::Format_RGBA8888_Premultiplied) {
        image = image.convertToFormat(QImage::Format_RGBA8888);
    }

    // Store the image size before creating texture
    m_textureSizes.insert(id, image.size());

    // The floor texture is tiled across the whole field and seen at grazing
    // angles; without mipmaps the distant part turns into sparkling noise.
    const QQuickWindow::CreateTextureOptions options =
        (id == TextureId::Floor) ? QQuickWindow::TextureHasMipmaps
                                 : QQuickWindow::CreateTextureOptions();
    QSGTexture *tex = m_window->createTextureFromImage(image, options);
    if (tex) {
        // Default texture settings - can be customized per texture if needed
        tex->setHorizontalWrapMode(QSGTexture::ClampToEdge);
        tex->setVerticalWrapMode(QSGTexture::ClampToEdge);
        tex->setFiltering(QSGTexture::Linear);
        tex->setMipmapFiltering(QSGTexture::None);

        // Special case: Floor texture needs repeat wrapping and mipmapping
        if (id == TextureId::Floor) {
            tex->setHorizontalWrapMode(QSGTexture::Repeat);
            tex->setVerticalWrapMode(QSGTexture::Repeat);
            tex->setMipmapFiltering(QSGTexture::Linear);
        }
    }

    return tex;
}

QImage TextureFactory::buildFontTexture() const
{
    const int glyphW = FontMetrics::GlyphWidth;
    const int glyphH = FontMetrics::GlyphHeight;
    const int glyphsPerLine = FontMetrics::GlyphsPerLine;

    // Max atlas index used by TextNode::glyphIndex() is 0x80+65 (ё) = 193,
    // requiring 13 rows of 16 glyphs.
    const int rows = 13;
    const int width = glyphsPerLine * glyphW;
    const int height = rows * glyphH;

    QImage atlas(width, height, QImage::Format_ARGB32);
    atlas.fill(Qt::transparent);

    QFont font;
    font.setPixelSize(glyphH - 2);
    QFontMetricsF fm(font);

    // Every character the atlas must contain
    QVector<QChar> chars;
    for (int c = 0x20; c <= 0x7E; ++c) chars.append(QChar(c));
    for (int c = 0x410; c <= 0x44F; ++c) chars.append(QChar(c));
    chars.append(QChar(0x401)); // Ё
    chars.append(QChar(0x451)); // ё

    for (const QChar &ch : chars) {
        int idx = TextNode::glyphIndex(ch);
        if (idx < 0 || idx >= glyphsPerLine * rows)
            continue;

        const int col = idx % glyphsPerLine;
        const int row = idx / glyphsPerLine;
        const double cellX = col * glyphW;
        const double cellY = row * glyphH;

        const QString str(ch);
        QRectF br = fm.boundingRect(str);
        const int gw = qCeil(br.width()) + 6;
        const int gh = qCeil(br.height()) + 6;

        // Render the glyph into its own tight image first
        QImage glyphImg(qMax(1, gw), qMax(1, gh), QImage::Format_ARGB32);
        glyphImg.fill(Qt::transparent);
        QPainter cp(&glyphImg);
        cp.setRenderHint(QPainter::TextAntialiasing);
        cp.setFont(font);
        cp.setPen(QColor(255, 255, 255, 255));
        cp.drawText(QPointF(3.0 - br.left(), 3.0 - br.top()), str);
        cp.end();

        // Scale to fit inside the 16x32 cell (keeping aspect, no bleed into neighbours)
        const double contentW = gw - 6;
        const double contentH = gh - 6;
        double s = qMin(15.0 / contentW, 30.0 / contentH);
        s = qMin(s, 1.0);
        const QSize scaledSize(gw * s >= 1 ? qRound(gw * s) : 1,
                               gh * s >= 1 ? qRound(gh * s) : 1);
        QImage scaled = glyphImg.scaled(scaledSize,
                                        Qt::IgnoreAspectRatio,
                                        Qt::SmoothTransformation);

        QPainter atlasPainter(&atlas);
        atlasPainter.setRenderHint(QPainter::SmoothPixmapTransform);
        atlasPainter.drawImage(QPointF(cellX + (glyphW - scaled.width()) / 2.0,
                                       cellY + (glyphH - scaled.height()) / 2.0),
                               scaled);
        atlasPainter.end();
    }

    return atlas;
}

QString TextureFactory::texturePath(TextureId id) const
{
    SettingsManager *settings = SettingsManager::instance();
    int vehicleType = settings->vehicle_vehicleType();

    switch (id) {
    case TextureId::Floor:
        return QStringLiteral(TEXTURE_PREFIX "floor.png");
    case TextureId::Font:
        return QStringLiteral(TEXTURE_PREFIX "Font.png");
    case TextureId::HydLift:
        return QStringLiteral(TEXTURE_PREFIX "Lift.png");
    case TextureId::QuestionMark:
        return QStringLiteral(TEXTURE_PREFIX "z_QuestionMark.png");
    case TextureId::FrontWheels:
        return QStringLiteral(TEXTURE_PREFIX "FrontWheels.png");
    case TextureId::ToolWheels:
        return QStringLiteral(TEXTURE_PREFIX "z_Tool.png");
    case TextureId::Tire:
        return QStringLiteral(TEXTURE_PREFIX "z_Tire.png");
    case TextureId::Tractor:
        if (vehicleType == 1)
            return VehicleBrands::imageResourcePath(VehicleBrands::instance()->textureRelativePath(VehicleBrands::Harvester, settings->brand_HBrand()));
        if (vehicleType == 2)
            return VehicleBrands::imageResourcePath(VehicleBrands::instance()->textureRelativePath(VehicleBrands::Articulated, settings->brand_WDBrand()));
        return VehicleBrands::imageResourcePath(VehicleBrands::instance()->textureRelativePath(VehicleBrands::Tractor, settings->brand_TBrand()));
    case TextureId::Harvester:
        return VehicleBrands::imageResourcePath(VehicleBrands::instance()->textureRelativePath(VehicleBrands::Harvester, settings->brand_HBrand()));
    case TextureId::Tractor4WDFront:
        return VehicleBrands::articulatedFrontResourcePath(settings->brand_WDBrand());
    case TextureId::Tractor4WDRear:
        return VehicleBrands::articulatedRearResourcePath(settings->brand_WDBrand());
    }

    return QString();
}
