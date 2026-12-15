// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 用例计数声明（self-check-structural 验证此块）：
// | method | level | factors | min | actual |
// |--------|-------|---------|-----|--------|
// | initFFmpeg | mid | complexity:3 | 2 | 3 |
// | initThumb | mid | complexity:5 | 2 | 3 |
// ─── 生成后填入 actual 列，低于 min 即违规 ───

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QFile>
#include <memory>

#include "stubext.h"
#include "addr_pri.h"
#include "imageengine/movieservice.h"

using namespace stub_ext;

// initFFmpeg and initThumb are private — access via ACCESS_PRIVATE_FUN
ACCESS_PRIVATE_FUN(MovieService, void(), initFFmpeg)
ACCESS_PRIVATE_FUN(MovieService, void(), initThumb)
// Access private fields to verify initThumb effects
ACCESS_PRIVATE_FIELD(MovieService, bool, m_bInitThumb)
ACCESS_PRIVATE_FIELD(MovieService, video_thumbnailer *, m_video_thumbnailer)
ACCESS_PRIVATE_FIELD(MovieService, mvideo_thumbnailer_create, m_creat_video_thumbnailer)
ACCESS_PRIVATE_FIELD(MovieService, mvideo_thumbnailer_destroy, m_mvideo_thumbnailer_destroy)

class MovieServiceInitTest : public ::testing::Test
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

    MovieService *service()
    {
        return MovieService::instance();
    }
};

// === initFFmpeg tests ===

// B1: Calling initFFmpeg does not crash (constructor already called it once)
TEST_F(MovieServiceInitTest, InitFFmpeg_SecondCall_DoesNotCrash)
{
    // The singleton constructor already called initFFmpeg.
    // Calling it again should be safe and not crash.
    call_private_fun::MovieServiceinitFFmpeg(*service());
    SUCCEED();
}

// B2: initFFmpeg is callable and returns void — verify no exception
TEST_F(MovieServiceInitTest, InitFFmpeg_Call_CompletesWithoutException)
{
    EXPECT_NO_THROW({
        call_private_fun::MovieServiceinitFFmpeg(*service());
    });
}

// B3: After initFFmpeg, parseFromFile on a non-existent file still returns invalid
// (verifies initFFmpeg set up the function pointers or gracefully handles their absence)
TEST_F(MovieServiceInitTest, InitFFmpeg_AfterCall_ParseFromFileStillWorks)
{
    call_private_fun::MovieServiceinitFFmpeg(*service());

    QTemporaryDir tmpDir;
    QFileInfo fi(tmpDir.filePath("nonexistent_after_init.mp4"));
    // Access parseFromFile via the existing test infrastructure pattern
    // parseFromFile is private but we can test via getMovieInfo which calls it
    QUrl url = QUrl::fromLocalFile(fi.absoluteFilePath());
    MovieInfo info = service()->getMovieInfo(url);
    EXPECT_FALSE(info.valid);
}

// === initThumb tests ===

// B1: initThumb with no libffmpegthumbnailer.so available — m_bInitThumb stays false
TEST_F(MovieServiceInitTest, InitThumb_NoLibraryAvailable_StaysUninitialized)
{
    // Stub libPath to return a name that won't resolve any library
    stub.set_lamda(get_private_fun::MovieServicelibPath(),
                   [](MovieService *, const QString &strlib) -> QString {
                       return "libnonexistent_thumb_library.so";
                   });

    call_private_fun::MovieServiceinitThumb(*service());

    // m_bInitThumb should remain false since the library can't be loaded
    bool initThumb = access_private_field::MovieServicem_bInitThumb(*service());
    EXPECT_FALSE(initThumb);
}

// B2: initThumb does not crash even when library is missing
TEST_F(MovieServiceInitTest, InitThumb_MissingLibrary_DoesNotCrash)
{
    stub.set_lamda(get_private_fun::MovieServicelibPath(),
                   [](MovieService *, const QString &) -> QString {
                       return "libdefinitely_missing.so";
                   });

    EXPECT_NO_THROW({
        call_private_fun::MovieServiceinitThumb(*service());
    });
}

// B3: initThumb with a real (but empty) .so file — library loads but functions don't resolve
TEST_F(MovieServiceInitTest, InitThumb_EmptySoFile_FunctionsNotResolved)
{
    // Create a fake .so file that exists but has no symbols
    QTemporaryDir tmpDir;
    QString fakeSoPath = tmpDir.filePath("libfake_thumbnailer.so");
    QFile fakeSo(fakeSoPath);
    ASSERT_TRUE(fakeSo.open(QIODevice::WriteOnly));
    fakeSo.write("not a real shared library");
    fakeSo.close();

    // Set LD_LIBRARY_PATH so libPath finds our fake .so
    qputenv("LD_LIBRARY_PATH", tmpDir.path().toLocal8Bit());

    call_private_fun::MovieServiceinitThumb(*service());

    // m_bInitThumb should be false because function pointers won't resolve
    bool initThumb = access_private_field::MovieServicem_bInitThumb(*service());
    EXPECT_FALSE(initThumb);

    qunsetenv("LD_LIBRARY_PATH");
}
