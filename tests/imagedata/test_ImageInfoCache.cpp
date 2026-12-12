// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for imageinfo.cpp internal classes:
// ImageInfoCache, LoadImageInfoRunnable, loadImage, notifyFinished, removeCache.
// These file-local classes are exercised through ImageInfo's public API.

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
#include <memory>

#include "imagedata/imageinfo.h"
#include "types.h"
#include "imagedata/thumbnailcache.h"
#include "globalcontrol.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

ACCESS_PRIVATE_FIELD(ImageInfo, QUrl, imageUrl)
ACCESS_PRIVATE_FIELD(ImageInfo, QSharedPointer<ImageInfoData>, data)
ACCESS_PRIVATE_FIELD(ImageInfo, int, currentIndex)
ACCESS_PRIVATE_FIELD(ImageInfo, ImageInfo::Status, imageStatus)
ACCESS_PRIVATE_FUN(ImageInfo, void(bool), refreshDataFromCache)
ACCESS_PRIVATE_FUN(ImageInfo, void(ImageInfo::Status), setStatus)

// ---- Fixture that allows real cache I/O (does NOT stub refreshDataFromCache) ----
class ImageInfoCacheTest : public ::testing::Test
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
};

// ─────────────────────── ImageInfoCache::load / LoadImageInfoRunnable::run ───────────────────────

// Loading a non-existent file triggers the full chain:
//   ImageInfoCache::load → LoadImageInfoRunnable::run → notifyFinished → loadFinished
// The runnable detects the file does not exist and sets type to NullImage.
TEST_F(ImageInfoCacheTest, LoadNonExistentFile_SetsErrorStatus)
{
    QUrl url = QUrl::fromLocalFile("/tmp/nonexistent_test_image_cache.jpg");
    QSignalSpy statusSpy(m_info.get(), &ImageInfo::statusChanged);

    m_info->setSource(url);

    // setSource triggers refreshDataFromCache(true) → CacheInstance()->load()
    // Since enableMultiThread is false, LoadImageInfoRunnable::run() executes synchronously.
    // notifyFinished posts loadFinished via QueuedConnection, so process events.
    QEventLoop loop;
    QTimer::singleShot(500, &loop, &QEventLoop::quit);
    loop.exec();

    EXPECT_GE(statusSpy.count(), 1);
    EXPECT_EQ(m_info->status(), ImageInfo::Error);
}

// Loading a valid image file exercises LoadImageInfoRunnable::run() → loadImage() → notifyFinished().
TEST_F(ImageInfoCacheTest, LoadValidImage_CompletesSuccessfully)
{
    QString path = createTempImage(32, 24);
    ASSERT_TRUE(QFileInfo::exists(path));

    QUrl url = QUrl::fromLocalFile(path);
    QSignalSpy statusSpy(m_info.get(), &ImageInfo::statusChanged);

    m_info->setSource(url);

    // Process the queued loadFinished callback
    QEventLoop loop;
    QTimer::singleShot(500, &loop, &QEventLoop::quit);
    loop.exec();

    // After successful load, status should be Ready
    EXPECT_EQ(m_info->status(), ImageInfo::Ready);
    EXPECT_EQ(m_info->width(), 32);
    EXPECT_EQ(m_info->height(), 24);
}

// ─────────────────────── ImageInfoCache::find (cache hit) ───────────────────────

// After loading, the data should be cached. A second ImageInfo accessing the same
// path should find it in cache (find() returns non-null → cache hit).
TEST_F(ImageInfoCacheTest, CacheHit_AfterLoad_SecondInfoGetsCachedData)
{
    QString path = createTempImage(40, 30);
    QUrl url = QUrl::fromLocalFile(path);

    // First ImageInfo loads the file
    auto info1 = std::make_unique<ImageInfo>(url);
    QEventLoop loop1;
    QTimer::singleShot(500, &loop1, &QEventLoop::quit);
    loop1.exec();
    ASSERT_EQ(info1->status(), ImageInfo::Ready);

    // Second ImageInfo should find data in cache (no reload needed)
    auto info2 = std::make_unique<ImageInfo>(url);
    QEventLoop loop2;
    QTimer::singleShot(300, &loop2, &QEventLoop::quit);
    loop2.exec();

    EXPECT_EQ(info2->status(), ImageInfo::Ready);
    EXPECT_EQ(info2->width(), 40);
    EXPECT_EQ(info2->height(), 30);
}

// ─────────────────────── ImageInfoCache::removeCache ───────────────────────

// clearCurrentCache() with valid data calls CacheInstance()->removeCache() for each frame.
TEST_F(ImageInfoCacheTest, ClearCurrentCache_WithData_RemovesFromCache)
{
    QString path = createTempImage(20, 20);
    QUrl url = QUrl::fromLocalFile(path);

    auto info = std::make_unique<ImageInfo>(url);
    QEventLoop loop1;
    QTimer::singleShot(500, &loop1, &QEventLoop::quit);
    loop1.exec();
    ASSERT_EQ(info->status(), ImageInfo::Ready);
    ASSERT_TRUE(access_private_field::ImageInfodata(*info));

    // clearCurrentCache should call removeCache and not crash
    info->clearCurrentCache();
    SUCCEED();
}

// clearCurrentCache() with null data should be a no-op (no crash).
TEST_F(ImageInfoCacheTest, ClearCurrentCache_NullData_NoCrash)
{
    m_info->clearCurrentCache();
    SUCCEED();
}

// ─────────────────────── ImageInfoCache::clearCache (static) ───────────────────────

// Static clearCache() clears the global cache without crashing.
TEST_F(ImageInfoCacheTest, StaticClearCache_NoCrash)
{
    ImageInfo::clearCache();
    SUCCEED();
}

// Static clearCache() can be called multiple times safely.
TEST_F(ImageInfoCacheTest, StaticClearCache_CallableMultipleTimes)
{
    ImageInfo::clearCache();
    ImageInfo::clearCache();
    ImageInfo::clearCache();
    SUCCEED();
}

// ─────────────────────── ImageInfoCache::loadFinished ───────────────────────

// After load completes, the cache contains data. Clearing and reloading should work.
TEST_F(ImageInfoCacheTest, ReloadAfterClear_LoadsAgain)
{
    QString path = createTempImage(16, 16);
    QUrl url = QUrl::fromLocalFile(path);

    auto info = std::make_unique<ImageInfo>(url);
    QEventLoop loop1;
    QTimer::singleShot(500, &loop1, &QEventLoop::quit);
    loop1.exec();
    ASSERT_EQ(info->status(), ImageInfo::Ready);

    // Clear cache and reload
    ImageInfo::clearCache();
    info->reloadData();
    EXPECT_EQ(info->status(), ImageInfo::Loading);

    QEventLoop loop2;
    QTimer::singleShot(500, &loop2, &QEventLoop::quit);
    loop2.exec();

    EXPECT_EQ(info->status(), ImageInfo::Ready);
}

// ─────────────────────── LoadImageInfoRunnable error paths ───────────────────────

// Loading a file that exists but is not a valid image exercises the damaged image path.
TEST_F(ImageInfoCacheTest, LoadInvalidImageFile_SetsErrorStatus)
{
    QString path = m_tempDir->path() + "/invalid.png";
    {
        QFile f(path);
        f.open(QIODevice::WriteOnly);
        f.write("not an image");
        f.close();
    }

    QUrl url = QUrl::fromLocalFile(path);
    m_info->setSource(url);

    QEventLoop loop;
    QTimer::singleShot(500, &loop, &QEventLoop::quit);
    loop.exec();

    // Invalid image → Error status
    EXPECT_EQ(m_info->status(), ImageInfo::Error);
}

// ─────────────────────── reloadData triggers cache load ───────────────────────

// reloadData() calls CacheInstance()->load() with reload=true.
TEST_F(ImageInfoCacheTest, ReloadData_TriggersCacheLoad)
{
    access_private_field::ImageInfoimageUrl(*m_info) = QUrl::fromLocalFile("/tmp/reload_cache_test.jpg");

    QSignalSpy spy(m_info.get(), &ImageInfo::statusChanged);
    m_info->reloadData();

    EXPECT_EQ(m_info->status(), ImageInfo::Loading);
    EXPECT_GE(spy.count(), 1);
}
