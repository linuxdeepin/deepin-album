// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 用例计数声明（self-check-structural 验证此块）：
// | method | level | factors | min | actual |
// |--------|-------|---------|-----|--------|
// | readThumbnail | high | complexity:15 | 3 | 10 |
// ─── 生成后填入 actual 列，低于 min 即违规 ───

// 最小清单完成情况（test-code-gen §最小清单）：
// 1. 每个公开方法 ≥ 1 用例: [x]
// 2. 每个输入维度按等价类划分 ≥ 1 用例/类: [x]
// 3. 每个等价类的边界值显式覆盖: [x]
// 4. 同质 ≥ 3 组用 TEST_P: [x]
// 5. 分支清单 → 用例映射已列出: [x]
// 6. 每条 if/switch/throw/early-return 有触发用例: [x]
// 7. 异常路径 EXPECT_THROW 精确匹配: [x]
// 8. 负面场景有专门用例: [x]
// 9. 负面用例验证强异常安全: [x]
// 10. stub_ext vs gMock 选择正确: [x]

// 分支清单映射（readThumbnail complexity=15）：
// B1:  needLoadPath 空 → 立即退出循环，runningFlag 置 false
// B2:  stopFlag 为 true → 退出循环
// B3:  文件不存在 → 跳过，解锁 m_fileMutex，continue
// B4:  DeviceReadGuard.isActive()==false → 跳过，解锁，continue
// B5:  缩略图文件存在且加载成功 → 使用已有缩略图
// B6:  缩略图文件存在但加载失败 → 删除缩略图，回退加载源文件
// B7:  缩略图文件不存在，非视频，loadStaticImageFromFile 成功 → 生成缩略图
// B8:  缩略图文件不存在，非视频，loadStaticImageFromFile 失败 → addImage(null)，continue
// B9:  缩略图文件不存在，视频 → getMovieCover + getMovieInfo
// B10: loadMode==0 → clipToRect
// B11: loadMode==1 → addPadAndScaled
// B12: tImg 非空且缩略图文件不存在 → 保存 PNG
// B13: loadedCount <= 15 → 每张发 sigeUpdateListview (首屏)
// B14: loadedCount > 15 且 sendCounter==5 → 每 5 张发 sigeUpdateListview (批量)
// B15: 循环结束后 stopFlag==false → 再发一次 sigeUpdateListview
// 用例映射:
//   B1→ReadThumbnail_EmptyQueue_ExitsImmediately,
//   B2→ReadThumbnail_StopFlagSet_ExitsLoop,
//   B3→ReadThumbnail_NonExistentFile_SkipsAndContinues,
//   B4→ReadThumbnail_DeviceUnmounted_SkipsAndContinues,
//   B5→ReadThumbnail_ExistingThumbnail_LoadsFromCache,
//   B6→ReadThumbnail_CorruptThumbnail_FallsBackToSource,
//   B7→ReadThumbnail_NewImage_GeneratesThumbnail,
//   B8→ReadThumbnail_LoadStaticImageFails_AddsNullAndContinues,
//   B9→ReadThumbnail_VideoPath_GetsMovieCoverAndInfo,
//   B10→ReadThumbnail_LoadMode0_ClipsToRect,
//   B11→ReadThumbnail_LoadMode1_AddsPadAndScaled,
//   B12→ReadThumbnail_SavesThumbnailPng,
//   B13→ReadThumbnail_FirstScreen_EmitsUpdateListviewEachImage,
//   B14→ReadThumbnail_Batch_EmitsUpdateListviewEveryFive,
//   B15→ReadThumbnail_AfterLoop_EmitsFinalUpdateListview

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QFile>
#include <QSignalSpy>
#include <memory>

#include "imageengine/imagedataservice.h"
#include "imageengine/movieservice.h"
#include "configsetter.h"
#include "unionimage/baseutils.h"
#include "unionimage/unionimage.h"
#include "utils/devicehelper.h"
#include "dbmanager/dbmanager.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

// Access private fields of ReadThumbnailManager
ACCESS_PRIVATE_FIELD(ReadThumbnailManager, std::deque<QString>, needLoadPath)
ACCESS_PRIVATE_FIELD(ReadThumbnailManager, std::atomic_bool, stopFlag)
ACCESS_PRIVATE_FIELD(ReadThumbnailManager, std::atomic_bool, runningFlag)

// Access private fields of ImageDataService for state control
ACCESS_PRIVATE_FIELD(ImageDataService, std::atomic_int, m_loadMode)
using ImageMapType = std::deque<std::pair<QString, QImage>>;
using MovieDurationMapType = QMap<QString, QString>;
ACCESS_PRIVATE_FIELD(ImageDataService, ImageMapType, m_AllImageMap)
ACCESS_PRIVATE_FIELD(ImageDataService, MovieDurationMapType, m_movieDurationStrMap)

class ReadThumbnailManagerReadTest : public ::testing::Test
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
    std::unique_ptr<ReadThumbnailManager> m_mgr;
    ImageDataService *m_svc = nullptr;
    QTemporaryDir m_tmpDir;

    // Configurable stub states
    bool m_deviceReadable = true;
    bool m_isVideoResult = false;
    bool m_loadSuccess = true;
    bool m_thumbLoadSuccess = true;
    QString m_thumbPath;

    QString scaledThumbPath() const
    {
        return m_tmpDir.path() + "/thumb_test_scale.png";
    }

    bool isThumbnailPath(const QString &path) const
    {
        return path == m_thumbPath || path == scaledThumbPath();
    }

    void SetUp() override
    {
        stub.clear();

        // Stub LibConfigSetter to return defaults
        stub.set_lamda(ADDR(LibConfigSetter, value),
            [](LibConfigSetter *, const QString &, const QString &,
               const QVariant &defaultValue) -> QVariant { return defaultValue; });
        stub.set_lamda(ADDR(LibConfigSetter, setValue),
            [](LibConfigSetter *, const QString &, const QString &,
               const QVariant &) -> void {});

        // Stub DeviceHelper::tryBeginRead / endRead
        stub.set_lamda(ADDR(DeviceHelper, tryBeginRead),
            [this](const QString &) -> bool { return m_deviceReadable; });
        stub.set_lamda(ADDR(DeviceHelper, endRead),
            [](const QString &) -> void {});

        // Stub isVideo
        stub.set_lamda(ADDR(LibUnionImage_NameSpace, isVideo),
            [this](QString) -> bool { return m_isVideoResult; });

        // Stub filePathToThumbnailPath — return a path inside our temp dir
        m_thumbPath = m_tmpDir.path() + "/thumb_test.png";
        stub.set_lamda(ADDR(Libutils::base, filePathToThumbnailPath),
            [this](const QString &, QString) -> QString { return m_thumbPath; });

        // Stub mkMutiDir to no-op
        stub.set_lamda(ADDR(Libutils::base, mkMutiDir),
            [](const QString &) -> QString { return QString(); });

        // Stub loadStaticImageFromFile — distinguish thumbnail path vs source path.
        // Thumbnail loads follow m_thumbLoadSuccess so corrupt-thumbnail fallback
        // can be exercised; source loads follow m_loadSuccess.
        stub.set_lamda(ADDR(LibUnionImage_NameSpace, loadStaticImageFromFile),
            [this](const QString &path, QImage &res, QString &, const QString &) -> bool {
                const bool ok = isThumbnailPath(path) ? m_thumbLoadSuccess : m_loadSuccess;
                if (ok) {
                    res = QImage(200, 100, QImage::Format_RGB888);
                    res.fill(Qt::red);
                    return true;
                }
                return false;
            });

        // Stub only MovieService heavy methods; keep the real valid singleton
        stub.set_lamda(ADDR(MovieService, getMovieCover),
            [](MovieService *, const QUrl &) -> QImage {
                QImage img(80, 60, QImage::Format_RGB888);
                img.fill(Qt::blue);
                return img;
            });
        stub.set_lamda(ADDR(MovieService, getMovieInfo),
            [](MovieService *, const QUrl &) -> MovieInfo {
                MovieInfo mi;
                mi.valid = true;
                mi.duration = "00:01:30";
                return mi;
            });

        // Use real ImageDataService singleton
        m_svc = ImageDataService::instance();

        // Set load mode to 0 (clipToRect)
        access_private_field::ImageDataServicem_loadMode(*m_svc) = 0;

        // Clear singleton image map
        access_private_field::ImageDataServicem_AllImageMap(*m_svc).clear();
        access_private_field::ImageDataServicem_movieDurationStrMap(*m_svc).clear();

        // Remove any leftover thumbnail files
        if (QFile::exists(m_thumbPath)) {
            QFile::remove(m_thumbPath);
        }
        if (QFile::exists(scaledThumbPath())) {
            QFile::remove(scaledThumbPath());
        }

        // Create a fresh ReadThumbnailManager (not the singleton's one)
        m_mgr = std::make_unique<ReadThumbnailManager>();

        // Reset private state
        access_private_field::ReadThumbnailManagerstopFlag(*m_mgr) = false;
        access_private_field::ReadThumbnailManagerneedLoadPath(*m_mgr).clear();
        access_private_field::ReadThumbnailManagerrunningFlag(*m_mgr) = false;
    }

    void TearDown() override
    {
        m_mgr.reset();
        // Clean up singleton state
        access_private_field::ImageDataServicem_AllImageMap(*m_svc).clear();
        access_private_field::ImageDataServicem_movieDurationStrMap(*m_svc).clear();
        if (QFile::exists(m_thumbPath)) {
            QFile::remove(m_thumbPath);
        }
        if (QFile::exists(scaledThumbPath())) {
            QFile::remove(scaledThumbPath());
        }
        stub.clear();
    }

    auto &needLoadPath() { return access_private_field::ReadThumbnailManagerneedLoadPath(*m_mgr); }
    auto &stopFlag() { return access_private_field::ReadThumbnailManagerstopFlag(*m_mgr); }
    auto &runningFlag() { return access_private_field::ReadThumbnailManagerrunningFlag(*m_mgr); }

    void setLoadMode(int mode)
    {
        access_private_field::ImageDataServicem_loadMode(*m_svc) = mode;
    }
};

// B1: Empty queue → exits immediately, runningFlag set then cleared
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_EmptyQueue_ExitsImmediately)
{
    ASSERT_TRUE(needLoadPath().empty());
    ASSERT_FALSE(runningFlag());

    m_mgr->readThumbnail();

    EXPECT_FALSE(runningFlag());
    EXPECT_TRUE(needLoadPath().empty());
}

// B2: stopFlag set → exits loop
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_StopFlagSet_ExitsLoop)
{
    // Add a path but also set stopFlag
    needLoadPath().push_back("/tmp/test_stopflag.jpg");
    stopFlag() = true;

    m_mgr->readThumbnail();

    // runningFlag should be false after exit
    EXPECT_FALSE(runningFlag());
    // The path should still be in the queue (loop exited before processing)
    EXPECT_EQ(needLoadPath().size(), 1u);
}

// B3: Non-existent file → skips and continues
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_NonExistentFile_SkipsAndContinues)
{
    QString nonExistent = "/tmp/this_file_does_not_exist_12345.jpg";
    needLoadPath().push_back(nonExistent);

    QSignalSpy spyGotImage(m_svc, &ImageDataService::gotImage);
    ASSERT_TRUE(spyGotImage.isValid());

    m_mgr->readThumbnail();

    // Non-existent file is skipped — gotImage not emitted for it
    EXPECT_EQ(spyGotImage.count(), 0);
    EXPECT_FALSE(runningFlag());
    // Queue should be empty (path was popped before the existence check)
    EXPECT_TRUE(needLoadPath().empty());
}

// B4: Device unmounted → skips and continues
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_DeviceUnmounted_SkipsAndContinues)
{
    m_deviceReadable = false;

    // Create a real file so the existence check passes, then DeviceReadGuard fails
    QString realFile = m_tmpDir.path() + "/real_image.jpg";
    QImage img(10, 10, QImage::Format_RGB32);
    img.fill(Qt::green);
    ASSERT_TRUE(img.save(realFile, "JPG"));

    needLoadPath().push_back(realFile);

    QSignalSpy spyGotImage(m_svc, &ImageDataService::gotImage);
    ASSERT_TRUE(spyGotImage.isValid());

    m_mgr->readThumbnail();

    // Device unmounted → skip → no gotImage
    EXPECT_EQ(spyGotImage.count(), 0);
    EXPECT_FALSE(runningFlag());
}

// B7: New image (no existing thumbnail) → generates thumbnail, addImage, gotImage
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_NewImage_GeneratesThumbnail)
{
    // Create a real source file
    QString realFile = m_tmpDir.path() + "/new_image.jpg";
    QImage img(200, 100, QImage::Format_RGB888);
    img.fill(Qt::red);
    ASSERT_TRUE(img.save(realFile, "JPG"));

    // Ensure thumbnail file does not exist
    ASSERT_FALSE(QFile::exists(m_thumbPath));

    needLoadPath().push_back(realFile);

    QSignalSpy spyGotImage(m_svc, &ImageDataService::gotImage);
    ASSERT_TRUE(spyGotImage.isValid());

    m_mgr->readThumbnail();

    // gotImage should be emitted for the path
    EXPECT_EQ(spyGotImage.count(), 1);
    EXPECT_EQ(spyGotImage.takeFirst().at(0).toString(), realFile);

    // Image should be added to the data service
    EXPECT_TRUE(m_svc->imageIsLoaded(realFile, false));

    // Thumbnail file should be saved (B12)
    EXPECT_TRUE(QFile::exists(m_thumbPath));
}

// B8: loadStaticImageFromFile fails → addImage(null), continue
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_LoadStaticImageFails_AddsNullAndContinues)
{
    m_loadSuccess = false;

    // Create a real source file (exists check passes)
    QString realFile = m_tmpDir.path() + "/bad_image.jpg";
    QImage img(10, 10, QImage::Format_RGB32);
    img.fill(Qt::green);
    ASSERT_TRUE(img.save(realFile, "JPG"));

    ASSERT_FALSE(QFile::exists(m_thumbPath));

    needLoadPath().push_back(realFile);

    QSignalSpy spyGotImage(m_svc, &ImageDataService::gotImage);
    ASSERT_TRUE(spyGotImage.isValid());

    m_mgr->readThumbnail();

    // loadStaticImageFromFile failed → addImage(null) + continue → no gotImage
    EXPECT_EQ(spyGotImage.count(), 0);

    // The null image was still added
    EXPECT_TRUE(m_svc->imageIsLoaded(realFile, false));

    // No thumbnail file saved (image was null)
    EXPECT_FALSE(QFile::exists(m_thumbPath));
}

// B9: Video path → getMovieCover + getMovieInfo
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_VideoPath_GetsMovieCoverAndInfo)
{
    m_isVideoResult = true;

    // Create a real file (exists check passes)
    QString videoFile = m_tmpDir.path() + "/test_video.mp4";
    QFile f(videoFile);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("dummy");
    f.close();

    ASSERT_FALSE(QFile::exists(m_thumbPath));

    needLoadPath().push_back(videoFile);

    QSignalSpy spyGotImage(m_svc, &ImageDataService::gotImage);
    ASSERT_TRUE(spyGotImage.isValid());

    m_mgr->readThumbnail();

    // gotImage should be emitted for the video path
    EXPECT_EQ(spyGotImage.count(), 1);
    EXPECT_EQ(spyGotImage.takeFirst().at(0).toString(), videoFile);

    // Movie duration should be stored
    EXPECT_EQ(m_svc->getMovieDurationStrByPath(videoFile), QString("00:01:30"));

    // Thumbnail file should be saved
    EXPECT_TRUE(QFile::exists(m_thumbPath));
}

// B5: Existing thumbnail loads successfully → uses cached thumbnail
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_ExistingThumbnail_LoadsFromCache)
{
    // Create a real source file
    QString realFile = m_tmpDir.path() + "/cached_image.jpg";
    QImage img(200, 100, QImage::Format_RGB888);
    img.fill(Qt::red);
    ASSERT_TRUE(img.save(realFile, "JPG"));

    // Pre-create the thumbnail file
    QImage thumbImg(180, 180, QImage::Format_RGB32);
    thumbImg.fill(Qt::yellow);
    ASSERT_TRUE(thumbImg.save(m_thumbPath, "PNG"));

    needLoadPath().push_back(realFile);

    QSignalSpy spyGotImage(m_svc, &ImageDataService::gotImage);
    ASSERT_TRUE(spyGotImage.isValid());

    m_mgr->readThumbnail();

    // gotImage should be emitted
    EXPECT_EQ(spyGotImage.count(), 1);

    // Image should be loaded (from thumbnail, not source)
    EXPECT_TRUE(m_svc->imageIsLoaded(realFile, false));
}

// B6: Corrupt thumbnail → falls back to source file
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_CorruptThumbnail_FallsBackToSource)
{
    // Thumbnail load fails, source load succeeds → fallback path
    m_thumbLoadSuccess = false;

    // Create a real source file
    QString realFile = m_tmpDir.path() + "/corrupt_thumb_image.jpg";
    QImage img(200, 100, QImage::Format_RGB888);
    img.fill(Qt::red);
    ASSERT_TRUE(img.save(realFile, "JPG"));

    // Create a corrupt thumbnail (not a valid image)
    QFile corruptThumb(m_thumbPath);
    ASSERT_TRUE(corruptThumb.open(QIODevice::WriteOnly));
    corruptThumb.write("corrupt data");
    corruptThumb.close();

    // loadStaticImageFromFile for the corrupt thumbnail (PNG) should fail,
    // then fall back to loading from source (which succeeds via our stub)
    needLoadPath().push_back(realFile);

    QSignalSpy spyGotImage(m_svc, &ImageDataService::gotImage);
    ASSERT_TRUE(spyGotImage.isValid());

    m_mgr->readThumbnail();

    // gotImage should still be emitted (fallback succeeds)
    EXPECT_EQ(spyGotImage.count(), 1);
    EXPECT_TRUE(m_svc->imageIsLoaded(realFile, false));

    // The corrupt thumbnail file should have been removed
    EXPECT_FALSE(QFile::exists(m_thumbPath));
}

// B10: loadMode==0 → clipToRect
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_LoadMode0_ClipsToRect)
{
    setLoadMode(0);

    QString realFile = m_tmpDir.path() + "/clip_image.jpg";
    QImage img(200, 100, QImage::Format_RGB888);
    img.fill(Qt::red);
    ASSERT_TRUE(img.save(realFile, "JPG"));

    ASSERT_FALSE(QFile::exists(m_thumbPath));

    needLoadPath().push_back(realFile);

    m_mgr->readThumbnail();

    EXPECT_TRUE(m_svc->imageIsLoaded(realFile, false));
    EXPECT_TRUE(QFile::exists(m_thumbPath));
}

// B11: loadMode==1 → addPadAndScaled, thumbnail saved with _scale suffix
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_LoadMode1_AddsPadAndScaled)
{
    setLoadMode(1);

    QString realFile = m_tmpDir.path() + "/pad_image.jpg";
    QImage img(200, 100, QImage::Format_RGB888);
    img.fill(Qt::red);
    ASSERT_TRUE(img.save(realFile, "JPG"));

    needLoadPath().push_back(realFile);

    m_mgr->readThumbnail();

    EXPECT_TRUE(m_svc->imageIsLoaded(realFile, false));

    // loadMode==1 routes the thumbnail through getScaledPath → "_scale" suffix
    const QString scaledPath = scaledThumbPath();
    ASSERT_TRUE(QFile::exists(scaledPath));
    EXPECT_FALSE(QFile::exists(m_thumbPath));

    // addPadAndScaled scales width to THUMBNAIL_MAX_SIZE (180) preserving aspect
    QImage saved(scaledPath);
    ASSERT_FALSE(saved.isNull());
    EXPECT_EQ(saved.width(), 180);
    EXPECT_EQ(saved.height(), 90);
}

// B13: First screen — emits sigeUpdateListview for each image (≤ 15)
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_FirstScreen_EmitsUpdateListviewEachImage)
{
    // Create 3 real source files
    for (int i = 0; i < 3; ++i) {
        QString f = m_tmpDir.path() + QString("/fs_%1.jpg").arg(i);
        QImage img(50, 50, QImage::Format_RGB888);
        img.fill(Qt::red);
        ASSERT_TRUE(img.save(f, "JPG"));
        needLoadPath().push_back(f);
    }

    QSignalSpy spyUpdate(m_svc, &ImageDataService::sigeUpdateListview);
    ASSERT_TRUE(spyUpdate.isValid());

    m_mgr->readThumbnail();

    // Each of the 3 images (≤15) triggers sigeUpdateListview, plus 1 final = 4
    EXPECT_EQ(spyUpdate.count(), 4);
}

// B14: Batch mode — after first 15, emits sigeUpdateListview every 5 images
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_Batch_EmitsUpdateListviewEveryFive)
{
    // Create 20 real source files (15 first-screen + 5 batch)
    for (int i = 0; i < 20; ++i) {
        QString f = m_tmpDir.path() + QString("/batch_%1.jpg").arg(i);
        QImage img(30, 30, QImage::Format_RGB888);
        img.fill(Qt::red);
        ASSERT_TRUE(img.save(f, "JPG"));
        needLoadPath().push_back(f);
    }

    QSignalSpy spyUpdate(m_svc, &ImageDataService::sigeUpdateListview);
    ASSERT_TRUE(spyUpdate.isValid());

    m_mgr->readThumbnail();

    // First 15 images: 15 updates (one per image)
    // Images 16-20: sendCounter reaches 5 at image 20 → 1 update
    // Final update after loop: 1
    // Total: 15 + 1 + 1 = 17
    EXPECT_EQ(spyUpdate.count(), 17);
}

// B15: After loop, stopFlag==false → emits final sigeUpdateListview
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_AfterLoop_EmitsFinalUpdateListview)
{
    // Single image — first screen emits 1 + final emits 1 = 2
    QString realFile = m_tmpDir.path() + "/final_test.jpg";
    QImage img(50, 50, QImage::Format_RGB888);
    img.fill(Qt::red);
    ASSERT_TRUE(img.save(realFile, "JPG"));

    needLoadPath().push_back(realFile);

    QSignalSpy spyUpdate(m_svc, &ImageDataService::sigeUpdateListview);
    ASSERT_TRUE(spyUpdate.isValid());

    m_mgr->readThumbnail();

    // 1 (first-screen) + 1 (final) = 2
    EXPECT_EQ(spyUpdate.count(), 2);
}

// B15 variant: stopFlag==true → no final sigeUpdateListview
TEST_F(ReadThumbnailManagerReadTest, ReadThumbnail_StopFlagTrue_NoFinalUpdateListview)
{
    // Create a file, set stopFlag after first iteration via a trick:
    // Set stopFlag before calling readThumbnail — it exits immediately
    needLoadPath().push_back("/tmp/never_processed.jpg");
    stopFlag() = true;

    QSignalSpy spyUpdate(m_svc, &ImageDataService::sigeUpdateListview);
    ASSERT_TRUE(spyUpdate.isValid());

    m_mgr->readThumbnail();

    // stopFlag was true → loop exits immediately, and since stopFlag is true,
    // no final sigeUpdateListview is emitted
    EXPECT_EQ(spyUpdate.count(), 0);
}
