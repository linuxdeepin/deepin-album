// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later

// Unit tests for PathViewProxyModel private helper methods:
// jumpToIndex, refreshBothSideData, previousPorxyIdx, nextProxyIdx,
// asyncUpdateLoadInfo, updateIndexInfo.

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

class PathViewProxyModelPrivateTest : public ::testing::Test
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
        stub.set_lamda(get_private_fun::ImageInforefreshDataFromCache(),
                       [](ImageInfo *, bool) {});

        m_sourceModel = std::make_unique<ImageSourceModel>();
        QList<QUrl> files;
        for (int i = 0; i < 5; ++i) {
            files << QUrl(QString("file:///tmp/test_priv_%1.jpg").arg(i));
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

// ─────────────────────── previousPorxyIdx ───────────────────────

TEST_F(PathViewProxyModelPrivateTest, PreviousProxyIdx_NormalCase)
{
    // Queue size is 5 (default), base=3 → 2
    EXPECT_EQ(m_proxy->previousPorxyIdx(3), 2);
    EXPECT_EQ(m_proxy->previousPorxyIdx(4), 3);
}

TEST_F(PathViewProxyModelPrivateTest, PreviousProxyIdx_WrapAround)
{
    // base=0 → (0-1+5)%5 = 4
    EXPECT_EQ(m_proxy->previousPorxyIdx(0), 4);
}

TEST_F(PathViewProxyModelPrivateTest, PreviousProxyIdx_MiddleIndex)
{
    EXPECT_EQ(m_proxy->previousPorxyIdx(2), 1);
}

// ─────────────────────── nextProxyIdx ───────────────────────

TEST_F(PathViewProxyModelPrivateTest, NextProxyIdx_NormalCase)
{
    EXPECT_EQ(m_proxy->nextProxyIdx(0), 1);
    EXPECT_EQ(m_proxy->nextProxyIdx(3), 4);
}

TEST_F(PathViewProxyModelPrivateTest, NextProxyIdx_WrapAround)
{
    // base=4 → (4+1)%5 = 0
    EXPECT_EQ(m_proxy->nextProxyIdx(4), 0);
}

TEST_F(PathViewProxyModelPrivateTest, NextProxyIdx_MiddleIndex)
{
    EXPECT_EQ(m_proxy->nextProxyIdx(2), 3);
}

// ─────────────────────── updateIndexInfo ───────────────────────

TEST_F(PathViewProxyModelPrivateTest, UpdateIndexInfo_UpdatesQueueEntry)
{
    auto newInfo = makeInfo(QUrl("file:///tmp/updated.jpg"), 7);
    m_proxy->updateIndexInfo(1, newInfo);
    EXPECT_EQ(m_proxy->indexQueue[1], newInfo);
    EXPECT_EQ(m_proxy->indexQueue[1]->index, 7);
    EXPECT_EQ(m_proxy->indexQueue[1]->url, QUrl("file:///tmp/updated.jpg"));
}

TEST_F(PathViewProxyModelPrivateTest, UpdateIndexInfo_EmitsDataChanged)
{
    QSignalSpy spy(m_proxy.get(), &PathViewProxyModel::dataChanged);
    auto newInfo = makeInfo(QUrl("file:///tmp/updated.jpg"), 3);
    m_proxy->updateIndexInfo(2, newInfo);
    ASSERT_EQ(spy.count(), 1);
    QList<QVariant> args = spy.takeFirst();
    EXPECT_EQ(args.at(0).toModelIndex().row(), 2);
    EXPECT_EQ(args.at(1).toModelIndex().row(), 2);
}

TEST_F(PathViewProxyModelPrivateTest, UpdateIndexInfo_NullInfo)
{
    m_proxy->updateIndexInfo(0, nullptr);
    EXPECT_EQ(m_proxy->indexQueue[0], nullptr);
}

TEST_F(PathViewProxyModelPrivateTest, UpdateIndexInfo_LastIndex)
{
    auto newInfo = makeInfo(QUrl("file:///tmp/last.jpg"), 4);
    m_proxy->updateIndexInfo(4, newInfo);
    EXPECT_EQ(m_proxy->indexQueue[4]->index, 4);
}

// ─────────────────────── refreshBothSideData ───────────────────────

TEST_F(PathViewProxyModelPrivateTest, RefreshBothSideData_ResetsJumpFlag)
{
    m_proxy->jumpFlag = PathViewProxyModel::Next;
    m_proxy->refreshBothSideData();
    EXPECT_EQ(m_proxy->jumpFlag, PathViewProxyModel::Current);
}

TEST_F(PathViewProxyModelPrivateTest, RefreshBothSideData_AlreadyCurrent_NoChange)
{
    m_proxy->jumpFlag = PathViewProxyModel::Current;
    m_proxy->refreshBothSideData();
    EXPECT_EQ(m_proxy->jumpFlag, PathViewProxyModel::Current);
}

TEST_F(PathViewProxyModelPrivateTest, RefreshBothSideData_UpdatesSideEntries)
{
    // Set up: current at proxy position 0 (source index 2), queue has 5 items:
    // [source 2, source 3, source 4, source 0, source 1]
    m_proxy->jumpFlag = PathViewProxyModel::Previous;

    // Nullify only side entries to verify they get repopulated;
    // the current entry (position 0) stays unchanged.
    m_proxy->indexQueue[3] = nullptr;
    m_proxy->indexQueue[4] = nullptr;

    m_proxy->refreshBothSideData();

    EXPECT_EQ(m_proxy->jumpFlag, PathViewProxyModel::Current);

    // Current entry (position 0) remains source index 2
    ASSERT_NE(m_proxy->indexQueue[0], nullptr);
    EXPECT_EQ(m_proxy->indexQueue[0]->index, 2);
    // With current at proxy position 0 and radius=2:
    // next side: position 1 → source 3, position 2 → source 4
    ASSERT_NE(m_proxy->indexQueue[1], nullptr);
    EXPECT_EQ(m_proxy->indexQueue[1]->index, 3);
    ASSERT_NE(m_proxy->indexQueue[2], nullptr);
    EXPECT_EQ(m_proxy->indexQueue[2]->index, 4);
    // previous side: position 3 → source 0, position 4 → source 1
    ASSERT_NE(m_proxy->indexQueue[3], nullptr);
    EXPECT_EQ(m_proxy->indexQueue[3]->index, 0);
    ASSERT_NE(m_proxy->indexQueue[4], nullptr);
    EXPECT_EQ(m_proxy->indexQueue[4]->index, 1);
}

// ─────────────────────── jumpToIndex ───────────────────────

TEST_F(PathViewProxyModelPrivateTest, JumpToIndex_NullCurrent_NoCrash)
{
    m_proxy->indexQueue.clear();
    m_proxy->indexQueue.append(nullptr);
    m_proxy->currentProxyIdx = 0;
    m_proxy->jumpToIndex(1, 0);
    SUCCEED();
}

TEST_F(PathViewProxyModelPrivateTest, JumpToIndex_ForwardJump_SetsNextFlag)
{
    // Current is at source index 2, jump to index 4 (forward)
    m_proxy->jumpToIndex(4, 0);
    EXPECT_EQ(m_proxy->jumpFlag, PathViewProxyModel::Next);
    // The jump index should be nextProxyIdx(currentProxyIdx)
    // currentProxyIdx is 0 (from resetModel(2,0)), nextProxyIdx(0) = 1
    EXPECT_EQ(m_proxy->currentProxyIdx, 1);
    // The jump index entry should now have source index 4
    ASSERT_NE(m_proxy->indexQueue[1], nullptr);
    EXPECT_EQ(m_proxy->indexQueue[1]->index, 4);
}

TEST_F(PathViewProxyModelPrivateTest, JumpToIndex_BackwardJump_SetsPreviousFlag)
{
    // Current is at source index 2, jump to index 0 (backward)
    m_proxy->jumpToIndex(0, 0);
    EXPECT_EQ(m_proxy->jumpFlag, PathViewProxyModel::Previous);
    // previousPorxyIdx(0) = 4
    EXPECT_EQ(m_proxy->currentProxyIdx, 4);
    ASSERT_NE(m_proxy->indexQueue[4], nullptr);
    EXPECT_EQ(m_proxy->indexQueue[4]->index, 0);
}

TEST_F(PathViewProxyModelPrivateTest, JumpToIndex_SameIndex_ForwardByFrameIndex)
{
    // Current at source index 2, frame 0; jump to index 2, frame 1 (forward by frame)
    // Since sourceIndex == current->index && frameIndex >= current->frameIndex → Next
    m_proxy->jumpToIndex(2, 1);
    EXPECT_EQ(m_proxy->jumpFlag, PathViewProxyModel::Next);
    EXPECT_EQ(m_proxy->currentProxyIdx, 1);
}

// ─────────────────────── asyncUpdateLoadInfo ───────────────────────

TEST_F(PathViewProxyModelPrivateTest, AsyncUpdateLoadInfo_NonZeroFrameIndex_NoOp)
{
    // frameIndex != 0 → function body is skipped (if block not entered)
    QSignalSpy spy(m_proxy.get(), &PathViewProxyModel::dataChanged);
    m_proxy->asyncUpdateLoadInfo(QUrl("file:///tmp/test_priv_2.jpg"), 2, 1);
    // No dataChanged should be emitted synchronously
    EXPECT_EQ(spy.count(), 0);
    SUCCEED();
}

TEST_F(PathViewProxyModelPrivateTest, AsyncUpdateLoadInfo_ZeroFrameIndex_NoCrash)
{
    // frameIndex == 0 → creates ImageInfo and connects signal
    // With refreshDataFromCache stubbed, this should not crash
    m_proxy->asyncUpdateLoadInfo(QUrl("file:///tmp/test_priv_2.jpg"), 2, 0);
    SUCCEED();
}

TEST_F(PathViewProxyModelPrivateTest, AsyncUpdateLoadInfo_InvalidUrl_NoCrash)
{
    // Even with an invalid URL, the function should not crash
    m_proxy->asyncUpdateLoadInfo(QUrl(""), 0, 0);
    SUCCEED();
}
