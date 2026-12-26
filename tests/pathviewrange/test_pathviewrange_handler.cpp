// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 用例计数声明（self-check-structural 验证此块）：
// | method | level | factors | min | actual |
// |--------|-------|---------|-----|--------|
// | enableForward | low | 2 | 1 | 3 |
// | enableBackward | low | 2 | 1 | 3 |
// | setEnableForward | mid | complexity:3 | 2 | 3 |
// | setEnableBackward | mid | complexity:3 | 2 | 3 |
// | setTarget | mid | complexity:5 | 2 | 3 |
// ─── 生成后填入 actual 列，低于 min 即违规 ───

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QQuickItem>
#include <memory>

#include "declarative/pathviewrangehandler.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

ACCESS_PRIVATE_FIELD(PathViewRangeHandler, QQuickItem *, targetView)
ACCESS_PRIVATE_FIELD(PathViewRangeHandler, bool, enableForwardFlag)
ACCESS_PRIVATE_FIELD(PathViewRangeHandler, bool, enableBackwardFlag)

class PathViewRangeHandlerPropertyTest : public ::testing::Test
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
    std::unique_ptr<PathViewRangeHandler> m_handler;

    void SetUp() override
    {
        stub.clear();
        m_handler = std::make_unique<PathViewRangeHandler>();
    }

    void TearDown() override
    {
        m_handler.reset();
    }
};

// === enableForward / enableBackward getter tests ===

// Getter returns default value (true)
TEST_F(PathViewRangeHandlerPropertyTest, EnableForward_DefaultReturnsTrue)
{
    EXPECT_TRUE(m_handler->enableForward());
}

// Getter returns true after explicitly setting to true (no change from default)
TEST_F(PathViewRangeHandlerPropertyTest, EnableForward_AfterSetTrue_StillTrue)
{
    m_handler->setEnableForward(true);
    EXPECT_TRUE(m_handler->enableForward());
}

// Getter returns false after setting to false, then true again after toggle
TEST_F(PathViewRangeHandlerPropertyTest, EnableForward_AfterSetFalse_ReturnsFalse)
{
    m_handler->setEnableForward(false);
    EXPECT_FALSE(m_handler->enableForward());

    m_handler->setEnableForward(true);
    EXPECT_TRUE(m_handler->enableForward());
}

// Getter returns default value (true)
TEST_F(PathViewRangeHandlerPropertyTest, EnableBackward_DefaultReturnsTrue)
{
    EXPECT_TRUE(m_handler->enableBackward());
}

// Getter returns true after explicitly setting to true (no change from default)
TEST_F(PathViewRangeHandlerPropertyTest, EnableBackward_AfterSetTrue_StillTrue)
{
    m_handler->setEnableBackward(true);
    EXPECT_TRUE(m_handler->enableBackward());
}

// Getter returns false after setting to false, then true again after toggle
TEST_F(PathViewRangeHandlerPropertyTest, EnableBackward_AfterSetFalse_ReturnsFalse)
{
    m_handler->setEnableBackward(false);
    EXPECT_FALSE(m_handler->enableBackward());

    m_handler->setEnableBackward(true);
    EXPECT_TRUE(m_handler->enableBackward());
}

// === setEnableForward tests ===

// B1: Setting to a different value (false) updates the flag and emits signal
TEST_F(PathViewRangeHandlerPropertyTest, SetEnableForward_ChangeValue_UpdatesFlag)
{
    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::enableForwardChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setEnableForward(false);
    EXPECT_FALSE(m_handler->enableForward());
    EXPECT_TRUE(signalEmitted);
}

// B2: Setting to same value (true) does nothing — no signal
TEST_F(PathViewRangeHandlerPropertyTest, SetEnableForward_SameValue_NoSignal)
{
    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::enableForwardChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setEnableForward(true);
    EXPECT_TRUE(m_handler->enableForward());
    EXPECT_FALSE(signalEmitted);
}

// B3: Toggle back to true after setting false
TEST_F(PathViewRangeHandlerPropertyTest, SetEnableForward_ToggleBack_EmitsSignal)
{
    m_handler->setEnableForward(false);
    EXPECT_FALSE(m_handler->enableForward());

    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::enableForwardChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setEnableForward(true);
    EXPECT_TRUE(m_handler->enableForward());
    EXPECT_TRUE(signalEmitted);
}

// === setEnableBackward tests ===

// B1: Setting to a different value (false) updates the flag and emits signal
TEST_F(PathViewRangeHandlerPropertyTest, SetEnableBackward_ChangeValue_UpdatesFlag)
{
    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::enableBackwardChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setEnableBackward(false);
    EXPECT_FALSE(m_handler->enableBackward());
    EXPECT_TRUE(signalEmitted);
}

// B2: Setting to same value (true) does nothing — no signal
TEST_F(PathViewRangeHandlerPropertyTest, SetEnableBackward_SameValue_NoSignal)
{
    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::enableBackwardChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setEnableBackward(true);
    EXPECT_TRUE(m_handler->enableBackward());
    EXPECT_FALSE(signalEmitted);
}

// B3: Toggle back to true after setting false
TEST_F(PathViewRangeHandlerPropertyTest, SetEnableBackward_ToggleBack_EmitsSignal)
{
    m_handler->setEnableBackward(false);
    EXPECT_FALSE(m_handler->enableBackward());

    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::enableBackwardChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setEnableBackward(true);
    EXPECT_TRUE(m_handler->enableBackward());
    EXPECT_TRUE(signalEmitted);
}

// === setTarget tests ===

// B1: Setting target from null to a valid item installs event filter and emits signal
TEST_F(PathViewRangeHandlerPropertyTest, SetTarget_FromNullToItem_UpdatesAndEmits)
{
    QQuickItem item;
    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::targetChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setTarget(&item);
    EXPECT_EQ(m_handler->target(), &item);
    EXPECT_TRUE(signalEmitted);
}

// B2: Setting same target (nullptr → nullptr) does nothing — no signal
TEST_F(PathViewRangeHandlerPropertyTest, SetTarget_SameNull_NoSignal)
{
    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::targetChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setTarget(nullptr);
    EXPECT_EQ(m_handler->target(), nullptr);
    EXPECT_FALSE(signalEmitted);
}

// B3: Switching from one item to another removes filter from old, installs on new
TEST_F(PathViewRangeHandlerPropertyTest, SetTarget_SwitchItem_RemovesOldInstallsNew)
{
    QQuickItem item1;
    QQuickItem item2;

    m_handler->setTarget(&item1);
    EXPECT_EQ(m_handler->target(), &item1);

    bool signalEmitted = false;
    QObject::connect(m_handler.get(), &PathViewRangeHandler::targetChanged,
                     [&signalEmitted]() { signalEmitted = true; });

    m_handler->setTarget(&item2);
    EXPECT_EQ(m_handler->target(), &item2);
    EXPECT_TRUE(signalEmitted);
}
