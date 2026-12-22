// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for LoadImageInfoRunnable branches:
//   loadImage() success/failure + 100x100 scaling assertion
//   notifyFinished() impact on cache
//   run() branches: device unavailable, file not exist, file not readable,
//                   non-multi-page frameIndex!=0, multi-page read failure
//
// LoadImageInfoRunnable and ImageInfoCache are file-local classes inside
// imageinfo.cpp, so they are exercised through ImageInfo's public API.
// ACCESS_PRIVATE_FIELD on ImageInfo lets us inspect internal data after load.

#include <gtest/gtest.h>
#include <QApplication>
#include <QUrl>
#include <QSignalSpy>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QImage>
#include <QEventLoop>
#include <QTimer>
#include <QFileInfo>
#include <QFile>
#include <memory>
#include <unistd.h>

#include "imagedata/imageinfo.h"
#include "types.h"
#include "imagedata/thumbnailcache.h"
#include "globalcontrol.h"
#include "utils/devicehelper.h"
#include "unionimage/unionimage.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

ACCESS_PRIVATE_FIELD(ImageInfo, QUrl, imageUrl)
ACCESS_PRIVATE_FIELD(ImageInfo, QSharedPointer<ImageInfoData>, data)
ACCESS_PRIVATE_FIELD(ImageInfo, ImageInfo::Status, imageStatus)

class LoadImageInfoRunnableTest : public ::testing::Test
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
    std::unique_ptr<ImageInfo> m_info;
    std::unique_ptr<QTemporaryDir> m_tempDir;
    // Path whose permissions were restricted by a test and must be restored in TearDown.
    QString m_restrictedFile;

    void SetUp() override
    {
        stub.clear();
        stub.set_lamda(ADDR(GlobalControl, enableMultiThread), []() -> bool { return false; });
        stub.set_lamda(ADDR(ThumbnailCache, contains), [](ThumbnailCache *, const QString &, int) -> bool { return false; });
        m_info = std::make_unique<ImageInfo>();
        m_tempDir = std::make_unique<QTemporaryDir>();
    }

    void TearDown() override
    {
        if (!m_restrictedFile.isEmpty()) {
            QFile::setPermissions(m_restrictedFile,
                                  QFile::ReadOwner | QFile::WriteOwner);
            m_restrictedFile.clear();
        }
        m_info.reset();
        m_tempDir.reset();
        stub.clear();
    }

    QImage makeTestImage(int w, int h)
    {
        QImage img(w, h, QImage::Format_RGB32);
        img.fill(Qt::blue);
        return img;
    }

    QString createTempImage(int w, int h)
    {
        QString path = m_tempDir->path() + "/test_image.png";
        QImage img = makeTestImage(w, h);
        img.save(path, "PNG");
        return path;
    }

    void processEvents(int ms = 500)
    {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    }
};

// ─────────────────────── loadImage() success + 100x100 scaling ───────────────────────

// Loading a 200x150 image exercises loadImage() success path:
//   loadImage() loads the image, sets sourceSize to original size,
//   and scales image to 100x100 (KeepAspectRatio → 100x75).
//   The original sourceSize is stored in data->size.
//   The scaled thumbnail is stored in ThumbnailCache.
TEST_F(LoadImageInfoRunnableTest, LoadImage_Success_SourceSizeAndThumbnailScaled)
{
    QString path = createTempImage(200, 150);
    ASSERT_TRUE(QFileInfo::exists(path));

    m_info->setSource(QUrl::fromLocalFile(path));
    processEvents();

    ASSERT_EQ(m_info->status(), ImageInfo::Ready);
    // sourceSize should be the original image dimensions
    EXPECT_EQ(m_info->width(), 200);
    EXPECT_EQ(m_info->height(), 150);

    // The thumbnail in ThumbnailCache should be scaled to 100x100 with KeepAspectRatio
    QImage thumb = ThumbnailCache::instance()->get(path, 0);
    ASSERT_FALSE(thumb.isNull());
    // 200x150 scaled with KeepAspectRatio to fit 100x100 → 100x75
    EXPECT_LE(thumb.width(), 100);
    EXPECT_LE(thumb.height(), 100);
    // Aspect ratio preserved: 200:150 == 100:75
    EXPECT_EQ(thumb.width() * 150, thumb.height() * 200);
}

// Loading a square image: 50x50 → scaled to 50x50 (already within 100x100)
TEST_F(LoadImageInfoRunnableTest, LoadImage_SquareImage_NoUpscaling)
{
    QString path = createTempImage(50, 50);
    ASSERT_TRUE(QFileInfo::exists(path));

    m_info->setSource(QUrl::fromLocalFile(path));
    processEvents();

    ASSERT_EQ(m_info->status(), ImageInfo::Ready);
    EXPECT_EQ(m_info->width(), 50);
    EXPECT_EQ(m_info->height(), 50);

    QImage thumb = ThumbnailCache::instance()->get(path, 0);
    ASSERT_FALSE(thumb.isNull());
    // 50x50 fits within 100x100, scaled(100,100,KeepAspectRatio) keeps it 50x50
    EXPECT_EQ(thumb.width(), 50);
    EXPECT_EQ(thumb.height(), 50);
}

// ─────────────────────── loadImage() failure ───────────────────────

// Stub loadStaticImageFromFile to return false: loadImage() returns false,
// run() sets type to DamagedImage, status becomes Error.
TEST_F(LoadImageInfoRunnableTest, LoadImage_Failure_SetsDamagedImage)
{
    stub.set_lamda(ADDR(LibUnionImage_NameSpace, loadStaticImageFromFile),
        [](const QString &, QImage &, QString &, const QString &) -> bool {
            return false;
        });

    // Create a file that exists so run() reaches loadImage()
    QString path = createTempImage(10, 10);
    ASSERT_TRUE(QFileInfo::exists(path));

    m_info->setSource(QUrl::fromLocalFile(path));
    processEvents();

    EXPECT_EQ(m_info->status(), ImageInfo::Error);
    EXPECT_EQ(m_info->type(), Types::DamagedImage);
}

// ─────────────────────── notifyFinished() impact on cache ───────────────────────

// After loading completes, notifyFinished() posts loadFinished() to ImageInfoCache,
// which stores the data. A second ImageInfo accessing the same path finds cached data.
TEST_F(LoadImageInfoRunnableTest, NotifyFinished_DataCachedForSecondImageInfo)
{
    QString path = createTempImage(64, 48);
    ASSERT_TRUE(QFileInfo::exists(path));

    // First ImageInfo loads and caches the data
    auto info1 = std::make_unique<ImageInfo>(QUrl::fromLocalFile(path));
    processEvents();
    ASSERT_EQ(info1->status(), ImageInfo::Ready);

    // Second ImageInfo should find data in cache (no reload)
    auto info2 = std::make_unique<ImageInfo>(QUrl::fromLocalFile(path));
    processEvents(300);

    EXPECT_EQ(info2->status(), ImageInfo::Ready);
    EXPECT_EQ(info2->width(), 64);
    EXPECT_EQ(info2->height(), 48);
}

// ─────────────────────── run() — device unavailable ───────────────────────

// Stub DeviceHelper::tryBeginRead to return false: DeviceReadGuard::isActive() is false,
// run() sets type to NullImage and calls notifyFinished. Status becomes Error.
TEST_F(LoadImageInfoRunnableTest, Run_DeviceUnavailable_SetsNullImage)
{
    stub.set_lamda(ADDR(DeviceHelper, tryBeginRead),
        [](const QString &) -> bool { return false; });

    QString path = createTempImage(32, 32);
    ASSERT_TRUE(QFileInfo::exists(path));

    m_info->setSource(QUrl::fromLocalFile(path));
    processEvents();

    EXPECT_EQ(m_info->status(), ImageInfo::Error);
    EXPECT_EQ(m_info->type(), Types::NullImage);
}

// ─────────────────────── run() — file does not exist ───────────────────────

// Loading a non-existent file: run() detects !data->exist, sets NullImage.
TEST_F(LoadImageInfoRunnableTest, Run_FileNotExist_SetsNullImage)
{
    QString path = m_tempDir->path() + "/nonexistent.png";

    m_info->setSource(QUrl::fromLocalFile(path));
    processEvents();

    EXPECT_EQ(m_info->status(), ImageInfo::Error);
    EXPECT_EQ(m_info->type(), Types::NullImage);
}

// ─────────────────────── run() — file not readable ───────────────────────

// Create a file with no read permission: run() sets NoPermissionImage.
TEST_F(LoadImageInfoRunnableTest, Run_FileNotReadable_SetsNoPermissionImage)
{
    // Root can read files regardless of permission bits, so the branch cannot be exercised as root.
    if (getuid() == 0) {
        GTEST_SKIP() << "Skipping unreadable-file test when running as root";
    }

    QString path = m_tempDir->path() + "/noperm.png";
    {
        QImage img(10, 10, QImage::Format_RGB32);
        img.fill(Qt::red);
        img.save(path, "PNG");
    }
    ASSERT_TRUE(QFileInfo::exists(path));

    // Remove read permission; TearDown restores it even if the test fails early.
    m_restrictedFile = path;
    QFile::setPermissions(path, QFile::WriteOwner);

    m_info->setSource(QUrl::fromLocalFile(path));
    processEvents();

    EXPECT_EQ(m_info->status(), ImageInfo::Error);
    EXPECT_EQ(m_info->type(), Types::NoPermissionImage);
}

// ─────────────────────── run() — non-multi-page frameIndex != 0 ───────────────────────

// For a non-multi-page image with frameIndex != 0: run() sets DamagedImage.
// Trigger by setting currentIndex to 1 then reloadData().
TEST_F(LoadImageInfoRunnableTest, Run_NonMultiPageFrameIndexNonZero_SetsDamagedImage)
{
    QString path = createTempImage(40, 30);
    ASSERT_TRUE(QFileInfo::exists(path));

    // First load with frameIndex=0 to populate cache
    m_info->setSource(QUrl::fromLocalFile(path));
    processEvents();
    ASSERT_EQ(m_info->status(), ImageInfo::Ready);

    // Clear cache and set frameIndex to 1, then reload
    ImageInfo::clearCache();
    m_info->setFrameIndex(1);
    m_info->reloadData();
    processEvents();

    EXPECT_EQ(m_info->status(), ImageInfo::Error);
    EXPECT_EQ(m_info->type(), Types::DamagedImage);
}

// ─────────────────────── run() — multi-page read failure ───────────────────────

// Stub getImageType to return ImageTypeMulti for a non-multi-page file:
// run() enters the multi-page branch, reader.jumpToImage(frameIndex) + reader.read()
// fails → DamagedImage.
TEST_F(LoadImageInfoRunnableTest, Run_MultiPageReadFailure_SetsDamagedImage)
{
    stub.set_lamda(ADDR(LibUnionImage_NameSpace, getImageType),
        [](const QString &) -> imageViewerSpace::ImageType {
            return imageViewerSpace::ImageTypeMulti;
        });

    QString path = createTempImage(30, 30);
    ASSERT_TRUE(QFileInfo::exists(path));

    m_info->setSource(QUrl::fromLocalFile(path));
    processEvents();

    EXPECT_EQ(m_info->status(), ImageInfo::Error);
    EXPECT_EQ(m_info->type(), Types::DamagedImage);
}
