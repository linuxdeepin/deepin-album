// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 用例计数声明（self-check-structural 验证此块）：
// | method | level | factors | min | actual |
// |--------|-------|---------|-----|--------|
// | MultiImageLoad::CacheImage::CacheImage | mid | complexity:3 | 2 | 4 |
// ─── 生成后填入 actual 列，低于 min 即违规 ───

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QImage>
#include <QSize>
#include <memory>

// CacheImage is a private nested struct of MultiImageLoad — expose it
#define private public
#include "thumbnailload.h"
#undef private

#include "configsetter.h"
#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

class CacheImageTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "test";
            static char *argv[] = {arg0, nullptr};
            new QGuiApplication(argc, argv);
        }
    }

    static void TearDownTestSuite() {}

    StubExt stub;

    void SetUp() override
    {
        stub.clear();
        // Stub LibConfigSetter::value to avoid null m_settings crash
        stub.set_lamda(ADDR(LibConfigSetter, value),
                       [](LibConfigSetter *, const QString &, const QString &,
                          const QVariant &defaultValue) -> QVariant {
                           return defaultValue;
                       });
    }

    void TearDown() override
    {
        stub.clear();
    }
};

// B1: Valid image larger than 100x100 — thumbnail scaled to 100x100, originSize preserves original
TEST_F(CacheImageTest, Constructor_LargeImage_ScalesThumbnail_PreservesOriginSize)
{
    QImage img(300, 200, QImage::Format_RGB32);
    img.fill(Qt::red);

    MultiImageLoad::CacheImage cache(img);

    EXPECT_EQ(cache.imgThumbnail.size(), QSize(100, 100));
    EXPECT_EQ(cache.originSize, QSize(300, 200));
}

// B2: Image already 100x100 — thumbnail stays 100x100
TEST_F(CacheImageTest, Constructor_ExactSize_ThumbnailUnchanged)
{
    QImage img(100, 100, QImage::Format_RGB32);
    img.fill(Qt::blue);

    MultiImageLoad::CacheImage cache(img);

    EXPECT_EQ(cache.imgThumbnail.size(), QSize(100, 100));
    EXPECT_EQ(cache.originSize, QSize(100, 100));
}

// B3: Null image — does not crash, thumbnail is null
TEST_F(CacheImageTest, Constructor_NullImage_DoesNotCrash)
{
    QImage nullImg;

    MultiImageLoad::CacheImage cache(nullImg);

    EXPECT_TRUE(cache.imgThumbnail.isNull());
    EXPECT_TRUE(cache.originSize.isEmpty());
}

// B4: Small image (smaller than 100x100) — still scaled to 100x100 (scaled up)
TEST_F(CacheImageTest, Constructor_SmallImage_ScalesUpToThumbnail)
{
    QImage img(50, 50, QImage::Format_RGB32);
    img.fill(Qt::green);

    MultiImageLoad::CacheImage cache(img);

    EXPECT_EQ(cache.imgThumbnail.size(), QSize(100, 100));
    EXPECT_EQ(cache.originSize, QSize(50, 50));
}
