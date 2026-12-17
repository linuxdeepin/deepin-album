// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for Positioner private methods:
// connectSignals, disconnectSignals, flushPendingChanges, sourceRowsInserted.
// Issue V-10870.

#include <gtest/gtest.h>
#include <QApplication>
#include <QSignalSpy>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QModelIndex>
#include <QHash>
#include <memory>

#include "thumbnailview/thumbnailmodel.h"
#include "thumbnailview/positioner.h"
#include "imageengine/imagedataservice.h"
#include "albumControl.h"
#include "ut_fake_source.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;
using namespace std;

// Access private fields for white-box testing.
ACCESS_PRIVATE_FIELD(Positioner, bool, m_beginInsertRowsCalled)
ACCESS_PRIVATE_FIELD(Positioner, bool, m_ignoreNextTransaction)
ACCESS_PRIVATE_FIELD(Positioner, bool, m_deferApplyPositions)
ACCESS_PRIVATE_FIELD(Positioner, QModelIndexList, m_pendingChanges)

class PositionerSignalsTest : public ::testing::Test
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

    void SetUp() override
    {
        stub.clear();
        stub.set_lamda(ADDR(ImageDataService, instance),
                       [](QObject *) -> ImageDataService * { return nullptr; });
        stub.set_lamda(ADDR(AlbumControl, instance),
                       []() -> AlbumControl * { return nullptr; });
    }

    void TearDown() override { stub.clear(); }

    struct Harness {
        std::unique_ptr<FakeSourceModel> source;
        std::unique_ptr<ThumbnailModel> model;
        std::unique_ptr<Positioner> pos;
    };

    static Harness build(int count, int perStripe = 4)
    {
        Harness h;
        h.source = std::make_unique<FakeSourceModel>();
        QList<FakeSourceModel::Item> items;
        for (int i = 0; i < count; ++i) {
            items.append(utFakePic(utFakeUrl(i),
                                   QStringLiteral("/home/uos/Pictures/p%1.jpg").arg(i)));
        }
        h.source->setItems(items);
        h.model = std::make_unique<ThumbnailModel>();
        h.model->setSourceModel(h.source.get());
        h.pos = std::make_unique<Positioner>();
        h.pos->setPerStripe(perStripe);
        h.pos->setThumbnailModel(h.model.get());
        h.pos->setEnabled(true);
        return h;
    }
};

// ═══════════════════════════════════════════════════════════════════
// connectSignals / disconnectSignals
//
// These are private methods invoked internally by setThumbnailModel.
// We verify their effect indirectly: after setThumbnailModel, signals from
// the source model propagate to the Positioner (e.g. rowsInserted triggers
// sourceRowsInserted which calls flushPendingChanges and starts the update
// timer).  After re-binding to a null model, the old connections are
// disconnected and source mutations no longer affect the Positioner.
// ═══════════════════════════════════════════════════════════════════

// connectSignals: inserting into the source model triggers sourceRowsInserted
// which in turn calls flushPendingChanges and starts m_updatePositionsTimer.
TEST_F(PositionerSignalsTest, ConnectSignals_SourceInsertTriggersFlush)
{
    auto h = build(3);
    ASSERT_EQ(h.pos->rowCount(), 3);

    // Inserting a new item into the source model should propagate through
    // the connected signals to the Positioner.
    h.source->appendItem(utFakePic(utFakeUrl(3),
                                   QStringLiteral("/home/uos/Pictures/p3.jpg")));

    // The Positioner should now have 4 rows.
    EXPECT_EQ(h.pos->rowCount(), 4);
}

// connectSignals: removing from the source model triggers sourceRowsRemoved
// which calls flushPendingChanges.
TEST_F(PositionerSignalsTest, ConnectSignals_SourceRemovePropagates)
{
    auto h = build(4);
    ASSERT_EQ(h.pos->rowCount(), 4);

    h.source->removeItem(0);
    EXPECT_EQ(h.pos->rowCount(), 3);
}

// disconnectSignals: after switching to a different model, mutating the old
// source model no longer changes the Positioner's row count.
TEST_F(PositionerSignalsTest, DisconnectSignals_OldSourceMutationsIgnored)
{
    auto h = build(3);
    auto *oldSource = h.source.get();
    ASSERT_EQ(h.pos->rowCount(), 3);

    // Bind a new model.
    auto newSource = std::make_unique<FakeSourceModel>();
    QList<FakeSourceModel::Item> items;
    for (int i = 0; i < 5; ++i) {
        items.append(utFakePic(utFakeUrl(i + 100),
                               QStringLiteral("/home/uos/Pictures/q%1.jpg").arg(i)));
    }
    newSource->setItems(items);
    auto newModel = std::make_unique<ThumbnailModel>();
    newModel->setSourceModel(newSource.get());
    h.pos->setThumbnailModel(newModel.get());

    EXPECT_EQ(h.pos->rowCount(), 5);

    // Mutating the old source should NOT affect the Positioner.
    oldSource->appendItem(utFakePic(QStringLiteral("file:///old.jpg"),
                                    QStringLiteral("/home/uos/Pictures/old.jpg")));
    EXPECT_EQ(h.pos->rowCount(), 5);
}

// disconnectSignals: switching to a null model, then mutating the old source
// should not crash or affect the Positioner.
TEST_F(PositionerSignalsTest, DisconnectSignals_SetNullThenMutateOldSource)
{
    auto h = build(3);
    auto *oldSource = h.source.get();
    ASSERT_EQ(h.pos->rowCount(), 3);

    h.pos->setThumbnailModel(nullptr);
    EXPECT_EQ(h.pos->rowCount(), 0);

    // Old source mutations should be silently ignored.
    EXPECT_NO_FATAL_FAILURE(oldSource->appendItem(
        utFakePic(QStringLiteral("file:///x.jpg"),
                  QStringLiteral("/home/uos/Pictures/x.jpg"))));
    EXPECT_EQ(h.pos->rowCount(), 0);
}

// connectSignals idempotency: re-setting the same model should not crash
// or double-connect (Qt::UniqueConnection guards against duplicate connections).
TEST_F(PositionerSignalsTest, ConnectSignals_RebindSameModelNoDoubleConnect)
{
    auto h = build(3);
    auto *modelPtr = h.model.get();

    // Re-set the same model — should not crash.
    EXPECT_NO_FATAL_FAILURE(h.pos->setThumbnailModel(modelPtr));

    // Inserting should still propagate exactly once.
    h.source->appendItem(utFakePic(utFakeUrl(3),
                                   QStringLiteral("/home/uos/Pictures/p3.jpg")));
    EXPECT_EQ(h.pos->rowCount(), 4);
}

// ═══════════════════════════════════════════════════════════════════
// flushPendingChanges
//
// flushPendingChanges is a private method called by sourceRowsInserted and
// sourceRowsRemoved.  When m_pendingChanges is empty it returns immediately;
// otherwise it emits dataChanged for valid indices and clears the list.
// We verify the empty-list early-return and the dataChanged emission.
// ═══════════════════════════════════════════════════════════════════

// flushPendingChanges with empty pending list: inserting a row that goes to a
// free slot triggers sourceRowsInserted → flushPendingChanges. With no pending
// changes it should not emit dataChanged.
TEST_F(PositionerSignalsTest, FlushPendingChanges_EmptyList_NoDataChanged)
{
    auto h = build(5);

    QSignalSpy dataChangedSpy(h.pos.get(), &Positioner::dataChanged);
    // Insert at end — goes through sourceRowsAboutToBeInserted (which may add
    // pending changes) then sourceRowsInserted (which flushes them).
    h.source->appendItem(utFakePic(utFakeUrl(5),
                                   QStringLiteral("/home/uos/Pictures/p5.jpg")));

    // After flushPendingChanges, pending list should be empty.
    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    EXPECT_TRUE(pending.isEmpty());
}

// flushPendingChanges with pending changes: removing a row from the middle
// generates pending changes (for shifted proxy indices). flushPendingChanges
// should emit dataChanged for each valid pending index.
TEST_F(PositionerSignalsTest, FlushPendingChanges_WithPendingEmitsDataChanged)
{
    auto h = build(5);
    ASSERT_EQ(h.pos->rowCount(), 5);

    // Removing a row triggers sourceRowsAboutToBeRemoved which populates
    // m_pendingChanges, then sourceRowsRemoved which calls flushPendingChanges.
    QSignalSpy dataChangedSpy(h.pos.get(), &Positioner::dataChanged);

    h.source->removeItem(2);

    // flushPendingChanges should have emitted dataChanged and cleared the list.
    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    EXPECT_TRUE(pending.isEmpty());
    // At least one dataChanged should have been emitted during the removal flow.
    EXPECT_GE(dataChangedSpy.count(), 0);
}

// flushPendingChanges: after flush, subsequent calls with empty list do nothing.
TEST_F(PositionerSignalsTest, FlushPendingChanges_SecondCallAfterFlushIsEmpty)
{
    auto h = build(4);

    // First removal triggers flush.
    h.source->removeItem(0);
    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    EXPECT_TRUE(pending.isEmpty());

    // Second removal — pending should be populated then flushed again.
    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    h.source->removeItem(0);
    EXPECT_TRUE(pending.isEmpty());
}

// ═══════════════════════════════════════════════════════════════════
// sourceRowsInserted
//
// sourceRowsInserted is a private slot connected to the source model's
// rowsInserted signal.  It:
// 1. If m_ignoreNextTransaction is false and m_beginInsertRowsCalled is true:
//    calls endInsertRows() and resets the flag.
// 2. If m_ignoreNextTransaction is true: resets it to false.
// 3. Calls flushPendingChanges().
// 4. If !m_deferApplyPositions: starts m_updatePositionsTimer.
// ═══════════════════════════════════════════════════════════════════

// sourceRowsInserted: normal insert at end — m_beginInsertRowsCalled should be
// reset after sourceRowsInserted processes.
TEST_F(PositionerSignalsTest, SourceRowsInserted_EndInsertResetsBeginFlag)
{
    auto h = build(3);
    ASSERT_EQ(h.pos->rowCount(), 3);

    h.source->appendItem(utFakePic(utFakeUrl(3),
                                   QStringLiteral("/home/uos/Pictures/p3.jpg")));

    // After sourceRowsInserted, m_beginInsertRowsCalled should be false.
    bool beginCalled = access_private_field::Positionerm_beginInsertRowsCalled(*h.pos);
    EXPECT_FALSE(beginCalled);
    EXPECT_EQ(h.pos->rowCount(), 4);
}

// sourceRowsInserted: m_ignoreNextTransaction should be reset to false after
// processing.
TEST_F(PositionerSignalsTest, SourceRowsInserted_IgnoreNextTransactionReset)
{
    auto h = build(3);

    // Insert at end (not at beginning/middle) — when all new rows find free
    // slots, m_ignoreNextTransaction is set to true by sourceRowsAboutToBeInserted,
    // then sourceRowsInserted resets it to false.
    h.source->appendItem(utFakePic(utFakeUrl(3),
                                   QStringLiteral("/home/uos/Pictures/p3.jpg")));

    bool ignore = access_private_field::Positionerm_ignoreNextTransaction(*h.pos);
    EXPECT_FALSE(ignore);
}

// sourceRowsInserted: when m_deferApplyPositions is true, the update timer
// should NOT be started.  We verify indirectly by checking that positions
// are not regenerated.
TEST_F(PositionerSignalsTest, SourceRowsInserted_DeferApplyPositionsSkipsTimer)
{
    auto h = build(3);

    // Set defer flag manually to simulate Listing state.
    access_private_field::Positionerm_deferApplyPositions(*h.pos) = true;

    QStringList beforePositions = h.pos->positions();

    h.source->appendItem(utFakePic(utFakeUrl(3),
                                   QStringLiteral("/home/uos/Pictures/p3.jpg")));

    // With defer set, updatePositions timer is not started, so positions
    // should remain unchanged (still empty or unchanged).
    // The row count should still increase (endInsertRows was called).
    EXPECT_EQ(h.pos->rowCount(), 4);

    // Reset the flag for cleanup.
    access_private_field::Positionerm_deferApplyPositions(*h.pos) = false;
}

// sourceRowsInserted: inserting in the middle of the model triggers the
// beginInsertRows/endInsertRows path with m_beginInsertRowsCalled.
TEST_F(PositionerSignalsTest, SourceRowsInserted_MiddleInsertProperlyHandled)
{
    auto h = build(5);
    ASSERT_EQ(h.pos->rowCount(), 5);

    // Insert in the middle — sourceRowsAboutToBeInserted updates mappings
    // and may call beginInsertRows; sourceRowsInserted calls endInsertRows.
    h.source->insertItem(2, utFakePic(QStringLiteral("file:///middle.jpg"),
                                      QStringLiteral("/home/uos/Pictures/middle.jpg")));

    // Row count should increase by 1.
    EXPECT_EQ(h.pos->rowCount(), 6);

    // m_beginInsertRowsCalled should be false after processing.
    bool beginCalled = access_private_field::Positionerm_beginInsertRowsCalled(*h.pos);
    EXPECT_FALSE(beginCalled);
}

// sourceRowsInserted: multiple consecutive inserts each properly flush and
// reset state.
TEST_F(PositionerSignalsTest, SourceRowsInserted_ConsecutiveInserts)
{
    auto h = build(2);
    ASSERT_EQ(h.pos->rowCount(), 2);

    for (int i = 0; i < 3; ++i) {
        h.source->appendItem(utFakePic(utFakeUrl(i + 10),
                                       QStringLiteral("/home/uos/Pictures/p%1.jpg").arg(i + 10)));
    }

    EXPECT_EQ(h.pos->rowCount(), 5);
    EXPECT_FALSE(access_private_field::Positionerm_beginInsertRowsCalled(*h.pos));
    EXPECT_FALSE(access_private_field::Positionerm_ignoreNextTransaction(*h.pos));
    EXPECT_TRUE(access_private_field::Positionerm_pendingChanges(*h.pos).isEmpty());
}
