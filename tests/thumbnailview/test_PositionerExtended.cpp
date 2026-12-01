// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for Positioner (issue V-9670).
// Covers indexForUrl, roleNames, index/parent/columnCount, map edge cases,
// sourceDataChanged, sourceStatusChanged (deferred positions & moves),
// sourceModelAboutToBeReset/sourceModelReset, sourceRowsAboutToBeRemoved/
// sourceRowsRemoved, sourceRowsAboutToBeMoved/sourceRowsMoved,
// sourceLayoutAboutToBeChanged/sourceLayoutChanged,
// setThumbnailModel rebind/null/duplicate, setEnabled/setPerStripe/
// setPositions dedup and deferred branches, and reset/move edge cases.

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

// Access ThumbnailModel::setStatus to control Listing/Ready transitions.
ACCESS_PRIVATE_FUN(ThumbnailModel, void(ThumbnailModel::Status), setStatus)

class PositionerExtendedTest : public ::testing::Test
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

    static QString urlAt(Harness &h, int row)
    {
        return h.pos->data(h.pos->index(row, 0), Roles::UrlRole).toString();
    }

    static void setStatus(ThumbnailModel *model, ThumbnailModel::Status s)
    {
        call_private_fun::ThumbnailModelsetStatus(*model, s);
    }
};

// ═══════════════════════════════════════════════════════════════════
// indexForUrl
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, IndexForUrlNoModel)
{
    Positioner pos;
    EXPECT_EQ(pos.indexForUrl(QUrl("file:///p0.jpg")), -1);
}

TEST_F(PositionerExtendedTest, IndexForUrlHit)
{
    auto h = build(5);
    // Identity mapping: source 2 → proxy 2, url = "file:///p2.jpg".
    EXPECT_EQ(h.pos->indexForUrl(QUrl(utFakeUrl(2))), 2);
    EXPECT_EQ(h.pos->indexForUrl(QUrl(utFakeUrl(0))), 0);
    EXPECT_EQ(h.pos->indexForUrl(QUrl(utFakeUrl(4))), 4);
}

TEST_F(PositionerExtendedTest, IndexForUrlMiss)
{
    auto h = build(3);
    EXPECT_EQ(h.pos->indexForUrl(QUrl("file:///nonexistent.jpg")), -1);
}

TEST_F(PositionerExtendedTest, IndexForUrlAfterRemap)
{
    auto h = build(4, 2);
    h.pos->setPositions({QStringLiteral("4"), QStringLiteral("2"),
                         utFakeUrl(3), QStringLiteral("0"), QStringLiteral("0"),
                         utFakeUrl(2), QStringLiteral("0"), QStringLiteral("1"),
                         utFakeUrl(1), QStringLiteral("1"), QStringLiteral("0"),
                         utFakeUrl(0), QStringLiteral("1"), QStringLiteral("1")});
    // Mapping: proxy 0→src3, 1→src2, 2→src1, 3→src0
    // indexForUrl uses FileNameRole → finds source index → maps via sourceToProxy.
    EXPECT_EQ(h.pos->indexForUrl(QUrl(utFakeUrl(0))), 3);
    EXPECT_EQ(h.pos->indexForUrl(QUrl(utFakeUrl(3))), 0);
}

// ═══════════════════════════════════════════════════════════════════
// roleNames
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, RoleNamesNoModel)
{
    Positioner pos;
    EXPECT_TRUE(pos.roleNames().isEmpty());
}

TEST_F(PositionerExtendedTest, RoleNamesWithModel)
{
    auto h = build(3);
    auto names = h.pos->roleNames();
    EXPECT_FALSE(names.isEmpty());
    // Should delegate to the thumbnail model's roleNames.
    EXPECT_EQ(names, h.model->roleNames());
}

// ═══════════════════════════════════════════════════════════════════
// index / parent / columnCount
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, IndexValidNoParent)
{
    auto h = build(3);
    QModelIndex idx = h.pos->index(1, 0);
    EXPECT_TRUE(idx.isValid());
    EXPECT_EQ(idx.row(), 1);
    EXPECT_EQ(idx.column(), 0);
}

TEST_F(PositionerExtendedTest, IndexWithValidParentReturnsInvalid)
{
    auto h = build(3);
    QModelIndex parentIdx = h.pos->index(0, 0);
    QModelIndex childIdx = h.pos->index(0, 0, parentIdx);
    EXPECT_FALSE(childIdx.isValid());
}

TEST_F(PositionerExtendedTest, ParentAlwaysReturnsInvalid)
{
    auto h = build(3);
    QModelIndex idx = h.pos->index(1, 0);
    QModelIndex parent = h.pos->parent(idx);
    EXPECT_FALSE(parent.isValid());
}

TEST_F(PositionerExtendedTest, ParentNoModelNoCrash)
{
    Positioner pos;
    QModelIndex fake = pos.index(0, 0);
    EXPECT_FALSE(pos.parent(fake).isValid());
}

TEST_F(PositionerExtendedTest, ColumnCountWithModel)
{
    auto h = build(3);
    EXPECT_EQ(h.pos->columnCount(), 1);
    EXPECT_EQ(h.pos->columnCount(QModelIndex()), 1);
}

TEST_F(PositionerExtendedTest, ColumnCountWithValidParent)
{
    auto h = build(3);
    // columnCount ignores parent (Q_UNUSED) and returns 1 when model exists.
    QModelIndex parentIdx = h.pos->index(0, 0);
    EXPECT_EQ(h.pos->columnCount(parentIdx), 1);
}

TEST_F(PositionerExtendedTest, ColumnCountNoModel)
{
    Positioner pos;
    EXPECT_EQ(pos.columnCount(), 0);
}

// ═══════════════════════════════════════════════════════════════════
// map edge cases
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, MapDisabledReturnsOriginal)
{
    auto h = build(5);
    h.pos->setEnabled(false);
    EXPECT_EQ(h.pos->map(3), 3);
}

TEST_F(PositionerExtendedTest, MapNoModelReturnsOriginal)
{
    Positioner pos;
    pos.setEnabled(true);
    EXPECT_EQ(pos.map(3), 3);
}

TEST_F(PositionerExtendedTest, MapOutOfBoundsReturnsMinusOne)
{
    auto h = build(3);
    EXPECT_EQ(h.pos->map(99), -1);
    EXPECT_EQ(h.pos->map(3), -1);
}

TEST_F(PositionerExtendedTest, MapValidRow)
{
    auto h = build(5);
    EXPECT_EQ(h.pos->map(0), 0);
    EXPECT_EQ(h.pos->map(4), 4);
}

// ═══════════════════════════════════════════════════════════════════
// setThumbnailModel: null, duplicate, rebind
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SetThumbnailModelEmitsSortModelChanged)
{
    auto h = build(0);
    QSignalSpy spy(h.pos.get(), &Positioner::sortModelChanged);
    auto model2 = std::make_unique<ThumbnailModel>();
    auto src2 = std::make_unique<FakeSourceModel>();
    src2->setItems({utFakePic(utFakeUrl(0), "/path/p0.jpg")});
    model2->setSourceModel(src2.get());
    h.pos->setThumbnailModel(model2.get());
    EXPECT_EQ(spy.count(), 1);
    EXPECT_EQ(h.pos->thumbnailModel(), model2.get());
}

TEST_F(PositionerExtendedTest, SetThumbnailModelSameNoSignal)
{
    auto h = build(3);
    QSignalSpy spy(h.pos.get(), &Positioner::sortModelChanged);
    h.pos->setThumbnailModel(h.model.get());
    EXPECT_EQ(spy.count(), 0);
}

TEST_F(PositionerExtendedTest, SetThumbnailModelNullAfterBound)
{
    auto h = build(3);
    QSignalSpy spy(h.pos.get(), &Positioner::sortModelChanged);
    h.pos->setThumbnailModel(nullptr);
    EXPECT_EQ(spy.count(), 1);
    EXPECT_EQ(h.pos->thumbnailModel(), nullptr);
    // After null model, rowCount returns 0.
    EXPECT_EQ(h.pos->rowCount(), 0);
}

TEST_F(PositionerExtendedTest, SetThumbnailModelRebindWorks)
{
    auto h = build(3);
    // Rebind to a new model with different items.
    auto src2 = std::make_unique<FakeSourceModel>();
    src2->setItems({utFakePic(QStringLiteral("file:///new0.jpg"), "/path/n0.jpg"),
                    utFakePic(QStringLiteral("file:///new1.jpg"), "/path/n1.jpg")});
    auto model2 = std::make_unique<ThumbnailModel>();
    model2->setSourceModel(src2.get());
    h.pos->setThumbnailModel(model2.get());
    EXPECT_EQ(h.pos->rowCount(), 2);
    EXPECT_EQ(h.pos->data(h.pos->index(0, 0), Roles::UrlRole).toString(),
              QStringLiteral("file:///new0.jpg"));
}

// ═══════════════════════════════════════════════════════════════════
// setEnabled dedup and signal
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SetEnabledSameValueNoSignal)
{
    auto h = build(3);
    QSignalSpy spy(h.pos.get(), &Positioner::enabledChanged);
    h.pos->setEnabled(true);  // already true
    EXPECT_EQ(spy.count(), 0);
}

TEST_F(PositionerExtendedTest, SetEnabledToggleEmitsSignal)
{
    auto h = build(3);
    QSignalSpy spy(h.pos.get(), &Positioner::enabledChanged);
    h.pos->setEnabled(false);
    EXPECT_EQ(spy.count(), 1);
    EXPECT_FALSE(h.pos->enabled());
}

TEST_F(PositionerExtendedTest, SetEnabledFalseThenTrueRebuildsMaps)
{
    auto h = build(3);
    h.pos->setEnabled(false);
    // Disabled path: rowCount delegates to m_thumbnialModel->rowCount(parent) → 3.
    EXPECT_EQ(h.pos->rowCount(), 3);
    h.pos->setEnabled(true);
    // Re-enabled: initMaps rebuilds identity mapping, rowCount = lastRow()+1 = 3.
    EXPECT_EQ(h.pos->rowCount(), 3);
    EXPECT_EQ(h.pos->map(0), 0);
    EXPECT_EQ(h.pos->map(2), 2);
}

// ═══════════════════════════════════════════════════════════════════
// setPerStripe dedup and invalid values
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SetPerStripeSameValueNoSignal)
{
    auto h = build(3, 4);
    QSignalSpy spy(h.pos.get(), &Positioner::perStripeChanged);
    h.pos->setPerStripe(4);
    EXPECT_EQ(spy.count(), 0);
}

TEST_F(PositionerExtendedTest, SetPerStripeZeroNoApplyPositions)
{
    auto h = build(4, 2);
    // Remap to non-identity.
    h.pos->setPositions({QStringLiteral("4"), QStringLiteral("2"),
                         utFakeUrl(3), QStringLiteral("0"), QStringLiteral("0"),
                         utFakeUrl(2), QStringLiteral("0"), QStringLiteral("1"),
                         utFakeUrl(1), QStringLiteral("1"), QStringLiteral("0"),
                         utFakeUrl(0), QStringLiteral("1"), QStringLiteral("1")});
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{3, 2, 1, 0}));
    // setPerStripe(0): perStripe <= 0, applyPositions not called.
    h.pos->setPerStripe(0);
    EXPECT_EQ(h.pos->perStripe(), 0);
    // Mapping should be unchanged.
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{3, 2, 1, 0}));
}

// ═══════════════════════════════════════════════════════════════════
// setPositions dedup and deferred
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SetPositionsSameValueNoSignal)
{
    auto h = build(4, 2);
    QStringList pos = {QStringLiteral("4"), QStringLiteral("2"),
                       utFakeUrl(3), QStringLiteral("0"), QStringLiteral("0"),
                       utFakeUrl(2), QStringLiteral("0"), QStringLiteral("1"),
                       utFakeUrl(1), QStringLiteral("1"), QStringLiteral("0"),
                       utFakeUrl(0), QStringLiteral("1"), QStringLiteral("1")};
    h.pos->setPositions(pos);
    QSignalSpy spy(h.pos.get(), &Positioner::positionsChanged);
    h.pos->setPositions(pos);  // same value
    EXPECT_EQ(spy.count(), 0);
}

TEST_F(PositionerExtendedTest, SetPositionsDeferredWhenListing)
{
    auto h = build(4, 2);
    // Put model in Listing state.
    setStatus(h.model.get(), ThumbnailModel::Listing);
    QStringList pos = {QStringLiteral("4"), QStringLiteral("2"),
                       utFakeUrl(3), QStringLiteral("0"), QStringLiteral("0"),
                       utFakeUrl(2), QStringLiteral("0"), QStringLiteral("1"),
                       utFakeUrl(1), QStringLiteral("1"), QStringLiteral("0"),
                       utFakeUrl(0), QStringLiteral("1"), QStringLiteral("1")};
    // setPositions should defer (m_deferApplyPositions = true), not apply yet.
    h.pos->setPositions(pos);
    // Identity mapping unchanged (deferred).
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{0, 1, 2, 3}));

    // Transition to Ready triggers sourceStatusChanged → applyPositions.
    setStatus(h.model.get(), ThumbnailModel::Ready);
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{3, 2, 1, 0}));
}

TEST_F(PositionerExtendedTest, SetPositionsDeferredTooShortResets)
{
    auto h = build(4, 2);
    // Start with a non-identity mapping.
    h.pos->setPositions({QStringLiteral("4"), QStringLiteral("2"),
                         utFakeUrl(3), QStringLiteral("0"), QStringLiteral("0"),
                         utFakeUrl(2), QStringLiteral("0"), QStringLiteral("1"),
                         utFakeUrl(1), QStringLiteral("1"), QStringLiteral("0"),
                         utFakeUrl(0), QStringLiteral("1"), QStringLiteral("1")});
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{3, 2, 1, 0}));

    // Put model in Listing, set short positions (deferred), then go Ready.
    setStatus(h.model.get(), ThumbnailModel::Listing);
    h.pos->setPositions({"a", "b"});  // too short (< 5)
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{3, 2, 1, 0}));

    setStatus(h.model.get(), ThumbnailModel::Ready);
    // applyPositions with too-short positions + m_deferApplyPositions → reset().
    // reset() rebuilds identity maps.
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{0, 1, 2, 3}));
}

// ═══════════════════════════════════════════════════════════════════
// sourceDataChanged
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SourceDataChangedEnabledEmitsForMappedRows)
{
    auto h = build(5);
    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    // Emit dataChanged on source row 2 → proxy row 2 (identity mapping).
    QModelIndex srcIdx = h.source->index(2, 0);
    emit h.source->dataChanged(srcIdx, srcIdx, {Roles::UrlRole});
    EXPECT_GE(spy.count(), 1);
    // The proxy dataChanged should reference proxy row 2.
    auto args = spy.takeFirst();
    QModelIndex topLeft = args.at(0).toModelIndex();
    EXPECT_EQ(topLeft.row(), 2);
}

TEST_F(PositionerExtendedTest, SourceDataChangedDisabledPassthrough)
{
    auto h = build(5);
    h.pos->setEnabled(false);
    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    QModelIndex srcIdx = h.source->index(1, 0);
    emit h.source->dataChanged(srcIdx, srcIdx, {Roles::UrlRole});
    EXPECT_EQ(spy.count(), 1);
    auto args = spy.takeFirst();
    QModelIndex topLeft = args.at(0).toModelIndex();
    EXPECT_EQ(topLeft.row(), 1);
}

TEST_F(PositionerExtendedTest, SourceDataChangedRangeMultipleRows)
{
    auto h = build(5);
    QSignalSpy spy(h.pos.get(), &Positioner::dataChanged);
    // Emit dataChanged on source rows 1..3 → proxy rows 1..3 (identity).
    QModelIndex srcStart = h.source->index(1, 0);
    QModelIndex srcEnd = h.source->index(3, 0);
    emit h.source->dataChanged(srcStart, srcEnd, {Roles::UrlRole});
    // Each source row in range emits a separate dataChanged.
    EXPECT_EQ(spy.count(), 3);
}

// ═══════════════════════════════════════════════════════════════════
// sourceStatusChanged with deferred moves
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SourceStatusChangedDeferredMoves)
{
    auto h = build(10);
    // Put model in Listing state.
    setStatus(h.model.get(), ThumbnailModel::Listing);
    // move() should defer and return -1.
    int result = h.pos->move({3, 7});
    EXPECT_EQ(result, -1);
    // Identity mapping unchanged.
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{0, 1, 2, 3}));

    // Transition to Ready triggers deferred move.
    setStatus(h.model.get(), ThumbnailModel::Ready);
    // The deferred move({3,7}) is executed. Since isBlank always returns false,
    // the while loop advances to until from==to, making it a no-op for the mapping.
    // But updateSelection is still called with the source row.
    EXPECT_EQ(h.model->selectedIndexes(), (QList<int>{3}));
}

// ═══════════════════════════════════════════════════════════════════
// sourceModelAboutToBeReset / sourceModelReset
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SourceModelResetViaThumbnailModelSrcModelReseted)
{
    auto h = build(5);
    // Apply non-identity positions.
    h.pos->setPositions({QStringLiteral("5"), QStringLiteral("4"),
                         utFakeUrl(4), QStringLiteral("0"), QStringLiteral("0"),
                         utFakeUrl(3), QStringLiteral("0"), QStringLiteral("1"),
                         utFakeUrl(2), QStringLiteral("1"), QStringLiteral("0"),
                         utFakeUrl(1), QStringLiteral("1"), QStringLiteral("1"),
                         utFakeUrl(0), QStringLiteral("1"), QStringLiteral("2")});
    EXPECT_EQ(h.pos->maps({0}), (QVariantList{4}));

    // Trigger source model reset → ThumbnailModel emits srcModelReseted →
    // Positioner::reset() rebuilds identity maps and clears positions.
    QList<FakeSourceModel::Item> newItems;
    for (int i = 0; i < 3; ++i) {
        newItems.append(utFakePic(utFakeUrl(i + 100),
                                  QStringLiteral("/home/uos/Pictures/q%1.jpg").arg(i)));
    }
    h.source->setItems(newItems);

    // After reset, mapping is identity for the new 3 items.
    EXPECT_EQ(h.pos->rowCount(), 3);
    EXPECT_EQ(h.pos->map(0), 0);
    EXPECT_EQ(h.pos->map(2), 2);
    EXPECT_TRUE(h.pos->positions().isEmpty());
}

TEST_F(PositionerExtendedTest, SourceModelAboutToBeResetDirectCall)
{
    auto h = build(3);
    // Call the private slot directly (it's not connected to any signal,
    // but we test it in isolation via QMetaObject::invokeMethod).
    QMetaObject::invokeMethod(h.pos.get(), "sourceModelAboutToBeReset");
    // Should have called beginResetModel; now call sourceModelReset to balance.
    QMetaObject::invokeMethod(h.pos.get(), "sourceModelReset");
    // After reset, identity maps rebuilt.
    EXPECT_EQ(h.pos->map(0), 0);
    EXPECT_EQ(h.pos->map(2), 2);
}

// ═══════════════════════════════════════════════════════════════════
// sourceRowsAboutToBeRemoved / sourceRowsRemoved
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SourceRowsRemovedEnabledUpdatesMapping)
{
    auto h = build(5);
    EXPECT_EQ(h.pos->rowCount(), 5);
    // Remove source row 2.
    h.source->removeItem(2);
    // After removal: proxy row 2 is a gap (not compacted), source indices > 2
    // are decremented by delta=1. lastRow stays 4 → rowCount = 5.
    // proxy→source: 0→0, 1→1, 2→(gap,-1), 3→2, 4→3
    EXPECT_EQ(h.pos->rowCount(), 5);
    EXPECT_EQ(h.pos->map(0), 0);
    EXPECT_EQ(h.pos->map(1), 1);
    EXPECT_EQ(h.pos->map(2), -1);
    EXPECT_EQ(h.pos->map(3), 2);
    EXPECT_EQ(h.pos->map(4), 3);
}

TEST_F(PositionerExtendedTest, SourceRowsRemovedDisabledPassthrough)
{
    auto h = build(5);
    h.pos->setEnabled(false);
    EXPECT_EQ(h.pos->rowCount(), 5);
    h.source->removeItem(2);
    // Disabled path: rowCount delegates to model, which now has 4.
    EXPECT_EQ(h.pos->rowCount(), 4);
}

TEST_F(PositionerExtendedTest, SourceRowsRemovedLastRow)
{
    auto h = build(3);
    EXPECT_EQ(h.pos->rowCount(), 3);
    // Remove the last source row.
    h.source->removeItem(2);
    EXPECT_EQ(h.pos->rowCount(), 2);
    EXPECT_EQ(h.pos->map(0), 0);
    EXPECT_EQ(h.pos->map(1), 1);
}

TEST_F(PositionerExtendedTest, SourceRowsRemovedMultipleRows)
{
    auto h = build(6);
    // Remove source row 1: proxy row 1 becomes a gap, source indices > 1
    // decremented by 1. lastRow stays 5 → rowCount = 6.
    h.source->removeItem(1);
    EXPECT_EQ(h.pos->rowCount(), 6);
    // proxy→source: 0→0, 1→(gap,-1), 2→1, 3→2, 4→3, 5→4
    EXPECT_EQ(h.pos->map(0), 0);
    EXPECT_EQ(h.pos->map(1), -1);
    EXPECT_EQ(h.pos->map(2), 1);

    // Remove another source row 1 (was originally row 2): proxy row 2 becomes
    // a gap, source indices > 1 decremented again.
    h.source->removeItem(1);
    EXPECT_EQ(h.pos->rowCount(), 6);
    // proxy→source: 0→0, 1→(gap), 2→(gap), 3→1, 4→2, 5→3
    EXPECT_EQ(h.pos->map(0), 0);
    EXPECT_EQ(h.pos->map(3), 1);
}

// ═══════════════════════════════════════════════════════════════════
// sourceRowsAboutToBeMoved / sourceRowsMoved
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SourceRowsMovedForwardsSignals)
{
    auto h = build(5);
    // Move source row 1 to row 3 (FakeSourceModel doesn't have a move method,
    // so we trigger via insert+remove or directly emit signals).
    // The Positioner forwards beginMoveRows/endMoveRows.
    // We can test by inserting at 3 and removing at 1 (equivalent to a move).
    // But more directly: test that sourceRowsAboutToBeMoved calls beginMoveRows
    // and sourceRowsMoved calls endMoveRows without crashing.
    //
    // Since FakeSourceModel doesn't support moves, we invoke the slots directly
    // to verify they don't crash and maintain model consistency.
    QMetaObject::invokeMethod(h.pos.get(), "sourceRowsAboutToBeMoved",
        Qt::DirectConnection,
        Q_ARG(QModelIndex, QModelIndex()),
        Q_ARG(int, 1), Q_ARG(int, 1),
        Q_ARG(QModelIndex, QModelIndex()),
        Q_ARG(int, 3));
    QMetaObject::invokeMethod(h.pos.get(), "sourceRowsMoved",
        Qt::DirectConnection,
        Q_ARG(QModelIndex, QModelIndex()),
        Q_ARG(int, 1), Q_ARG(int, 1),
        Q_ARG(QModelIndex, QModelIndex()),
        Q_ARG(int, 3));
    // Model should still be functional after move signal forwarding.
    EXPECT_EQ(h.pos->rowCount(), 5);
}

TEST_F(PositionerExtendedTest, SourceRowsMovedDisabled)
{
    auto h = build(5);
    h.pos->setEnabled(false);
    // When disabled, sourceRowsAboutToBeMoved still calls beginMoveRows
    // (the slot doesn't check m_enabled).
    QMetaObject::invokeMethod(h.pos.get(), "sourceRowsAboutToBeMoved",
        Qt::DirectConnection,
        Q_ARG(QModelIndex, QModelIndex()),
        Q_ARG(int, 0), Q_ARG(int, 0),
        Q_ARG(QModelIndex, QModelIndex()),
        Q_ARG(int, 2));
    QMetaObject::invokeMethod(h.pos.get(), "sourceRowsMoved",
        Qt::DirectConnection,
        Q_ARG(QModelIndex, QModelIndex()),
        Q_ARG(int, 0), Q_ARG(int, 0),
        Q_ARG(QModelIndex, QModelIndex()),
        Q_ARG(int, 2));
    EXPECT_EQ(h.pos->rowCount(), 5);
}

// ═══════════════════════════════════════════════════════════════════
// sourceLayoutAboutToBeChanged / sourceLayoutChanged
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, SourceLayoutChangedEnabledRebuildsMaps)
{
    auto h = build(4, 2);
    // Apply non-identity positions.
    h.pos->setPositions({QStringLiteral("4"), QStringLiteral("2"),
                         utFakeUrl(3), QStringLiteral("0"), QStringLiteral("0"),
                         utFakeUrl(2), QStringLiteral("0"), QStringLiteral("1"),
                         utFakeUrl(1), QStringLiteral("1"), QStringLiteral("0"),
                         utFakeUrl(0), QStringLiteral("1"), QStringLiteral("1")});
    EXPECT_EQ(h.pos->maps({0}), (QVariantList{3}));

    // Trigger layout change: sourceLayoutChanged calls initMaps (identity).
    h.source->emitLayoutChange();

    // After layout change, maps should be rebuilt to identity.
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3}), (QVariantList{0, 1, 2, 3}));
}

TEST_F(PositionerExtendedTest, SourceLayoutChangedDisabledNoRebuild)
{
    auto h = build(4, 2);
    h.pos->setEnabled(false);
    // When disabled, sourceLayoutChanged does NOT call initMaps.
    // It still emits layoutChanged.
    QSignalSpy layoutSpy(h.pos.get(), &Positioner::layoutChanged);
    h.source->emitLayoutChange();
    EXPECT_GE(layoutSpy.count(), 1);
}

TEST_F(PositionerExtendedTest, SourceLayoutAboutToBeChangedForwardsSignal)
{
    auto h = build(3);
    QSignalSpy spy(h.pos.get(), &Positioner::layoutAboutToBeChanged);
    h.source->emitLayoutChange();
    EXPECT_GE(spy.count(), 1);
}

// ═══════════════════════════════════════════════════════════════════
// reset edge cases
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, ResetEmptyMappingNoCrash)
{
    auto h = build(0);
    h.pos->reset();
    EXPECT_TRUE(h.pos->positions().isEmpty());
    // rowCount with empty mapping: lastRow()=0 → rowCount=1.
    EXPECT_EQ(h.pos->rowCount(), 1);
}

TEST_F(PositionerExtendedTest, ResetEmitsPositionsChanged)
{
    auto h = build(4, 2);
    h.pos->setPositions({QStringLiteral("4"), QStringLiteral("2"),
                         utFakeUrl(3), QStringLiteral("0"), QStringLiteral("0"),
                         utFakeUrl(2), QStringLiteral("0"), QStringLiteral("1"),
                         utFakeUrl(1), QStringLiteral("1"), QStringLiteral("0"),
                         utFakeUrl(0), QStringLiteral("1"), QStringLiteral("1")});
    EXPECT_FALSE(h.pos->positions().isEmpty());

    QSignalSpy spy(h.pos.get(), &Positioner::positionsChanged);
    h.pos->reset();
    EXPECT_EQ(spy.count(), 1);
    EXPECT_TRUE(h.pos->positions().isEmpty());
}

// ═══════════════════════════════════════════════════════════════════
// move edge cases
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, MoveUnknownRowSkipsSelection)
{
    auto h = build(5);
    // Move row 99 to row 1: sourceRow == -1 (not in mapping) → continue.
    int result = h.pos->move({99, 1});
    EXPECT_EQ(result, 1);
    // No selection update for unknown rows.
    EXPECT_TRUE(h.model->selectedIndexes().isEmpty());
}

TEST_F(PositionerExtendedTest, MoveSameRowNoChange)
{
    auto h = build(5);
    int result = h.pos->move({2, 2});
    EXPECT_EQ(result, 2);
    EXPECT_EQ(h.pos->maps({0, 1, 2, 3, 4}), (QVariantList{0, 1, 2, 3, 4}));
}

TEST_F(PositionerExtendedTest, MoveToMinusOneUsesFirstFreeRow)
{
    auto h = build(10);
    // to == -1 → firstFreeRow(); with identity mapping (no gaps),
    // firstFreeRow() returns -1 → to = lastRow()+1 = 10.
    // Then while loop advances until from == to (isBlank always false).
    // With from=3, to ends up at 3 → from==to → continue (no-op).
    int result = h.pos->move({3, -1});
    // The result is toIndices[0] which was updated to 3.
    EXPECT_EQ(result, 3);
}

TEST_F(PositionerExtendedTest, MoveSinglePair)
{
    auto h = build(10);
    // Move proxy row 0 to row 5. Since isBlank always returns false, the
    // while loop advances to until from==to (0), making it a no-op for the
    // mapping. But updateSelection still selects the source row.
    int result = h.pos->move({0, 5});
    EXPECT_EQ(result, 0);
    EXPECT_EQ(h.model->selectedIndexes(), (QList<int>{0}));
}

// ═══════════════════════════════════════════════════════════════════
// rowCount / data edge cases
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, RowCountWithValidParentReturnsZero)
{
    auto h = build(5);
    QModelIndex parentIdx = h.pos->index(0, 0);
    EXPECT_EQ(h.pos->rowCount(parentIdx), 0);
}

TEST_F(PositionerExtendedTest, RowCountNoModelReturnsZero)
{
    Positioner pos;
    EXPECT_EQ(pos.rowCount(), 0);
}

TEST_F(PositionerExtendedTest, DataNoModelReturnsEmpty)
{
    Positioner pos;
    QModelIndex idx = pos.index(0, 0);
    EXPECT_EQ(pos.data(idx, Roles::UrlRole), QVariant());
}

TEST_F(PositionerExtendedTest, DataDisabledNoModelReturnsEmpty)
{
    Positioner pos;
    pos.setEnabled(false);
    QModelIndex idx = pos.index(0, 0);
    EXPECT_EQ(pos.data(idx, Roles::UrlRole), QVariant());
}

TEST_F(PositionerExtendedTest, DataEnabledMappedReturnsSourceData)
{
    auto h = build(3);
    QModelIndex idx = h.pos->index(1, 0);
    EXPECT_EQ(h.pos->data(idx, Roles::UrlRole).toString(), utFakeUrl(1));
    EXPECT_EQ(h.pos->data(idx, Roles::FilePathRole).toString(),
              QStringLiteral("/home/uos/Pictures/p1.jpg"));
}

// ═══════════════════════════════════════════════════════════════════
// isBlank
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, IsBlankAlwaysFalseNoModel)
{
    Positioner pos;
    EXPECT_FALSE(pos.isBlank(0));
    EXPECT_FALSE(pos.isBlank(-1));
    EXPECT_FALSE(pos.isBlank(999));
}

// ═══════════════════════════════════════════════════════════════════
// positions getter
// ═══════════════════════════════════════════════════════════════════

TEST_F(PositionerExtendedTest, PositionsEmptyByDefault)
{
    Positioner pos;
    EXPECT_TRUE(pos.positions().isEmpty());
}

TEST_F(PositionerExtendedTest, PositionsPopulatedAfterUpdatePositions)
{
    auto h = build(4, 2);
    QMetaObject::invokeMethod(h.pos.get(), "updatePositions");
    EXPECT_FALSE(h.pos->positions().isEmpty());
    EXPECT_EQ(h.pos->positions().size(), 2 + 4 * 3);  // header(2) + 4 items × 3 fields
}
