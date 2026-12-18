// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <QCoreApplication>
#include <QSettings>
#include <QVariant>
#include <QString>
#include <QSignalSpy>
#include <QTemporaryFile>
#include <QMutex>

#include "stubext.h"
#include "addr_pri.h"
#include "configsetter.h"

using namespace stub_ext;

ACCESS_PRIVATE_FIELD(LibConfigSetter, QSettings *, m_settings)

class LibConfigSetterTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QCoreApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "test";
            static char *argv[] = {arg0, nullptr};
            new QCoreApplication(argc, argv);
        }
    }

    void SetUp() override
    {
        setter = LibConfigSetter::instance();
        ASSERT_NE(setter, nullptr);

        tempFile.reset(new QTemporaryFile);
        ASSERT_TRUE(tempFile->open());
        QString path = tempFile->fileName();
        tempFile->close();

        testSettings = new QSettings(path, QSettings::IniFormat);
        access_private_field::LibConfigSetterm_settings(*setter) = testSettings;
    }

    void TearDown() override
    {
        access_private_field::LibConfigSetterm_settings(*setter) = nullptr;
        delete testSettings;
        testSettings = nullptr;
    }

    LibConfigSetter *setter = nullptr;
    QSettings *testSettings = nullptr;
    std::unique_ptr<QTemporaryFile> tempFile;
};

// ---- setValue + value round-trip ----

TEST_F(LibConfigSetterTest, SetValue_ThenValueReturnsSame)
{
    setter->setValue("group1", "key1", 42);
    QVariant result = setter->value("group1", "key1");
    EXPECT_EQ(result.toInt(), 42);
}

TEST_F(LibConfigSetterTest, SetValue_StringValue)
{
    setter->setValue("groupA", "name", QString("hello"));
    EXPECT_EQ(setter->value("groupA", "name").toString(), QString("hello"));
}

TEST_F(LibConfigSetterTest, SetValue_BoolValue)
{
    setter->setValue("groupB", "flag", true);
    EXPECT_TRUE(setter->value("groupB", "flag").toBool());
}

TEST_F(LibConfigSetterTest, SetValue_OverwritesExistingKey)
{
    setter->setValue("g", "k", 1);
    setter->setValue("g", "k", 99);
    EXPECT_EQ(setter->value("g", "k").toInt(), 99);
}

TEST_F(LibConfigSetterTest, setValue_EmitsValueChangedSignal)
{
    QSignalSpy spy(setter, &LibConfigSetter::valueChanged);
    setter->setValue("grp", "key", "val");
    EXPECT_EQ(spy.count(), 1);
    QList<QVariant> args = spy.takeFirst();
    EXPECT_EQ(args.at(0).toString(), QString("grp"));
    EXPECT_EQ(args.at(1).toString(), QString("key"));
    EXPECT_EQ(args.at(2).toString(), QString("val"));
}

// ---- value ----

TEST_F(LibConfigSetterTest, Value_NonExistentKeyReturnsDefault)
{
    QVariant result = setter->value("group1", "nokey", 123);
    EXPECT_EQ(result.toInt(), 123);
}

TEST_F(LibConfigSetterTest, Value_EmptyGroup)
{
    setter->setValue("", "emptyGroupKey", "data");
    EXPECT_EQ(setter->value("", "emptyGroupKey").toString(), QString("data"));
}

TEST_F(LibConfigSetterTest, Value_DifferentGroupsAreIndependent)
{
    setter->setValue("g1", "k", 1);
    setter->setValue("g2", "k", 2);
    EXPECT_EQ(setter->value("g1", "k").toInt(), 1);
    EXPECT_EQ(setter->value("g2", "k").toInt(), 2);
}

// ---- contains ----

TEST_F(LibConfigSetterTest, Contains_ReturnsTrueForExisting)
{
    setter->setValue("group1", "key1", "val");
    EXPECT_TRUE(setter->contains("group1", "key1"));
}

TEST_F(LibConfigSetterTest, Contains_ReturnsFalseForNonExistent)
{
    EXPECT_FALSE(setter->contains("group1", "nonexistent"));
}

TEST_F(LibConfigSetterTest, Contains_DoesNotFindKeyInWrongGroup)
{
    setter->setValue("g1", "k", 1);
    EXPECT_TRUE(setter->contains("g1", "k"));
    EXPECT_FALSE(setter->contains("g2", "k"));
}

TEST_F(LibConfigSetterTest, Contains_EmptyGroup)
{
    setter->setValue("", "key", "val");
    EXPECT_TRUE(setter->contains("", "key"));
}

// ---- loadConfig tests ----

#include <QDir>
#include <QFile>
#include <QFileInfo>

ACCESS_PRIVATE_FIELD(LibConfigSetter, imageViewerSpace::ImgViewerType, m_viewType)

static const QString ALBUM_CONFIG_PATH =
    QDir::homePath() + "/.config/deepin/deepin-album/config.conf";
static const QString IMAGE_VIEWER_CONFIG_PATH =
    QDir::homePath() + "/.config/deepin/deepin-image-viewer/config.conf";

// Helper: back up and remove a config file, return backup path (empty if no file existed)
static QString backupConfigFile(const QString &path)
{
    QFileInfo fi(path);
    if (!fi.exists())
        return QString();
    QString backup = path + ".ut_backup";
    QFile::remove(backup);
    if (QFile::rename(path, backup))
        return backup;
    return QString();
}

// Helper: restore config file from backup
static void restoreConfigFile(const QString &path, const QString &backup)
{
    QFile::remove(path);
    if (!backup.isEmpty())
        QFile::rename(backup, path);
}

// Helper: ensure parent dir exists for a file path
static void ensureParentDir(const QString &filePath)
{
    QDir().mkpath(QFileInfo(filePath).absolutePath());
}

// B1: same type → early return, m_settings unchanged
TEST_F(LibConfigSetterTest, LoadConfig_SameType_EarlyReturn)
{
    access_private_field::LibConfigSetterm_viewType(*setter) = imageViewerSpace::ImgViewerTypeAlbum;
    QSettings *oldSettings = testSettings;
    access_private_field::LibConfigSetterm_settings(*setter) = oldSettings;

    setter->loadConfig(imageViewerSpace::ImgViewerTypeAlbum);

    // m_settings should not have been replaced
    EXPECT_EQ(access_private_field::LibConfigSetterm_settings(*setter), oldSettings);
    // m_viewType should remain unchanged
    EXPECT_EQ(access_private_field::LibConfigSetterm_viewType(*setter), imageViewerSpace::ImgViewerTypeAlbum);
}

// B2: Album type writes default values
TEST_F(LibConfigSetterTest, LoadConfig_AlbumType_WritesDefaults)
{
    access_private_field::LibConfigSetterm_viewType(*setter) = imageViewerSpace::ImgViewerTypeNull;

    ensureParentDir(ALBUM_CONFIG_PATH);
    QString backup = backupConfigFile(ALBUM_CONFIG_PATH);

    setter->loadConfig(imageViewerSpace::ImgViewerTypeAlbum);

    // m_settings now points to the real album config
    QSettings *albumSettings = access_private_field::LibConfigSetterm_settings(*setter);
    ASSERT_NE(albumSettings, nullptr);
    EXPECT_EQ(albumSettings->value("loadDayView").toInt(), 1);
    EXPECT_EQ(albumSettings->value("loadImport").toInt(), 1);
    EXPECT_EQ(albumSettings->value("animationDuration").toInt(), 400);
    EXPECT_EQ(albumSettings->value("largeImagePreviewAnimationDuration").toInt(), 800);
    EXPECT_EQ(albumSettings->value("enableSidebarAnimation").toInt(), 0);

    // cleanup
    delete albumSettings;
    access_private_field::LibConfigSetterm_settings(*setter) = nullptr;
    QFile::remove(ALBUM_CONFIG_PATH);
    restoreConfigFile(ALBUM_CONFIG_PATH, backup);
    // restore m_settings to a fresh temp QSettings for subsequent tests
    QString tmpPath = tempFile->fileName() + ".restore";
    testSettings = new QSettings(tmpPath, QSettings::IniFormat);
    access_private_field::LibConfigSetterm_settings(*setter) = testSettings;
    access_private_field::LibConfigSetterm_viewType(*setter) = imageViewerSpace::ImgViewerTypeNull;
}

// B2: Album type does not overwrite already-existing keys
TEST_F(LibConfigSetterTest, LoadConfig_AlbumType_DoesNotOverwriteExistingKeys)
{
    access_private_field::LibConfigSetterm_viewType(*setter) = imageViewerSpace::ImgViewerTypeNull;

    ensureParentDir(ALBUM_CONFIG_PATH);
    QString backup = backupConfigFile(ALBUM_CONFIG_PATH);

    // Pre-populate the config file with custom values
    {
        QSettings preExisting(ALBUM_CONFIG_PATH, QSettings::IniFormat);
        preExisting.setValue("loadDayView", 999);
        preExisting.setValue("animationDuration", 123);
    }

    setter->loadConfig(imageViewerSpace::ImgViewerTypeAlbum);

    QSettings *albumSettings = access_private_field::LibConfigSetterm_settings(*setter);
    ASSERT_NE(albumSettings, nullptr);
    // Existing keys should not be overwritten
    EXPECT_EQ(albumSettings->value("loadDayView").toInt(), 999);
    EXPECT_EQ(albumSettings->value("animationDuration").toInt(), 123);
    // Non-existing keys should get defaults
    EXPECT_EQ(albumSettings->value("loadImport").toInt(), 1);
    EXPECT_EQ(albumSettings->value("largeImagePreviewAnimationDuration").toInt(), 800);
    EXPECT_EQ(albumSettings->value("enableSidebarAnimation").toInt(), 0);

    // cleanup
    delete albumSettings;
    access_private_field::LibConfigSetterm_settings(*setter) = nullptr;
    QFile::remove(ALBUM_CONFIG_PATH);
    restoreConfigFile(ALBUM_CONFIG_PATH, backup);
    QString tmpPath = tempFile->fileName() + ".restore2";
    testSettings = new QSettings(tmpPath, QSettings::IniFormat);
    access_private_field::LibConfigSetterm_settings(*setter) = testSettings;
    access_private_field::LibConfigSetterm_viewType(*setter) = imageViewerSpace::ImgViewerTypeNull;
}

// B3: Non-Album type does not write default values
TEST_F(LibConfigSetterTest, LoadConfig_NonAlbumType_NoDefaultsWritten)
{
    access_private_field::LibConfigSetterm_viewType(*setter) = imageViewerSpace::ImgViewerTypeNull;

    ensureParentDir(IMAGE_VIEWER_CONFIG_PATH);
    QString backup = backupConfigFile(IMAGE_VIEWER_CONFIG_PATH);

    setter->loadConfig(imageViewerSpace::ImgViewerTypeLocal);

    QSettings *ivSettings = access_private_field::LibConfigSetterm_settings(*setter);
    ASSERT_NE(ivSettings, nullptr);
    // No default keys should be present
    EXPECT_FALSE(ivSettings->contains("loadDayView"));
    EXPECT_FALSE(ivSettings->contains("loadImport"));
    EXPECT_FALSE(ivSettings->contains("animationDuration"));
    EXPECT_FALSE(ivSettings->contains("largeImagePreviewAnimationDuration"));
    EXPECT_FALSE(ivSettings->contains("enableSidebarAnimation"));

    // cleanup
    delete ivSettings;
    access_private_field::LibConfigSetterm_settings(*setter) = nullptr;
    QFile::remove(IMAGE_VIEWER_CONFIG_PATH);
    restoreConfigFile(IMAGE_VIEWER_CONFIG_PATH, backup);
    QString tmpPath = tempFile->fileName() + ".restore3";
    testSettings = new QSettings(tmpPath, QSettings::IniFormat);
    access_private_field::LibConfigSetterm_settings(*setter) = testSettings;
    access_private_field::LibConfigSetterm_viewType(*setter) = imageViewerSpace::ImgViewerTypeNull;
}
