// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 用例计数声明（self-check-structural 验证此块）：
// | method | level | factors | min | actual |
// |--------|-------|---------|-----|--------|
// | rect | mid | 3 | 2 | 3 |
// | intersected | mid | 4 | 2 | 4 |
// | manhattanLength | mid | 3 | 2 | 4 |
// ─── 生成后填入 actual 列，低于 min 即违规 ───

// 分支清单映射：
// rect:
//   B1: p1 < p2 (正常方向) → QRect 归一化
//   B2: p1 > p2 (反向) → QRect 自动归一化
//   B3: p1 == p2 (退化点) → 零尺寸 QRect
// 用例映射:
//   B1→Rect_NormalOrder_ReturnsNormalized
//   B2→Rect_ReversedOrder_ReturnsNormalized
//   B3→Rect_SamePoint_ReturnsZeroSize
//
// intersected:
//   B1: r1 与 r2 相交 → 返回交集
//   B2: r1 与 r2 相离 → 返回空 QRect
//   B3: r1 包含 r2 → 返回 r2
//   B4: r1 与 r2 边界接触 → 返回边界交集
// 用例映射:
//   B1→Intersected_Overlapping_ReturnsIntersection
//   B2→Intersected_Disjoint_ReturnsEmpty
//   B3→Intersected_Contained_ReturnsInner
//   B4→Intersected_BoundaryTouch_ReturnsLine
//
// manhattanLength:
//   B1: p1 > p2 (正方向) → 正值
//   B2: p1 < p2 (负方向) → 正值 (绝对值)
//   B3: p1 == p2 → 0
//   B4: 对称性 p1,p2 与 p2,p1 相等
// 用例映射:
//   B1→ManhattanLength_PositiveDirection_ReturnsCorrectValue
//   B2→ManhattanLength_NegativeDirection_ReturnsCorrectValue
//   B3→ManhattanLength_SamePoint_ReturnsZero
//   B4→ManhattanLength_Symmetric_ReturnsSameResult

#include <gtest/gtest.h>
#include <QApplication>
#include <QPoint>
#include <QRect>
#include <memory>

#include "albumControl.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

class AlbumControlGeometryTest : public ::testing::Test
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
    AlbumControl *m_ac = nullptr;

    void SetUp() override
    {
        stub.clear();
        stub.set_lamda(ADDR(AlbumControl, initMonitor), [](AlbumControl *) -> void {});
        stub.set_lamda(ADDR(AlbumControl, initDeviceMonitor), [](AlbumControl *) -> void {});
        m_ac = AlbumControl::instance();
    }

    void TearDown() override {}
};

// === rect tests ===

// B1: p1 < p2 (正常方向) → 返回归一化的 QRect
TEST_F(AlbumControlGeometryTest, Rect_NormalOrder_ReturnsNormalized)
{
    QPoint p1(10, 20);
    QPoint p2(50, 60);
    QRect result = m_ac->rect(p1, p2);

    EXPECT_EQ(result.x(), 10);
    EXPECT_EQ(result.y(), 20);
    EXPECT_EQ(result.width(), 40);
    EXPECT_EQ(result.height(), 40);
}

// B2: p1 > p2 (反向) → QRect 自动归一化
TEST_F(AlbumControlGeometryTest, Rect_ReversedOrder_ReturnsNormalized)
{
    QPoint p1(50, 60);
    QPoint p2(10, 20);
    QRect result = m_ac->rect(p1, p2);

    EXPECT_EQ(result.x(), 10);
    EXPECT_EQ(result.y(), 20);
    EXPECT_EQ(result.width(), 40);
    EXPECT_EQ(result.height(), 40);
}

// B3: p1 == p2 (退化点) → 零尺寸 QRect
TEST_F(AlbumControlGeometryTest, Rect_SamePoint_ReturnsZeroSize)
{
    QPoint p1(30, 40);
    QPoint p2(30, 40);
    QRect result = m_ac->rect(p1, p2);

    EXPECT_EQ(result.x(), 30);
    EXPECT_EQ(result.y(), 40);
    EXPECT_EQ(result.width(), 0);
    EXPECT_EQ(result.height(), 0);
}

// === intersected tests ===

// B1: r1 与 r2 相交 → 返回交集
TEST_F(AlbumControlGeometryTest, Intersected_Overlapping_ReturnsIntersection)
{
    QRect r1(0, 0, 100, 100);
    QRect r2(50, 50, 100, 100);
    QRect result = m_ac->intersected(r1, r2);

    EXPECT_EQ(result.x(), 50);
    EXPECT_EQ(result.y(), 50);
    EXPECT_EQ(result.width(), 50);
    EXPECT_EQ(result.height(), 50);
}

// B2: r1 与 r2 相离 → 返回空 QRect
TEST_F(AlbumControlGeometryTest, Intersected_Disjoint_ReturnsEmpty)
{
    QRect r1(0, 0, 50, 50);
    QRect r2(100, 100, 50, 50);
    QRect result = m_ac->intersected(r1, r2);

    EXPECT_TRUE(result.isEmpty());
}

// B3: r1 包含 r2 → 返回 r2
TEST_F(AlbumControlGeometryTest, Intersected_Contained_ReturnsInner)
{
    QRect r1(0, 0, 200, 200);
    QRect r2(50, 50, 50, 50);
    QRect result = m_ac->intersected(r1, r2);

    EXPECT_EQ(result, r2);
}

// B4: r1 与 r2 边界接触 → 返回边界交集 (线/点)
TEST_F(AlbumControlGeometryTest, Intersected_BoundaryTouch_ReturnsLine)
{
    QRect r1(0, 0, 50, 50);
    QRect r2(50, 0, 50, 50);
    QRect result = m_ac->intersected(r1, r2);

    EXPECT_EQ(result.x(), 50);
    EXPECT_EQ(result.y(), 0);
    EXPECT_EQ(result.width(), 0);
    EXPECT_EQ(result.height(), 50);
}

// === manhattanLength tests ===

// B1: p1 > p2 (正方向) → 正确值
TEST_F(AlbumControlGeometryTest, ManhattanLength_PositiveDirection_ReturnsCorrectValue)
{
    QPoint p1(10, 20);
    QPoint p2(3, 5);
    int result = m_ac->manhattanLength(p1, p2);

    EXPECT_EQ(result, 7 + 15);
}

// B2: p1 < p2 (负方向) → 正值 (绝对值)
TEST_F(AlbumControlGeometryTest, ManhattanLength_NegativeDirection_ReturnsCorrectValue)
{
    QPoint p1(3, 5);
    QPoint p2(10, 20);
    int result = m_ac->manhattanLength(p1, p2);

    EXPECT_EQ(result, 7 + 15);
}

// B3: p1 == p2 → 0
TEST_F(AlbumControlGeometryTest, ManhattanLength_SamePoint_ReturnsZero)
{
    QPoint p1(42, 42);
    QPoint p2(42, 42);
    int result = m_ac->manhattanLength(p1, p2);

    EXPECT_EQ(result, 0);
}

// B4: 对称性 — p1,p2 与 p2,p1 返回相同结果
TEST_F(AlbumControlGeometryTest, ManhattanLength_Symmetric_ReturnsSameResult)
{
    QPoint p1(7, 19);
    QPoint p2(31, 3);

    int r1 = m_ac->manhattanLength(p1, p2);
    int r2 = m_ac->manhattanLength(p2, p1);

    EXPECT_EQ(r1, r2);
}
