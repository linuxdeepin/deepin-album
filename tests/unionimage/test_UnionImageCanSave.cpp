// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QIODevice>

#include "unionimage/unionimage.h"

namespace LibUnionImage_NameSpace {
UNIONIMAGESHARED_EXPORT const QString getFileFormat(const QString &path);
}

class UnionImageCanSaveTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char *argv[] = {(char *)"test_unionimage_cansave", nullptr};
            new QGuiApplication(argc, argv);
        }
    }

    void SetUp() override
    {
        ASSERT_TRUE(tempDir.isValid());
    }

    QTemporaryDir tempDir;

    QString createImage(const QString &name, const char *format)
    {
        QString path = tempDir.filePath(name);
        QImage img(10, 10, QImage::Format_ARGB32);
        img.fill(Qt::red);
        img.save(path, format);
        return path;
    }

    QString createRawFile(const QString &name, const QByteArray &content = "data")
    {
        QString path = tempDir.filePath(name);
        QFile f(path);
        f.open(QIODevice::WriteOnly);
        f.write(content);
        f.close();
        return path;
    }

    bool createAnimatedGif(const QString &path)
    {
        static const unsigned char gifData[] = {
            0x47, 0x49, 0x46, 0x38, 0x39, 0x61,
            0x01, 0x00, 0x01, 0x00, 0x80, 0x00, 0x00,
            0xFF, 0x00, 0x00, 0x00, 0xFF, 0x00,
            0x21, 0xFF, 0x0B,
            0x4E, 0x45, 0x54, 0x53, 0x43, 0x41, 0x50, 0x45, 0x32, 0x2E, 0x30,
            0x03, 0x01, 0x00, 0x00, 0x00,
            0x21, 0xF9, 0x04, 0x04, 0x0A, 0x00, 0x00, 0x00,
            0x2C, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00,
            0x02, 0x02, 0x44, 0x01, 0x00,
            0x21, 0xF9, 0x04, 0x04, 0x0A, 0x00, 0x00, 0x00,
            0x2C, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00,
            0x02, 0x02, 0x44, 0x01, 0x00,
            0x3B
        };

        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(reinterpret_cast<const char *>(gifData), sizeof(gifData));
        f.close();

        QImageReader reader(path);
        return reader.imageCount() > 1;
    }
};

// =========================================================================
//  canSave — supported suffixes
// =========================================================================

TEST_F(UnionImageCanSaveTest, CanSave_PNG_ReturnsTrue)
{
    QString path = createImage("test.png", "PNG");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_JPG_ReturnsTrue)
{
    QString path = createImage("test.jpg", "JPG");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_BMP_ReturnsTrue)
{
    QString path = createImage("test.bmp", "BMP");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_JPEG_ReturnsTrue)
{
    QString path = createImage("test.jpeg", "JPEG");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_PGM_ReturnsTrue)
{
    QString path = createImage("test.pgm", "PGM");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_PPM_ReturnsTrue)
{
    QString path = createImage("test.ppm", "PPM");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

// =========================================================================
//  canSave — mixed-case suffixes
// =========================================================================

TEST_F(UnionImageCanSaveTest, CanSave_UpperCasePNG_ReturnsTrue)
{
    QString path = createImage("test.PNG", "PNG");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_MixedCaseJpg_ReturnsTrue)
{
    QString path = createImage("test.Jpg", "JPG");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_MixedCaseBmP_ReturnsTrue)
{
    QString path = createImage("test.BmP", "BMP");
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

// =========================================================================
//  canSave — unsupported suffixes
// =========================================================================

TEST_F(UnionImageCanSaveTest, CanSave_Txt_ReturnsFalse)
{
    QString path = createRawFile("test.txt", "not an image");
    EXPECT_FALSE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_UnknownBmp2Suffix_ReturnsFalse)
{
    QString path = createRawFile("test.bmp2", "data");
    EXPECT_FALSE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_NoSuffix_ReturnsFalse)
{
    QString path = createRawFile("noextension", "data");
    EXPECT_FALSE(LibUnionImage_NameSpace::canSave(path));
}

// =========================================================================
//  canSave — nonexistent paths
// =========================================================================

TEST_F(UnionImageCanSaveTest, CanSave_NonexistentPng_ReturnsTrue)
{
    QString path = tempDir.filePath("nonexistent.png");
    EXPECT_FALSE(QFileInfo(path).exists());
    EXPECT_TRUE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_NonexistentTxt_ReturnsFalse)
{
    QString path = tempDir.filePath("nonexistent.txt");
    EXPECT_FALSE(QFileInfo(path).exists());
    EXPECT_FALSE(LibUnionImage_NameSpace::canSave(path));
}

TEST_F(UnionImageCanSaveTest, CanSave_NonexistentNoSuffix_ReturnsFalse)
{
    QString path = tempDir.filePath("nonexistent_no_suffix");
    EXPECT_FALSE(QFileInfo(path).exists());
    EXPECT_FALSE(LibUnionImage_NameSpace::canSave(path));
}

// =========================================================================
//  canSave — multi-frame image (imageCount() > 1 branch)
// =========================================================================

TEST_F(UnionImageCanSaveTest, CanSave_MultiFrameGif_ReturnsFalse)
{
    if (!QImageReader::supportedImageFormats().contains("gif")) {
        GTEST_SKIP() << "GIF format not supported by QImageReader in this environment";
    }

    QString path = tempDir.filePath("animated.gif");
    if (!createAnimatedGif(path)) {
        GTEST_SKIP() << "Failed to create a multi-frame GIF that QImageReader recognizes "
                        "as having imageCount() > 1; skipping imageCount() > 1 branch coverage";
    }

    QImageReader reader(path);
    ASSERT_GT(reader.imageCount(), 1)
        << "Precondition: GIF must have multiple frames";

    EXPECT_FALSE(LibUnionImage_NameSpace::canSave(path));
}

// =========================================================================
//  getFileFormat
// =========================================================================

TEST_F(UnionImageCanSaveTest, GetFileFormat_NormalPath)
{
    EXPECT_EQ(LibUnionImage_NameSpace::getFileFormat("/path/to/image.png"), "png");
}

TEST_F(UnionImageCanSaveTest, GetFileFormat_UpperCaseSuffix)
{
    EXPECT_EQ(LibUnionImage_NameSpace::getFileFormat("/path/to/image.PNG"), "PNG");
}

TEST_F(UnionImageCanSaveTest, GetFileFormat_MixedCaseSuffix)
{
    EXPECT_EQ(LibUnionImage_NameSpace::getFileFormat("/path/to/image.JpG"), "JpG");
}

TEST_F(UnionImageCanSaveTest, GetFileFormat_NoSuffix)
{
    EXPECT_EQ(LibUnionImage_NameSpace::getFileFormat("/path/to/image"), "");
}

TEST_F(UnionImageCanSaveTest, GetFileFormat_MultipleDots)
{
    EXPECT_EQ(LibUnionImage_NameSpace::getFileFormat("/path/to/image.backup.final.png"), "png");
}

TEST_F(UnionImageCanSaveTest, GetFileFormat_DotOnly)
{
    EXPECT_EQ(LibUnionImage_NameSpace::getFileFormat("/path/to/.hidden"), "hidden");
}

TEST_F(UnionImageCanSaveTest, GetFileFormat_EmptyPath)
{
    EXPECT_EQ(LibUnionImage_NameSpace::getFileFormat(""), "");
}
