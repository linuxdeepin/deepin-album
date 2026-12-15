// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/*
 * Supplementary unit tests for FileControl — covers private methods not
 * exercised by test_filecontrol.cpp or test_filecontrol_extra.cpp:
 *   createShortcutString, getFileNameFromFilePath (DBImgInfo static),
 *   invalidateImageMetadata.
 *
 * 分支列表:
 *   createShortcutString: B1 first call builds JSON; B2 cached return on second call
 *   getFileNameFromFilePath: B1 normal path with slash; B2 path without slash → empty;
 *       B3 empty path → empty; B4 path with multiple slashes; B5 path with trailing slash
 *   invalidateImageMetadata: B1 empty path → no-op; B2 path != m_metadataPath → no-op;
 *       B3 path == m_metadataPath → clears metadata + emits signal;
 *       B4 second call after clear → no-op (path no longer matches)
 *
 * 用例计数声明:
 * | method | level | factors | min | actual |
 * |--------|-------|---------|-----|--------|
 * | createShortcutString | high | complexity:4 | 3 | 4 |
 * | getFileNameFromFilePath | high | complexity:5 | 3 | 5 |
 * | invalidateImageMetadata | high | complexity:4 | 3 | 4 |
 */

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <QVariant>

#include "filecontrol.h"
#include "unionimage/unionimage.h"
#include "unionimage/unionimage_global.h"
#include "configsetter.h"
#include "types.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

// Grant access to private methods and fields of FileControl.
ACCESS_PRIVATE_FUN(FileControl, QString(), createShortcutString)
ACCESS_PRIVATE_FUN(FileControl, void(const QString &), invalidateImageMetadata)
ACCESS_PRIVATE_FIELD(FileControl, QString, m_metadataPath)
ACCESS_PRIVATE_FIELD(FileControl, QString, m_shortcutString)
ACCESS_PRIVATE_FIELD(FileControl, uint, m_metadataRevision)

class FileControlMethodsTest : public ::testing::Test
{
protected:
    StubExt stub;

    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "test";
            static char *argv[] = {arg0, nullptr};
            new QGuiApplication(argc, argv);
        }
    }

    void SetUp() override
    {
        stub.set_lamda(ADDR(LibUnionImage_NameSpace, localPath),
            [](const QUrl &url) -> QString { return url.toLocalFile(); });
    }

    void TearDown() override
    {
        stub.clear();
    }
};

// ============ createShortcutString ============

// B1: First call builds and caches a non-empty JSON string.
TEST_F(FileControlMethodsTest, CreateShortcutString_FirstCallReturnsNonEmptyJson)
{
    FileControl fc;
    QString result = FileControlcreateShortcutString(fc);
    EXPECT_FALSE(result.isEmpty());

    QJsonDocument doc = QJsonDocument::fromJson(result.toUtf8());
    EXPECT_TRUE(doc.isObject());
    QJsonObject obj = doc.object();
    EXPECT_TRUE(obj.contains("shortcut"));
    EXPECT_TRUE(obj.value("shortcut").isArray());
}

// B1: The JSON contains expected shortcut groups.
TEST_F(FileControlMethodsTest, CreateShortcutString_ContainsExpectedGroups)
{
    FileControl fc;
    QString result = FileControlcreateShortcutString(fc);
    QJsonDocument doc = QJsonDocument::fromJson(result.toUtf8());
    QJsonObject obj = doc.object();
    QJsonArray groups = obj.value("shortcut").toArray();

    EXPECT_GE(groups.size(), 3);

    QSet<QString> groupNames;
    for (const QJsonValue &groupVal : groups) {
        QJsonObject group = groupVal.toObject();
        groupNames.insert(group.value("groupName").toString());
    }
    EXPECT_TRUE(groupNames.contains("Image Viewing"));
    EXPECT_TRUE(groupNames.contains("Settings"));
    EXPECT_TRUE(groupNames.contains("Live Text"));
}

// B1: The "Image Viewing" group contains expected shortcut items.
TEST_F(FileControlMethodsTest, CreateShortcutString_ImageViewingGroupHasItems)
{
    FileControl fc;
    QString result = FileControlcreateShortcutString(fc);
    QJsonDocument doc = QJsonDocument::fromJson(result.toUtf8());
    QJsonArray groups = doc.object().value("shortcut").toArray();

    QJsonObject viewingGroup;
    for (const QJsonValue &groupVal : groups) {
        QJsonObject group = groupVal.toObject();
        if (group.value("groupName").toString() == "Image Viewing") {
            viewingGroup = group;
            break;
        }
    }

    QJsonArray items = viewingGroup.value("groupItems").toArray();
    EXPECT_GE(items.size(), 10);

    QSet<QString> shortcutNames;
    for (const QJsonValue &itemVal : items) {
        shortcutNames.insert(itemVal.toObject().value("name").toString());
    }
    EXPECT_TRUE(shortcutNames.contains("Fullscreen"));
    EXPECT_TRUE(shortcutNames.contains("Rename"));
    EXPECT_TRUE(shortcutNames.contains("Print"));
}

// B2: Second call returns cached string (same content, no rebuild).
TEST_F(FileControlMethodsTest, CreateShortcutString_SecondCallReturnsCachedValue)
{
    FileControl fc;
    QString first = FileControlcreateShortcutString(fc);
    QString second = FileControlcreateShortcutString(fc);
    EXPECT_EQ(first, second);
    EXPECT_FALSE(first.isEmpty());
}

// ============ getFileNameFromFilePath (DBImgInfo static) ============

// B1: Normal path with slash returns filename.
TEST_F(FileControlMethodsTest, GetFileNameFromFilePath_NormalPathReturnsFileName)
{
    QString result = DBImgInfo::getFileNameFromFilePath("/home/user/photo.jpg");
    EXPECT_EQ(result, QString("photo.jpg"));
}

// B2: Path without slash returns empty string.
TEST_F(FileControlMethodsTest, GetFileNameFromFilePath_NoSlashReturnsEmpty)
{
    QString result = DBImgInfo::getFileNameFromFilePath("nofile");
    EXPECT_TRUE(result.isEmpty());
}

// B3: Empty path returns empty string.
TEST_F(FileControlMethodsTest, GetFileNameFromFilePath_EmptyPathReturnsEmpty)
{
    QString result = DBImgInfo::getFileNameFromFilePath("");
    EXPECT_TRUE(result.isEmpty());
}

// B4: Path with multiple slashes returns last component.
TEST_F(FileControlMethodsTest, GetFileNameFromFilePath_DeepPathReturnsLastComponent)
{
    QString result = DBImgInfo::getFileNameFromFilePath("/a/b/c/d/e/f.png");
    EXPECT_EQ(result, QString("f.png"));
}

// B5: Path with trailing slash returns empty (nothing after last slash).
TEST_F(FileControlMethodsTest, GetFileNameFromFilePath_TrailingSlashReturnsEmpty)
{
    QString result = DBImgInfo::getFileNameFromFilePath("/home/user/");
    EXPECT_TRUE(result.isEmpty());
}

// ============ invalidateImageMetadata ============

// B1: Empty path → no-op, no signal emitted.
TEST_F(FileControlMethodsTest, InvalidateImageMetadata_EmptyPath_NoOp)
{
    FileControl fc;
    QSignalSpy spy(&fc, &FileControl::metadataRevisionChanged);

    FileControlinvalidateImageMetadata(fc, QString());

    EXPECT_EQ(spy.count(), 0);
}

// B2: Path != m_metadataPath → no-op, no signal emitted.
TEST_F(FileControlMethodsTest, InvalidateImageMetadata_DifferentPath_NoOp)
{
    FileControl fc;
    FileControlm_metadataPath(fc) = QStringLiteral("/original/path.jpg");
    QSignalSpy spy(&fc, &FileControl::metadataRevisionChanged);

    FileControlinvalidateImageMetadata(fc, QStringLiteral("/different/path.jpg"));

    EXPECT_EQ(spy.count(), 0);
    EXPECT_EQ(FileControlm_metadataPath(fc), QString("/original/path.jpg"));
}

// B3: Path == m_metadataPath → clears metadata + emits signal.
TEST_F(FileControlMethodsTest, InvalidateImageMetadata_MatchingPath_ClearsAndEmits)
{
    FileControl fc;
    QString testPath = QStringLiteral("/test/image.jpg");
    FileControlm_metadataPath(fc) = testPath;
    uint revisionBefore = FileControlm_metadataRevision(fc);
    QSignalSpy spy(&fc, &FileControl::metadataRevisionChanged);

    FileControlinvalidateImageMetadata(fc, testPath);

    EXPECT_EQ(spy.count(), 1);
    EXPECT_TRUE(FileControlm_metadataPath(fc).isEmpty());
    EXPECT_EQ(FileControlm_metadataRevision(fc), revisionBefore + 1);
}

// B4: Second call after clear → no-op (path no longer matches).
TEST_F(FileControlMethodsTest, InvalidateImageMetadata_SecondCallAfterClear_NoOp)
{
    FileControl fc;
    QString testPath = QStringLiteral("/test/image.jpg");
    FileControlm_metadataPath(fc) = testPath;

    FileControlinvalidateImageMetadata(fc, testPath);
    uint revisionAfterFirst = FileControlm_metadataRevision(fc);

    QSignalSpy spy(&fc, &FileControl::metadataRevisionChanged);
    FileControlinvalidateImageMetadata(fc, testPath);

    EXPECT_EQ(spy.count(), 0);
    EXPECT_EQ(FileControlm_metadataRevision(fc), revisionAfterFirst);
}
