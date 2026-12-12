// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for QImageItem:
// initDamage, nativeHeight, nativeWidth, setFillMode, updateDamageImage.

#include <gtest/gtest.h>
#include <QApplication>
#include <QImage>
#include <QSignalSpy>
#include <QQuickItem>
#include <memory>

#include "thumbnailview/qimageitem.h"
#include "imageengine/imagedataservice.h"
#include "configsetter.h"

#include "stubext.h"

using namespace stub_ext;

class QImageItemExtendedTest : public ::testing::Test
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

    QImage makeTestImage(int w, int h)
    {
        QImage img(w, h, QImage::Format_RGB32);
        img.fill(Qt::green);
        return img;
    }
};

// ─────────────────────────── nativeWidth ───────────────────────────

// Default image is null → nativeWidth returns 0.
TEST_F(QImageItemExtendedTest, NativeWidth_DefaultZero)
{
    EXPECT_EQ(m_item->nativeWidth(), 0);
}

// After setting an image, nativeWidth returns the image width (dpr defaults to 1).
TEST_F(QImageItemExtendedTest, NativeWidth_ReturnsImageWidth)
{
    QImage img = makeTestImage(48, 32);
    m_item->setImage(img);
    EXPECT_EQ(m_item->nativeWidth(), 48);
}

// nativeWidth respects devicePixelRatio.
TEST_F(QImageItemExtendedTest, NativeWidth_RespectsDevicePixelRatio)
{
    QImage img = makeTestImage(60, 40);
    img.setDevicePixelRatio(2);
    m_item->setImage(img);
    EXPECT_EQ(m_item->nativeWidth(), 30);
}

// ─────────────────────────── nativeHeight ───────────────────────────

// Default image is null → nativeHeight returns 0.
TEST_F(QImageItemExtendedTest, NativeHeight_DefaultZero)
{
    EXPECT_EQ(m_item->nativeHeight(), 0);
}

// After setting an image, nativeHeight returns the image height (dpr defaults to 1).
TEST_F(QImageItemExtendedTest, NativeHeight_ReturnsImageHeight)
{
    QImage img = makeTestImage(48, 32);
    m_item->setImage(img);
    EXPECT_EQ(m_item->nativeHeight(), 32);
}

// nativeHeight respects devicePixelRatio.
TEST_F(QImageItemExtendedTest, NativeHeight_RespectsDevicePixelRatio)
{
    QImage img = makeTestImage(60, 40);
    img.setDevicePixelRatio(2);
    m_item->setImage(img);
    EXPECT_EQ(m_item->nativeHeight(), 20);
}

// nativeWidth/nativeHeight after resetImage returns to 0.
TEST_F(QImageItemExtendedTest, NativeSize_AfterReset_ReturnsZero)
{
    m_item->setImage(makeTestImage(50, 50));
    ASSERT_EQ(m_item->nativeWidth(), 50);
    ASSERT_EQ(m_item->nativeHeight(), 50);

    m_item->resetImage();
    EXPECT_EQ(m_item->nativeWidth(), 0);
    EXPECT_EQ(m_item->nativeHeight(), 0);
}

// ─────────────────────────── setFillMode ───────────────────────────

// Default fillMode is Stretch.
TEST_F(QImageItemExtendedTest, FillMode_DefaultStretch)
{
    EXPECT_EQ(m_item->fillMode(), QImageItem::Stretch);
}

// Setting a different fillMode changes the value and emits fillModeChanged.
TEST_F(QImageItemExtendedTest, SetFillMode_PreserveAspectFit_EmitsSignal)
{
    QSignalSpy spy(m_item.get(), &QImageItem::fillModeChanged);
    m_item->setFillMode(QImageItem::PreserveAspectFit);
    EXPECT_EQ(m_item->fillMode(), QImageItem::PreserveAspectFit);
    EXPECT_EQ(spy.count(), 1);
}

// Setting the same fillMode does not emit the signal.
TEST_F(QImageItemExtendedTest, SetFillMode_SameValue_NoSignal)
{
    m_item->setFillMode(QImageItem::PreserveAspectFit);
    ASSERT_EQ(m_item->fillMode(), QImageItem::PreserveAspectFit);

    QSignalSpy spy(m_item.get(), &QImageItem::fillModeChanged);
    m_item->setFillMode(QImageItem::PreserveAspectFit);
    EXPECT_EQ(spy.count(), 0);
}

// Set fillMode to PreserveAspectCrop.
TEST_F(QImageItemExtendedTest, SetFillMode_PreserveAspectCrop)
{
    QSignalSpy spy(m_item.get(), &QImageItem::fillModeChanged);
    m_item->setFillMode(QImageItem::PreserveAspectCrop);
    EXPECT_EQ(m_item->fillMode(), QImageItem::PreserveAspectCrop);
    EXPECT_EQ(spy.count(), 1);
}

// Set fillMode to Tile.
TEST_F(QImageItemExtendedTest, SetFillMode_Tile)
{
    m_item->setFillMode(QImageItem::Tile);
    EXPECT_EQ(m_item->fillMode(), QImageItem::Tile);
}

// Set fillMode to TileVertically.
TEST_F(QImageItemExtendedTest, SetFillMode_TileVertically)
{
    m_item->setFillMode(QImageItem::TileVertically);
    EXPECT_EQ(m_item->fillMode(), QImageItem::TileVertically);
}

// Set fillMode to TileHorizontally.
TEST_F(QImageItemExtendedTest, SetFillMode_TileHorizontally)
{
    m_item->setFillMode(QImageItem::TileHorizontally);
    EXPECT_EQ(m_item->fillMode(), QImageItem::TileHorizontally);
}

// Set fillMode to Pad.
TEST_F(QImageItemExtendedTest, SetFillMode_Pad)
{
    m_item->setFillMode(QImageItem::Pad);
    EXPECT_EQ(m_item->fillMode(), QImageItem::Pad);
}

// Cycle through all fill modes and verify each transition emits the signal.
TEST_F(QImageItemExtendedTest, SetFillMode_CycleAllModes)
{
    QSignalSpy spy(m_item.get(), &QImageItem::fillModeChanged);

    m_item->setFillMode(QImageItem::PreserveAspectFit);
    m_item->setFillMode(QImageItem::PreserveAspectCrop);
    m_item->setFillMode(QImageItem::Tile);
    m_item->setFillMode(QImageItem::TileVertically);
    m_item->setFillMode(QImageItem::TileHorizontally);
    m_item->setFillMode(QImageItem::Pad);
    m_item->setFillMode(QImageItem::Stretch);

    EXPECT_EQ(m_item->fillMode(), QImageItem::Stretch);
    EXPECT_EQ(spy.count(), 7);
}

// ─────────────────────────── initDamage / updateDamageImage ───────────────────────────

// initDamage is a static method that initializes the damage image. Should not crash.
TEST_F(QImageItemExtendedTest, InitDamage_NoCrash)
{
    QImageItem::initDamage();
    SUCCEED();
}

// initDamage can be called multiple times safely.
TEST_F(QImageItemExtendedTest, InitDamage_CallableMultipleTimes)
{
    QImageItem::initDamage();
    QImageItem::initDamage();
    QImageItem::initDamage();
    SUCCEED();
}

// initDamage after setImage still works (static, independent of instance state).
TEST_F(QImageItemExtendedTest, InitDamage_AfterSetImage_NoCrash)
{
    m_item->setImage(makeTestImage(10, 10));
    QImageItem::initDamage();
    SUCCEED();
}
