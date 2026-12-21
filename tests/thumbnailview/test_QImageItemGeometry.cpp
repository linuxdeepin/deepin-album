// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for QImageItem:
// - updateDamageImage(): Light/Dark theme branches
// - geometryChange()/geometryChanged(): painted rect and signal updates

#include <gtest/gtest.h>
#include <QApplication>
#include <QImage>
#include <QSignalSpy>
#include <QQuickItem>
#include <QQuickPaintedItem>
#include <memory>

#include <DGuiApplicationHelper>
#include <DDciIcon>

#include "thumbnailview/qimageitem.h"
#include "imageengine/imagedataservice.h"
#include "configsetter.h"

#include "stubext.h"
#include "addr_pri.h"

DGUI_USE_NAMESPACE

using namespace stub_ext;

// Access private static method updateDamageImage
ACCESS_PRIVATE_STATIC_FUN(QImageItem, void(), updateDamageImage)
// Access private field m_paintedRect
ACCESS_PRIVATE_FIELD(QImageItem, QRect, m_paintedRect)
// Access private static field s_damage without redefining it (that macro emits a definition
// which would collide with the one in qimageitem.cpp).
PRIVATE_ACCESS_DETAIL_ACCESS_PRIVATE_STATIC_FIELD(QImageItemSDamageTag, QImageItem, QImage, s_damage)

class QImageItemGeometryTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "test";
            static char *argv[] = {arg0, nullptr};
            new QApplication(argc, argv);
        }
    }

    static void TearDownTestSuite() {}

    StubExt stub;
    std::unique_ptr<QImageItem> m_item;

    void SetUp() override
    {
        stub.clear();

        stub.set_lamda(ADDR(LibConfigSetter, value),
            [](LibConfigSetter *, const QString &, const QString &, const QVariant &dv) -> QVariant {
                return dv;
            });

        stub.set_lamda(ADDR(QQuickItem, update), []() {});

        m_item = std::make_unique<QImageItem>();
    }

    void TearDown() override
    {
        m_item.reset();
        stub.clear();
    }

    // Stub DGuiApplicationHelper::themeType so updateDamageImage picks the given theme branch.
    void setThemeType(DGuiApplicationHelper::ColorType type)
    {
        stub.set_lamda(ADDR(DGuiApplicationHelper, themeType),
            [type]() { return type; });
    }

    // Stub DDciIcon::pixmap to return a known non-null pixmap so updateDamageImage produces
    // a deterministic s_damage image regardless of the installed icon theme.
    void stubDciIconPixmap()
    {
        // DTK6 has no 3-arg pixmap overload; the source (qimageitem.cpp:57) calls the 5-arg form
        // pixmap(qreal, int, Theme, Mode, const DDciIconPalette &) const, so stub that overload.
        using PixmapFn = QPixmap (DDciIcon::*)(qreal, int, DDciIcon::Theme, DDciIcon::Mode,
                                               const DDciIconPalette &) const;
        stub.set_lamda(static_cast<PixmapFn>(&DDciIcon::pixmap),
            [](DDciIcon *, qreal, int, DDciIcon::Theme, DDciIcon::Mode,
               const DDciIconPalette &) -> QPixmap {
                QPixmap pixmap(200, 200);
                pixmap.fill(Qt::red);
                return pixmap;
            });
    }

    QImage makeTestImage(int w, int h)
    {
        QImage img(w, h, QImage::Format_RGB32);
        img.fill(Qt::blue);
        return img;
    }
};

// ============ updateDamageImage: Light theme branch ============

// updateDamageImage with LightType theme should populate s_damage from the DCI icon.
TEST_F(QImageItemGeometryTest, UpdateDamageImage_LightTheme_UpdatesDamageImage)
{
    auto &damage = access_private_static_field::QImageItem::QImageItems_damage();
    damage = QImage();
    stubDciIconPixmap();
    setThemeType(DGuiApplicationHelper::LightType);

    call_private_static_fun::QImageItem::QImageItemupdateDamageImage();

    EXPECT_FALSE(damage.isNull());
    EXPECT_EQ(damage.size(), QSize(200, 200));
}

// ============ updateDamageImage: Dark theme branch ============

TEST_F(QImageItemGeometryTest, UpdateDamageImage_DarkTheme_UpdatesDamageImage)
{
    auto &damage = access_private_static_field::QImageItem::QImageItems_damage();
    damage = QImage();
    stubDciIconPixmap();
    setThemeType(DGuiApplicationHelper::DarkType);

    call_private_static_fun::QImageItem::QImageItemupdateDamageImage();

    EXPECT_FALSE(damage.isNull());
    EXPECT_EQ(damage.size(), QSize(200, 200));
}

// ============ updateDamageImage: both themes called sequentially ============

TEST_F(QImageItemGeometryTest, UpdateDamageImage_BothThemes_UpdatesDamageImage)
{
    auto &damage = access_private_static_field::QImageItem::QImageItems_damage();
    stubDciIconPixmap();

    damage = QImage();
    setThemeType(DGuiApplicationHelper::LightType);
    call_private_static_fun::QImageItem::QImageItemupdateDamageImage();
    EXPECT_FALSE(damage.isNull());

    damage = QImage();
    setThemeType(DGuiApplicationHelper::DarkType);
    call_private_static_fun::QImageItem::QImageItemupdateDamageImage();
    EXPECT_FALSE(damage.isNull());
}

// ============ updateDamageImage: called via initDamage ============

TEST_F(QImageItemGeometryTest, InitDamage_LightTheme_UpdatesDamageImage)
{
    auto &damage = access_private_static_field::QImageItem::QImageItems_damage();
    damage = QImage();
    stubDciIconPixmap();
    setThemeType(DGuiApplicationHelper::LightType);

    QImageItem::initDamage();

    EXPECT_FALSE(damage.isNull());
    EXPECT_EQ(damage.size(), QSize(200, 200));
}

TEST_F(QImageItemGeometryTest, InitDamage_DarkTheme_UpdatesDamageImage)
{
    auto &damage = access_private_static_field::QImageItem::QImageItems_damage();
    damage = QImage();
    stubDciIconPixmap();
    setThemeType(DGuiApplicationHelper::DarkType);

    QImageItem::initDamage();

    EXPECT_FALSE(damage.isNull());
    EXPECT_EQ(damage.size(), QSize(200, 200));
}

// ============ geometryChange/geometryChanged: painted rect update ============

// Setting width/height triggers geometryChange, which calls updatePaintedRect.
// In Stretch mode (default), paintedRect = boundingRect.
TEST_F(QImageItemGeometryTest, GeometryChange_UpdatesPaintedRect)
{
    ASSERT_EQ(m_item->paintedWidth(), 0);
    ASSERT_EQ(m_item->paintedHeight(), 0);

    m_item->setWidth(100);
    m_item->setHeight(80);

    // After geometry change, paintedRect should be updated to boundingRect (100x80)
    EXPECT_EQ(m_item->paintedWidth(), 100);
    EXPECT_EQ(m_item->paintedHeight(), 80);
}

// Geometry change with image set — paintedRect should still match bounding rect in Stretch mode
TEST_F(QImageItemGeometryTest, GeometryChange_WithImage_UpdatesPaintedRect)
{
    m_item->setImage(makeTestImage(50, 50));
    ASSERT_EQ(m_item->paintedWidth(), 0);

    m_item->setWidth(200);
    m_item->setHeight(150);

    EXPECT_EQ(m_item->paintedWidth(), 200);
    EXPECT_EQ(m_item->paintedHeight(), 150);
}

// Geometry change emits paintedWidthChanged and paintedHeightChanged when rect changes
TEST_F(QImageItemGeometryTest, GeometryChange_EmitsPaintedSizeSignals)
{
    QSignalSpy widthSpy(m_item.get(), &QImageItem::paintedWidthChanged);
    QSignalSpy heightSpy(m_item.get(), &QImageItem::paintedHeightChanged);

    m_item->setWidth(120);
    m_item->setHeight(90);

    EXPECT_GE(widthSpy.count(), 1);
    EXPECT_GE(heightSpy.count(), 1);
    EXPECT_EQ(m_item->paintedWidth(), 120);
    EXPECT_EQ(m_item->paintedHeight(), 90);
}

// Geometry change from non-zero to same size — no signal (destRect == sourceRect)
TEST_F(QImageItemGeometryTest, GeometryChange_SameSize_NoSignal)
{
    m_item->setWidth(100);
    m_item->setHeight(80);
    ASSERT_EQ(m_item->paintedWidth(), 100);
    ASSERT_EQ(m_item->paintedHeight(), 80);

    QSignalSpy widthSpy(m_item.get(), &QImageItem::paintedWidthChanged);
    QSignalSpy heightSpy(m_item.get(), &QImageItem::paintedHeightChanged);

    // Set same size again
    m_item->setWidth(100);
    m_item->setHeight(80);

    EXPECT_EQ(widthSpy.count(), 0);
    EXPECT_EQ(heightSpy.count(), 0);
}

// Geometry change with PreserveAspectFit fill mode
TEST_F(QImageItemGeometryTest, GeometryChange_PreserveAspectFit_UpdatesPaintedRect)
{
    m_item->setFillMode(QImageItem::PreserveAspectFit);
    m_item->setImage(makeTestImage(100, 50));  // 2:1 aspect ratio

    m_item->setWidth(200);
    m_item->setHeight(200);

    // With PreserveAspectFit, image is scaled to fit within 200x200 keeping 2:1 ratio → 200x100
    EXPECT_EQ(m_item->paintedWidth(), 200);
    EXPECT_EQ(m_item->paintedHeight(), 100);
}

// Geometry change with PreserveAspectCrop fill mode
TEST_F(QImageItemGeometryTest, GeometryChange_PreserveAspectCrop_UpdatesPaintedRect)
{
    m_item->setFillMode(QImageItem::PreserveAspectCrop);
    m_item->setImage(makeTestImage(100, 50));  // 2:1 aspect ratio

    m_item->setWidth(200);
    m_item->setHeight(200);

    // With PreserveAspectCrop, image is scaled to fill 200x200 expanding → 400x200
    EXPECT_EQ(m_item->paintedWidth(), 400);
    EXPECT_EQ(m_item->paintedHeight(), 200);
}

// Direct access to m_paintedRect via private field accessor after geometry change
TEST_F(QImageItemGeometryTest, GeometryChange_PaintedRectMatchesBoundingRect)
{
    m_item->setWidth(64);
    m_item->setHeight(48);

    const QRect &rect = access_private_field::QImageItemm_paintedRect(*m_item);
    EXPECT_EQ(rect.width(), 64);
    EXPECT_EQ(rect.height(), 48);
}

// Multiple sequential geometry changes
TEST_F(QImageItemGeometryTest, GeometryChange_MultipleChanges_FinalSizeCorrect)
{
    m_item->setWidth(10);
    m_item->setHeight(10);
    ASSERT_EQ(m_item->paintedWidth(), 10);

    m_item->setWidth(50);
    m_item->setHeight(30);

    m_item->setWidth(200);
    m_item->setHeight(100);

    EXPECT_EQ(m_item->paintedWidth(), 200);
    EXPECT_EQ(m_item->paintedHeight(), 100);
}
