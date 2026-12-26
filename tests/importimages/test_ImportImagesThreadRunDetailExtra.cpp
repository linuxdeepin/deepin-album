// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 用例计数声明（self-check-structural 验证此块）：
// | method | level | factors | min | actual |
// |--------|-------|---------|-----|--------|
// | runDetail(B6') | high | 1 | 1 | 1 |
// | runDetail(B9) | high | 1 | 1 | 1 |
// | runDetail(B12) | high | 1 | 1 | 1 |
// | runDetail(B13 UID=0) | high | 1 | 1 | 1 |
// | runDetail(B13 UID>0) | high | 1 | 1 | 1 |
// | runDetail(B14) | high | 1 | 1 | 1 |
// | setData(QStringList) | mid | 2 | 2 | 2 |
// | setData(QList<QUrl>) | mid | 2 | 2 | 2 |
// ─── 生成后填入 actual 列，低于 min 即违规 ───

// 补充分支清单映射（延续 test_importimages.cpp 的分支编号）：
// B6'→RunDetailExtra_GetDBInfoNull_SkipsAndEmitsFailed
// B9→RunDetailExtra_UIDNegative_AllInDB_EmitsRepeatUrls
// B12→RunDetailExtra_AlreadyInDB_UIDNonNeg_CallsAddCustomAlbumId
// B13(UID=0)→RunDetailExtra_UIDZero_InsertIntoFavourite
// B13(UID>0)/B14→RunDetailExtra_UIDPositive_InsertIntoAutoImport_EmitsSignals
// setData(QStringList,0)空列表→SetData_EmptyStringList_UIDZero
// setData(QList<QUrl>,checkRepeat=true)→SetData_UrlList_CheckRepeatTrue

#include <gtest/gtest.h>
#include <QApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QImage>
#include <QFile>
#include <QFileInfo>
#include <memory>

#include "imageengine/imageenginethread.h"
#include "dbmanager/dbmanager.h"
#include "albumControl.h"
#include "albumgloabl.h"
#include "unionimage/unionimage.h"
#include "unionimage/baseutils.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

ACCESS_PRIVATE_FIELD(ImportImagesThread, QStringList, m_paths)
ACCESS_PRIVATE_FIELD(ImportImagesThread, int, m_UID)
ACCESS_PRIVATE_FIELD(ImportImagesThread, bool, m_notifyUI)
ACCESS_PRIVATE_FIELD(ImportImagesThread, bool, m_checkRepeat)
ACCESS_PRIVATE_FUN(ImportImagesThread, void(), runDetail)

class ImportImagesThreadExtraTest : public ::testing::Test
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
    std::unique_ptr<ImportImagesThread> m_thread;

    void SetUp() override
    {
        stub.clear();

        stub.set_lamda(ADDR(DBManager, getPathsByAlbum),
                       [](DBManager *, const int) -> QStringList { return QStringList(); });
        stub.set_lamda(ADDR(DBManager, getExistingPaths),
                       [](DBManager *, const QStringList &) -> QSet<QString> { return QSet<QString>(); });
        stub.set_lamda(ADDR(DBManager, insertImgInfos),
                       [](DBManager *, const DBImgInfoList &) {});
        stub.set_lamda(ADDR(DBManager, addCustomAlbumIdByPaths),
                       [](DBManager *, int, const QStringList &) {});
        stub.set_lamda(ADDR(DBManager, insertIntoAlbum),
                       [](DBManager *, int, const QStringList &, AlbumDBType) -> bool { return true; });
        stub.set_lamda(ADDR(DBManager, removeCustomAutoImportPath),
                       [](DBManager *, int) {});

        m_thread = std::make_unique<ImportImagesThread>();
    }

    void TearDown() override
    {
        m_thread.reset();
    }

    QString createTempImage(QTemporaryDir &dir, const QString &name, int width, int height)
    {
        QString filePath = dir.path() + "/" + name;
        QImage img(width, height, QImage::Format_RGB32);
        img.fill(Qt::red);
        EXPECT_TRUE(img.save(filePath, "PNG"));
        return filePath;
    }
};

// B6': 有效图片文件但 getDBInfo 返回 ItemTypeNull → 跳过, emit sigImportFailed
TEST_F(ImportImagesThreadExtraTest, RunDetailExtra_GetDBInfoNull_SkipsAndEmitsFailed)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QString filePath = createTempImage(dir, "img.png", 100, 100);

    stub.set_lamda(ADDR(AlbumControl, getDBInfo),
                   [](AlbumControl *, const QString &, bool) -> DBImgInfo {
                       DBImgInfo info;
                       info.itemType = ItemTypeNull;
                       return info;
                   });

    access_private_field::ImportImagesThreadm_paths(*m_thread) = QStringList{filePath};
    access_private_field::ImportImagesThreadm_UID(*m_thread) = -1;

    QSignalSpy failedSpy(m_thread.get(), &ImportImagesThread::sigImportFailed);
    QSignalSpy finishedSpy(m_thread.get(), &ImportImagesThread::sigImportFinished);

    call_private_fun::ImportImagesThreadrunDetail(*m_thread);

    EXPECT_EQ(failedSpy.count(), 1);
    EXPECT_EQ(failedSpy.at(0).at(0).toInt(), 1);
    EXPECT_EQ(finishedSpy.count(), 0);
}

// B9: m_UID < 0, m_checkRepeat = true, 全部路径已在库(其他相册) → emit sigRepeatUrls 提前返回
TEST_F(ImportImagesThreadExtraTest, RunDetailExtra_UIDNegative_AllInDB_EmitsRepeatUrls)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QString filePath = createTempImage(dir, "img.png", 100, 100);
    QString canonicalPath = QFileInfo(filePath).canonicalFilePath();

    stub.set_lamda(ADDR(DBManager, getExistingPaths),
                   [canonicalPath](DBManager *, const QStringList &) -> QSet<QString> {
                       return QSet<QString>{canonicalPath};
                   });

    access_private_field::ImportImagesThreadm_paths(*m_thread) = QStringList{filePath};
    access_private_field::ImportImagesThreadm_UID(*m_thread) = -1;
    // m_checkRepeat defaults to true

    QSignalSpy repeatSpy(m_thread.get(), &ImportImagesThread::sigRepeatUrls);
    QSignalSpy finishedSpy(m_thread.get(), &ImportImagesThread::sigImportFinished);

    call_private_fun::ImportImagesThreadrunDetail(*m_thread);

    EXPECT_EQ(repeatSpy.count(), 1);
    EXPECT_EQ(finishedSpy.count(), 0);
}

// B12: m_UID >= 0 且 alreadyInDBPaths 非空 → 调用 addCustomAlbumIdByPaths(m_UID, paths)
TEST_F(ImportImagesThreadExtraTest, RunDetailExtra_AlreadyInDB_UIDNonNeg_CallsAddCustomAlbumId)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QString filePath = createTempImage(dir, "img.png", 100, 100);
    QString canonicalPath = QFileInfo(filePath).canonicalFilePath();

    stub.set_lamda(ADDR(DBManager, getExistingPaths),
                   [canonicalPath](DBManager *, const QStringList &) -> QSet<QString> {
                       return QSet<QString>{canonicalPath};
                   });

    int capturedUID = -999;
    QStringList capturedPaths;
    stub.set_lamda(ADDR(DBManager, addCustomAlbumIdByPaths),
                   [&capturedUID, &capturedPaths](DBManager *, int UID, const QStringList &paths) {
                       capturedUID = UID;
                       capturedPaths = paths;
                   });

    access_private_field::ImportImagesThreadm_paths(*m_thread) = QStringList{filePath};
    access_private_field::ImportImagesThreadm_UID(*m_thread) = 5;

    call_private_fun::ImportImagesThreadrunDetail(*m_thread);

    EXPECT_EQ(capturedUID, 5);
    ASSERT_EQ(capturedPaths.size(), 1);
    EXPECT_EQ(capturedPaths.first(), canonicalPath);
}

// B13 (m_UID == 0): 调用 insertIntoAlbum(0, filePaths, AlbumDBType::Favourite)
TEST_F(ImportImagesThreadExtraTest, RunDetailExtra_UIDZero_InsertIntoFavourite)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QString filePath = createTempImage(dir, "img.png", 100, 100);

    int capturedUID = -999;
    QStringList capturedPaths;
    AlbumDBType capturedType = AlbumDBType::TypeCount;
    stub.set_lamda(ADDR(DBManager, insertIntoAlbum),
                   [&capturedUID, &capturedPaths, &capturedType](DBManager *, int UID, const QStringList &paths, AlbumDBType atype) -> bool {
                       capturedUID = UID;
                       capturedPaths = paths;
                       capturedType = atype;
                       return true;
                   });

    access_private_field::ImportImagesThreadm_paths(*m_thread) = QStringList{filePath};
    access_private_field::ImportImagesThreadm_UID(*m_thread) = 0;

    call_private_fun::ImportImagesThreadrunDetail(*m_thread);

    EXPECT_EQ(capturedUID, 0);
    EXPECT_EQ(capturedType, AlbumDBType::Favourite);
    ASSERT_EQ(capturedPaths.size(), 1);
}

// B13 (m_UID > 0) + B14: insertIntoAlbum with AutoImport + emit sigRefreshSlider/sigAddCustomAlbum
TEST_F(ImportImagesThreadExtraTest, RunDetailExtra_UIDPositive_InsertIntoAutoImport_EmitsSignals)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QString filePath = createTempImage(dir, "img.png", 100, 100);

    int capturedUID = -999;
    QStringList capturedPaths;
    AlbumDBType capturedType = AlbumDBType::TypeCount;
    stub.set_lamda(ADDR(DBManager, insertIntoAlbum),
                   [&capturedUID, &capturedPaths, &capturedType](DBManager *, int UID, const QStringList &paths, AlbumDBType atype) -> bool {
                       capturedUID = UID;
                       capturedPaths = paths;
                       capturedType = atype;
                       return true;
                   });

    access_private_field::ImportImagesThreadm_paths(*m_thread) = QStringList{filePath};
    access_private_field::ImportImagesThreadm_UID(*m_thread) = 7;

    auto *ac = AlbumControl::instance();
    QSignalSpy refreshSpy(ac, &AlbumControl::sigRefreshSlider);
    QSignalSpy addCustomSpy(ac, &AlbumControl::sigAddCustomAlbum);

    call_private_fun::ImportImagesThreadrunDetail(*m_thread);

    // B13 (UID > 0): insertIntoAlbum with AutoImport
    EXPECT_EQ(capturedUID, 7);
    EXPECT_EQ(capturedType, AlbumDBType::AutoImport);
    ASSERT_EQ(capturedPaths.size(), 1);

    // B14: sigRefreshSlider and sigAddCustomAlbum emitted
    EXPECT_EQ(refreshSpy.count(), 1);
    EXPECT_EQ(addCustomSpy.count(), 1);
    EXPECT_EQ(addCustomSpy.at(0).at(0).toInt(), 7);
}

// === setData 第二等价类 ===

// setData(QStringList, 0) 空列表: m_paths 为空, m_UID = 0
TEST_F(ImportImagesThreadExtraTest, SetData_EmptyStringList_UIDZero)
{
    stub.set_lamda(ADDR(LibUnionImage_NameSpace, localPath),
                   [](const QUrl &url) -> QString { return url.toLocalFile(); });

    ImportImagesThread thread;
    QStringList emptyPaths;
    thread.setData(emptyPaths, 0);

    const auto &stored = access_private_field::ImportImagesThreadm_paths(thread);
    EXPECT_EQ(stored.size(), 0);
    EXPECT_EQ(access_private_field::ImportImagesThreadm_UID(thread), 0);
}

// setData(QList<QUrl>, ..., checkRepeat=true): 第二等价类 (现有测试用 checkRepeat=false)
TEST_F(ImportImagesThreadExtraTest, SetData_UrlList_CheckRepeatTrue)
{
    stub.set_lamda(ADDR(LibUnionImage_NameSpace, localPath),
                   [](const QUrl &url) -> QString { return url.toLocalFile(); });

    ImportImagesThread thread;
    QList<QUrl> urls{QUrl("file:///a/b.png"), QUrl("file:///c/d.jpg")};
    thread.setData(urls, 3, true);

    const auto &stored = access_private_field::ImportImagesThreadm_paths(thread);
    EXPECT_EQ(stored.size(), 2);
    EXPECT_EQ(access_private_field::ImportImagesThreadm_UID(thread), 3);
    EXPECT_TRUE(access_private_field::ImportImagesThreadm_checkRepeat(thread));
}
