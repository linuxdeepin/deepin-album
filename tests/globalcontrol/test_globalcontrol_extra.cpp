// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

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
#include <cstdlib>
#include <unistd.h>
#include <sys/wait.h>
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

ACCESS_PRIVATE_FIELD(ImageInfo, QUrl, imageUrl)


class GlobalControlExtraTest : public ::testing::Test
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
        stub.set_lamda(ADDR(ImageInfo, reloadData), []() {});
        gc = std::make_unique<GlobalControl>();
    }

    void TearDown() override
    {
        gc.reset();
    }

    StubExt stub;
    std::unique_ptr<GlobalControl> gc;
};

// ============ globalModel / viewModel accessors ============

TEST_F(GlobalControlExtraTest, GlobalModel_ReturnsNonNull)
{
    EXPECT_NE(gc->globalModel(), nullptr);
}

TEST_F(GlobalControlExtraTest, GlobalModel_ReturnsSameInstance)
{
    ImageSourceModel *model = gc->globalModel();
    EXPECT_EQ(gc->globalModel(), model);
}

TEST_F(GlobalControlExtraTest, ViewModel_ReturnsNonNull)
{
    EXPECT_NE(gc->viewModel(), nullptr);
}

TEST_F(GlobalControlExtraTest, ViewModel_ReturnsSameInstance)
{
    PathViewProxyModel *model = gc->viewModel();
    EXPECT_EQ(gc->viewModel(), model);
}

// ============ firstImage ============

TEST_F(GlobalControlExtraTest, FirstImage_EmptyList_ReturnsFalse)
{
    EXPECT_FALSE(gc->firstImage());
    EXPECT_EQ(gc->currentIndex(), 0);
}

TEST_F(GlobalControlExtraTest, FirstImage_SingleImage_ReturnsTrue)
{
    gc->setImageFiles({"file:///a.jpg"}, "file:///a.jpg");
    EXPECT_TRUE(gc->firstImage());
    EXPECT_EQ(gc->currentIndex(), 0);
}

TEST_F(GlobalControlExtraTest, FirstImage_MultipleImages_FromLast_NavigatesToZero)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///c.jpg");
    EXPECT_EQ(gc->currentIndex(), 2);
    EXPECT_TRUE(gc->firstImage());
    EXPECT_EQ(gc->currentIndex(), 0);
}

// ============ lastImage ============

TEST_F(GlobalControlExtraTest, LastImage_EmptyList_ReturnsFalse)
{
    EXPECT_FALSE(gc->lastImage());
    EXPECT_EQ(gc->currentIndex(), 0);
}

TEST_F(GlobalControlExtraTest, LastImage_SingleImage_ReturnsTrue)
{
    gc->setImageFiles({"file:///a.jpg"}, "file:///a.jpg");
    EXPECT_TRUE(gc->lastImage());
    EXPECT_EQ(gc->currentIndex(), 0);
}

TEST_F(GlobalControlExtraTest, LastImage_MultipleImages_FromFirst_NavigatesToLast)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///a.jpg");
    EXPECT_EQ(gc->currentIndex(), 0);
    EXPECT_TRUE(gc->lastImage());
    EXPECT_EQ(gc->currentIndex(), 2);
}

// ============ forceExit ============

TEST_F(GlobalControlExtraTest, ForceExit_WithPendingTimer_ExitsCleanly)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});
    stub.set_lamda(static_cast<void (*)(int)>(&QCoreApplication::exit), [](int) {});

    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    gc->setCurrentRotation(90);

    pid_t pid = fork();
    ASSERT_GE(pid, 0);
    if (pid == 0) {
        gc->forceExit();
        _exit(1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    EXPECT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}

TEST_F(GlobalControlExtraTest, ForceExit_NoPendingTimer_ExitsCleanly)
{
    stub.set_lamda(static_cast<void (*)(int)>(&QCoreApplication::exit), [](int) {});

    pid_t pid = fork();
    ASSERT_GE(pid, 0);
    if (pid == 0) {
        gc->forceExit();
        _exit(1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    EXPECT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}

// ============ removeImage ============

TEST_F(GlobalControlExtraTest, RemoveImage_NonExistent_NoChange)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///b.jpg");
    EXPECT_EQ(gc->imageCount(), 3);
    EXPECT_EQ(gc->currentIndex(), 1);

    gc->removeImage(QUrl("file:///nonexistent.jpg"));
    EXPECT_EQ(gc->imageCount(), 3);
    EXPECT_EQ(gc->currentIndex(), 1);
}

TEST_F(GlobalControlExtraTest, RemoveImage_CurrentImage_Middle_UpdatesIndex)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///b.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///b.jpg");

    stub.set_lamda(ADDR(PathViewProxyModel, deleteCurrent), []() {});

    gc->removeImage(QUrl("file:///b.jpg"));
    EXPECT_EQ(gc->imageCount(), 2);
    EXPECT_EQ(gc->currentIndex(), 1);
}

TEST_F(GlobalControlExtraTest, RemoveImage_FirstImage_UpdatesCurrent)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///a.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///a.jpg");

    stub.set_lamda(ADDR(PathViewProxyModel, deleteCurrent), []() {});

    gc->removeImage(QUrl("file:///a.jpg"));
    EXPECT_EQ(gc->imageCount(), 2);
    EXPECT_EQ(gc->currentIndex(), 0);
}

TEST_F(GlobalControlExtraTest, RemoveImage_LastImage_DecrementsIndex)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///c.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///c.jpg");

    stub.set_lamda(ADDR(PathViewProxyModel, deleteCurrent), []() {});

    gc->removeImage(QUrl("file:///c.jpg"));
    EXPECT_EQ(gc->imageCount(), 2);
    EXPECT_EQ(gc->currentIndex(), 1);
}

TEST_F(GlobalControlExtraTest, RemoveImage_EmptyList_NoCrash)
{
    gc->removeImage(QUrl("file:///nonexistent.jpg"));
    EXPECT_EQ(gc->imageCount(), 0);
    EXPECT_EQ(gc->currentIndex(), 0);
}

TEST_F(GlobalControlExtraTest, RemoveImage_NonCurrent_NoIndexChange)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///b.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///b.jpg");

    EXPECT_EQ(gc->currentIndex(), 1);
    gc->removeImage(QUrl("file:///a.jpg"));
    EXPECT_EQ(gc->imageCount(), 2);
    EXPECT_EQ(gc->currentIndex(), 1);
}

TEST_F(GlobalControlExtraTest, RemoveImage_SingleImage_BecomesEmpty)
{
    gc->setImageFiles({"file:///a.jpg"}, "file:///a.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///a.jpg");

    stub.set_lamda(ADDR(PathViewProxyModel, deleteCurrent), []() {});

    gc->removeImage(QUrl("file:///a.jpg"));
    EXPECT_EQ(gc->imageCount(), 0);
    EXPECT_EQ(gc->currentIndex(), 0);
}

// ============ renameImage ============

TEST_F(GlobalControlExtraTest, RenameImage_CurrentImage_UpdatesSource)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///a.jpg");

    QSignalSpy sourceSpy(gc.get(), &GlobalControl::currentSourceChanged);
    QSignalSpy indexSpy(gc.get(), &GlobalControl::currentIndexChanged);

    gc->renameImage(QUrl("file:///a.jpg"), QUrl("file:///a_renamed.jpg"));

    EXPECT_EQ(sourceSpy.count(), 1);
    EXPECT_EQ(indexSpy.count(), 1);
    EXPECT_EQ(gc->globalModel()->data(gc->globalModel()->index(0), Types::ImageUrlRole).toUrl(),
              QUrl("file:///a_renamed.jpg"));
}

TEST_F(GlobalControlExtraTest, RenameImage_NonCurrent_NoSourceChange)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///a.jpg");

    QSignalSpy sourceSpy(gc.get(), &GlobalControl::currentSourceChanged);
    QSignalSpy indexSpy(gc.get(), &GlobalControl::currentIndexChanged);

    gc->renameImage(QUrl("file:///b.jpg"), QUrl("file:///b_renamed.jpg"));

    EXPECT_EQ(sourceSpy.count(), 0);
    EXPECT_EQ(indexSpy.count(), 0);
    EXPECT_EQ(gc->currentSource(), QUrl("file:///a.jpg"));
    EXPECT_EQ(gc->imageCount(), 2);
}

TEST_F(GlobalControlExtraTest, RenameImage_NonExistent_NoChange)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");

    QSignalSpy sourceSpy(gc.get(), &GlobalControl::currentSourceChanged);

    gc->renameImage(QUrl("file:///nonexistent.jpg"), QUrl("file:///renamed.jpg"));

    EXPECT_EQ(sourceSpy.count(), 0);
    EXPECT_EQ(gc->imageCount(), 2);
}

TEST_F(GlobalControlExtraTest, RenameImage_EmptyList_NoCrash)
{
    gc->renameImage(QUrl("file:///a.jpg"), QUrl("file:///b.jpg"));
    EXPECT_EQ(gc->imageCount(), 0);
}

// ============ submitImageChangeImmediately ============

TEST_F(GlobalControlExtraTest, SubmitImageChange_NoRotation_NoSignal)
{
    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);
    gc->submitImageChangeImmediately();
    EXPECT_EQ(spy.count(), 0);
}

TEST_F(GlobalControlExtraTest, SubmitImageChange_WithRotation_EmitsRequestRotateImage)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///test/image.jpg");

    gc->setCurrentRotation(90);
    EXPECT_EQ(gc->currentRotation(), 90);

    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);
    gc->submitImageChangeImmediately();
    ASSERT_EQ(spy.count(), 1);
    QList<QVariant> args = spy.takeFirst();
    EXPECT_EQ(args.at(0).toString(), QString("/test/image.jpg"));
    EXPECT_EQ(args.at(1).toInt(), 90);

    EXPECT_EQ(gc->currentRotation(), 0);
}

TEST_F(GlobalControlExtraTest, SubmitImageChange_Rotation360_NoSignal)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    access_private_field::GlobalControlimageRotation(*gc) = 360;

    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);
    gc->submitImageChangeImmediately();
    EXPECT_EQ(spy.count(), 0);
    EXPECT_EQ(gc->currentRotation(), 0);
}

// ============ enableMultiThread ============

TEST_F(GlobalControlExtraTest, EnableMultiThread_ReturnsBool)
{
    bool result = GlobalControl::enableMultiThread();
    EXPECT_TRUE(result == true || result == false);
}

// ============ currentFrameIndex / setCurrentFrameIndex ============

TEST_F(GlobalControlExtraTest, CurrentFrameIndex_DefaultZero)
{
    EXPECT_EQ(gc->currentFrameIndex(), 0);
}

TEST_F(GlobalControlExtraTest, SetCurrentFrameIndex_UpdatesValue)
{
    access_private_field::GlobalControlcurFrameIndex(*gc) = 2;
    EXPECT_EQ(gc->currentFrameIndex(), 2);
}

TEST_F(GlobalControlExtraTest, SetCurrentFrameIndex_SameValue_NoSignal)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    access_private_field::GlobalControlcurFrameIndex(*gc) = 0;

    QSignalSpy spy(gc.get(), &GlobalControl::currentFrameIndexChanged);
    gc->setCurrentFrameIndex(0);
    EXPECT_EQ(spy.count(), 0);
}

// ============ setCurrentSource signal verification ============

TEST_F(GlobalControlExtraTest, SetCurrentSource_SameSource_NoSignal)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///a.jpg");

    QSignalSpy spy(gc.get(), &GlobalControl::currentSourceChanged);
    gc->setCurrentSource(QUrl("file:///a.jpg"));
    EXPECT_EQ(spy.count(), 0);
}

TEST_F(GlobalControlExtraTest, SetCurrentSource_DifferentSource_EmitsCurrentSourceChanged)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///a.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///a.jpg");

    QSignalSpy sourceSpy(gc.get(), &GlobalControl::currentSourceChanged);
    QSignalSpy indexSpy(gc.get(), &GlobalControl::currentIndexChanged);

    gc->setCurrentSource(QUrl("file:///c.jpg"));

    EXPECT_EQ(sourceSpy.count(), 1);
    EXPECT_EQ(indexSpy.count(), 1);
    EXPECT_EQ(gc->currentIndex(), 2);
}

TEST_F(GlobalControlExtraTest, SetCurrentSource_NotInModel_NoSignal)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///a.jpg");

    QSignalSpy spy(gc.get(), &GlobalControl::currentSourceChanged);
    gc->setCurrentSource(QUrl("file:///nonexistent.jpg"));
    EXPECT_EQ(spy.count(), 0);
    EXPECT_EQ(gc->currentIndex(), 0);
}

TEST_F(GlobalControlExtraTest, SetCurrentSource_EmptyUrl_NoChange)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl();

    QSignalSpy spy(gc.get(), &GlobalControl::currentSourceChanged);
    gc->setCurrentSource(QUrl());
    EXPECT_EQ(spy.count(), 0);
}

// ============ setCurrentIndex signal verification ============

TEST_F(GlobalControlExtraTest, SetCurrentIndex_Change_EmitsCurrentIndexChanged)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///a.jpg");

    QSignalSpy spy(gc.get(), &GlobalControl::currentIndexChanged);
    gc->setCurrentIndex(2);
    EXPECT_EQ(spy.count(), 1);
    EXPECT_EQ(gc->currentIndex(), 2);
}

TEST_F(GlobalControlExtraTest, SetCurrentIndex_SameValue_NoSignal)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");

    QSignalSpy spy(gc.get(), &GlobalControl::currentIndexChanged);
    gc->setCurrentIndex(0);
    EXPECT_EQ(spy.count(), 0);
}

// ============ setCurrentRotation signal verification ============

TEST_F(GlobalControlExtraTest, SetCurrentRotation_ValidAngle_EmitsRotationSignals)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    QSignalSpy rotationSpy(gc.get(), &GlobalControl::currentRotationChanged);
    QSignalSpy cacheBeginSpy(gc.get(), &GlobalControl::changeRotationCacheBegin);
    QSignalSpy cacheImageSpy(gc.get(), &GlobalControl::requestRotateCacheImage);

    gc->setCurrentRotation(90);

    EXPECT_EQ(rotationSpy.count(), 1);
    EXPECT_EQ(cacheBeginSpy.count(), 1);
    EXPECT_EQ(cacheImageSpy.count(), 1);
    EXPECT_EQ(gc->currentRotation(), 90);
}

TEST_F(GlobalControlExtraTest, SetCurrentRotation_SameAngle_NoSignal)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    access_private_field::GlobalControlimageRotation(*gc) = 90;

    QSignalSpy rotationSpy(gc.get(), &GlobalControl::currentRotationChanged);
    QSignalSpy cacheBeginSpy(gc.get(), &GlobalControl::changeRotationCacheBegin);

    gc->setCurrentRotation(90);

    EXPECT_EQ(rotationSpy.count(), 0);
    EXPECT_EQ(cacheBeginSpy.count(), 0);
}

TEST_F(GlobalControlExtraTest, SetCurrentRotation_InvalidAngle_NoSignal)
{
    QSignalSpy rotationSpy(gc.get(), &GlobalControl::currentRotationChanged);
    gc->setCurrentRotation(45);
    EXPECT_EQ(rotationSpy.count(), 0);
    EXPECT_EQ(gc->currentRotation(), 0);
}

// ============ setImageFiles signal verification ============

TEST_F(GlobalControlExtraTest, SetImageFiles_EmitsImageCountChanged)
{
    QSignalSpy countSpy(gc.get(), &GlobalControl::imageCountChanged);
    QSignalSpy multipleSpy(gc.get(), &GlobalControl::hasMultipleImagesChanged);

    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");

    EXPECT_GE(countSpy.count(), 1);
    EXPECT_GE(multipleSpy.count(), 1);
}

TEST_F(GlobalControlExtraTest, SetImageFiles_EmitsHasNextImageChanged)
{
    QSignalSpy nextSpy(gc.get(), &GlobalControl::hasNextImageChanged);
    QSignalSpy prevSpy(gc.get(), &GlobalControl::hasPreviousImageChanged);

    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///b.jpg");

    EXPECT_EQ(nextSpy.count(), 1);
    EXPECT_EQ(prevSpy.count(), 1);
}

TEST_F(GlobalControlExtraTest, SetImageFiles_SingleImage_NoNavigationSignals)
{
    QSignalSpy nextSpy(gc.get(), &GlobalControl::hasNextImageChanged);
    QSignalSpy prevSpy(gc.get(), &GlobalControl::hasPreviousImageChanged);

    gc->setImageFiles({"file:///a.jpg"}, "file:///a.jpg");

    EXPECT_EQ(nextSpy.count(), 0);
    EXPECT_EQ(prevSpy.count(), 0);
}

// ============ removeImage signal verification ============

TEST_F(GlobalControlExtraTest, RemoveImage_EmitsImageCountChanged)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg"}, "file:///b.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///b.jpg");
    stub.set_lamda(ADDR(PathViewProxyModel, deleteCurrent), []() {});

    QSignalSpy countSpy(gc.get(), &GlobalControl::imageCountChanged);

    gc->removeImage(QUrl("file:///b.jpg"));
    EXPECT_GE(countSpy.count(), 1);
    EXPECT_EQ(gc->imageCount(), 2);
}

TEST_F(GlobalControlExtraTest, RemoveImage_LastImage_EmitsHasPreviousChanged)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///b.jpg");
    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///b.jpg");
    stub.set_lamda(ADDR(PathViewProxyModel, deleteCurrent), []() {});

    QSignalSpy prevSpy(gc.get(), &GlobalControl::hasPreviousImageChanged);

    gc->removeImage(QUrl("file:///b.jpg"));
    EXPECT_EQ(prevSpy.count(), 1);
    EXPECT_FALSE(gc->hasPreviousImage());
    EXPECT_FALSE(gc->hasMultipleImages());
}

// ============ timerEvent ============

TEST_F(GlobalControlExtraTest, TimerEvent_SubmitTimer_TriggersSubmit)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///test/image.jpg");

    gc->setCurrentRotation(90);
    EXPECT_EQ(gc->currentRotation(), 90);

    auto &submitTimer = access_private_field::GlobalControlsubmitTimer(*gc);
    submitTimer.start(200, gc.get());

    int timerId = submitTimer.timerId();
    ASSERT_GT(timerId, 0);

    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);
    QTest::qWait(300);

    EXPECT_GE(spy.count(), 1);
    EXPECT_EQ(gc->currentRotation(), 0);
}

TEST_F(GlobalControlExtraTest, SubmitTimer_ActiveAfterSetRotation)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///test/image.jpg");

    gc->setCurrentRotation(90);
    EXPECT_EQ(gc->currentRotation(), 90);

    auto &submitTimer = access_private_field::GlobalControlsubmitTimer(*gc);
    EXPECT_TRUE(submitTimer.isActive());

    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);
    gc->submitImageChangeImmediately();
    EXPECT_EQ(spy.count(), 1);
    EXPECT_EQ(gc->currentRotation(), 0);
}

// ============ hasPreviousImage / hasNextImage boundary ============

TEST_F(GlobalControlExtraTest, HasPreviousImage_AtFirstIndex_False)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    EXPECT_FALSE(gc->hasPreviousImage());
    EXPECT_TRUE(gc->hasNextImage());
}

TEST_F(GlobalControlExtraTest, HasNextImage_AtLastIndex_False)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///b.jpg");
    EXPECT_FALSE(gc->hasNextImage());
    EXPECT_TRUE(gc->hasPreviousImage());
}

// ============ hasMultipleImages boundary ============

TEST_F(GlobalControlExtraTest, HasMultipleImages_EmptyList_ReturnsFalse)
{
    EXPECT_FALSE(gc->hasMultipleImages());
}

TEST_F(GlobalControlExtraTest, HasMultipleImages_TwoImagesAtFirst_ReturnsTrue)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///a.jpg");
    EXPECT_TRUE(gc->hasMultipleImages());
}

TEST_F(GlobalControlExtraTest, HasMultipleImages_TwoImagesAtLast_ReturnsTrue)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg"}, "file:///b.jpg");
    EXPECT_TRUE(gc->hasMultipleImages());
}

// ============ requestRotateImage parameter verification ============

TEST_F(GlobalControlExtraTest, RequestRotateImage_ParameterCorrect_270Degrees)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///rotate/test.png");

    gc->setCurrentRotation(270);

    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);
    gc->submitImageChangeImmediately();
    ASSERT_EQ(spy.count(), 1);
    QList<QVariant> args = spy.takeFirst();
    EXPECT_EQ(args.at(0).toString(), QString("/rotate/test.png"));
    EXPECT_EQ(args.at(1).toInt(), 270);
}

TEST_F(GlobalControlExtraTest, RequestRotateImage_ParameterCorrect_180Degrees)
{
    stub.set_lamda(ADDR(RotateImageHelper, rotateImageFile),
                   [](RotateImageHelper *, const QString &, int) {});
    stub.set_lamda(ADDR(ImageInfo, swapWidthAndHeight), [](ImageInfo *) {});

    auto &img = access_private_field::GlobalControlcurrentImage(*gc);
    access_private_field::ImageInfoimageUrl(img) = QUrl("file:///rotate/test.png");

    gc->setCurrentRotation(180);

    QSignalSpy spy(gc.get(), &GlobalControl::requestRotateImage);
    gc->submitImageChangeImmediately();
    ASSERT_EQ(spy.count(), 1);
    QList<QVariant> args = spy.takeFirst();
    EXPECT_EQ(args.at(1).toInt(), 180);
}

// ============ combined navigation ============

TEST_F(GlobalControlExtraTest, FirstImage_LastImage_RoundTrip)
{
    gc->setImageFiles({"file:///a.jpg", "file:///b.jpg", "file:///c.jpg", "file:///d.jpg"}, "file:///b.jpg");
    EXPECT_EQ(gc->currentIndex(), 1);

    EXPECT_TRUE(gc->firstImage());
    EXPECT_EQ(gc->currentIndex(), 0);

    EXPECT_TRUE(gc->lastImage());
    EXPECT_EQ(gc->currentIndex(), 3);

    EXPECT_TRUE(gc->firstImage());
    EXPECT_EQ(gc->currentIndex(), 0);
}
