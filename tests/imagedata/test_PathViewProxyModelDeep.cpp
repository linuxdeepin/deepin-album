// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for PathViewProxyModel private methods:
// createNextIndexInfo, createPreviousIndexInfo, infoFromIndex, sourcePath.

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QList>
#include <QUrl>
#include <QVariant>
#include <QHash>
#include <QByteArray>
#include <QSharedPointer>
#include <memory>

#include "types.h"
#include "imagedata/imagesourcemodel.h"
#include "imagedata/imageinfo.h"

// Access private members of PathViewProxyModel
#define private public
#include "imagedata/pathviewproxymodel.h"
#undef private

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

ACCESS_PRIVATE_FUN(ImageInfo, void(bool), refreshDataFromCache)

class PathViewProxyModelDeepTest : public ::testing::Test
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
    std::unique_ptr<ImageSourceModel> m_sourceModel;
    std::unique_ptr<PathViewProxyModel> m_proxy;

    void SetUp() override
    {
        stub.clear();
        // Stub refreshDataFromCache to prevent real file I/O during ImageInfo creation
        stub.set_lamda(get_private_fun::ImageInforefreshDataFromCache(),
                       [](ImageInfo *, bool) {});

        m_sourceModel = std::make_unique<ImageSourceModel>();
        QList<QUrl> files;
        for (int i = 0; i < 5; ++i) {
            files << QUrl(QString("file:///tmp/test_deep_%1.jpg").arg(i));
        }
        m_sourceModel->setImageFiles(files);

        m_proxy = std::make_unique<PathViewProxyModel>(m_sourceModel.get());
        m_proxy->resetModel(2, 0);
    }

    void TearDown() override
    {
        m_proxy.reset();
        m_sourceModel.reset();
        stub.clear();
    }

    PathViewProxyModel::IndexInfoPtr makeInfo(const QUrl &url, int index, int frameCount = 1, int frameIndex = 0)
    {
        auto info = PathViewProxyModel::IndexInfoPtr::create();
        info->url = url;
        info->index = index;
        info->frameCount = frameCount;
        info->frameIndex = frameIndex;
        return info;
    }
};

// ─────────────────────── sourcePath ───────────────────────

// Valid source index returns the URL from the source model.
TEST_F(PathViewProxyModelDeepTest, SourcePath_ValidIndex_ReturnsUrl)
{
    QUrl url = m_proxy->sourcePath(0);
    EXPECT_EQ(url, QUrl("file:///tmp/test_deep_0.jpg"));
}

// Valid source index in the middle returns the correct URL.
TEST_F(PathViewProxyModelDeepTest, SourcePath_MiddleIndex_ReturnsUrl)
{
    QUrl url = m_proxy->sourcePath(3);
    EXPECT_EQ(url, QUrl("file:///tmp/test_deep_3.jpg"));
}

// Last valid index returns the correct URL.
TEST_F(PathViewProxyModelDeepTest, SourcePath_LastIndex_ReturnsUrl)
{
    QUrl url = m_proxy->sourcePath(4);
    EXPECT_EQ(url, QUrl("file:///tmp/test_deep_4.jpg"));
}

// Out-of-range index (>= rowCount) returns empty URL.
TEST_F(PathViewProxyModelDeepTest, SourcePath_OutOfRange_ReturnsEmpty)
{
    QUrl url = m_proxy->sourcePath(5);
    EXPECT_TRUE(url.isEmpty());
}

// Negative index returns empty URL.
TEST_F(PathViewProxyModelDeepTest, SourcePath_NegativeIndex_ReturnsEmpty)
{
    QUrl url = m_proxy->sourcePath(-1);
    EXPECT_TRUE(url.isEmpty());
}

// ─────────────────────── infoFromIndex ───────────────────────

// Valid index returns IndexInfo with correct url and index.
TEST_F(PathViewProxyModelDeepTest, InfoFromIndex_ValidIndex_ReturnsInfo)
{
    auto info = m_proxy->infoFromIndex(1);
    ASSERT_NE(info, nullptr);
    EXPECT_EQ(info->index, 1);
    EXPECT_EQ(info->url, QUrl("file:///tmp/test_deep_1.jpg"));
    EXPECT_GE(info->frameCount, 1);
    EXPECT_EQ(info->frameIndex, 0);
}

// Valid index with frameIndex returns bounded frameIndex.
TEST_F(PathViewProxyModelDeepTest, InfoFromIndex_ValidIndexWithFrameIndex_ReturnsBoundedFrame)
{
    auto info = m_proxy->infoFromIndex(0, 0);
    ASSERT_NE(info, nullptr);
    EXPECT_EQ(info->frameIndex, 0);
}

// Invalid index (out of range) returns nullptr.
TEST_F(PathViewProxyModelDeepTest, InfoFromIndex_OutOfRange_ReturnsNull)
{
    auto info = m_proxy->infoFromIndex(100);
    EXPECT_EQ(info, nullptr);
}

// Negative index returns nullptr.
TEST_F(PathViewProxyModelDeepTest, InfoFromIndex_NegativeIndex_ReturnsNull)
{
    auto info = m_proxy->infoFromIndex(-1);
    EXPECT_EQ(info, nullptr);
}

// ─────────────────────── createPreviousIndexInfo ───────────────────────

// Null baseInfo returns nullptr.
TEST_F(PathViewProxyModelDeepTest, CreatePreviousIndexInfo_NullBase_ReturnsNull)
{
    PathViewProxyModel::IndexInfoPtr nullInfo;
    auto result = m_proxy->createPreviousIndexInfo(nullInfo);
    EXPECT_EQ(result, nullptr);
}

// baseInfo with frameIndex > 0 returns same image with frameIndex - 1.
TEST_F(PathViewProxyModelDeepTest, CreatePreviousIndexInfo_FrameIndexGreaterThanZero_ReturnsPreviousFrame)
{
    auto base = makeInfo(QUrl("file:///tmp/test_deep_2.jpg"), 2, 5, 3);
    auto result = m_proxy->createPreviousIndexInfo(base);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(result->index, 2);
    EXPECT_EQ(result->frameIndex, 2);
    EXPECT_EQ(result->frameCount, 5);
}

// baseInfo with frameIndex == 0 returns previous image, last frame.
TEST_F(PathViewProxyModelDeepTest, CreatePreviousIndexInfo_FrameIndexZero_ReturnsPreviousImage)
{
    auto base = makeInfo(QUrl("file:///tmp/test_deep_2.jpg"), 2, 1, 0);
    auto result = m_proxy->createPreviousIndexInfo(base);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(result->index, 1);
    EXPECT_EQ(result->url, QUrl("file:///tmp/test_deep_1.jpg"));
    // frameIndex should be frameCount - 1 of the previous image (default 1 → 0)
    EXPECT_EQ(result->frameIndex, 0);
}

// baseInfo at index 0 with frameIndex 0 → previous image index is -1 (out of range) → nullptr.
TEST_F(PathViewProxyModelDeepTest, CreatePreviousIndexInfo_AtFirstImage_ReturnsNull)
{
    auto base = makeInfo(QUrl("file:///tmp/test_deep_0.jpg"), 0, 1, 0);
    auto result = m_proxy->createPreviousIndexInfo(base);
    // sourcePath(-1) returns empty → infoFromIndex returns nullptr
    EXPECT_EQ(result, nullptr);
}

// ─────────────────────── createNextIndexInfo ───────────────────────

// Null baseInfo returns nullptr.
TEST_F(PathViewProxyModelDeepTest, CreateNextIndexInfo_NullBase_ReturnsNull)
{
    PathViewProxyModel::IndexInfoPtr nullInfo;
    auto result = m_proxy->createNextIndexInfo(nullInfo);
    EXPECT_EQ(result, nullptr);
}

// baseInfo with frameIndex < frameCount - 1 returns same image with frameIndex + 1.
TEST_F(PathViewProxyModelDeepTest, CreateNextIndexInfo_FrameIndexLessThanMax_ReturnsNextFrame)
{
    auto base = makeInfo(QUrl("file:///tmp/test_deep_2.jpg"), 2, 5, 2);
    auto result = m_proxy->createNextIndexInfo(base);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(result->index, 2);
    EXPECT_EQ(result->frameIndex, 3);
    EXPECT_EQ(result->frameCount, 5);
}

// baseInfo at last frame (frameIndex == frameCount - 1) returns next image, frame 0.
TEST_F(PathViewProxyModelDeepTest, CreateNextIndexInfo_AtLastFrame_ReturnsNextImage)
{
    auto base = makeInfo(QUrl("file:///tmp/test_deep_2.jpg"), 2, 3, 2);
    auto result = m_proxy->createNextIndexInfo(base);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(result->index, 3);
    EXPECT_EQ(result->url, QUrl("file:///tmp/test_deep_3.jpg"));
    EXPECT_EQ(result->frameIndex, 0);
}

// baseInfo at last image, last frame → next image index is out of range → nullptr.
TEST_F(PathViewProxyModelDeepTest, CreateNextIndexInfo_AtLastImage_ReturnsNull)
{
    auto base = makeInfo(QUrl("file:///tmp/test_deep_4.jpg"), 4, 1, 0);
    auto result = m_proxy->createNextIndexInfo(base);
    // sourcePath(5) returns empty → infoFromIndex returns nullptr
    EXPECT_EQ(result, nullptr);
}

// ─────────────────────── createNext/Previous integration ───────────────────────

// Chaining createNext and createPrevious returns to the original index.
TEST_F(PathViewProxyModelDeepTest, CreateNextThenPrevious_ReturnsToOriginal)
{
    auto base = makeInfo(QUrl("file:///tmp/test_deep_2.jpg"), 2, 1, 0);
    auto next = m_proxy->createNextIndexInfo(base);
    ASSERT_NE(next, nullptr);
    EXPECT_EQ(next->index, 3);

    auto prev = m_proxy->createPreviousIndexInfo(next);
    ASSERT_NE(prev, nullptr);
    EXPECT_EQ(prev->index, 2);
}

// Chaining createPrevious and createNext returns to the original index.
TEST_F(PathViewProxyModelDeepTest, CreatePreviousThenNext_ReturnsToOriginal)
{
    auto base = makeInfo(QUrl("file:///tmp/test_deep_2.jpg"), 2, 1, 0);
    auto prev = m_proxy->createPreviousIndexInfo(base);
    ASSERT_NE(prev, nullptr);
    EXPECT_EQ(prev->index, 1);

    auto next = m_proxy->createNextIndexInfo(prev);
    ASSERT_NE(next, nullptr);
    EXPECT_EQ(next->index, 2);
}
