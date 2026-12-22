// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for MouseEventListener::handleUngrab() branches:
//   1. !m_enableMouse → early return, no signals emitted
//   2. m_pressed == false → no signals, timer not stopped
//   3. m_pressed == true → stop timer, set m_pressed=false, emit pressedChanged + canceled
//   4. childMouseEventFilter with QEvent::UngrabMouse → calls handleUngrab
//
// handleUngrab() is a private slot, invoked via QMetaObject::invokeMethod.
// childMouseEventFilter() is protected, exposed via a testable subclass.

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QEvent>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTimer>
#include <QMetaObject>
#include <QQuickWindow>
#include <QQuickItem>
#include <memory>

#include "thumbnailview/mouseeventlistener.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

ACCESS_PRIVATE_FIELD(MouseEventListener, bool, m_enableMouse)
ACCESS_PRIVATE_FIELD(MouseEventListener, bool, m_pressed)
ACCESS_PRIVATE_FIELD(MouseEventListener, QTimer *, m_pressAndHoldTimer)

class TestableMouseEventListener : public MouseEventListener
{
public:
    using MouseEventListener::MouseEventListener;
    using MouseEventListener::childMouseEventFilter;
};

class MouseEventListenerUngrabTest : public ::testing::Test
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

    void SetUp() override
    {
        stub.clear();
    }

    void TearDown() override
    {
        stub.clear();
    }

    void invokeHandleUngrab(MouseEventListener *obj)
    {
        QMetaObject::invokeMethod(obj, "handleUngrab", Qt::DirectConnection);
    }
};

// ─────────────────────── handleUngrab() — !m_enableMouse early return ───────────────────────

// When m_enableMouse is false, handleUngrab() returns immediately without
// emitting pressedChanged or canceled, even if m_pressed is true.
TEST_F(MouseEventListenerUngrabTest, HandleUngrab_DisabledMouse_NoSignals)
{
    TestableMouseEventListener listener;
    access_private_field::MouseEventListenerm_enableMouse(listener) = false;
    access_private_field::MouseEventListenerm_pressed(listener) = true;

    QSignalSpy pressedChangedSpy(&listener, &MouseEventListener::pressedChanged);
    QSignalSpy canceledSpy(&listener, &MouseEventListener::canceled);

    invokeHandleUngrab(&listener);

    EXPECT_EQ(pressedChangedSpy.count(), 0);
    EXPECT_EQ(canceledSpy.count(), 0);
    // m_pressed should remain true since early return doesn't modify it
    EXPECT_TRUE(listener.isPressed());
}

// ─────────────────────── handleUngrab() — m_pressed false, no signals ───────────────────────

// When m_enableMouse is true but m_pressed is false, handleUngrab() does not
// emit any signals (the inner if-block is skipped).
TEST_F(MouseEventListenerUngrabTest, HandleUngrab_NotPressed_NoSignals)
{
    TestableMouseEventListener listener;
    access_private_field::MouseEventListenerm_enableMouse(listener) = true;
    access_private_field::MouseEventListenerm_pressed(listener) = false;

    QSignalSpy pressedChangedSpy(&listener, &MouseEventListener::pressedChanged);
    QSignalSpy canceledSpy(&listener, &MouseEventListener::canceled);

    invokeHandleUngrab(&listener);

    EXPECT_EQ(pressedChangedSpy.count(), 0);
    EXPECT_EQ(canceledSpy.count(), 0);
    EXPECT_FALSE(listener.isPressed());
}

// ─────────────────────── handleUngrab() — m_pressed true, stops timer and emits ───────────────────────

// When m_pressed is true, handleUngrab() stops the pressAndHoldTimer,
// sets m_pressed to false, and emits pressedChanged + canceled.
TEST_F(MouseEventListenerUngrabTest, HandleUngrab_Pressed_StopsTimerAndEmitsSignals)
{
    TestableMouseEventListener listener;
    access_private_field::MouseEventListenerm_enableMouse(listener) = true;
    access_private_field::MouseEventListenerm_pressed(listener) = true;

    // Start the timer so we can verify it gets stopped
    auto *timer = access_private_field::MouseEventListenerm_pressAndHoldTimer(listener);
    ASSERT_NE(timer, nullptr);
    timer->start(10000);
    ASSERT_TRUE(timer->isActive());

    QSignalSpy pressedChangedSpy(&listener, &MouseEventListener::pressedChanged);
    QSignalSpy canceledSpy(&listener, &MouseEventListener::canceled);

    invokeHandleUngrab(&listener);

    EXPECT_FALSE(timer->isActive());
    EXPECT_FALSE(listener.isPressed());
    EXPECT_EQ(pressedChangedSpy.count(), 1);
    EXPECT_EQ(canceledSpy.count(), 1);
}

// ─────────────────────── handleUngrab() — pressed true but timer not active ───────────────────────

// When m_pressed is true but the timer was never started, handleUngrab()
// still stops the timer (no-op) and emits both signals.
TEST_F(MouseEventListenerUngrabTest, HandleUngrab_PressedTimerInactive_StillEmitsSignals)
{
    TestableMouseEventListener listener;
    access_private_field::MouseEventListenerm_enableMouse(listener) = true;
    access_private_field::MouseEventListenerm_pressed(listener) = true;

    auto *timer = access_private_field::MouseEventListenerm_pressAndHoldTimer(listener);
    ASSERT_NE(timer, nullptr);
    ASSERT_FALSE(timer->isActive());

    QSignalSpy pressedChangedSpy(&listener, &MouseEventListener::pressedChanged);
    QSignalSpy canceledSpy(&listener, &MouseEventListener::canceled);

    invokeHandleUngrab(&listener);

    EXPECT_FALSE(timer->isActive());
    EXPECT_FALSE(listener.isPressed());
    EXPECT_EQ(pressedChangedSpy.count(), 1);
    EXPECT_EQ(canceledSpy.count(), 1);
}

// ─────────────────────── childMouseEventFilter — QEvent::UngrabMouse ───────────────────────

// childMouseEventFilter with QEvent::UngrabMouse event calls handleUngrab().
// When m_pressed is true, this should emit pressedChanged and canceled.
TEST_F(MouseEventListenerUngrabTest, ChildMouseEventFilter_UngrabMouse_CallsHandleUngrab)
{
    TestableMouseEventListener listener;
    access_private_field::MouseEventListenerm_enableMouse(listener) = true;
    access_private_field::MouseEventListenerm_pressed(listener) = true;

    // Start the timer to verify it gets stopped via the filter path
    auto *timer = access_private_field::MouseEventListenerm_pressAndHoldTimer(listener);
    timer->start(10000);
    ASSERT_TRUE(timer->isActive());

    QSignalSpy pressedChangedSpy(&listener, &MouseEventListener::pressedChanged);
    QSignalSpy canceledSpy(&listener, &MouseEventListener::canceled);

    // Create a dummy child item (not a MouseEventListener) to pass as the item arg
    QQuickItem dummyChild;
    QEvent ungrabEvent(QEvent::UngrabMouse);
    listener.childMouseEventFilter(&dummyChild, &ungrabEvent);

    EXPECT_FALSE(timer->isActive());
    EXPECT_FALSE(listener.isPressed());
    EXPECT_EQ(pressedChangedSpy.count(), 1);
    EXPECT_EQ(canceledSpy.count(), 1);
}

// childMouseEventFilter with QEvent::UngrabMouse when not pressed → no signals.
TEST_F(MouseEventListenerUngrabTest, ChildMouseEventFilter_UngrabMouse_NotPressed_NoSignals)
{
    TestableMouseEventListener listener;
    access_private_field::MouseEventListenerm_enableMouse(listener) = true;
    access_private_field::MouseEventListenerm_pressed(listener) = false;

    QSignalSpy pressedChangedSpy(&listener, &MouseEventListener::pressedChanged);
    QSignalSpy canceledSpy(&listener, &MouseEventListener::canceled);

    QQuickItem dummyChild;
    QEvent ungrabEvent(QEvent::UngrabMouse);
    listener.childMouseEventFilter(&dummyChild, &ungrabEvent);

    EXPECT_EQ(pressedChangedSpy.count(), 0);
    EXPECT_EQ(canceledSpy.count(), 0);
    EXPECT_FALSE(listener.isPressed());
}

// childMouseEventFilter with QEvent::UngrabMouse when m_enableMouse is false → no signals.
TEST_F(MouseEventListenerUngrabTest, ChildMouseEventFilter_UngrabMouse_DisabledMouse_NoSignals)
{
    TestableMouseEventListener listener;
    access_private_field::MouseEventListenerm_enableMouse(listener) = false;
    access_private_field::MouseEventListenerm_pressed(listener) = true;

    QSignalSpy pressedChangedSpy(&listener, &MouseEventListener::pressedChanged);
    QSignalSpy canceledSpy(&listener, &MouseEventListener::canceled);

    QQuickItem dummyChild;
    QEvent ungrabEvent(QEvent::UngrabMouse);
    listener.childMouseEventFilter(&dummyChild, &ungrabEvent);

    EXPECT_EQ(pressedChangedSpy.count(), 0);
    EXPECT_EQ(canceledSpy.count(), 0);
    EXPECT_TRUE(listener.isPressed());
}
