// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for RubberBand::geometryChange()/geometryChanged():
//   - Verifies m_geometry is updated to newGeometry on various geometry changes
//   - Tests position changes (x, y), size changes (width, height), combined changes
//   - Tests boundary conditions: empty rectangle, negative dimensions
//   - Verifies intersects() reflects the updated m_geometry
//
// geometryChange/geometryChanged is protected; it is triggered by setting
// QQuickItem properties (setX, setY, setWidth, setHeight) which Qt processes
// through the geometry change callback. ACCESS_PRIVATE_FIELD is used to read
// m_geometry directly for verification.

#include <gtest/gtest.h>
#include <QApplication>
#include <QQuickWindow>
#include <QQuickItem>
#include <QCoreApplication>
#include <memory>

#include "thumbnailview/rubberband.h"

#include "addr_pri.h"

ACCESS_PRIVATE_FIELD(RubberBand, QRectF, m_geometry)

class RubberBandGeometryTest : public ::testing::Test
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

    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<RubberBand> m_rubberBand;

    void SetUp() override
    {
        m_window = std::make_unique<QQuickWindow>();
        m_rubberBand = std::make_unique<RubberBand>(m_window->contentItem());
    }

    void TearDown() override
    {
        m_rubberBand.reset();
        m_window.reset();
    }

    QRectF getMGeometry()
    {
        return access_private_field::RubberBandm_geometry(*m_rubberBand);
    }

    void setMGeometry(const QRectF &rect)
    {
        access_private_field::RubberBandm_geometry(*m_rubberBand) = rect;
    }

    void syncGeometry()
    {
        QCoreApplication::processEvents();
    }
};

// ─────────────────────── Initial geometry is empty ───────────────────────

TEST_F(RubberBandGeometryTest, InitialGeometry_IsEmpty)
{
    EXPECT_TRUE(getMGeometry().isEmpty());
}

// ─────────────────────── Position changes update m_geometry ───────────────────────

TEST_F(RubberBandGeometryTest, SetX_UpdatesMGeometry)
{
    m_rubberBand->setX(50);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom.x(), 50);
}

TEST_F(RubberBandGeometryTest, SetY_UpdatesMGeometry)
{
    m_rubberBand->setY(75);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom.y(), 75);
}

TEST_F(RubberBandGeometryTest, SetXY_UpdatesMGeometryPosition)
{
    m_rubberBand->setX(30);
    m_rubberBand->setY(40);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom.x(), 30);
    EXPECT_EQ(geom.y(), 40);
}

// ─────────────────────── Size changes update m_geometry ───────────────────────

TEST_F(RubberBandGeometryTest, SetWidth_UpdatesMGeometry)
{
    m_rubberBand->setWidth(200);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom.width(), 200);
}

TEST_F(RubberBandGeometryTest, SetHeight_UpdatesMGeometry)
{
    m_rubberBand->setHeight(150);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom.height(), 150);
}

TEST_F(RubberBandGeometryTest, SetWidthHeight_UpdatesMGeometrySize)
{
    m_rubberBand->setWidth(120);
    m_rubberBand->setHeight(80);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom.width(), 120);
    EXPECT_EQ(geom.height(), 80);
}

// ─────────────────────── Combined position + size changes ───────────────────────

TEST_F(RubberBandGeometryTest, SetAllDimensions_UpdatesMGeometryFully)
{
    m_rubberBand->setX(10);
    m_rubberBand->setY(20);
    m_rubberBand->setWidth(100);
    m_rubberBand->setHeight(200);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom, QRectF(10, 20, 100, 200));
}

// ─────────────────────── Empty rectangle (width=0 or height=0) ───────────────────────

TEST_F(RubberBandGeometryTest, ZeroWidth_UpdatesMGeometry)
{
    m_rubberBand->setX(0);
    m_rubberBand->setY(0);
    m_rubberBand->setWidth(0);
    m_rubberBand->setHeight(50);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom.width(), 0);
    EXPECT_EQ(geom.height(), 50);
    // intersects with an empty-width rect should return false
    EXPECT_FALSE(m_rubberBand->intersects(QRectF(0, 0, 100, 100)));
}

TEST_F(RubberBandGeometryTest, ZeroHeight_UpdatesMGeometry)
{
    m_rubberBand->setX(0);
    m_rubberBand->setY(0);
    m_rubberBand->setWidth(50);
    m_rubberBand->setHeight(0);
    syncGeometry();

    QRectF geom = getMGeometry();
    EXPECT_EQ(geom.width(), 50);
    EXPECT_EQ(geom.height(), 0);
    EXPECT_FALSE(m_rubberBand->intersects(QRectF(0, 0, 100, 100)));
}

// ─────────────────────── intersects() reflects m_geometry ───────────────────────

TEST_F(RubberBandGeometryTest, Intersects_OverlappingRectangles_ReturnsTrue)
{
    m_rubberBand->setX(0);
    m_rubberBand->setY(0);
    m_rubberBand->setWidth(100);
    m_rubberBand->setHeight(100);
    syncGeometry();

    EXPECT_TRUE(m_rubberBand->intersects(QRectF(50, 50, 100, 100)));
    EXPECT_TRUE(m_rubberBand->intersects(QRectF(0, 0, 50, 50)));
}

TEST_F(RubberBandGeometryTest, Intersects_NonOverlappingRectangles_ReturnsFalse)
{
    m_rubberBand->setX(0);
    m_rubberBand->setY(0);
    m_rubberBand->setWidth(50);
    m_rubberBand->setHeight(50);
    syncGeometry();

    EXPECT_FALSE(m_rubberBand->intersects(QRectF(100, 100, 50, 50)));
    EXPECT_FALSE(m_rubberBand->intersects(QRectF(51, 0, 50, 50)));
}

TEST_F(RubberBandGeometryTest, Intersects_TouchingEdges_ReturnsFalse)
{
    // Adjacent rectangles that share an edge but don't overlap → intersects returns false
    m_rubberBand->setX(0);
    m_rubberBand->setY(0);
    m_rubberBand->setWidth(50);
    m_rubberBand->setHeight(50);
    syncGeometry();

    // Right edge touches left edge of test rect
    EXPECT_FALSE(m_rubberBand->intersects(QRectF(50, 0, 50, 50)));
}

TEST_F(RubberBandGeometryTest, Intersects_ContainedRectangle_ReturnsTrue)
{
    m_rubberBand->setX(0);
    m_rubberBand->setY(0);
    m_rubberBand->setWidth(200);
    m_rubberBand->setHeight(200);
    syncGeometry();

    // A smaller rect fully inside the rubberband
    EXPECT_TRUE(m_rubberBand->intersects(QRectF(50, 50, 20, 20)));
}

// ─────────────────────── Direct m_geometry manipulation ───────────────────────

// Verify intersects() works correctly when m_geometry is set directly
// (simulating what geometryChange does: m_geometry = newGeometry)
TEST_F(RubberBandGeometryTest, DirectMGeometrySet_IntersectsReflectsValue)
{
    setMGeometry(QRectF(10, 10, 100, 100));

    EXPECT_TRUE(m_rubberBand->intersects(QRectF(50, 50, 20, 20)));
    EXPECT_FALSE(m_rubberBand->intersects(QRectF(200, 200, 50, 50)));
}

TEST_F(RubberBandGeometryTest, DirectMGeometrySet_EmptyRect_IntersectsReturnsFalse)
{
    setMGeometry(QRectF());

    EXPECT_FALSE(m_rubberBand->intersects(QRectF(0, 0, 100, 100)));
}

TEST_F(RubberBandGeometryTest, DirectMGeometrySet_NegativePosition_IntersectsCorrect)
{
    setMGeometry(QRectF(-50, -50, 100, 100));

    EXPECT_TRUE(m_rubberBand->intersects(QRectF(0, 0, 50, 50)));
    EXPECT_TRUE(m_rubberBand->intersects(QRectF(-40, -40, 20, 20)));
    EXPECT_FALSE(m_rubberBand->intersects(QRectF(100, 100, 50, 50)));
}

// ─────────────────────── Multiple geometry changes ───────────────────────

TEST_F(RubberBandGeometryTest, MultipleGeometryChanges_LatestWins)
{
    m_rubberBand->setX(0);
    m_rubberBand->setY(0);
    m_rubberBand->setWidth(100);
    m_rubberBand->setHeight(100);
    syncGeometry();

    EXPECT_EQ(getMGeometry(), QRectF(0, 0, 100, 100));

    // Change to a different geometry
    m_rubberBand->setX(200);
    m_rubberBand->setY(300);
    m_rubberBand->setWidth(50);
    m_rubberBand->setHeight(75);
    syncGeometry();

    EXPECT_EQ(getMGeometry(), QRectF(200, 300, 50, 75));

    // intersects should reflect the new geometry
    EXPECT_TRUE(m_rubberBand->intersects(QRectF(210, 310, 30, 30)));
    EXPECT_FALSE(m_rubberBand->intersects(QRectF(0, 0, 100, 100)));
}
