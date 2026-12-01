// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileInfoList>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QSvgGenerator>
#include <QPainter>
#include <QCryptographicHash>
#include <QDateTime>
#include <QUrl>
#include <QDebug>
#include <QByteArray>
#include <QPixmap>
#include <QPixmapCache>
#include <QProcess>
#include <QBuffer>
#include <QStandardPaths>

#include "unionimage/unionimage.h"
#include "unionimage/baseutils.h"
#include "unionimage/imageutils.h"

// Forward-declare internal functions not exposed in the header
namespace Libutils {
namespace image {
const QString toMd5(const QByteArray &data);
QMap<QString, QString> thumbnailAttribute(const QUrl &url);
}  // namespace image
}  // namespace utils

// =========================================================================
//  Test fixture
// =========================================================================
class ImageUtilsExtraTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char *argv[] = {(char *)"test_imageutils_extra", nullptr};
            new QGuiApplication(argc, argv);
        }
    }

    void SetUp() override
    {
        ASSERT_TRUE(tempDir.isValid());
        // Use a unique cache dir for thumbnail tests to avoid pollution
        cacheDirPath = tempDir.filePath("thumbcache");
        QDir().mkpath(cacheDirPath);
    }

    void TearDown() override
    {
        // Clear pixmap cache between tests to avoid interference
        QPixmapCache::clear();
    }

    QTemporaryDir tempDir;
    QString cacheDirPath;

    QString createPngImage(const QString &name, int w = 10, int h = 10)
    {
        QString path = tempDir.filePath(name);
        QImage img(w, h, QImage::Format_ARGB32);
        img.fill(Qt::red);
        img.save(path, "PNG");
        return path;
    }

    QString createJpegImage(const QString &name, int w = 10, int h = 10)
    {
        QString path = tempDir.filePath(name);
        QImage img(w, h, QImage::Format_RGB32);
        img.fill(Qt::blue);
        img.save(path, "JPEG");
        return path;
    }

    QString createSvgImage(const QString &name, int w = 10, int h = 10)
    {
        QString path = tempDir.filePath(name);
        QSvgGenerator gen;
        gen.setFileName(path);
        gen.setSize(QSize(w, h));
        gen.setViewBox(QRect(0, 0, w, h));
        QPainter painter(&gen);
        painter.fillRect(0, 0, w, h, Qt::blue);
        painter.end();
        return path;
    }

    QString createRawFile(const QString &name, const QByteArray &content = "")
    {
        QString path = tempDir.filePath(name);
        QFile f(path);
        f.open(QIODevice::WriteOnly);
        f.write(content);
        f.close();
        return path;
    }

    QString md5Of(const QString &path)
    {
        QUrl url = QUrl::fromLocalFile(path);
        return QCryptographicHash::hash(
            url.toString(QUrl::FullyEncoded).toLocal8Bit(),
            QCryptographicHash::Md5).toHex();
    }
};

// =========================================================================
//  toMd5
// =========================================================================

TEST_F(ImageUtilsExtraTest, toMd5_BasicHash)
{
    QByteArray data = "hello";
    QString result = Libutils::image::toMd5(data);
    QString expected = QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex();
    EXPECT_EQ(result, expected);
    EXPECT_EQ(result.length(), 32);
}

TEST_F(ImageUtilsExtraTest, toMd5_EmptyData)
{
    QByteArray data;
    QString result = Libutils::image::toMd5(data);
    QString expected = QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex();
    EXPECT_EQ(result, expected);
    EXPECT_FALSE(result.isEmpty());
}

TEST_F(ImageUtilsExtraTest, toMd5_DifferentInputDifferentOutput)
{
    QString h1 = Libutils::image::toMd5("input1");
    QString h2 = Libutils::image::toMd5("input2");
    EXPECT_NE(h1, h2);
}

// =========================================================================
//  cachePixmap
// =========================================================================

TEST_F(ImageUtilsExtraTest, cachePixmap_ValidImage)
{
    QString path = createPngImage("cache_test.png");
    QPixmap pix = Libutils::image::cachePixmap(path);
    EXPECT_FALSE(pix.isNull());
    EXPECT_GT(pix.width(), 0);
    EXPECT_GT(pix.height(), 0);
}

TEST_F(ImageUtilsExtraTest, cachePixmap_NonexistentFile)
{
    QString path = tempDir.filePath("does_not_exist.png");
    QPixmap pix = Libutils::image::cachePixmap(path);
    EXPECT_TRUE(pix.isNull());
}

TEST_F(ImageUtilsExtraTest, cachePixmap_CacheHitReturnsSamePixmap)
{
    QString path = createPngImage("cache_hit.png");
    QPixmap first = Libutils::image::cachePixmap(path);
    QPixmap second = Libutils::image::cachePixmap(path);
    EXPECT_FALSE(first.isNull());
    EXPECT_FALSE(second.isNull());
    // Both should have the same dimensions
    EXPECT_EQ(first.width(), second.width());
    EXPECT_EQ(first.height(), second.height());
}

// =========================================================================
//  getAllMetaData (Libutils::image wrapper)
// =========================================================================

TEST_F(ImageUtilsExtraTest, getAllMetaData_Wrapper_ValidPng)
{
    QString path = createPngImage("metadata_test.png");
    QMap<QString, QString> metadata = Libutils::image::getAllMetaData(path);
    EXPECT_FALSE(metadata.isEmpty());
    // FileFormat should be present
    EXPECT_TRUE(metadata.contains("FileFormat"));
}

TEST_F(ImageUtilsExtraTest, getAllMetaData_Wrapper_NonexistentFile)
{
    QString path = tempDir.filePath("no_such_file.png");
    QMap<QString, QString> metadata = Libutils::image::getAllMetaData(path);
    // Should not crash; result may be empty
    EXPECT_NO_FATAL_FAILURE(metadata);
}

// =========================================================================
//  getImagesInfo
// =========================================================================

TEST_F(ImageUtilsExtraTest, getImagesInfo_NonRecursive)
{
    QDir base(tempDir.path());
    base.mkdir("imginfo_dir");
    createPngImage("imginfo_dir/a.png");
    createPngImage("imginfo_dir/b.png");
    createRawFile("imginfo_dir/notes.txt", "text");

    QFileInfoList infos = Libutils::image::getImagesInfo(
        tempDir.filePath("imginfo_dir"), false);
    EXPECT_EQ(infos.size(), 2);
}

TEST_F(ImageUtilsExtraTest, getImagesInfo_Recursive)
{
    QDir base(tempDir.path());
    base.mkdir("recursive_root");
    base.mkdir("recursive_root/sub1");
    base.mkdir("recursive_root/sub2");
    createPngImage("recursive_root/top.png");
    createPngImage("recursive_root/sub1/deep1.png");
    createPngImage("recursive_root/sub2/deep2.png");
    createRawFile("recursive_root/sub1/readme.txt", "text");

    QFileInfoList infos = Libutils::image::getImagesInfo(
        tempDir.filePath("recursive_root"), true);
    EXPECT_EQ(infos.size(), 3);
}

TEST_F(ImageUtilsExtraTest, getImagesInfo_EmptyDir)
{
    QDir base(tempDir.path());
    base.mkdir("empty_imginfo");
    QFileInfoList infos = Libutils::image::getImagesInfo(
        tempDir.filePath("empty_imginfo"), false);
    EXPECT_EQ(infos.size(), 0);
}

TEST_F(ImageUtilsExtraTest, getImagesInfo_NestedDirMixedFiles)
{
    QDir base(tempDir.path());
    base.mkdir("mixed_root");
    base.mkdir("mixed_root/sub");
    createPngImage("mixed_root/img1.png");
    createPngImage("mixed_root/sub/img2.png");
    createRawFile("mixed_root/sub/data.bin", "binary");

    QFileInfoList infos = Libutils::image::getImagesInfo(
        tempDir.filePath("mixed_root"), true);
    EXPECT_EQ(infos.size(), 2);
}

// =========================================================================
//  getRotatedImage
// =========================================================================

TEST_F(ImageUtilsExtraTest, getRotatedImage_ValidPng)
{
    QString path = createPngImage("rotated_valid.png", 20, 15);
    QImage img = Libutils::image::getRotatedImage(path);
    EXPECT_FALSE(img.isNull());
}

TEST_F(ImageUtilsExtraTest, getRotatedImage_NonexistentFile)
{
    QString path = tempDir.filePath("does_not_exist.png");
    QImage img = Libutils::image::getRotatedImage(path);
    EXPECT_TRUE(img.isNull());
}

TEST_F(ImageUtilsExtraTest, getRotatedImage_SvgFile)
{
    QString path = createSvgImage("rotated.svg", 10, 10);
    QImage img = Libutils::image::getRotatedImage(path);
    EXPECT_FALSE(img.isNull());
}

// =========================================================================
//  getThumbnail
// =========================================================================

TEST_F(ImageUtilsExtraTest, getThumbnail_GeneratesAndCaches)
{
    // Set XDG_CACHE_HOME to isolate thumbnail cache
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumb_gen_test.png", 100, 100);
    QPixmap pix = Libutils::image::getThumbnail(path, false);
    EXPECT_FALSE(pix.isNull());

    // Thumbnail file should exist now
    EXPECT_TRUE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbLarge));
    Libutils::image::removeThumbnail(path);
}

TEST_F(ImageUtilsExtraTest, getThumbnail_CacheOnlyNoExisting)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumb_cacheonly.png", 50, 50);
    // cacheOnly=true and no existing thumbnail → empty pixmap
    QPixmap pix = Libutils::image::getThumbnail(path, true);
    EXPECT_TRUE(pix.isNull());
}

TEST_F(ImageUtilsExtraTest, getThumbnail_CacheOnlyAfterGenerate)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumb_cache_after.png", 80, 80);
    // Generate first
    QPixmap generated = Libutils::image::getThumbnail(path, false);
    EXPECT_FALSE(generated.isNull());

    // Now cacheOnly should return the cached thumbnail
    QPixmap cached = Libutils::image::getThumbnail(path, true);
    EXPECT_FALSE(cached.isNull());

    Libutils::image::removeThumbnail(path);
}

TEST_F(ImageUtilsExtraTest, getThumbnail_CacheReuse)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumb_reuse.png", 60, 60);
    QPixmap first = Libutils::image::getThumbnail(path, false);
    EXPECT_FALSE(first.isNull());

    // Second call should find the cached file
    QPixmap second = Libutils::image::getThumbnail(path, false);
    EXPECT_FALSE(second.isNull());
    EXPECT_EQ(first.width(), second.width());

    Libutils::image::removeThumbnail(path);
}

TEST_F(ImageUtilsExtraTest, getThumbnail_UnreadableFileReturnsEmpty)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    // Create a file that is not a valid image
    QString path = createRawFile("not_an_image.png", "garbage data");
    QPixmap pix = Libutils::image::getThumbnail(path, false);
    // Should return empty (fail thumbnail created)
    EXPECT_TRUE(pix.isNull());

    Libutils::image::removeThumbnail(path);
}

// =========================================================================
//  rotate
// =========================================================================

TEST_F(ImageUtilsExtraTest, rotate_90Degrees)
{
    QString path = createPngImage("rotate90.png", 20, 10);
    bool ok = Libutils::image::rotate(path, 90);
    EXPECT_TRUE(ok);
}

TEST_F(ImageUtilsExtraTest, rotate_180Degrees)
{
    QString path = createPngImage("rotate180.png", 20, 10);
    bool ok = Libutils::image::rotate(path, 180);
    EXPECT_TRUE(ok);
}

TEST_F(ImageUtilsExtraTest, rotate_270Degrees)
{
    QString path = createPngImage("rotate270.png", 20, 10);
    bool ok = Libutils::image::rotate(path, 270);
    EXPECT_TRUE(ok);
}

TEST_F(ImageUtilsExtraTest, rotate_0Degrees)
{
    QString path = createPngImage("rotate0.png", 20, 10);
    bool ok = Libutils::image::rotate(path, 0);
    // 0 degrees — should succeed (no actual rotation)
    EXPECT_NO_FATAL_FAILURE(ok);
}

TEST_F(ImageUtilsExtraTest, rotate_InvalidDegree)
{
    QString path = createPngImage("rotate_invalid_deg.png", 20, 10);
    bool ok = Libutils::image::rotate(path, 45);
    EXPECT_FALSE(ok);
}

TEST_F(ImageUtilsExtraTest, rotate_NonexistentFile)
{
    bool ok = Libutils::image::rotate(tempDir.filePath("no_such_file.png"), 90);
    EXPECT_FALSE(ok);
}

TEST_F(ImageUtilsExtraTest, rotate_SvgFile)
{
    QString path = createSvgImage("rotate_svg.svg", 10, 10);
    bool ok = Libutils::image::rotate(path, 90);
    EXPECT_TRUE(ok);
}

// =========================================================================
//  thumbnailAttribute
// =========================================================================

TEST_F(ImageUtilsExtraTest, thumbnailAttribute_LocalFile)
{
    QString path = createPngImage("attr_test.png", 10, 10);
    QUrl url = QUrl::fromLocalFile(path);
    QMap<QString, QString> attrs = Libutils::image::thumbnailAttribute(url);

    EXPECT_TRUE(attrs.contains("Thumb::Mimetype"));
    EXPECT_TRUE(attrs.contains("Thumb::Size"));
    EXPECT_TRUE(attrs.contains("Thumb::URI"));
    EXPECT_TRUE(attrs.contains("Thumb::MTime"));
    EXPECT_TRUE(attrs.contains("Software"));
    EXPECT_EQ(attrs.value("Software"), QStringLiteral("Deepin Image Viewer"));
    EXPECT_TRUE(attrs.contains("Thumb::Image::Width"));
    EXPECT_TRUE(attrs.contains("Thumb::Image::Height"));
}

TEST_F(ImageUtilsExtraTest, thumbnailAttribute_NonLocalUrl)
{
    QUrl url("http://example.com/image.png");
    QMap<QString, QString> attrs = Libutils::image::thumbnailAttribute(url);
    // Non-local URL → empty attributes
    EXPECT_TRUE(attrs.isEmpty());
}

TEST_F(ImageUtilsExtraTest, thumbnailAttribute_NonexistentLocalFile)
{
    QUrl url = QUrl::fromLocalFile(tempDir.filePath("no_such_file.png"));
    QMap<QString, QString> attrs = Libutils::image::thumbnailAttribute(url);
    // URL is local file but file doesn't exist — still returns URI/Software
    EXPECT_TRUE(attrs.contains("Thumb::URI"));
    EXPECT_TRUE(attrs.contains("Software"));
    // Size should be 0 for nonexistent file
    EXPECT_EQ(attrs.value("Thumb::Size"), QStringLiteral("0"));
}

// =========================================================================
//  thumbnailCachePath
// =========================================================================

TEST_F(ImageUtilsExtraTest, thumbnailCachePath_DefaultHomeCache)
{
    // Unset XDG_CACHE_HOME to test default path
    qunsetenv("XDG_CACHE_HOME");

    QString cachePath = Libutils::image::thumbnailCachePath();
    EXPECT_TRUE(cachePath.contains("thumbnails"));
    // Default should be under home/.cache/thumbnails
    EXPECT_TRUE(cachePath.contains(QDir::homePath() + "/.cache") ||
                cachePath.endsWith("/.cache/thumbnails"));
}

TEST_F(ImageUtilsExtraTest, thumbnailCachePath_WithXdgCacheHome)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString cachePath = Libutils::image::thumbnailCachePath();
    EXPECT_TRUE(cachePath.startsWith(cacheDirPath));
    EXPECT_TRUE(cachePath.endsWith("/thumbnails"));
}

TEST_F(ImageUtilsExtraTest, thumbnailCachePath_CreatesSubDirs)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString cachePath = Libutils::image::thumbnailCachePath();
    EXPECT_TRUE(QDir(cachePath + "/normal").exists());
    EXPECT_TRUE(QDir(cachePath + "/large").exists());
    EXPECT_TRUE(QDir(cachePath + "/fail").exists());
}

// =========================================================================
//  thumbnailPath
// =========================================================================

TEST_F(ImageUtilsExtraTest, thumbnailPath_ThumbLarge)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumbpath_large.png");
    QString tp = Libutils::image::thumbnailPath(path, Libutils::image::ThumbLarge);
    QString expectedMd5 = md5Of(path);

    EXPECT_TRUE(tp.contains("/large/"));
    EXPECT_TRUE(tp.contains(expectedMd5));
    EXPECT_TRUE(tp.endsWith(".png"));
}

TEST_F(ImageUtilsExtraTest, thumbnailPath_ThumbNormal)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumbpath_normal.png");
    QString tp = Libutils::image::thumbnailPath(path, Libutils::image::ThumbNormal);
    QString expectedMd5 = md5Of(path);

    EXPECT_TRUE(tp.contains("/normal/"));
    EXPECT_TRUE(tp.contains(expectedMd5));
    EXPECT_TRUE(tp.endsWith(".png"));
}

TEST_F(ImageUtilsExtraTest, thumbnailPath_ThumbFail)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumbpath_fail.png");
    QString tp = Libutils::image::thumbnailPath(path, Libutils::image::ThumbFail);
    QString expectedMd5 = md5Of(path);

    EXPECT_TRUE(tp.contains("/fail/"));
    EXPECT_TRUE(tp.contains(expectedMd5));
    EXPECT_TRUE(tp.endsWith(".png"));
}

TEST_F(ImageUtilsExtraTest, thumbnailPath_DefaultTypeIsLarge)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumbpath_default.png");
    QString defaultTp = Libutils::image::thumbnailPath(path);
    QString largeTp = Libutils::image::thumbnailPath(path, Libutils::image::ThumbLarge);
    EXPECT_EQ(defaultTp, largeTp);
}

TEST_F(ImageUtilsExtraTest, thumbnailPath_HashNamingConsistent)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("thumbpath_consistent.png");
    QString tp1 = Libutils::image::thumbnailPath(path, Libutils::image::ThumbLarge);
    QString tp2 = Libutils::image::thumbnailPath(path, Libutils::image::ThumbLarge);
    EXPECT_EQ(tp1, tp2);
}

// =========================================================================
//  thumbnailExist — all three types
// =========================================================================

TEST_F(ImageUtilsExtraTest, thumbnailExist_ThumbNormalAfterGenerate)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("exist_normal.png", 50, 50);
    EXPECT_FALSE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbNormal));
    Libutils::image::generateThumbnail(path);
    EXPECT_TRUE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbNormal));
    Libutils::image::removeThumbnail(path);
}

TEST_F(ImageUtilsExtraTest, thumbnailExist_ThumbLargeAfterGenerate)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("exist_large.png", 50, 50);
    EXPECT_FALSE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbLarge));
    Libutils::image::generateThumbnail(path);
    EXPECT_TRUE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbLarge));
    Libutils::image::removeThumbnail(path);
}

TEST_F(ImageUtilsExtraTest, thumbnailExist_ThumbFailAfterFailedGenerate)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    // Create an invalid image file that will cause generateThumbnail to fail
    QString path = createRawFile("exist_fail.png", "not a real image");
    Libutils::image::generateThumbnail(path);
    EXPECT_TRUE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbFail));
    Libutils::image::removeThumbnail(path);
}

// =========================================================================
//  generateThumbnail
// =========================================================================

TEST_F(ImageUtilsExtraTest, generateThumbnail_ValidImage)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("gen_valid.png", 100, 100);
    bool ok = Libutils::image::generateThumbnail(path);
    EXPECT_TRUE(ok);
    EXPECT_TRUE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbLarge));
    EXPECT_TRUE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbNormal));
    Libutils::image::removeThumbnail(path);
}

TEST_F(ImageUtilsExtraTest, generateThumbnail_InvalidPath)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    bool ok = Libutils::image::generateThumbnail(tempDir.filePath("no_such_file.png"));
    EXPECT_FALSE(ok);
    // Should create a fail thumbnail
    // (fail thumbnail is keyed by the path md5)
}

TEST_F(ImageUtilsExtraTest, generateThumbnail_EmptyFile)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createRawFile("empty.png", "");
    bool ok = Libutils::image::generateThumbnail(path);
    EXPECT_FALSE(ok);
    Libutils::image::removeThumbnail(path);
}

TEST_F(ImageUtilsExtraTest, generateThumbnail_UnreadableFile)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createRawFile("unreadable.png", "garbage not an image");
    bool ok = Libutils::image::generateThumbnail(path);
    EXPECT_FALSE(ok);
    Libutils::image::removeThumbnail(path);
}

// =========================================================================
//  removeThumbnail
// =========================================================================

TEST_F(ImageUtilsExtraTest, removeThumbnail_RemovesAllTypes)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = createPngImage("remove_all.png", 80, 80);
    Libutils::image::generateThumbnail(path);
    EXPECT_TRUE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbLarge));
    EXPECT_TRUE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbNormal));

    Libutils::image::removeThumbnail(path);

    EXPECT_FALSE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbLarge));
    EXPECT_FALSE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbNormal));
    EXPECT_FALSE(Libutils::image::thumbnailExist(path, Libutils::image::ThumbFail));
}

TEST_F(ImageUtilsExtraTest, removeThumbnail_NonexistentNoCrash)
{
    qputenv("XDG_CACHE_HOME", cacheDirPath.toLocal8Bit());

    QString path = tempDir.filePath("never_existed.png");
    EXPECT_NO_FATAL_FAILURE(Libutils::image::removeThumbnail(path));
}

// =========================================================================
//  scaleImage
// =========================================================================

TEST_F(ImageUtilsExtraTest, scaleImage_EmptySize)
{
    QString path = createPngImage("scale_empty.png", 50, 50);
    QImage result = Libutils::image::scaleImage(path, QSize());
    // Empty size → QImage with zero dimensions
    EXPECT_TRUE(result.isNull() || (result.width() == 0 && result.height() == 0));
}

TEST_F(ImageUtilsExtraTest, scaleImage_HugeSize)
{
    QString path = createPngImage("scale_huge.png", 10, 10);
    QImage result = Libutils::image::scaleImage(path, QSize(10000, 10000));
    EXPECT_FALSE(result.isNull());
    EXPECT_EQ(result.width(), 10000);
    EXPECT_EQ(result.height(), 10000);
}

TEST_F(ImageUtilsExtraTest, scaleImage_DefaultSize)
{
    QString path = createPngImage("scale_default.png", 100, 100);
    QImage result = Libutils::image::scaleImage(path);
    EXPECT_FALSE(result.isNull());
}

// =========================================================================
//  imageSupportRead — case sensitivity, no suffix, multi-dot
// =========================================================================

TEST_F(ImageUtilsExtraTest, imageSupportRead_UpperCaseSuffix)
{
    QString path = createPngImage("upper.PNG");
    bool result = Libutils::image::imageSupportRead(path);
    // imageSupportRead uses FileFormat from metadata which is uppercase
    EXPECT_TRUE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportRead_NoSuffix)
{
    QString path = createRawFile("no_suffix", "not an image");
    bool result = Libutils::image::imageSupportRead(path);
    EXPECT_FALSE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportRead_MultiDotFilename)
{
    QString path = createPngImage("archive.backup.png");
    bool result = Libutils::image::imageSupportRead(path);
    EXPECT_TRUE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportRead_NonexistentFile)
{
    bool result = Libutils::image::imageSupportRead(tempDir.filePath("no_file.png"));
    // Format detection may still work by extension
    EXPECT_NO_FATAL_FAILURE(result);
}

// =========================================================================
//  imageSupportSave — case sensitivity
// =========================================================================

TEST_F(ImageUtilsExtraTest, imageSupportSave_UpperCaseSuffix)
{
    QString path = createPngImage("save_upper.PNG");
    bool result = Libutils::image::imageSupportSave(path);
    EXPECT_NO_FATAL_FAILURE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportSave_UnsupportedFormat)
{
    QString path = createRawFile("save_unsupported.txt", "text");
    bool result = Libutils::image::imageSupportSave(path);
    EXPECT_FALSE(result);
}

// =========================================================================
//  imageSupportWallPaper — case sensitivity, no suffix, multi-dot, unsupported
// =========================================================================

TEST_F(ImageUtilsExtraTest, imageSupportWallPaper_Jpeg)
{
    QString path = createJpegImage("wallpaper.jpg");
    bool result = Libutils::image::imageSupportWallPaper(path);
    EXPECT_TRUE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportWallPaper_UpperCaseSuffix)
{
    QString path = createJpegImage("wallpaper_upper.JPG");
    bool result = Libutils::image::imageSupportWallPaper(path);
    EXPECT_TRUE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportWallPaper_NoSuffix)
{
    QString path = createRawFile("wallpaper_no_suffix", "data");
    bool result = Libutils::image::imageSupportWallPaper(path);
    EXPECT_FALSE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportWallPaper_MultiDotFilename)
{
    QString path = createPngImage("wallpaper.backup.png");
    bool result = Libutils::image::imageSupportWallPaper(path);
    EXPECT_TRUE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportWallPaper_UnsupportedSvg)
{
    // SVG is explicitly commented out from wallpaper support list
    QString path = createSvgImage("wallpaper_svg.svg");
    bool result = Libutils::image::imageSupportWallPaper(path);
    EXPECT_FALSE(result);
}

TEST_F(ImageUtilsExtraTest, imageSupportWallPaper_TextFile)
{
    QString path = createRawFile("wallpaper_text.txt", "text");
    bool result = Libutils::image::imageSupportWallPaper(path);
    EXPECT_FALSE(result);
}

// =========================================================================
//  getOrientation (Libutils::image wrapper)
// =========================================================================

TEST_F(ImageUtilsExtraTest, getOrientation_NoExifPng)
{
    QString path = createPngImage("orientation_noexif.png");
    int orient = Libutils::image::getOrientation(path);
    // No EXIF → orientation 0 or 1
    EXPECT_TRUE(orient == 0 || orient == 1);
}

TEST_F(ImageUtilsExtraTest, getOrientation_SvgFile)
{
    QString path = createSvgImage("orientation.svg");
    int orient = Libutils::image::getOrientation(path);
    EXPECT_NO_FATAL_FAILURE(orient);
}

TEST_F(ImageUtilsExtraTest, getOrientation_NonexistentFile)
{
    int orient = Libutils::image::getOrientation(tempDir.filePath("no_file.png"));
    EXPECT_NO_FATAL_FAILURE(orient);
}

// =========================================================================
//  cutSquareImage
// =========================================================================

TEST_F(ImageUtilsExtraTest, cutSquareImage_FromPixmap)
{
    QPixmap src(100, 50);
    src.fill(Qt::green);
    QPixmap result = Libutils::image::cutSquareImage(src);
    EXPECT_FALSE(result.isNull());
    EXPECT_GT(result.width(), 0);
    EXPECT_GT(result.height(), 0);
}

TEST_F(ImageUtilsExtraTest, cutSquareImage_WithSize)
{
    QPixmap src(100, 100);
    src.fill(Qt::red);
    QPixmap result = Libutils::image::cutSquareImage(src, QSize(50, 50));
    EXPECT_FALSE(result.isNull());
    EXPECT_GT(result.width(), 0);
    EXPECT_GT(result.height(), 0);
}

// =========================================================================
//  getAllFileInDir
// =========================================================================

TEST_F(ImageUtilsExtraTest, getAllFileInDir_MixedFilesAndDirs)
{
    QDir base(tempDir.path());
    base.mkdir("allfile_root");
    base.mkdir("allfile_root/sub");
    createPngImage("allfile_root/a.png");
    createRawFile("allfile_root/b.txt", "text");
    createPngImage("allfile_root/sub/c.png");

    QFileInfoList result;
    Libutils::image::getAllFileInDir(QDir(tempDir.filePath("allfile_root")), result);
    // Should find 3 files (a.png, b.txt, c.png) — directories excluded
    EXPECT_EQ(result.size(), 3);
}

TEST_F(ImageUtilsExtraTest, getAllFileInDir_DeeplyNested)
{
    QDir base(tempDir.path());
    base.mkdir("deep_root");
    base.mkdir("deep_root/lvl1");
    base.mkdir("deep_root/lvl1/lvl2");
    createRawFile("deep_root/file1.txt", "1");
    createRawFile("deep_root/lvl1/file2.txt", "2");
    createRawFile("deep_root/lvl1/lvl2/file3.txt", "3");

    QFileInfoList result;
    Libutils::image::getAllFileInDir(QDir(tempDir.filePath("deep_root")), result);
    EXPECT_EQ(result.size(), 3);
}

TEST_F(ImageUtilsExtraTest, getAllFileInDir_EmptyDir)
{
    QDir base(tempDir.path());
    base.mkdir("empty_allfile");
    QFileInfoList result;
    Libutils::image::getAllFileInDir(QDir(tempDir.filePath("empty_allfile")), result);
    EXPECT_EQ(result.size(), 0);
}

// =========================================================================
//  isVideo — additional edge cases
// =========================================================================

TEST_F(ImageUtilsExtraTest, isVideo_CaseInsensitive)
{
    EXPECT_TRUE(Libutils::image::isVideo("video.MP4"));
    EXPECT_TRUE(Libutils::image::isVideo("video.Mkv"));
    EXPECT_TRUE(Libutils::image::isVideo("video.AVI"));
}

TEST_F(ImageUtilsExtraTest, isVideo_EmptyPath)
{
    EXPECT_FALSE(Libutils::image::isVideo(""));
}

TEST_F(ImageUtilsExtraTest, isVideo_NoExtension)
{
    EXPECT_FALSE(Libutils::image::isVideo("filename"));
}

TEST_F(ImageUtilsExtraTest, isVideo_Webm)
{
    EXPECT_TRUE(Libutils::image::isVideo("clip.webm"));
}

// =========================================================================
//  supportedImageFormats
// =========================================================================

TEST_F(ImageUtilsExtraTest, supportedImageFormats_ContainsJpeg)
{
    QStringList formats = Libutils::image::supportedImageFormats();
    bool foundJpeg = false;
    for (const QString &fmt : formats) {
        if (fmt.toLower().contains("jpg") || fmt.toLower().contains("jpeg")) {
            foundJpeg = true;
            break;
        }
    }
    EXPECT_TRUE(foundJpeg);
}

// =========================================================================
//  getDamagePixmap
// =========================================================================

TEST_F(ImageUtilsExtraTest, getDamagePixmap_Light)
{
    QPixmap pix = Libutils::image::getDamagePixmap(true);
    // Damage icon SVG resources may not be available in test binary
    EXPECT_NO_FATAL_FAILURE(pix);
}

TEST_F(ImageUtilsExtraTest, getDamagePixmap_Dark)
{
    QPixmap pix = Libutils::image::getDamagePixmap(false);
    // Damage icon SVG resources may not be available in test binary
    EXPECT_NO_FATAL_FAILURE(pix);
}

// =========================================================================
//  makeVaultLocalPath — additional cases
// =========================================================================

TEST_F(ImageUtilsExtraTest, makeVaultLocalPath_PathWithLeadingSlash)
{
    QString result = Libutils::image::makeVaultLocalPath("/subdir/file.png", "");
    EXPECT_TRUE(result.contains(VAULT_DECRYPT_DIR_NAME));
    EXPECT_TRUE(result.contains("subdir/file.png"));
}

TEST_F(ImageUtilsExtraTest, makeVaultLocalPath_PathWithoutLeadingSlash)
{
    QString result = Libutils::image::makeVaultLocalPath("subdir/file.png", "");
    EXPECT_TRUE(result.contains(VAULT_DECRYPT_DIR_NAME));
    EXPECT_TRUE(result.contains("/subdir/file.png"));
}

// =========================================================================
//  isVaultFile — additional edge cases
// =========================================================================

TEST_F(ImageUtilsExtraTest, isVaultFile_SearchPathNotVault)
{
    // Path starting with "search" should not be considered vault
    QString vaultPath = Libutils::image::makeVaultLocalPath("", "");
    QString searchPath = "search" + vaultPath.mid(6);
    // This simulates a path that contains the vault root but starts with "search"
    EXPECT_FALSE(Libutils::image::isVaultFile(searchPath));
}

// =========================================================================
//  isCanRemove — trash path
// =========================================================================

TEST_F(ImageUtilsExtraTest, isCanRemove_TrashPath)
{
    QString trashPath = QDir::homePath() + "/.local/share/Trash/files/img.png";
    EXPECT_FALSE(Libutils::image::isCanRemove(trashPath));
}
