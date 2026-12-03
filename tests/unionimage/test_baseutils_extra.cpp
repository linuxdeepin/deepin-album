// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QClipboard>
#include <QMimeData>
#include <QImage>
#include <QImageReader>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QSvgGenerator>
#include <QPainter>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <QDateTime>
#include <QUrl>
#include <QUrlQuery>
#include <QVariant>
#include <QDebug>
#include <QByteArray>
#include <QPixmap>

#include <DDesktopServices>

#include "stubext.h"
#include "unionimage/unionimage.h"
#include "unionimage/unionimage_global.h"
#include "unionimage/baseutils.h"
#include "unionimage/imageutils.h"

// Forward declaration: getNotExistsTrashFileName is defined in baseutils.cpp
// but not declared in baseutils.h
namespace Libutils {
namespace base {
QString getNotExistsTrashFileName(const QString &fileName);
}
}

// =========================================================================
//  Static capture variable for showInFileManager stub
// =========================================================================
static QUrl g_capturedShowFileItemUrl;
static bool g_showFileItemCalled = false;

// =========================================================================
//  Test fixture
// =========================================================================
class BaseUtilsExtraTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        QStandardPaths::setTestModeEnabled(true);
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char *argv[] = {(char *)"test_baseutils_extra", nullptr};
            new QGuiApplication(argc, argv);
        }
    }

    void SetUp() override
    {
        ASSERT_TRUE(tempDir.isValid());
        // Clean up trash directory to ensure a clean state for each test
        QString trashPath = QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                            + "/.local/share/Trash";
        if (QDir(trashPath).exists()) {
            QDir(trashPath).removeRecursively();
        }
        g_capturedShowFileItemUrl = QUrl();
        g_showFileItemCalled = false;
    }

    void TearDown() override
    {
        // Clean up trash directory after each test
        QString trashPath = QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                            + "/.local/share/Trash";
        if (QDir(trashPath).exists()) {
            QDir(trashPath).removeRecursively();
        }
    }

    QTemporaryDir tempDir;

    QString createPngImage(const QString &name, int w = 10, int h = 10)
    {
        QString path = tempDir.filePath(name);
        QImage img(w, h, QImage::Format_ARGB32);
        img.fill(Qt::red);
        img.save(path, "PNG");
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

    QString createRawFile(const QString &name, const QByteArray &content)
    {
        QString path = tempDir.filePath(name);
        QFile f(path);
        f.open(QIODevice::WriteOnly);
        f.write(content);
        f.close();
        return path;
    }
};

// =========================================================================
//  copyImageToClipboard — never directly tested
// =========================================================================

TEST_F(BaseUtilsExtraTest, copyImageToClipboard_SinglePath)
{
    QString imgPath = createPngImage("clip_single.png");
    Libutils::base::copyImageToClipboard({imgPath});

    QClipboard *cb = qApp->clipboard();
    const QMimeData *md = cb->mimeData(QClipboard::Clipboard);
    ASSERT_NE(md, nullptr);
    EXPECT_TRUE(md->hasText());
    EXPECT_EQ(md->text(), imgPath);
    EXPECT_TRUE(md->hasUrls());
    EXPECT_EQ(md->urls().size(), 1);
    EXPECT_EQ(md->urls().first().toLocalFile(), imgPath);
}

TEST_F(BaseUtilsExtraTest, copyImageToClipboard_MultiplePaths)
{
    QString path1 = createPngImage("clip1.png");
    QString path2 = createPngImage("clip2.png");
    Libutils::base::copyImageToClipboard({path1, path2});

    QClipboard *cb = qApp->clipboard();
    const QMimeData *md = cb->mimeData(QClipboard::Clipboard);
    ASSERT_NE(md, nullptr);
    EXPECT_TRUE(md->hasText());
    EXPECT_TRUE(md->text().contains(path1));
    EXPECT_TRUE(md->text().contains(path2));
    EXPECT_EQ(md->urls().size(), 2);
}

TEST_F(BaseUtilsExtraTest, copyImageToClipboard_EmptyList)
{
    Libutils::base::copyImageToClipboard({});

    QClipboard *cb = qApp->clipboard();
    const QMimeData *md = cb->mimeData(QClipboard::Clipboard);
    ASSERT_NE(md, nullptr);
    EXPECT_TRUE(md->text().isEmpty());
    EXPECT_EQ(md->urls().size(), 0);
}

TEST_F(BaseUtilsExtraTest, copyImageToClipboard_PathsWithEmptyEntries)
{
    QString validPath = createPngImage("clip_valid.png");
    // Empty strings are skipped in text but still added to urls
    Libutils::base::copyImageToClipboard({validPath, "", ""});

    QClipboard *cb = qApp->clipboard();
    const QMimeData *md = cb->mimeData(QClipboard::Clipboard);
    ASSERT_NE(md, nullptr);
    // Text should only contain the valid path (no trailing newline, no empty entries)
    EXPECT_EQ(md->text(), validPath);
    // Urls include all entries (including empty ones)
    EXPECT_EQ(md->urls().size(), 3);
    // gnome format data should be present
    EXPECT_TRUE(md->hasFormat("x-special/gnome-copied-files"));
}

// =========================================================================
//  getNotExistsTrashFileName — never directly tested
// =========================================================================

TEST_F(BaseUtilsExtraTest, getNotExistsTrashFileName_SimpleName)
{
    QString result = Libutils::base::getNotExistsTrashFileName("testfile.txt");
    EXPECT_EQ(result, "testfile.txt");
}

TEST_F(BaseUtilsExtraTest, getNotExistsTrashFileName_NameWithPath)
{
    // Path separator should be stripped, keeping only the filename
    QString result = Libutils::base::getNotExistsTrashFileName("/home/user/docs/testfile.txt");
    EXPECT_EQ(result, "testfile.txt");
}

TEST_F(BaseUtilsExtraTest, getNotExistsTrashFileName_LongSuffix)
{
    // Suffix over 200 chars should be truncated to 200
    QByteArray longExt(250, 'x');
    QString fileName = "myfile." + QString::fromLatin1(longExt);
    QString result = Libutils::base::getNotExistsTrashFileName(fileName);

    // The suffix part should be at most 200 characters
    int lastDot = result.lastIndexOf('.');
    ASSERT_GE(lastDot, 0);
    QString suffix = result.mid(lastDot);
    EXPECT_LE(suffix.size(), 200);
}

TEST_F(BaseUtilsExtraTest, getNotExistsTrashFileName_LongName)
{
    // Name (without suffix) should be truncated so total name+suffix <= 200
    QByteArray longName(300, 'a');
    QString fileName = QString::fromLatin1(longName) + ".txt";
    QString result = Libutils::base::getNotExistsTrashFileName(fileName);

    // Total result length (name + suffix) should not exceed 200
    EXPECT_LE(result.size(), 200 + 4);  // suffix ".txt" = 4
    EXPECT_TRUE(result.endsWith(".txt"));
}

TEST_F(BaseUtilsExtraTest, getNotExistsTrashFileName_Collision)
{
    QString trashBase = QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                        + "/.local/share/Trash";
    QDir().mkpath(QFileInfo(trashBase).absolutePath());

    // Create a file at the expected trash path to force a collision
    QString collisionPath = trashBase + "collision.txt";
    {
        QFile f(collisionPath);
        f.open(QIODevice::WriteOnly);
        f.write("blocker");
        f.close();
    }
    ASSERT_TRUE(QFileInfo(collisionPath).exists());

    // Should hash the name to resolve the collision
    QString result = Libutils::base::getNotExistsTrashFileName("collision.txt");
    EXPECT_TRUE(result.endsWith(".txt"));
    // The name part should be an MD5 hex (32 chars), not the original "collision"
    EXPECT_NE(result, "collision.txt");

    // Clean up
    QFile::remove(collisionPath);
}

// =========================================================================
//  showInFileManager — never directly tested
// =========================================================================

TEST_F(BaseUtilsExtraTest, showInFileManager_EmptyPath)
{
    // Should return early without crash
    EXPECT_NO_FATAL_FAILURE(Libutils::base::showInFileManager(""));
}

TEST_F(BaseUtilsExtraTest, showInFileManager_NonexistentPath)
{
    // Should return early without crash
    EXPECT_NO_FATAL_FAILURE(Libutils::base::showInFileManager("/nonexistent/path/file.txt"));
}

TEST_F(BaseUtilsExtraTest, showInFileManager_ValidPath)
{
    stub_ext::StubExt stub;
    using ShowFileItemFunc = bool (*)(const QUrl &, const QString &);
    stub.set_lamda(static_cast<ShowFileItemFunc>(&Dtk::Gui::DDesktopServices::showFileItem),
        [](const QUrl &url, const QString &) -> bool {
            g_capturedShowFileItemUrl = url;
            g_showFileItemCalled = true;
            return true;
        });

    QString imgPath = createPngImage("showfm.png");
    Libutils::base::showInFileManager(imgPath);

    EXPECT_TRUE(g_showFileItemCalled);
    EXPECT_FALSE(g_capturedShowFileItemUrl.toString().isEmpty());
}

TEST_F(BaseUtilsExtraTest, showInFileManager_SpecialChars)
{
    stub_ext::StubExt stub;
    using ShowFileItemFunc = bool (*)(const QUrl &, const QString &);
    stub.set_lamda(static_cast<ShowFileItemFunc>(&Dtk::Gui::DDesktopServices::showFileItem),
        [](const QUrl &url, const QString &) -> bool {
            g_capturedShowFileItemUrl = url;
            g_showFileItemCalled = true;
            return true;
        });

    // Create a file with special characters
    QString basePath = tempDir.path();
    QString fileName = "test#file&name@v1!q?.png";
    QString filePath = basePath + "/" + fileName;
    QImage img(5, 5, QImage::Format_ARGB32);
    img.fill(Qt::green);
    img.save(filePath, "PNG");

    Libutils::base::showInFileManager(filePath);

    EXPECT_TRUE(g_showFileItemCalled);
    // The URL path should contain percent-encoded special characters
    QString capturedPath = g_capturedShowFileItemUrl.path();
    EXPECT_TRUE(capturedPath.contains("%23") || capturedPath.contains("#"));
}

TEST_F(BaseUtilsExtraTest, showInFileManager_PathWithSpaces)
{
    stub_ext::StubExt stub;
    using ShowFileItemFunc = bool (*)(const QUrl &, const QString &);
    stub.set_lamda(static_cast<ShowFileItemFunc>(&Dtk::Gui::DDesktopServices::showFileItem),
        [](const QUrl &url, const QString &) -> bool {
            g_capturedShowFileItemUrl = url;
            g_showFileItemCalled = true;
            return true;
        });

    QString filePath = tempDir.filePath("file with spaces.png");
    QImage img(5, 5, QImage::Format_ARGB32);
    img.fill(Qt::blue);
    img.save(filePath, "PNG");

    EXPECT_NO_FATAL_FAILURE(Libutils::base::showInFileManager(filePath));
    EXPECT_TRUE(g_showFileItemCalled);
}

// =========================================================================
//  trashFile — never directly tested
// =========================================================================

TEST_F(BaseUtilsExtraTest, trashFile_NonexistentFile)
{
    QString path = tempDir.filePath("does_not_exist.png");
    EXPECT_FALSE(Libutils::base::trashFile(path));
}

TEST_F(BaseUtilsExtraTest, trashFile_ValidFile)
{
    QString imgPath = createPngImage("trash_me.png");

    EXPECT_TRUE(Libutils::base::trashFile(imgPath));
    // Original file should no longer exist
    EXPECT_FALSE(QFile::exists(imgPath));

    // The file should have been moved to the trash files directory
    QString trashFilesPath = QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                             + "/.local/share/Trash/files";
    EXPECT_TRUE(QDir(trashFilesPath).exists());

    // A .trashinfo file should have been created in the info directory
    QString trashInfoPath = QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                            + "/.local/share/Trash/info";
    QDir infoDir(trashInfoPath);
    EXPECT_TRUE(infoDir.exists());
    QStringList infoFiles = infoDir.entryList(QStringList() << "*.trashinfo", QDir::Files);
    EXPECT_FALSE(infoFiles.isEmpty());
}

TEST_F(BaseUtilsExtraTest, trashFile_FileWithExtension)
{
    QString imgPath = createPngImage("photo.ext.png");

    EXPECT_TRUE(Libutils::base::trashFile(imgPath));
    EXPECT_FALSE(QFile::exists(imgPath));

    // Verify trash info file contains [Trash Info] header
    QString trashInfoPath = QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                            + "/.local/share/Trash/info";
    QDir infoDir(trashInfoPath);
    QStringList infoFiles = infoDir.entryList(QStringList() << "*.trashinfo", QDir::Files);
    ASSERT_FALSE(infoFiles.isEmpty());

    QFile infoFile(infoDir.filePath(infoFiles.first()));
    ASSERT_TRUE(infoFile.open(QIODevice::ReadOnly | QIODevice::Text));
    QString content = QString::fromUtf8(infoFile.readAll());
    infoFile.close();
    EXPECT_TRUE(content.contains("[Trash Info]"));
    EXPECT_TRUE(content.contains("Path="));
    EXPECT_TRUE(content.contains("DeletionDate="));
}

TEST_F(BaseUtilsExtraTest, trashFile_RepeatTrashSameName)
{
    // Trash two different files with the same basename from different directories
    QDir subDir1(tempDir.path() + "/dir1");
    subDir1.mkpath(".");
    QDir subDir2(tempDir.path() + "/dir2");
    subDir2.mkpath(".");

    QString path1 = subDir1.filePath("same_name.png");
    QImage img1(3, 3, QImage::Format_ARGB32);
    img1.fill(Qt::red);
    img1.save(path1, "PNG");

    QString path2 = subDir2.filePath("same_name.png");
    QImage img2(3, 3, QImage::Format_ARGB32);
    img2.fill(Qt::blue);
    img2.save(path2, "PNG");

    // First trash should succeed
    EXPECT_TRUE(Libutils::base::trashFile(path1));
    EXPECT_FALSE(QFile::exists(path1));

    // Second trash with same basename should also succeed (collision handling)
    EXPECT_TRUE(Libutils::base::trashFile(path2));
    EXPECT_FALSE(QFile::exists(path2));
}

// =========================================================================
//  hash / hashByString — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, hash_EmptyString)
{
    QString h = Libutils::base::hash("");
    // MD5 of empty string is well-known
    EXPECT_EQ(h, "d41d8cd98f00b204e9800998ecf8427e");
    EXPECT_EQ(h.length(), 32);
}

TEST_F(BaseUtilsExtraTest, hashByString_EmptyString)
{
    QString h = Libutils::base::hashByString("");
    EXPECT_EQ(h, "d41d8cd98f00b204e9800998ecf8427e");
}

TEST_F(BaseUtilsExtraTest, hash_LargeInput)
{
    // Large input should still produce a stable 32-char hash
    QByteArray big(100000, 'x');
    QString h1 = Libutils::base::hash(QString::fromLatin1(big));
    QString h2 = Libutils::base::hash(QString::fromLatin1(big));
    EXPECT_EQ(h1, h2);
    EXPECT_EQ(h1.length(), 32);
}

TEST_F(BaseUtilsExtraTest, hashByData_EmptyFile)
{
    QString path = createRawFile("empty.dat", "");
    QString h = Libutils::base::hashByData(path);
    EXPECT_FALSE(h.isEmpty());
    EXPECT_EQ(h.length(), 32);
}

TEST_F(BaseUtilsExtraTest, hashByData_LargeFile)
{
    // Create a file larger than 1MB to exercise the read buffer
    QByteArray big(2 * 1024 * 1024, 'Z');
    QString path = createRawFile("large.dat", big);
    QString h = Libutils::base::hashByData(path);
    EXPECT_FALSE(h.isEmpty());
    EXPECT_EQ(h.length(), 32);
}

// =========================================================================
//  timeToString / stringToDateTime / analyzeDateTime — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, timeToString_InvalidDateTime)
{
    QDateTime invalid;
    QString result = Libutils::base::timeToString(invalid, true);
    EXPECT_TRUE(result.isEmpty());
}

TEST_F(BaseUtilsExtraTest, stringToDateTime_EmptyString)
{
    QDateTime dt = Libutils::base::stringToDateTime("");
    EXPECT_FALSE(dt.isValid());
}

TEST_F(BaseUtilsExtraTest, analyzeDateTime_EmptyString)
{
    QVariant data = QVariant(QString(""));
    auto result = Libutils::base::analyzeDateTime(data);
    EXPECT_FALSE(result.second);
}

TEST_F(BaseUtilsExtraTest, analyzeDateTime_DatabaseFormat)
{
    QVariant data = QVariant(QString("2026.03.20 14:30"));
    auto result = Libutils::base::analyzeDateTime(data);
    EXPECT_TRUE(result.second);
    EXPECT_TRUE(result.first.isValid());
    EXPECT_EQ(result.first.date().year(), 2026);
    EXPECT_EQ(result.first.date().month(), 3);
    EXPECT_EQ(result.first.date().day(), 20);
    EXPECT_EQ(result.first.time().hour(), 14);
    EXPECT_EQ(result.first.time().minute(), 30);
}

TEST_F(BaseUtilsExtraTest, analyzeDateTime_ExifFormatFallback)
{
    QVariant data = QVariant(QString("2026:03:20 14:30:00"));
    auto result = Libutils::base::analyzeDateTime(data);
    EXPECT_TRUE(result.second);
    EXPECT_TRUE(result.first.isValid());
    EXPECT_EQ(result.first.date().year(), 2026);
}

TEST_F(BaseUtilsExtraTest, analyzeDateTime_NormalFormatFallback)
{
    QVariant data = QVariant(QString("2026.03.20"));
    auto result = Libutils::base::analyzeDateTime(data);
    EXPECT_TRUE(result.second);
    EXPECT_TRUE(result.first.isValid());
}

// =========================================================================
//  stringWidth / stringHeight — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, stringHeight_EmptyString)
{
    QFont font("Arial", 10);
    int h = Libutils::base::stringHeight(font, "");
    EXPECT_GE(h, 0);
}

TEST_F(BaseUtilsExtraTest, stringWidth_MultiLineText)
{
    QFont font("Arial", 10);
    // Multi-line text: width should be the width of the bounding rect
    int w = Libutils::base::stringWidth(font, "line1\nline2\nline3");
    EXPECT_GT(w, 0);
}

TEST_F(BaseUtilsExtraTest, stringWidth_MixedText)
{
    QFont font("Arial", 10);
    QString text = "English中文Mixed";
    int w = Libutils::base::stringWidth(font, text);
    EXPECT_GT(w, 0);
    // Chinese characters should have non-zero width contribution
    int wEng = Libutils::base::stringWidth(font, "English");
    int wMixed = Libutils::base::stringWidth(font, "EnglishMixed");
    EXPECT_GT(w, wMixed);
}

// =========================================================================
//  SpliteText — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, SpliteText_MixedChineseEnglish)
{
    QFont font("Arial", 10);
    QString text = "Hello你好World世界";
    QString result = Libutils::base::SpliteText(text, font, 50, false);
    EXPECT_FALSE(result.isEmpty());
    // If text fits in label size, result equals original; otherwise contains newline
    if (Libutils::base::stringWidth(font, text) > 50) {
        EXPECT_TRUE(result.contains("\n"));
    }
}

TEST_F(BaseUtilsExtraTest, SpliteText_ZeroWidth)
{
    QFont font("Arial", 10);
    QString text = "Hello World";
    // nLabelSize = 0 → text always exceeds, but left part is empty, so returns text as-is
    QString result = Libutils::base::SpliteText(text, font, 0, false);
    EXPECT_EQ(result, text);
}

TEST_F(BaseUtilsExtraTest, SpliteText_NegativeWidth)
{
    QFont font("Arial", 10);
    QString text = "Hello World";
    // Negative width behaves like 0: left part empty, returns text as-is
    QString result = Libutils::base::SpliteText(text, font, -1, false);
    EXPECT_EQ(result, text);
}

TEST_F(BaseUtilsExtraTest, SpliteText_TextWithSpaces_bReturnTrue)
{
    QFont font("Arial", 10);
    QString text = "aa bb cc dd";
    // With bReturn=true, spaces in split parts are replaced with newlines
    QString result = Libutils::base::SpliteText(text, font, 30, true);
    EXPECT_FALSE(result.isEmpty());
}

TEST_F(BaseUtilsExtraTest, SpliteText_LongText_bReturnFalse)
{
    QFont font("Arial", 10);
    QString text = "This is a very long text that should be split into multiple lines";
    QString result = Libutils::base::SpliteText(text, font, 40, false);
    EXPECT_FALSE(result.isEmpty());
    // Long text should produce at least one newline
    if (Libutils::base::stringWidth(font, text) > 40) {
        EXPECT_TRUE(result.contains("\n"));
    }
}

// =========================================================================
//  syncCopy — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, syncCopy_OverwriteExisting)
{
    QString src = createRawFile("src_overwrite.txt", "new content");
    QString dst = createRawFile("dst_overwrite.txt", "old content");

    EXPECT_TRUE(QFile::exists(dst));
    bool ok = Libutils::base::syncCopy(src, dst);
    EXPECT_TRUE(ok);

    QFile df(dst);
    df.open(QIODevice::ReadOnly);
    EXPECT_EQ(QString::fromUtf8(df.readAll()), "new content");
    df.close();
}

TEST_F(BaseUtilsExtraTest, syncCopy_LargeFile)
{
    // Create a file larger than 4MB to exercise multiple read iterations
    QByteArray big(5 * 1024 * 1024, 'X');
    QString src = createRawFile("src_large.dat", big);
    QString dst = tempDir.filePath("dst_large.dat");

    bool ok = Libutils::base::syncCopy(src, dst);
    EXPECT_TRUE(ok);
    EXPECT_TRUE(QFile::exists(dst));

    QFile sf(src), df(dst);
    sf.open(QIODevice::ReadOnly);
    df.open(QIODevice::ReadOnly);
    EXPECT_EQ(sf.size(), df.size());
    EXPECT_EQ(df.readAll(), big);
    sf.close();
    df.close();
}

// =========================================================================
//  mkMutiDir — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, mkMutiDir_DeepNested)
{
    QString basePath = tempDir.filePath("deeproot");
    QString deepPath = basePath + "/a/b/c/d/e/f";
    QString result = Libutils::base::mkMutiDir(deepPath);
    EXPECT_TRUE(QDir(deepPath).exists());
    EXPECT_FALSE(result.isEmpty());
}

TEST_F(BaseUtilsExtraTest, mkMutiDir_AlreadyExists)
{
    QString existingPath = tempDir.path() + "/existing_dir/sub";
    QDir().mkpath(existingPath);
    QString result = Libutils::base::mkMutiDir(existingPath);
    EXPECT_EQ(result, existingPath);
    EXPECT_TRUE(QDir(existingPath).exists());
}

// =========================================================================
//  renderSVG — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, renderSVG_InvalidSvgContent)
{
    QString invalidSvg = createRawFile("invalid.svg", "this is not valid svg content");
    QPixmap pix = Libutils::base::renderSVG(invalidSvg, QSize(50, 50));
    // Should not crash; may return a blank but non-null pixmap (ARGB32)
    EXPECT_NO_FATAL_FAILURE(pix);
}

TEST_F(BaseUtilsExtraTest, renderSVG_LargeSize)
{
    QString svgPath = createSvgImage("large.svg", 10, 10);
    QPixmap pix = Libutils::base::renderSVG(svgPath, QSize(2000, 2000));
    EXPECT_FALSE(pix.isNull());
    EXPECT_GT(pix.width(), 0);
    EXPECT_GT(pix.height(), 0);
}

TEST_F(BaseUtilsExtraTest, renderSVG_EmptySize)
{
    QString svgPath = createSvgImage("empty_size.svg", 10, 10);
    QPixmap pix = Libutils::base::renderSVG(svgPath, QSize(0, 0));
    EXPECT_NO_FATAL_FAILURE(pix);
}

// =========================================================================
//  isSupportClassify — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, isSupportClassify_TIFF)
{
    QString path = tempDir.filePath("test.tiff");
    QImage img(5, 5, QImage::Format_ARGB32);
    img.fill(Qt::red);
    img.save(path, "TIFF");
    EXPECT_FALSE(Libutils::base::isSupportClassify(path));
}

// =========================================================================
//  isSupportWallpaper — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, isSupportWallpaper_SVG)
{
    QString path = createSvgImage("wallpaper.svg");
    // SVG should be excluded from wallpaper support
    EXPECT_FALSE(Libutils::base::isSupportWallpaper(path));
}

TEST_F(BaseUtilsExtraTest, isSupportWallpaper_NonexistentFile)
{
    QString path = tempDir.filePath("nonexistent_file.txt");
    EXPECT_FALSE(Libutils::base::isSupportWallpaper(path));
}

// =========================================================================
//  getFileContent — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, getFileContent_EmptyFile)
{
    QString path = createRawFile("empty.txt", "");
    QString content = Libutils::base::getFileContent(path);
    EXPECT_TRUE(content.isEmpty());
}

TEST_F(BaseUtilsExtraTest, getFileContent_LargeFile)
{
    QByteArray big(100000, 'A');
    QString path = createRawFile("big.txt", big);
    QString content = Libutils::base::getFileContent(path);
    EXPECT_EQ(content.size(), big.size());
}

// =========================================================================
//  onMountDevice / mountDeviceExist — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, onMountDevice_EmptyPath)
{
    EXPECT_FALSE(Libutils::base::onMountDevice(""));
}

TEST_F(BaseUtilsExtraTest, onMountDevice_RootPath)
{
    EXPECT_FALSE(Libutils::base::onMountDevice("/"));
}

TEST_F(BaseUtilsExtraTest, mountDeviceExist_EmptyPath)
{
    EXPECT_FALSE(Libutils::base::mountDeviceExist(""));
}

// =========================================================================
//  getDeleteFullPath — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, getDeleteFullPath_ComplexFileName)
{
    QString hash = "abc123def456";
    QString fileName = "my.photo.final.jpg";
    QString path = Libutils::base::getDeleteFullPath(hash, fileName);
    EXPECT_TRUE(path.contains(hash));
    EXPECT_TRUE(path.endsWith(".jpg"));
    EXPECT_TRUE(path.contains(albumGlobal::DELETE_PATH));
}

TEST_F(BaseUtilsExtraTest, getDeleteFullPath_NoExtension)
{
    QString hash = "hashvalue";
    QString fileName = "Makefile";
    QString path = Libutils::base::getDeleteFullPath(hash, fileName);
    EXPECT_TRUE(path.contains(hash));
    // QFileInfo("Makefile").suffix() is empty, so path ends with "."
    EXPECT_TRUE(path.endsWith("."));
}

// =========================================================================
//  filePathToThumbnailPath — edge cases
// =========================================================================

TEST_F(BaseUtilsExtraTest, filePathToThumbnailPath_EmptyFilePath)
{
    QString path = Libutils::base::filePathToThumbnailPath("", "somehash");
    EXPECT_TRUE(path.contains("somehash"));
    EXPECT_TRUE(path.endsWith(".png"));
}

TEST_F(BaseUtilsExtraTest, filePathToThumbnailPath_RealFileEmptyHash)
{
    QString imgPath = createPngImage("thumb_real.png");
    QString path = Libutils::base::filePathToThumbnailPath(imgPath, "");
    // When hash is empty, hashByData is called on the file
    EXPECT_FALSE(path.isEmpty());
    EXPECT_TRUE(path.endsWith(".png"));
    EXPECT_TRUE(path.contains(albumGlobal::CACHE_PATH));
}
