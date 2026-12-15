// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Extended unit tests for ThumbnailModel::selectUrlsVariantList (private).
//
// selectUrlsVariantList() is called internally by setSelected, toggleSelected,
// setRangeSelected, updateSelection, and clearSelection. The result is passed
// to GlobalStatus::instance()->setSelectedPaths(). These tests verify the
// side-effect through GlobalStatus::selectedPaths().
//
// | method | level | factors | min | actual |
// |--------|-------|---------|-----|--------|
// | selectUrlsVariantList (via setSelected) | high | complexity:3 | 3 | 3 |
// | selectUrlsVariantList (via toggleSelected) | mid | complexity:2 | 2 | 2 |
// | selectUrlsVariantList (via setRangeSelected) | mid | complexity:2 | 2 | 2 |
// | selectUrlsVariantList (via updateSelection) | mid | complexity:2 | 2 | 2 |
// | selectUrlsVariantList (via clearSelection) | mid | complexity:2 | 2 | 2 |

#include <gtest/gtest.h>
#include <QApplication>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <memory>

#include "types.h"
#include "thumbnailview/thumbnailmodel.h"
#include "thumbnailview/roles.h"
#include "imageengine/imagedataservice.h"
#include "albumControl.h"
#include "globalstatus.h"
#include "ut_fake_source.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;
using namespace std;

class ThumbnailModelSelectUrlsTest : public ::testing::Test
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
    std::unique_ptr<ThumbnailModel> m_model;
    FakeSourceModel *m_source = nullptr;

    void SetUp() override
    {
        stub.clear();

        stub.set_lamda(ADDR(ImageDataService, instance),
                       [](QObject *) -> ImageDataService * { return nullptr; });

        stub.set_lamda(ADDR(AlbumControl, instance),
                       []() -> AlbumControl * { return nullptr; });

        m_source = new FakeSourceModel();
        m_model = std::make_unique<ThumbnailModel>();
        m_model->setSourceModel(m_source);

        GlobalStatus::instance()->setSelectedPaths(QVariantList());
    }

    void TearDown() override
    {
        m_model.reset();
        delete m_source;
        m_source = nullptr;
        GlobalStatus::instance()->setSelectedPaths(QVariantList());
        stub.clear();
    }

    void fillPics(int n)
    {
        QList<FakeSourceModel::Item> items;
        for (int i = 0; i < n; ++i)
            items.append(utFakePic(utFakeUrl(i),
                                   QStringLiteral("/home/uos/Pictures/p%1.jpg").arg(i)));
        m_source->setItems(items);
    }

    bool selectedPathsContains(const QString &url)
    {
        QVariantList paths = GlobalStatus::instance()->selectedPaths();
        for (const QVariant &v : paths) {
            if (v.toString() == url)
                return true;
        }
        return false;
    }
};

// ─────────── selectUrlsVariantList via setSelected ───────────

// setSelected() calls selectUrlsVariantList() which updates GlobalStatus.
TEST_F(ThumbnailModelSelectUrlsTest, SetSelected_UpdatesGlobalStatus)
{
    fillPics(3);
    m_model->setSelected(1);

    QVariantList paths = GlobalStatus::instance()->selectedPaths();
    EXPECT_EQ(paths.size(), 1);
    EXPECT_EQ(paths.at(0).toString(), utFakeUrl(1));
}

// setSelected() on multiple different rows accumulates in GlobalStatus.
TEST_F(ThumbnailModelSelectUrlsTest, SetSelected_MultipleRows_UpdatesGlobalStatus)
{
    fillPics(5);
    m_model->setSelected(0);
    m_model->setSelected(2);
    m_model->setSelected(4);

    QVariantList paths = GlobalStatus::instance()->selectedPaths();
    EXPECT_EQ(paths.size(), 3);
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(0)));
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(2)));
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(4)));
}

// setSelected() on empty model does not crash and GlobalStatus stays empty.
TEST_F(ThumbnailModelSelectUrlsTest, SetSelected_EmptyModel_GlobalStaysEmpty)
{
    m_model->setSelected(0);
    QVariantList paths = GlobalStatus::instance()->selectedPaths();
    EXPECT_TRUE(paths.isEmpty());
}

// ─────────── selectUrlsVariantList via toggleSelected ───────────

// toggleSelected() adds and then removes from GlobalStatus.
TEST_F(ThumbnailModelSelectUrlsTest, ToggleSelected_AddsAndRemovesFromGlobalStatus)
{
    fillPics(3);
    m_model->toggleSelected(1);
    EXPECT_EQ(GlobalStatus::instance()->selectedPaths().size(), 1);

    m_model->toggleSelected(1);
    EXPECT_EQ(GlobalStatus::instance()->selectedPaths().size(), 0);
}

// toggleSelected() on multiple rows updates GlobalStatus with all.
TEST_F(ThumbnailModelSelectUrlsTest, ToggleSelected_MultipleRows_UpdatesGlobalStatus)
{
    fillPics(4);
    m_model->toggleSelected(0);
    m_model->toggleSelected(2);

    QVariantList paths = GlobalStatus::instance()->selectedPaths();
    EXPECT_EQ(paths.size(), 2);
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(0)));
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(2)));
}

// ─────────── selectUrlsVariantList via setRangeSelected ───────────

// setRangeSelected() selects a contiguous range in GlobalStatus.
TEST_F(ThumbnailModelSelectUrlsTest, SetRangeSelected_UpdatesGlobalStatus)
{
    fillPics(5);
    m_model->setRangeSelected(1, 3);

    QVariantList paths = GlobalStatus::instance()->selectedPaths();
    EXPECT_EQ(paths.size(), 3);
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(1)));
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(2)));
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(3)));
}

// setRangeSelected() with single element range updates GlobalStatus.
TEST_F(ThumbnailModelSelectUrlsTest, SetRangeSelected_SingleElement_UpdatesGlobalStatus)
{
    fillPics(3);
    m_model->setRangeSelected(2, 2);

    QVariantList paths = GlobalStatus::instance()->selectedPaths();
    EXPECT_EQ(paths.size(), 1);
    EXPECT_EQ(paths.at(0).toString(), utFakeUrl(2));
}

// ─────────── selectUrlsVariantList via updateSelection ───────────

// updateSelection() without toggle replaces selection in GlobalStatus.
TEST_F(ThumbnailModelSelectUrlsTest, UpdateSelection_NoToggle_UpdatesGlobalStatus)
{
    fillPics(5);
    m_model->updateSelection({0, 2, 4}, false);

    QVariantList paths = GlobalStatus::instance()->selectedPaths();
    EXPECT_EQ(paths.size(), 3);
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(0)));
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(2)));
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(4)));
}

// updateSelection() with toggle adds to existing selection.
TEST_F(ThumbnailModelSelectUrlsTest, UpdateSelection_Toggle_UpdatesGlobalStatus)
{
    fillPics(5);
    m_model->setSelected(1);
    m_model->updateSelection({3}, true);

    QVariantList paths = GlobalStatus::instance()->selectedPaths();
    EXPECT_EQ(paths.size(), 2);
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(1)));
    EXPECT_TRUE(selectedPathsContains(utFakeUrl(3)));
}

// ─────────── selectUrlsVariantList via clearSelection ───────────

// clearSelection() empties GlobalStatus.
TEST_F(ThumbnailModelSelectUrlsTest, ClearSelection_EmptiesGlobalStatus)
{
    fillPics(3);
    m_model->setSelected(0);
    m_model->setSelected(1);
    ASSERT_EQ(GlobalStatus::instance()->selectedPaths().size(), 2);

    m_model->clearSelection();
    EXPECT_EQ(GlobalStatus::instance()->selectedPaths().size(), 0);
}

// clearSelection() on already-empty selection is a no-op for GlobalStatus.
TEST_F(ThumbnailModelSelectUrlsTest, ClearSelection_OnEmpty_NoOpGlobalStatus)
{
    fillPics(3);
    m_model->clearSelection();
    EXPECT_EQ(GlobalStatus::instance()->selectedPaths().size(), 0);
}
