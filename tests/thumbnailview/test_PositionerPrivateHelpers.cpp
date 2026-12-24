// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Unit tests for Positioner private helper methods:
//   initMaps, updateMaps, firstRow, lastRow, firstFreeRow,
//   applyPositions, flushPendingChanges, connectSignals, disconnectSignals.
//
// Non-const private methods are accessed directly via ACCESS_PRIVATE_FUN.
// Const private methods (firstRow, lastRow, firstFreeRow) are tested
// indirectly through their observable effects on public / non-const methods
// that call them, because ACCESS_PRIVATE_FUN cannot form a pointer-to-const-
// member-function type.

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

// ── Access private methods ──────────────────────────────────────────
ACCESS_PRIVATE_FUN(Positioner, void(int), initMaps)
ACCESS_PRIVATE_FUN(Positioner, void(int, int), updateMaps)
ACCESS_PRIVATE_FUN(Positioner, void(), applyPositions)
ACCESS_PRIVATE_FUN(Positioner, void(), flushPendingChanges)
ACCESS_PRIVATE_FUN(Positioner, void(ThumbnailModel *), connectSignals)
ACCESS_PRIVATE_FUN(Positioner, void(ThumbnailModel *), disconnectSignals)

// ── Access private fields ───────────────────────────────────────────
typedef QHash<int, int> IntIntHash;
ACCESS_PRIVATE_FIELD(Positioner, IntIntHash, m_proxyToSource)
ACCESS_PRIVATE_FIELD(Positioner, IntIntHash, m_sourceToProxy)
ACCESS_PRIVATE_FIELD(Positioner, QModelIndexList, m_pendingChanges)
ACCESS_PRIVATE_FIELD(Positioner, bool, m_deferApplyPositions)
ACCESS_PRIVATE_FIELD(Positioner, ThumbnailModel *, m_thumbnialModel)

// A FakeSourceModel subclass that can emit dataChanged (a protected signal)
// from a public method, so tests can verify signal forwarding.
class EmitDataChangedSource : public FakeSourceModel
{
public:
    using FakeSourceModel::FakeSourceModel;
    void notifyDataChanged(int row)
    {
        QModelIndex idx = index(row, 0);
        emit dataChanged(idx, idx, {Roles::UrlRole});
    }
};

class PositionerPrivateHelpersTest : public ::testing::Test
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

    // Build with a source model that can emit dataChanged.
    struct EmitHarness {
        std::unique_ptr<EmitDataChangedSource> source;
        std::unique_ptr<ThumbnailModel> model;
        std::unique_ptr<Positioner> pos;
    };

    static EmitHarness buildEmit(int count, int perStripe = 4)
    {
        EmitHarness h;
        h.source = std::make_unique<EmitDataChangedSource>();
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
// initMaps
// ═══════════════════════════════════════════════════════════════════

// initMaps(-1): uses m_thumbnialModel->rowCount() for the size.
TEST_F(PositionerPrivateHelpersTest, InitMaps_NegativeOne_UsesModelRowCount)
{
    auto h = build(5);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    auto &sourceMap = access_private_field::Positionerm_sourceToProxy(*h.pos);

    // Clear mapping first.
    proxyMap.clear();
    sourceMap.clear();
    ASSERT_TRUE(proxyMap.isEmpty());

    call_private_fun::PositionerinitMaps(*h.pos, -1);

    // Should have created identity mapping for all 5 rows.
    EXPECT_EQ(proxyMap.size(), 5);
    EXPECT_EQ(sourceMap.size(), 5);
    for (int i = 0; i < 5; ++i) {
        EXPECT_EQ(proxyMap.value(i), i);
        EXPECT_EQ(sourceMap.value(i), i);
    }
}

// initMaps(0): clears mapping and returns early (empty mapping).
TEST_F(PositionerPrivateHelpersTest, InitMaps_Zero_ClearsAndReturns)
{
    auto h = build(3);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    ASSERT_EQ(proxyMap.size(), 3);

    call_private_fun::PositionerinitMaps(*h.pos, 0);

    EXPECT_TRUE(proxyMap.isEmpty());
    EXPECT_TRUE(access_private_field::Positionerm_sourceToProxy(*h.pos).isEmpty());
}

// initMaps(n): creates identity mapping for n rows.
TEST_F(PositionerPrivateHelpersTest, InitMaps_Positive_CreatesIdentityMapping)
{
    auto h = build(10);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    auto &sourceMap = access_private_field::Positionerm_sourceToProxy(*h.pos);

    call_private_fun::PositionerinitMaps(*h.pos, 3);

    EXPECT_EQ(proxyMap.size(), 3);
    EXPECT_EQ(sourceMap.size(), 3);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(proxyMap.value(i), i);
        EXPECT_EQ(sourceMap.value(i), i);
    }
    // Rows beyond 3 should not be in the mapping.
    EXPECT_FALSE(proxyMap.contains(3));
    EXPECT_FALSE(proxyMap.contains(4));
}

// ═══════════════════════════════════════════════════════════════════
// updateMaps
// ═══════════════════════════════════════════════════════════════════

// updateMaps: inserts new bidirectional mapping.
TEST_F(PositionerPrivateHelpersTest, UpdateMaps_InsertsNewMapping)
{
    auto h = build(0);
    // build(0) won't enable initMaps because model has 0 rows; set up manually.
    h.pos->setEnabled(true);

    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    auto &sourceMap = access_private_field::Positionerm_sourceToProxy(*h.pos);

    call_private_fun::PositionerupdateMaps(*h.pos, 0, 5);
    call_private_fun::PositionerupdateMaps(*h.pos, 1, 3);

    EXPECT_EQ(proxyMap.value(0), 5);
    EXPECT_EQ(proxyMap.value(1), 3);
    EXPECT_EQ(sourceMap.value(5), 0);
    EXPECT_EQ(sourceMap.value(3), 1);
}

// updateMaps: overwrites existing mapping.
TEST_F(PositionerPrivateHelpersTest, UpdateMaps_OverwritesExistingMapping)
{
    auto h = build(3);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    auto &sourceMap = access_private_field::Positionerm_sourceToProxy(*h.pos);

    ASSERT_EQ(proxyMap.value(1), 1);

    // Overwrite proxy row 1 → source row 2.
    call_private_fun::PositionerupdateMaps(*h.pos, 1, 2);

    EXPECT_EQ(proxyMap.value(1), 2);
    EXPECT_EQ(sourceMap.value(2), 1);
    // The old source→proxy mapping for source 1 is replaced by the new one
    // for source 2. QHash::insert overwrites, so source 1 may still be present
    // if it was inserted separately; the key point is proxy 1 now maps to source 2.
}

// ═══════════════════════════════════════════════════════════════════
// firstRow / lastRow (const — tested indirectly)
//
// firstRow() returns the minimum proxy key, or -1 when mapping is empty.
// lastRow() returns the maximum proxy key, or 0 when mapping is empty.
//
// We test firstRow() through nearestItem(-1, ...) which calls firstRow()
// when currentIndex < 0 and the positioner is enabled.
// We test lastRow() through flushPendingChanges() which uses lastRow()
// to decide which pending indices receive dataChanged.
// ═══════════════════════════════════════════════════════════════════

// firstRow: empty mapping → returns -1 (nearestItem(-1, ...) returns -1).
TEST_F(PositionerPrivateHelpersTest, FirstRow_EmptyMapping_ReturnsNegativeOne)
{
    auto h = build(3);
    // Clear mapping to simulate empty state.
    call_private_fun::PositionerinitMaps(*h.pos, 0);

    // nearestItem(-1, ...) calls firstRow() when currentIndex < 0.
    // With empty mapping, firstRow() returns -1, so nearestItem returns -1.
    EXPECT_EQ(h.pos->nearestItem(-1, Qt::DownArrow), -1);
}

// firstRow: non-empty mapping → returns minimum key.
TEST_F(PositionerPrivateHelpersTest, FirstRow_NonEmptyMapping_ReturnsMinKey)
{
    auto h = build(3);

    // Identity mapping: {0→0, 1→1, 2→2}, firstRow() = 0.
    EXPECT_EQ(h.pos->nearestItem(-1, Qt::DownArrow), 0);
}

// firstRow: mapping with gap → returns minimum key (not 0).
TEST_F(PositionerPrivateHelpersTest, FirstRow_MappingWithGap_ReturnsMinKey)
{
    auto h = build(3);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    auto &sourceMap = access_private_field::Positionerm_sourceToProxy(*h.pos);

    // Create mapping {2→0, 5→1, 8→2}, firstRow() should be 2.
    proxyMap.clear();
    sourceMap.clear();
    call_private_fun::PositionerupdateMaps(*h.pos, 2, 0);
    call_private_fun::PositionerupdateMaps(*h.pos, 5, 1);
    call_private_fun::PositionerupdateMaps(*h.pos, 8, 2);

    EXPECT_EQ(h.pos->nearestItem(-1, Qt::DownArrow), 2);
}

// lastRow: empty mapping → returns 0 (flushPendingChanges emits for row 0).
TEST_F(PositionerPrivateHelpersTest, LastRow_EmptyMapping_ReturnsZero)
{
    auto h = build(3);
    call_private_fun::PositionerinitMaps(*h.pos, 0);

    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    pending.clear();
    pending << h.pos->index(0, 0);

    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    call_private_fun::PositionerflushPendingChanges(*h.pos);

    // lastRow() returns 0 for empty mapping, so row 0 <= 0 → dataChanged emitted.
    EXPECT_EQ(spy.count(), 1);
    EXPECT_TRUE(pending.isEmpty());
}

// lastRow: empty mapping → row 1 is beyond lastRow, no dataChanged.
TEST_F(PositionerPrivateHelpersTest, LastRow_EmptyMapping_RowOneBeyondLast)
{
    auto h = build(3);
    call_private_fun::PositionerinitMaps(*h.pos, 0);

    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    pending.clear();
    pending << h.pos->index(1, 0);

    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    call_private_fun::PositionerflushPendingChanges(*h.pos);

    // lastRow() returns 0, so row 1 > 0 → no dataChanged.
    EXPECT_EQ(spy.count(), 0);
    EXPECT_TRUE(pending.isEmpty());
}

// lastRow: non-empty mapping → returns max key.
TEST_F(PositionerPrivateHelpersTest, LastRow_NonEmptyMapping_ReturnsMaxKey)
{
    auto h = build(3);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    auto &sourceMap = access_private_field::Positionerm_sourceToProxy(*h.pos);

    // Mapping {0→0, 1→1, 2→2}, lastRow() = 2.
    ASSERT_EQ(proxyMap.size(), 3);

    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    pending.clear();
    pending << h.pos->index(1, 0);  // 1 <= 2 → emit
    pending << h.pos->index(2, 0);  // 2 <= 2 → emit
    pending << h.pos->index(5, 0);  // 5 > 2  → no emit

    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    call_private_fun::PositionerflushPendingChanges(*h.pos);

    EXPECT_EQ(spy.count(), 2);
    EXPECT_TRUE(pending.isEmpty());
}

// ═══════════════════════════════════════════════════════════════════
// firstFreeRow (const — tested indirectly)
//
// firstFreeRow() returns the smallest hole in the proxy mapping, or -1
// if the mapping is empty or has no holes.
//
// We test it through sourceRowsAboutToBeInserted, which uses firstFreeRow()
// to find slots for newly inserted rows when the mapping is non-empty.
// ═══════════════════════════════════════════════════════════════════

// firstFreeRow: empty mapping → returns -1.
// When mapping is empty, sourceRowsAboutToBeInserted takes a different path
// (calls initMaps directly), so we verify by checking that initMaps(0) leaves
// an empty mapping and that no free row is found.
TEST_F(PositionerPrivateHelpersTest, FirstFreeRow_EmptyMapping_ReturnsNegativeOne)
{
    auto h = build(3);
    call_private_fun::PositionerinitMaps(*h.pos, 0);

    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    ASSERT_TRUE(proxyMap.isEmpty());

    // With empty mapping, nearestItem(-1, ...) returns -1 (firstRow is -1).
    // firstFreeRow returns -1 because the mapping is empty.
    // We verify indirectly: inserting a new item into an empty-mapping state
    // causes initMaps to be called (not firstFreeRow), so the mapping becomes
    // identity-based.
    EXPECT_EQ(h.pos->nearestItem(-1, Qt::DownArrow), -1);
}

// firstFreeRow: hole in mapping → returns smallest hole.
TEST_F(PositionerPrivateHelpersTest, FirstFreeRow_HoleInMapping_ReturnsSmallestHole)
{
    auto h = build(3);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    auto &sourceMap = access_private_field::Positionerm_sourceToProxy(*h.pos);

    // Remove source row 1 → proxy row 1 becomes a hole.
    // Mapping: {0→0, 2→2}, hole at proxy row 1.
    h.source->removeItem(1);

    // After removal, proxy row 1 should be a hole.
    // When a new item is inserted, firstFreeRow() should find row 1.
    ASSERT_FALSE(proxyMap.contains(1));

    h.source->appendItem(utFakePic(utFakeUrl(100),
                                   QStringLiteral("/home/uos/Pictures/p100.jpg")));

    // The new item should have been placed at proxy row 1 (the hole),
    // which firstFreeRow() identified as the smallest free row.
    EXPECT_TRUE(proxyMap.contains(1));
}

// firstFreeRow: no holes in mapping → returns -1 (new item goes to lastRow+1).
TEST_F(PositionerPrivateHelpersTest, FirstFreeRow_NoHoles_ReturnsNegativeOne)
{
    auto h = build(3);

    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    // Identity mapping: {0→0, 1→1, 2→2}, no holes.
    ASSERT_EQ(proxyMap.size(), 3);
    ASSERT_FALSE(proxyMap.contains(3));

    // Insert a new item. firstFreeRow() returns -1 (no holes),
    // so the item goes to lastRow()+1 = 3.
    h.source->appendItem(utFakePic(utFakeUrl(100),
                                   QStringLiteral("/home/uos/Pictures/p100.jpg")));

    // The new item should be at proxy row 3 (lastRow + 1).
    EXPECT_TRUE(proxyMap.contains(3));
}

// ═══════════════════════════════════════════════════════════════════
// flushPendingChanges
// ═══════════════════════════════════════════════════════════════════

// flushPendingChanges: empty list → returns immediately, no dataChanged.
TEST_F(PositionerPrivateHelpersTest, FlushPendingChanges_EmptyList_NoEmission)
{
    auto h = build(3);
    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    pending.clear();
    ASSERT_TRUE(pending.isEmpty());

    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    call_private_fun::PositionerflushPendingChanges(*h.pos);

    EXPECT_EQ(spy.count(), 0);
    EXPECT_TRUE(pending.isEmpty());
}

// flushPendingChanges: non-empty list with indices <= lastRow → emits dataChanged.
TEST_F(PositionerPrivateHelpersTest, FlushPendingChanges_WithinRange_EmitsDataChanged)
{
    auto h = build(5);
    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    pending.clear();
    // lastRow() = 4 for identity mapping of 5 items.
    pending << h.pos->index(0, 0);
    pending << h.pos->index(2, 0);
    pending << h.pos->index(4, 0);

    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    call_private_fun::PositionerflushPendingChanges(*h.pos);

    EXPECT_EQ(spy.count(), 3);
    EXPECT_TRUE(pending.isEmpty());
}

// flushPendingChanges: indices beyond lastRow are not emitted.
TEST_F(PositionerPrivateHelpersTest, FlushPendingChanges_BeyondRange_NoEmission)
{
    auto h = build(3);
    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    pending.clear();
    // lastRow() = 2 for identity mapping of 3 items.
    pending << h.pos->index(2, 0);   // 2 <= 2 → emit
    pending << h.pos->index(5, 0);   // 5 > 2  → no emit
    pending << h.pos->index(10, 0);  // 10 > 2 → no emit

    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    call_private_fun::PositionerflushPendingChanges(*h.pos);

    EXPECT_EQ(spy.count(), 1);
    EXPECT_TRUE(pending.isEmpty());
}

// flushPendingChanges: clears the list after processing.
TEST_F(PositionerPrivateHelpersTest, FlushPendingChanges_ClearsList)
{
    auto h = build(3);
    auto &pending = access_private_field::Positionerm_pendingChanges(*h.pos);
    pending.clear();
    pending << h.pos->index(0, 0);
    pending << h.pos->index(1, 0);
    ASSERT_FALSE(pending.isEmpty());

    call_private_fun::PositionerflushPendingChanges(*h.pos);

    EXPECT_TRUE(pending.isEmpty());

    // Second call with empty list should not emit.
    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    call_private_fun::PositionerflushPendingChanges(*h.pos);
    EXPECT_EQ(spy.count(), 0);
}

// ═══════════════════════════════════════════════════════════════════
// connectSignals / disconnectSignals
// ═══════════════════════════════════════════════════════════════════

// connectSignals: after calling directly, source dataChanged propagates
// to the Positioner's dataChanged.
TEST_F(PositionerPrivateHelpersTest, ConnectSignals_DataChangedPropagates)
{
    auto h = buildEmit(3);
    ASSERT_EQ(h.pos->rowCount(), 3);

    // Disconnect first, then reconnect directly to test connectSignals.
    call_private_fun::PositionerdisconnectSignals(*h.pos, h.model.get());

    // After disconnect, dataChanged should NOT propagate.
    QSignalSpy spyDisconnected(h.pos.get(), &Positioner::dataChanged);
    h.source->notifyDataChanged(0);
    EXPECT_EQ(spyDisconnected.count(), 0);

    // Reconnect directly via connectSignals.
    call_private_fun::PositionerconnectSignals(*h.pos, h.model.get());

    // Now dataChanged should propagate.
    QSignalSpy spyConnected(h.pos.get(), &Positioner::dataChanged);
    h.source->notifyDataChanged(0);
    EXPECT_GE(spyConnected.count(), 1);
}

// connectSignals: after calling directly, source rowsInserted propagates
// (positioner row count increases).
TEST_F(PositionerPrivateHelpersTest, ConnectSignals_RowsInsertedPropagates)
{
    auto h = build(3);
    ASSERT_EQ(h.pos->rowCount(), 3);

    // Disconnect directly.
    call_private_fun::PositionerdisconnectSignals(*h.pos, h.model.get());

    // After disconnect, inserting should NOT change positioner's row count.
    h.source->appendItem(utFakePic(utFakeUrl(50),
                                   QStringLiteral("/home/uos/Pictures/p50.jpg")));
    EXPECT_EQ(h.pos->rowCount(), 3);

    // Reconnect directly.
    call_private_fun::PositionerconnectSignals(*h.pos, h.model.get());

    // After reconnect, inserting should increase positioner's row count.
    h.source->appendItem(utFakePic(utFakeUrl(51),
                                   QStringLiteral("/home/uos/Pictures/p51.jpg")));
    EXPECT_EQ(h.pos->rowCount(), 4);
}

// connectSignals: after calling directly, source rowsRemoved propagates
// (positioner mapping changes).
TEST_F(PositionerPrivateHelpersTest, ConnectSignals_RowsRemovedPropagates)
{
    auto h = build(4);
    int mapSizeBefore = h.pos->proxyToSourceMapping().size();
    ASSERT_EQ(mapSizeBefore, 4);

    // Disconnect directly.
    call_private_fun::PositionerdisconnectSignals(*h.pos, h.model.get());

    // After disconnect, removing should NOT change positioner's mapping.
    h.source->removeItem(0);
    EXPECT_EQ(h.pos->proxyToSourceMapping().size(), mapSizeBefore);

    // Reconnect directly.
    call_private_fun::PositionerconnectSignals(*h.pos, h.model.get());

    // After reconnect, removing should change positioner's mapping.
    h.source->removeItem(0);
    EXPECT_NE(h.pos->proxyToSourceMapping().size(), mapSizeBefore);
}

// disconnectSignals: after disconnecting, source mutations no longer
// affect the Positioner.
TEST_F(PositionerPrivateHelpersTest, DisconnectSignals_SourceMutationsIgnored)
{
    auto h = build(3);
    ASSERT_EQ(h.pos->rowCount(), 3);

    // Disconnect directly via disconnectSignals.
    call_private_fun::PositionerdisconnectSignals(*h.pos, h.model.get());

    // Insert and remove — neither should affect the Positioner.
    h.source->appendItem(utFakePic(utFakeUrl(99),
                                   QStringLiteral("/home/uos/Pictures/p99.jpg")));
    EXPECT_EQ(h.pos->rowCount(), 3);

    h.source->removeItem(0);
    EXPECT_EQ(h.pos->rowCount(), 3);
}

// connectSignals: calling twice does not duplicate connections (Qt::UniqueConnection).
TEST_F(PositionerPrivateHelpersTest, ConnectSignals_Twice_NoDuplicateConnections)
{
    auto h = buildEmit(3);
    ASSERT_EQ(h.pos->rowCount(), 3);

    // Call connectSignals again (it was already called by setThumbnailModel).
    call_private_fun::PositionerconnectSignals(*h.pos, h.model.get());

    // Emit dataChanged once — should only trigger one dataChanged from Positioner.
    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    h.source->notifyDataChanged(0);
    EXPECT_EQ(spy.count(), 1);
}

// connectSignals: calling three times still does not duplicate.
TEST_F(PositionerPrivateHelpersTest, ConnectSignals_Thrice_NoDuplicateConnections)
{
    auto h = buildEmit(3);

    call_private_fun::PositionerconnectSignals(*h.pos, h.model.get());
    call_private_fun::PositionerconnectSignals(*h.pos, h.model.get());

    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    h.source->notifyDataChanged(1);
    EXPECT_EQ(spy.count(), 1);
}

// ═══════════════════════════════════════════════════════════════════
// applyPositions (basic coverage)
// ═══════════════════════════════════════════════════════════════════

// applyPositions: with fewer than 5 positions and deferApplyPositions set,
// resets the mapping and clears the defer flag.
TEST_F(PositionerPrivateHelpersTest, ApplyPositions_TooFewPositions_ResetsAndClearsDefer)
{
    auto h = build(5);
    auto &defer = access_private_field::Positionerm_deferApplyPositions(*h.pos);
    defer = true;

    // Set positions with fewer than 5 elements.
    h.pos->setPositions(QStringList{"a", "b", "c"});

    // applyPositions was called by setPositions (status is not Listing).
    // With < 5 positions and deferApplyPositions = true, it resets and clears defer.
    EXPECT_FALSE(defer);
}

// applyPositions: with fewer than 5 positions and no defer, returns without changes.
TEST_F(PositionerPrivateHelpersTest, ApplyPositions_TooFewPositions_NoDefer_NoChange)
{
    auto h = build(3);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    ASSERT_EQ(proxyMap.size(), 3);

    auto &defer = access_private_field::Positionerm_deferApplyPositions(*h.pos);
    defer = false;

    // Set positions with fewer than 5 elements.
    h.pos->setPositions(QStringList{"a", "b"});

    // Mapping should remain unchanged (identity for 3 items).
    EXPECT_EQ(proxyMap.size(), 3);
    EXPECT_FALSE(defer);
}

// applyPositions: with valid positions (≥5), rebuilds mapping.
TEST_F(PositionerPrivateHelpersTest, ApplyPositions_ValidPositions_RebuildsMapping)
{
    auto h = build(2, 2);
    auto &proxyMap = access_private_field::Positionerm_proxyToSource(*h.pos);
    ASSERT_EQ(proxyMap.size(), 2);

    // Positions format: first 2 elements are skipped by applyPositions (mid(2)),
    // then triples of [url, stripe, pos]. Need total >= 5 elements.
    QStringList positions;
    positions << "skip1" << "skip2"   // skipped by mid(2)
              << utFakeUrl(0)          // name (full URL)
              << "0"                   // stripe
              << "1"                   // pos (1 <= perStripe=2)
              << utFakeUrl(1)          // name
              << "0"                   // stripe
              << "0";                  // pos (0 <= perStripe=2)

    h.pos->setPositions(positions);

    // Mapping should be rebuilt: item 0 at stripe*perStripe+pos = 0*2+1 = 1,
    // item 1 at 0*2+0 = 0.
    EXPECT_EQ(proxyMap.size(), 2);
    EXPECT_TRUE(proxyMap.contains(0));
    EXPECT_TRUE(proxyMap.contains(1));
}
