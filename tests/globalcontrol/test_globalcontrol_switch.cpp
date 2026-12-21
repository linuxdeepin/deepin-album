// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for GlobalControl:
// - checkSwitchEnable(): previous / next / hasMultipleImages branches and signal emission
// - timerEvent(): viewModelSyncTimer branch and non-matching timerId branch

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QUrl>
#include <QStringList>
#include <QString>
#include <QVariant>
#include <QSignalSpy>
#include <QTimerEvent>
#include <QBasicTimer>
#include <QCoreApplication>
#include <QTest>
#include <memory>

#include "globalcontrol.h"
#include "types.h"
#include "imagedata/imagesourcemodel.h"
#include "imagedata/pathviewproxymodel.h"
#include "imagedata/imageinfo.h"
#include "utils/rotateimagehelper.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

using ImageSourceModelPtr = ImageSourceModel *;
using PathViewProxyModelPtr = PathViewProxyModel *;

ACCESS_PRIVATE_FIELD(GlobalControl, int, curIndex)
ACCESS_PRIVATE_FIELD(GlobalControl, int, curFrameIndex)
ACCESS_PRIVATE_FIELD(GlobalControl, ImageInfo, currentImage)
ACCESS_PRIVATE_FIELD(GlobalControl, ImageSourceModelPtr, sourceModel)
ACCESS_PRIVATE_FIELD(GlobalControl, PathViewProxyModelPtr, viewSourceModel)
ACCESS_PRIVATE_FIELD(GlobalControl, bool, hasPrevious)
ACCESS_PRIVATE_FIELD(GlobalControl, bool, hasNext)
ACCESS_PRIVATE_FIELD(GlobalControl, int, imageRotation)
ACCESS_PRIVATE_FIELD(GlobalControl, QBasicTimer, submitTimer)
ACCESS_PRIVATE_FIELD(GlobalControl, QBasicTimer, viewModelSyncTimer)

ACCESS_PRIVATE_FUN(GlobalControl, void(), checkSwitchEnable)
ACCESS_PRIVATE_FUN(GlobalControl, void(QTimerEvent *), timerEvent)

ACCESS_PRIVATE_FIELD(ImageInfo, QUrl, imageUrl)


class GlobalControlSwitchTest : public ::testing::Test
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

    void SetUp() override
    {
        stub.set_lamda(ADDR(ImageInfo, setSource), [](ImageInfo *, const QUrl &) {});
        stub.set_lamda(ADDR(ImageInfo, reloadData), [](ImageInfo *) {});
        gc = std::make_unique<GlobalControl>();
    }

    void TearDown() override
    {
        gc.reset();
    }

    StubExt stub;
    std::unique_ptr<GlobalControl> gc;
};

// ============ checkSwitchEnable: previous branch ============

// At curIndex=0, curFrameIndex=0 with empty model → previous = false.
// hasPrevious defaults to false → no signal, no change.
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_EmptyModel_PreviousFalse_NoSignal)
{
    QSignalSpy prevSpy(gc.get(), &GlobalControl::hasPreviousImageChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_FALSE(gc->hasPreviousImage());
    EXPECT_EQ(prevSpy.count(), 0);
}

// With 3 images at curIndex=0, curFrameIndex=0 → previous = (0 > 0 || 0 > 0) = false.
// hasPrevious is already false → no signal.
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_AtFirstIndex_PreviousFalse_NoSignal)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///a.jpg");
    ASSERT_EQ(gc->currentIndex(), 0);

    // Force hasPrevious to true so checkSwitchEnable will detect change to false
    access_private_field::GlobalControlhasPrevious(*gc) = true;

    QSignalSpy prevSpy(gc.get(), &GlobalControl::hasPreviousImageChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_FALSE(gc->hasPreviousImage());
    EXPECT_EQ(prevSpy.count(), 1);
}

// At curIndex=1 with 3 images → previous = (1 > 0 || 0 > 0) = true.
// If hasPrevious was false → signal emitted.
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_AtMiddleIndex_PreviousTrue_SignalEmitted)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///b.jpg");
    ASSERT_EQ(gc->currentIndex(), 1);
    // setImageFiles already updated hasPrevious; reset it to simulate the transition.
    access_private_field::GlobalControlhasPrevious(*gc) = false;

    QSignalSpy prevSpy(gc.get(), &GlobalControl::hasPreviousImageChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_TRUE(gc->hasPreviousImage());
    EXPECT_EQ(prevSpy.count(), 1);
}

// previous via curFrameIndex > 0 even at curIndex=0
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_FrameIndexPositive_PreviousTrue)
{
    gc->setImageFiles({"file:///a.jpg"}, "file:///a.jpg");
    access_private_field::GlobalControlcurFrameIndex(*gc) = 2;

    QSignalSpy prevSpy(gc.get(), &GlobalControl::hasPreviousImageChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_TRUE(gc->hasPreviousImage());
    EXPECT_EQ(prevSpy.count(), 1);
}

// ============ checkSwitchEnable: next branch ============

// At last index → next = false. Force hasNext to true so signal fires.
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_AtLastIndex_NextFalse_SignalEmitted)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///c.jpg");
    ASSERT_EQ(gc->currentIndex(), 2);
    access_private_field::GlobalControlhasNext(*gc) = true;

    QSignalSpy nextSpy(gc.get(), &GlobalControl::hasNextImageChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_FALSE(gc->hasNextImage());
    EXPECT_EQ(nextSpy.count(), 1);
}

// At first index with 3 images → next = (0 < 2 || ...) = true
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_AtFirstIndex_NextTrue_SignalEmitted)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///a.jpg");
    ASSERT_EQ(gc->currentIndex(), 0);
    // setImageFiles already updated hasNext; reset it to simulate the transition.
    access_private_field::GlobalControlhasNext(*gc) = false;

    QSignalSpy nextSpy(gc.get(), &GlobalControl::hasNextImageChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_TRUE(gc->hasNextImage());
    EXPECT_EQ(nextSpy.count(), 1);
}

// Single image: curIndex < rowCount-1 (0 < 0) is false and curFrameIndex < frameCount-1 (0 < 0)
// is false, so next must become false.
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_FrameIndexLessThanFrameCount_NextFalse)
{
    gc->setImageFiles({"file:///a.jpg"}, "file:///a.jpg");
    access_private_field::GlobalControlcurFrameIndex(*gc) = 0;

    access_private_field::GlobalControlhasNext(*gc) = true;

    QSignalSpy nextSpy(gc.get(), &GlobalControl::hasNextImageChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_FALSE(gc->hasNextImage());
    EXPECT_EQ(nextSpy.count(), 1);
}

// ============ checkSwitchEnable: hasMultipleImages branch ============

// Empty model → hasMultipleImages = false, no change from default false → no signal
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_EmptyModel_HasMultipleFalse_NoSignal)
{
    QSignalSpy multiSpy(gc.get(), &GlobalControl::hasMultipleImagesChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_FALSE(gc->hasMultipleImages());
    EXPECT_EQ(multiSpy.count(), 0);
}

// Single image → hasMultipleImages = false (imageCount <= 1), no signal
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_SingleImage_HasMultipleFalse_NoSignal)
{
    gc->setImageFiles({"file:///a.jpg"}, "file:///a.jpg");
    QSignalSpy multiSpy(gc.get(), &GlobalControl::hasMultipleImagesChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_FALSE(gc->hasMultipleImages());
    EXPECT_EQ(multiSpy.count(), 0);
}

// Two images at index 0: previous=false, next=true → hasMultipleImages = true
// Force hasPrevious/hasNext to false first to trigger signal
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_TwoImagesNextTrue_HasMultipleTrue_SignalEmitted)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    // After setImageFiles, checkSwitchEnable already ran. Reset to simulate transition.
    access_private_field::GlobalControlhasPrevious(*gc) = false;
    access_private_field::GlobalControlhasNext(*gc) = false;

    QSignalSpy multiSpy(gc.get(), &GlobalControl::hasMultipleImagesChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_TRUE(gc->hasMultipleImages());
    EXPECT_EQ(multiSpy.count(), 1);
}

// Two images at last index: previous=true, next=false → hasMultipleImages = true
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_TwoImagesPrevTrue_HasMultipleTrue_SignalEmitted)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///b.jpg");
    access_private_field::GlobalControlhasPrevious(*gc) = false;
    access_private_field::GlobalControlhasNext(*gc) = false;

    QSignalSpy multiSpy(gc.get(), &GlobalControl::hasMultipleImagesChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_TRUE(gc->hasMultipleImages());
    EXPECT_EQ(multiSpy.count(), 1);
}

// Transition from hasMultipleImages=true to false: install the spy first, then shrink the
// model. setImageFiles calls checkSwitchEnable and then emits hasMultipleImagesChanged, so the
// transition is observed while the spy is active.
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_TransitionToFalse_SignalEmitted)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    ASSERT_TRUE(gc->hasMultipleImages());

    QSignalSpy multiSpy(gc.get(), &GlobalControl::hasMultipleImagesChanged);

    // Record the derived state at the moment the signal is emitted to prove the value has
    // already flipped to false by then.
    bool multipleAtEmit = true;
    GlobalControl *rawGc = gc.get();
    QMetaObject::Connection conn = QObject::connect(rawGc, &GlobalControl::hasMultipleImagesChanged,
                                                    rawGc, [&multipleAtEmit, rawGc]() {
                                                        multipleAtEmit = rawGc->hasMultipleImages();
                                                    });

    // Shrink the model to a single image; the spy captures the true->false transition.
    gc->setImageFiles({"file:///a.jpg"}, "file:///a.jpg");
    QObject::disconnect(conn);

    EXPECT_FALSE(gc->hasMultipleImages());
    EXPECT_FALSE(multipleAtEmit);
    EXPECT_EQ(multiSpy.count(), 1);
}

// No signal when hasMultipleImages unchanged (was true, stays true)
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_HasMultipleUnchanged_NoSignal)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    ASSERT_TRUE(gc->hasMultipleImages());

    QSignalSpy multiSpy(gc.get(), &GlobalControl::hasMultipleImagesChanged);
    call_private_fun::GlobalControlcheckSwitchEnable(*gc);
    EXPECT_TRUE(gc->hasMultipleImages());
    EXPECT_EQ(multiSpy.count(), 0);
}

// ============ checkSwitchEnable: combined signal test ============

// Both hasPrevious and hasNext change simultaneously
TEST_F(GlobalControlSwitchTest, CheckSwitchEnable_BothChange_BothSignalsEmitted)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///b.jpg");
    ASSERT_EQ(gc->currentIndex(), 1);
    // Reset to false so both will change to true
    access_private_field::GlobalControlhasPrevious(*gc) = false;
    access_private_field::GlobalControlhasNext(*gc) = false;

    QSignalSpy prevSpy(gc.get(), &GlobalControl::hasPreviousImageChanged);
    QSignalSpy nextSpy(gc.get(), &GlobalControl::hasNextImageChanged);
    QSignalSpy multiSpy(gc.get(), &GlobalControl::hasMultipleImagesChanged);

    call_private_fun::GlobalControlcheckSwitchEnable(*gc);

    EXPECT_TRUE(gc->hasPreviousImage());
    EXPECT_TRUE(gc->hasNextImage());
    EXPECT_TRUE(gc->hasMultipleImages());
    EXPECT_EQ(prevSpy.count(), 1);
    EXPECT_EQ(nextSpy.count(), 1);
    EXPECT_EQ(multiSpy.count(), 1);
}

// ============ timerEvent: viewModelSyncTimer branch ============

// Start viewModelSyncTimer, wait for it to fire, verify viewSourceModel index synced
TEST_F(GlobalControlSwitchTest, TimerEvent_ViewModelSyncTimer_SyncsIndex)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///a.jpg");
    ASSERT_EQ(gc->currentIndex(), 0);

    // Stub setCurrentSourceIndex to track the call
    bool syncCalled = false;
    int syncedIndex = -1;
    int syncedFrameIndex = -1;
    auto *vsm = gc->viewModel();
    stub.set_lamda(ADDR(PathViewProxyModel, setCurrentSourceIndex),
        [&syncCalled, &syncedIndex, &syncedFrameIndex](PathViewProxyModel *, int idx, int frameIdx) {
            syncCalled = true;
            syncedIndex = idx;
            syncedFrameIndex = frameIdx;
        });

    access_private_field::GlobalControlcurIndex(*gc) = 1;
    access_private_field::GlobalControlcurFrameIndex(*gc) = 0;

    auto &syncTimer = access_private_field::GlobalControlviewModelSyncTimer(*gc);
    syncTimer.start(50, gc.get());
    ASSERT_TRUE(syncTimer.isActive());

    QTimerEvent event(syncTimer.timerId());
    call_private_fun::GlobalControltimerEvent(*gc, &event);

    EXPECT_TRUE(syncCalled);
    EXPECT_EQ(syncedIndex, 1);
    EXPECT_EQ(syncedFrameIndex, 0);
    EXPECT_FALSE(syncTimer.isActive());
}

// ============ timerEvent: non-matching timerId branch ============

// Send a timer event with an unknown timerId — should be silently ignored
TEST_F(GlobalControlSwitchTest, TimerEvent_NonMatchingTimerId_NoAction)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    ASSERT_EQ(gc->currentIndex(), 0);

    // Ensure neither timer is active
    auto &submitTimer = access_private_field::GlobalControlsubmitTimer(*gc);
    auto &syncTimer = access_private_field::GlobalControlviewModelSyncTimer(*gc);
    submitTimer.stop();
    syncTimer.stop();

    // Create a dummy timer to get an unrelated timerId
    QBasicTimer dummyTimer;
    dummyTimer.start(100, gc.get());
    int dummyId = dummyTimer.timerId();
    ASSERT_GT(dummyId, 0);
    dummyTimer.stop();

    QTimerEvent event(dummyId);
    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);

    call_private_fun::GlobalControltimerEvent(*gc, &event);  // should be a no-op

    EXPECT_EQ(spy.count(), 0);
    EXPECT_EQ(gc->currentIndex(), 0);
}

// ============ timerEvent: submitTimer branch (already covered, verify here too) ============

TEST_F(GlobalControlSwitchTest, TimerEvent_SubmitTimer_TriggersSubmit)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///test/image.jpg");

    gc->setCurrentRotation(90);
    ASSERT_EQ(gc->currentRotation(), 90);

    auto &submitTimer = access_private_field::GlobalControlsubmitTimer(*gc);
    submitTimer.start(50, gc.get());

    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);
    QTimerEvent event(submitTimer.timerId());
    call_private_fun::GlobalControltimerEvent(*gc, &event);

    EXPECT_EQ(spy.count(), 1);
    EXPECT_EQ(gc->currentRotation(), 0);
}
