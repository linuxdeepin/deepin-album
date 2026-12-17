// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for MouseEventListener::screenForGlobalPos
// (private static method).
// Issue V-10870.
//
// screenForGlobalPos iterates QGuiApplication::screens() and returns the
// QScreen whose geometry contains the given global position, or nullptr if
// none matches.

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QScreen>
#include <QPoint>
#include <QRect>
#include <QSignalSpy>
#include <memory>

#include "thumbnailview/mouseeventlistener.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

// screenForGlobalPos is a private static method.  We access it via the
// private-field/function accessor macros.
ACCESS_PRIVATE_FUN(MouseEventListener,
                   QScreen *(const QPoint &),
                   screenForGlobalPos)

class ScreenForGlobalPosTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char name[] = "test_screenforglobalpos";
            static char *argv[] = {name, nullptr};
            static QGuiApplication app(argc, argv);
        }
    }

    static void TearDownTestSuite() {}

    StubExt stub;

    void SetUp() override { stub.clear(); }
    void TearDown() override { stub.clear(); }

    // Helper: get the primary screen geometry for assertions.
    static QRect primaryGeometry()
    {
        auto *primary = QGuiApplication::primaryScreen();
        return primary ? primary->geometry() : QRect(0, 0, 1920, 1080);
    }
};

// screenForGlobalPos with a point inside the primary screen geometry:
// should return a non-null QScreen.
TEST_F(ScreenForGlobalPosTest, PointOnPrimaryScreenReturnsScreen)
{
    QRect geo = primaryGeometry();
    QPoint center(geo.center());

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(center);
    EXPECT_NE(screen, nullptr);
}

// screenForGlobalPos with the top-left corner of the primary screen:
// boundary — should return the primary screen.
TEST_F(ScreenForGlobalPosTest, PointAtScreenOriginReturnsScreen)
{
    QRect geo = primaryGeometry();
    QPoint topLeft(geo.topLeft());

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(topLeft);
    EXPECT_NE(screen, nullptr);
}

// screenForGlobalPos with the bottom-right corner of the primary screen:
// boundary — should return the primary screen.
TEST_F(ScreenForGlobalPosTest, PointAtScreenBottomRightReturnsScreen)
{
    QRect geo = primaryGeometry();
    QPoint bottomRight(geo.bottomRight());

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(bottomRight);
    EXPECT_NE(screen, nullptr);
}

// screenForGlobalPos with a point far outside any screen geometry:
// should return nullptr.
TEST_F(ScreenForGlobalPosTest, PointOutsideAllScreensReturnsNull)
{
    // Use a very large offset that is unlikely to be within any screen.
    QPoint farAway(100000, 100000);

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(farAway);
    EXPECT_EQ(screen, nullptr);
}

// screenForGlobalPos with a negative coordinate far outside any screen:
// should return nullptr.
TEST_F(ScreenForGlobalPosTest, PointWithNegativeCoordsReturnsNull)
{
    QPoint negative(-100000, -100000);

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(negative);
    EXPECT_EQ(screen, nullptr);
}

// screenForGlobalPos with the origin (0,0): typically the top-left of the
// primary screen — should return a non-null screen in most offscreen setups.
TEST_F(ScreenForGlobalPosTest, PointAtOriginReturnsScreen)
{
    QPoint origin(0, 0);

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(origin);
    // In offscreen platform, (0,0) is usually within the primary screen.
    // If not, this is still a valid result (nullptr).
    if (screen) {
        EXPECT_TRUE(screen->geometry().contains(origin));
    }
}

// screenForGlobalPos: verify that the returned screen's geometry actually
// contains the queried point.
TEST_F(ScreenForGlobalPosTest, ReturnedScreenGeometryContainsPoint)
{
    QRect geo = primaryGeometry();
    QPoint testPoint(geo.left() + geo.width() / 3,
                     geo.top() + geo.height() / 3);

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(testPoint);
    ASSERT_NE(screen, nullptr);
    EXPECT_TRUE(screen->geometry().contains(testPoint));
}

// screenForGlobalPos: a point just outside the primary screen's right edge
// (in single-screen setups) should return nullptr or a different screen.
TEST_F(ScreenForGlobalPosTest, PointJustOutsideRightEdge)
{
    QRect geo = primaryGeometry();
    QPoint justOutside(geo.right() + 1, geo.top());

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(justOutside);
    // In a single-screen offscreen setup, this should be nullptr.
    // In multi-screen setups, it might be another screen — both are valid.
    if (screen) {
        EXPECT_NE(screen, QGuiApplication::primaryScreen());
    }
}

// screenForGlobalPos: a point just outside the primary screen's bottom edge
// (in single-screen setups) should return nullptr or a different screen.
TEST_F(ScreenForGlobalPosTest, PointJustOutsideBottomEdge)
{
    QRect geo = primaryGeometry();
    QPoint justOutside(geo.left(), geo.bottom() + 1);

    auto *screen = call_private_fun::MouseEventListenerscreenForGlobalPos(justOutside);
    if (screen) {
        EXPECT_NE(screen, QGuiApplication::primaryScreen());
    }
}

// screenForGlobalPos: consistent results — calling twice with the same point
// should return the same screen.
TEST_F(ScreenForGlobalPosTest, SamePointReturnsConsistentScreen)
{
    QRect geo = primaryGeometry();
    QPoint center(geo.center());

    auto *screen1 = call_private_fun::MouseEventListenerscreenForGlobalPos(center);
    auto *screen2 = call_private_fun::MouseEventListenerscreenForGlobalPos(center);

    EXPECT_EQ(screen1, screen2);
}
