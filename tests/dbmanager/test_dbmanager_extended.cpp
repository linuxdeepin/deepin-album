// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

//
// Extended unit tests for DBManager — covers methods not exercised by
// test_dbmanager.cpp or test_dbmanager_extra.cpp:
//   - isDefaultAutoImportDB (boundary / range)
//   - getDefaultNotifyPaths / getDefaultNotifyPaths_group (tuple contents)
//   - defaultNotifyPathExists (exists / not-exists / not-dir / invalid-UID)
//   - getInfosByNameTimeline (filename / time / empty / special chars)
//   - insertSpUID (4 branches including Favorite migration)
//   - checkClassNameColumn (table without / with ClassName)
//   - checkDatabase upgrade path (version "5.9" → "6.0")
//   - sigDeleteProgress signal sequence via QSignalSpy
//

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QSqlQuery>
#include <QSqlDatabase>
#include <QDateTime>
#include <QSignalSpy>

#include "dbmanager/dbmanager.h"
#include "albumControl.h"
#include "unionimage/unionimage.h"
#include "unionimage/unionimage_global.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

// Access private methods
ACCESS_PRIVATE_FUN(DBManager, void(), checkDatabase)
ACCESS_PRIVATE_FUN(DBManager, void(const QString &), checkClassNameColumn)
ACCESS_PRIVATE_FUN(DBManager, const DBImgInfoList(const QString &) const, getInfosByNameTimeline)
ACCESS_PRIVATE_FUN(DBManager, void(const QString &, AlbumDBType, DBManager::SpUID), insertSpUID)

// ---- Helper: build a DBImgInfo for testing ----
static DBImgInfo makeImgInfoExt(const QString &path,
                                ItemType type = ItemTypePic,
                                const QString &className = QString(),
                                const QDateTime &time = QDateTime(QDate(2024, 6, 15), QTime(10, 30)))
{
    DBImgInfo info;
    info.filePath = path;
    info.itemType = type;
    info.className = className;
    info.time = time;
    info.changeTime = time;
    info.importTime = time;
    info.albumUID = "-1";
    return info;
}

// Remove all default notify paths for a given UID so that
// defaultNotifyPathExists returns false.
static void removeAllDefaultPathsForUID(int uid)
{
    auto tuple = DBManager::getDefaultNotifyPaths();
    auto uidList = std::get<2>(tuple);
    auto pathsList = std::get<0>(tuple);
    for (int i = 0; i < uidList.size(); ++i) {
        if (uidList[i] == uid) {
            QDir(pathsList[i]).removeRecursively();
        }
    }
}

// ---- Test fixture ----
class DBManagerExtendedTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "test_dbmanager_extended";
            static char *argv[] = {arg0, nullptr};
            new QGuiApplication(argc, argv);
        }

        s_dataHome = QDir::tempPath() + "/deepin-album-dbmanager-ut-"
                     + QString::number(QCoreApplication::applicationPid());
        QDir().mkpath(s_dataHome);
        qputenv("XDG_DATA_HOME", s_dataHome.toUtf8());

        m_db = DBManager::instance();

        QSqlDatabase db = QSqlDatabase::database();
        if (!db.isOpen()) {
            call_private_fun::DBManagercheckDatabase(*m_db);
        }
    }

    static void TearDownTestSuite()
    {
        // Final cleanup is handled by DBManagerTest::TearDownTestSuite().
    }

    void SetUp() override
    {
        m_db = DBManager::instance();
    }

    void TearDown() override
    {
        cleanupAllImages();
    }

    static void cleanupAllImages()
    {
        QSqlDatabase db = QSqlDatabase::database();
        if (!db.isOpen())
            return;
        QSqlQuery q(db);
        q.exec("DELETE FROM ImageTable3");
        q.exec("DELETE FROM AlbumTable3 WHERE UID >= 5");
        q.exec("DELETE FROM TrashTable3");
        q.exec("DELETE FROM CustomAutoImportPathTable3");
    }

    QString insertTestImage(const QString &filePath, const QString &uid = "-1")
    {
        DBImgInfoList infos;
        DBImgInfo info = makeImgInfoExt(filePath);
        info.albumUID = uid;
        infos << info;
        m_db->insertImgInfos(infos);
        return LibUnionImage_NameSpace::hashByString(filePath);
    }

    static DBManager *m_db;
    static QString s_dataHome;
};

DBManager *DBManagerExtendedTest::m_db = nullptr;
QString DBManagerExtendedTest::s_dataHome;

// =========================================================================
// 1. isDefaultAutoImportDB — boundary and range tests
// =========================================================================

TEST_F(DBManagerExtendedTest, IsDefaultAutoImportDB_BoundaryNotInAnyAlbum)
{
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(DBManager::u_NotInAnyAlbum));
}

TEST_F(DBManagerExtendedTest, IsDefaultAutoImportDB_BoundaryFavorite)
{
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(DBManager::u_Favorite));
}

TEST_F(DBManagerExtendedTest, IsDefaultAutoImportDB_BoundaryCustomStart)
{
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(DBManager::u_CustomStart));
}

TEST_F(DBManagerExtendedTest, IsDefaultAutoImportDB_InsideRange)
{
    EXPECT_TRUE(DBManager::isDefaultAutoImportDB(DBManager::u_ScreenCapture));
    EXPECT_TRUE(DBManager::isDefaultAutoImportDB(DBManager::u_Camera));
    EXPECT_TRUE(DBManager::isDefaultAutoImportDB(DBManager::u_Draw));
}

TEST_F(DBManagerExtendedTest, IsDefaultAutoImportDB_OutsideRange)
{
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(-5));
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(-1));
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(0));
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(4));
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(5));
    EXPECT_FALSE(DBManager::isDefaultAutoImportDB(100));
}

// =========================================================================
// 2. getDefaultNotifyPaths — tuple contents
// =========================================================================

TEST_F(DBManagerExtendedTest, GetDefaultNotifyPaths_ReturnsNonEmptyTuple)
{
    auto tuple = DBManager::getDefaultNotifyPaths();
    auto paths = std::get<0>(tuple);
    auto names = std::get<1>(tuple);
    auto uids = std::get<2>(tuple);

    auto picPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    auto moviePaths = QStandardPaths::standardLocations(QStandardPaths::MoviesLocation);

    int expectedSize = 0;
    if (!picPaths.isEmpty())
        expectedSize += 3;
    if (!moviePaths.isEmpty())
        expectedSize += 2;

    EXPECT_EQ(paths.size(), expectedSize);
    EXPECT_EQ(names.size(), expectedSize);
    EXPECT_EQ(uids.size(), expectedSize);
}

TEST_F(DBManagerExtendedTest, GetDefaultNotifyPaths_ContainsExpectedPaths)
{
    auto tuple = DBManager::getDefaultNotifyPaths();
    auto paths = std::get<0>(tuple);

    auto picPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    auto moviePaths = QStandardPaths::standardLocations(QStandardPaths::MoviesLocation);

    if (!picPaths.isEmpty()) {
        QString picBase = picPaths[0];
        EXPECT_TRUE(paths.contains(picBase + "/Screenshots"));
        EXPECT_TRUE(paths.contains(picBase + "/Camera"));
        EXPECT_TRUE(paths.contains(picBase + "/Draw"));
    }

    if (!moviePaths.isEmpty()) {
        QString movieBase = moviePaths[0];
        EXPECT_TRUE(paths.contains(movieBase + "/Screen Recordings"));
        EXPECT_TRUE(paths.contains(movieBase + "/Camera"));
    }
}

TEST_F(DBManagerExtendedTest, GetDefaultNotifyPaths_UIDsMatchExpectedValues)
{
    auto tuple = DBManager::getDefaultNotifyPaths();
    auto uids = std::get<2>(tuple);

    EXPECT_TRUE(uids.contains(DBManager::u_ScreenCapture));
    EXPECT_TRUE(uids.contains(DBManager::u_Camera));
    if (uids.size() > 2)
        EXPECT_TRUE(uids.contains(DBManager::u_Draw));
}

// =========================================================================
// 3. getDefaultNotifyPaths_group — tuple contents
// =========================================================================

TEST_F(DBManagerExtendedTest, GetDefaultNotifyPathsGroup_ReturnsThreeGroups)
{
    auto tuple = DBManager::getDefaultNotifyPaths_group();
    auto paths = std::get<0>(tuple);
    auto names = std::get<1>(tuple);
    auto uids = std::get<2>(tuple);

    EXPECT_EQ(paths.size(), 3);
    EXPECT_EQ(names.size(), 3);
    EXPECT_EQ(uids.size(), 3);
}

TEST_F(DBManagerExtendedTest, GetDefaultNotifyPathsGroup_GroupPathsCorrect)
{
    auto tuple = DBManager::getDefaultNotifyPaths_group();
    auto paths = std::get<0>(tuple);
    auto uids = std::get<2>(tuple);

    auto picPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    auto moviePaths = QStandardPaths::standardLocations(QStandardPaths::MoviesLocation);

    ASSERT_FALSE(picPaths.isEmpty());
    ASSERT_FALSE(moviePaths.isEmpty());

    QString picBase = picPaths[0];
    QString movieBase = moviePaths[0];

    for (int i = 0; i < 3; ++i) {
        if (uids[i] == DBManager::u_ScreenCapture) {
            EXPECT_EQ(paths[i].size(), 2);
            EXPECT_TRUE(paths[i].contains(picBase + "/Screenshots"));
            EXPECT_TRUE(paths[i].contains(movieBase + "/Screen Recordings"));
        } else if (uids[i] == DBManager::u_Camera) {
            EXPECT_EQ(paths[i].size(), 2);
            EXPECT_TRUE(paths[i].contains(picBase + "/Camera"));
            EXPECT_TRUE(paths[i].contains(movieBase + "/Camera"));
        } else if (uids[i] == DBManager::u_Draw) {
            EXPECT_EQ(paths[i].size(), 1);
            EXPECT_TRUE(paths[i].contains(picBase + "/Draw"));
        }
    }
}

// =========================================================================
// 4. defaultNotifyPathExists — exists / not-exists / not-dir / invalid-UID
//    Uses u_Draw (UID=3) which has only one path (Pictures/Draw),
//    making it straightforward to control existence.
// =========================================================================

TEST_F(DBManagerExtendedTest, DefaultNotifyPathExists_InvalidUIDReturnsFalse)
{
    EXPECT_FALSE(DBManager::defaultNotifyPathExists(DBManager::u_NotInAnyAlbum));
    EXPECT_FALSE(DBManager::defaultNotifyPathExists(DBManager::u_Favorite));
    EXPECT_FALSE(DBManager::defaultNotifyPathExists(DBManager::u_CustomStart));
    EXPECT_FALSE(DBManager::defaultNotifyPathExists(100));
}

TEST_F(DBManagerExtendedTest, DefaultNotifyPathExists_DirNotExistsReturnsFalse)
{
    // u_Draw only maps to Pictures/Draw — remove it to ensure non-existence
    removeAllDefaultPathsForUID(DBManager::u_Draw);
    EXPECT_FALSE(DBManager::defaultNotifyPathExists(DBManager::u_Draw));
}

TEST_F(DBManagerExtendedTest, DefaultNotifyPathExists_DirExistsReturnsTrue)
{
    auto picPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    if (picPaths.isEmpty())
        GTEST_SKIP() << "PicturesLocation not available";

    QString drawDir = picPaths[0] + "/Draw";
    QDir().mkpath(drawDir);

    EXPECT_TRUE(DBManager::defaultNotifyPathExists(DBManager::u_Draw));

    QDir(drawDir).removeRecursively();
}

TEST_F(DBManagerExtendedTest, DefaultNotifyPathExists_FileNotDirReturnsFalse)
{
    auto picPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    if (picPaths.isEmpty())
        GTEST_SKIP() << "PicturesLocation not available";

    QString drawPath = picPaths[0] + "/Draw";
    QDir(drawPath).removeRecursively();

    // Create a regular file where the directory should be
    QDir().mkpath(picPaths[0]);
    QFile f(drawPath);
    if (f.open(QIODevice::WriteOnly)) {
        f.write("not-a-dir");
        f.close();
    }

    EXPECT_FALSE(DBManager::defaultNotifyPathExists(DBManager::u_Draw));

    QFile::remove(drawPath);
}

// =========================================================================
// 5. getInfosByNameTimeline — filename / time / empty / special chars
// =========================================================================

TEST_F(DBManagerExtendedTest, GetInfosByNameTimeline_FilenameMatch)
{
    DBImgInfoList infos;
    infos << makeImgInfoExt("/ext/timeline_beach.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2024, 6, 15), QTime(10, 30)));
    infos << makeImgInfoExt("/ext/timeline_mountain.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2024, 7, 20), QTime(14, 0)));
    infos << makeImgInfoExt("/ext/other_file.png", ItemTypePic, QString(),
                            QDateTime(QDate(2024, 8, 1), QTime(9, 0)));
    m_db->insertImgInfos(infos);

    DBImgInfoList result = call_private_fun::DBManagergetInfosByNameTimeline(*m_db, "timeline");
    EXPECT_EQ(result.size(), 2);
}

TEST_F(DBManagerExtendedTest, GetInfosByNameTimeline_TimeMatch)
{
    DBImgInfoList infos;
    infos << makeImgInfoExt("/ext/time_match_1.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2024, 6, 15), QTime(10, 30)));
    infos << makeImgInfoExt("/ext/time_match_2.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2023, 6, 15), QTime(8, 0)));
    infos << makeImgInfoExt("/ext/no_time_match.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2024, 7, 20), QTime(14, 0)));
    m_db->insertImgInfos(infos);

    DBImgInfoList result = call_private_fun::DBManagergetInfosByNameTimeline(*m_db, "2024");
    EXPECT_GE(result.size(), 2);
}

TEST_F(DBManagerExtendedTest, GetInfosByNameTimeline_EmptyResult)
{
    DBImgInfoList infos;
    infos << makeImgInfoExt("/ext/empty_test.jpg");
    m_db->insertImgInfos(infos);

    DBImgInfoList result = call_private_fun::DBManagergetInfosByNameTimeline(*m_db, "nonexistent_keyword_xyz");
    EXPECT_TRUE(result.isEmpty());
}

TEST_F(DBManagerExtendedTest, GetInfosByNameTimeline_SpecialCharacters)
{
    DBImgInfoList infos;
    infos << makeImgInfoExt("/ext/special_test.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2024, 6, 15), QTime(10, 30)));
    m_db->insertImgInfos(infos);

    DBImgInfoList result = call_private_fun::DBManagergetInfosByNameTimeline(*m_db, "'; DROP TABLE--");
    EXPECT_TRUE(result.isEmpty());

    QSqlDatabase db = QSqlDatabase::database();
    QStringList tables = db.tables();
    EXPECT_TRUE(tables.contains("ImageTable3"));
}

TEST_F(DBManagerExtendedTest, GetInfosByNameTimeline_OrderedByTimeDesc)
{
    DBImgInfoList infos;
    infos << makeImgInfoExt("/ext/order_oldest.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2023, 1, 1), QTime(1, 0)));
    infos << makeImgInfoExt("/ext/order_newest.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2024, 12, 31), QTime(23, 0)));
    infos << makeImgInfoExt("/ext/order_middle.jpg", ItemTypePic, QString(),
                            QDateTime(QDate(2024, 6, 15), QTime(10, 0)));
    m_db->insertImgInfos(infos);

    DBImgInfoList result = call_private_fun::DBManagergetInfosByNameTimeline(*m_db, "order");
    ASSERT_EQ(result.size(), 3);

    EXPECT_GE(result[0].time, result[1].time);
    EXPECT_GE(result[1].time, result[2].time);
}

// =========================================================================
// 6. insertSpUID — 4 branches
// =========================================================================

TEST_F(DBManagerExtendedTest, InsertSpUID_BranchAlreadyExistsReturnsEarly)
{
    // u_Favorite (0) is inserted during checkDatabase initialization.
    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);

    q.exec("SELECT COUNT(*) FROM AlbumTable3 WHERE UID=0");
    ASSERT_TRUE(q.next());
    int countBefore = q.value(0).toInt();
    ASSERT_GE(countBefore, 1);

    call_private_fun::DBManagerinsertSpUID(*m_db, "Favorite", Favourite, DBManager::u_Favorite);

    q.exec("SELECT COUNT(*) FROM AlbumTable3 WHERE UID=0");
    ASSERT_TRUE(q.next());
    int countAfter = q.value(0).toInt();
    EXPECT_EQ(countAfter, countBefore);
}

TEST_F(DBManagerExtendedTest, InsertSpUID_BranchPathNotExistsNoInsert)
{
    // Use u_Draw (3) which maps to only Pictures/Draw.
    // Remove the directory so defaultNotifyPathExists returns false.
    removeAllDefaultPathsForUID(DBManager::u_Draw);

    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);
    q.exec("DELETE FROM AlbumTable3 WHERE UID=3");

    call_private_fun::DBManagerinsertSpUID(*m_db, "Draw", AutoImport, DBManager::u_Draw);

    q.exec("SELECT COUNT(*) FROM AlbumTable3 WHERE UID=3");
    ASSERT_TRUE(q.next());
    EXPECT_EQ(q.value(0).toInt(), 0);
}

TEST_F(DBManagerExtendedTest, InsertSpUID_BranchNewInsertWithPathExists)
{
    auto picPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    if (picPaths.isEmpty())
        GTEST_SKIP() << "PicturesLocation not available";

    QString drawDir = picPaths[0] + "/Draw";
    QDir().mkpath(drawDir);

    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);
    q.exec("DELETE FROM AlbumTable3 WHERE UID=3");

    call_private_fun::DBManagerinsertSpUID(*m_db, "Draw", AutoImport, DBManager::u_Draw);

    q.prepare("SELECT AlbumName FROM AlbumTable3 WHERE UID=3");
    q.exec();
    ASSERT_TRUE(q.next());
    EXPECT_EQ(q.value(0).toString().toStdString(), "Draw");

    QDir(drawDir).removeRecursively();
    q.exec("DELETE FROM AlbumTable3 WHERE UID=3");
}

TEST_F(DBManagerExtendedTest, InsertSpUID_BranchFavoriteMigration)
{
    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);

    // Delete existing UID=0 entries
    q.exec("DELETE FROM AlbumTable3 WHERE UID=0");

    // Insert a stale Favorite album with a different UID but AlbumDBType=Favourite(0)
    q.prepare("INSERT INTO AlbumTable3 (AlbumName, PathHash, AlbumDBType, UID) VALUES (?, ?, ?, ?)");
    q.addBindValue("OldFavorite");
    q.addBindValue("");
    q.addBindValue(static_cast<int>(Favourite));
    q.addBindValue(999);
    ASSERT_TRUE(q.exec());

    q.exec("SELECT COUNT(*) FROM AlbumTable3 WHERE UID=999");
    ASSERT_TRUE(q.next());
    EXPECT_EQ(q.value(0).toInt(), 1);

    // Call insertSpUID with u_Favorite — should insert UID=0 and migrate
    call_private_fun::DBManagerinsertSpUID(*m_db, "Favorite", Favourite, DBManager::u_Favorite);

    // UID=0 should now exist
    q.exec("SELECT COUNT(*) FROM AlbumTable3 WHERE UID=0");
    ASSERT_TRUE(q.next());
    EXPECT_GE(q.value(0).toInt(), 1);

    // The stale UID=999 should have been migrated to UID=0
    q.exec("SELECT COUNT(*) FROM AlbumTable3 WHERE UID=999");
    ASSERT_TRUE(q.next());
    EXPECT_EQ(q.value(0).toInt(), 0);

    // Cleanup: remove extra rows, keep one Favorite entry
    q.exec("DELETE FROM AlbumTable3 WHERE UID=0 AND AlbumName != 'Favorite'");
}

// =========================================================================
// 7. checkClassNameColumn — table without / with ClassName
//    NOTE: table name must NOT contain the substring "ClassName",
//    because checkClassNameColumn checks the CREATE TABLE SQL string
//    for "ClassName" (case-insensitive), which includes the table name.
// =========================================================================

TEST_F(DBManagerExtendedTest, CheckClassNameColumn_AddsColumnWhenMissing)
{
    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);

    q.exec("DROP TABLE IF EXISTS UT_TestTableA");
    ASSERT_TRUE(q.exec("CREATE TABLE UT_TestTableA ("
                       "PathHash TEXT, FilePath TEXT)"));

    // Verify ClassName is not in the table definition
    q.exec("SELECT sql FROM sqlite_master WHERE type='table' AND name='UT_TestTableA'");
    ASSERT_TRUE(q.next());
    EXPECT_FALSE(q.value(0).toString().contains("ClassName", Qt::CaseInsensitive));

    // Call checkClassNameColumn
    call_private_fun::DBManagercheckClassNameColumn(*m_db, "UT_TestTableA");

    // Verify ClassName was added
    ASSERT_TRUE(q.exec("PRAGMA table_info(UT_TestTableA)"));
    QStringList columns;
    while (q.next()) {
        columns << q.value(1).toString();
    }
    EXPECT_TRUE(columns.contains("ClassName"));

    q.exec("DROP TABLE IF EXISTS UT_TestTableA");
}

TEST_F(DBManagerExtendedTest, CheckClassNameColumn_NoOpWhenColumnExists)
{
    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);

    q.exec("DROP TABLE IF EXISTS UT_TestTableB");
    ASSERT_TRUE(q.exec("CREATE TABLE UT_TestTableB ("
                       "PathHash TEXT, FilePath TEXT, ClassName TEXT)"));

    call_private_fun::DBManagercheckClassNameColumn(*m_db, "UT_TestTableB");

    // Verify table still has exactly one ClassName column
    ASSERT_TRUE(q.exec("PRAGMA table_info(UT_TestTableB)"));
    int classNameCount = 0;
    while (q.next()) {
        if (q.value(1).toString() == "ClassName")
            classNameCount++;
    }
    EXPECT_EQ(classNameCount, 1);

    q.exec("DROP TABLE IF EXISTS UT_TestTableB");
}

// =========================================================================
// 8. checkDatabase upgrade path — version "5.9" → "6.0"
//    Sets AlbumVersion to "5.9" then calls checkDatabase() to trigger
//    the upgrade path, which calls checkClassNameColumn and updates
//    the version to "6.0".
// =========================================================================

TEST_F(DBManagerExtendedTest, CheckDatabase_UpgradeFrom59To60)
{
    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);

    // Set version to "5.9" to simulate an old database
    ASSERT_TRUE(q.exec("UPDATE AlbumVersion SET version = '5.9'"));

    q.exec("SELECT version FROM AlbumVersion");
    ASSERT_TRUE(q.next());
    EXPECT_EQ(q.value(0).toString().toStdString(), "5.9");

    // Call checkDatabase() to trigger the upgrade path.
    // checkDatabase() will detect version "5.9", call checkClassNameColumn
    // on ImageTable3 and TrashTable3, and update the version to "6.0".
    // NOTE: checkDatabase() calls QSqlDatabase::addDatabase("QSQLITE") which
    // replaces the default connection, so we must obtain a fresh connection
    // and create a new QSqlQuery afterwards.
    call_private_fun::DBManagercheckDatabase(*m_db);

    db = QSqlDatabase::database();
    QSqlQuery q2(db);

    // Verify version was upgraded to "6.0"
    q2.exec("SELECT version FROM AlbumVersion");
    ASSERT_TRUE(q2.next());
    EXPECT_EQ(q2.value(0).toString().toStdString(), "6.0");

    // Verify ClassName column still exists in ImageTable3
    ASSERT_TRUE(q2.exec("PRAGMA table_info(ImageTable3)"));
    QStringList imgColumns;
    while (q2.next()) {
        imgColumns << q2.value(1).toString();
    }
    EXPECT_TRUE(imgColumns.contains("ClassName"));

    // Verify ClassName column still exists in TrashTable3
    ASSERT_TRUE(q2.exec("PRAGMA table_info(TrashTable3)"));
    QStringList trashColumns;
    while (q2.next()) {
        trashColumns << q2.value(1).toString();
    }
    EXPECT_TRUE(trashColumns.contains("ClassName"));
}

// =========================================================================
// 9. sigDeleteProgress — QSignalSpy on insertTrashImgInfos
// =========================================================================

TEST_F(DBManagerExtendedTest, SigDeleteProgress_EmittedWithCorrectSequence)
{
    StubExt stub;
    stub.set_lamda(ADDR(AlbumControl, initMonitor), [](AlbumControl *) -> void {});
    stub.set_lamda(ADDR(AlbumControl, initDeviceMonitor), [](AlbumControl *) -> void {});

    AlbumControl *ac = AlbumControl::instance();
    ASSERT_NE(ac, nullptr);

    QSignalSpy spy(ac, &AlbumControl::sigDeleteProgress);

    DBImgInfoList infos;
    infos << makeImgInfoExt("/ext/delete_progress_1.jpg");
    infos << makeImgInfoExt("/ext/delete_progress_2.jpg");
    infos << makeImgInfoExt("/ext/delete_progress_3.jpg");

    m_db->insertTrashImgInfos(infos, true);

    EXPECT_EQ(spy.count(), 3);

    if (spy.count() >= 3) {
        QList<QVariant> args1 = spy.takeFirst();
        EXPECT_EQ(args1.at(0).toInt(), 1);
        EXPECT_EQ(args1.at(1).toInt(), 3);

        QList<QVariant> args2 = spy.takeFirst();
        EXPECT_EQ(args2.at(0).toInt(), 2);
        EXPECT_EQ(args2.at(1).toInt(), 3);

        QList<QVariant> args3 = spy.takeFirst();
        EXPECT_EQ(args3.at(0).toInt(), 3);
        EXPECT_EQ(args3.at(1).toInt(), 3);
    }

    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);
    q.exec("DELETE FROM TrashTable3");
}

TEST_F(DBManagerExtendedTest, SigDeleteProgress_NotEmittedWhenShowWaitDialogFalse)
{
    StubExt stub;
    stub.set_lamda(ADDR(AlbumControl, initMonitor), [](AlbumControl *) -> void {});
    stub.set_lamda(ADDR(AlbumControl, initDeviceMonitor), [](AlbumControl *) -> void {});

    AlbumControl *ac = AlbumControl::instance();
    ASSERT_NE(ac, nullptr);

    QSignalSpy spy(ac, &AlbumControl::sigDeleteProgress);

    DBImgInfoList infos;
    infos << makeImgInfoExt("/ext/no_progress_1.jpg");
    infos << makeImgInfoExt("/ext/no_progress_2.jpg");

    m_db->insertTrashImgInfos(infos, false);

    EXPECT_EQ(spy.count(), 0);

    QSqlDatabase db = QSqlDatabase::database();
    QSqlQuery q(db);
    q.exec("DELETE FROM TrashTable3");
}

TEST_F(DBManagerExtendedTest, SigDeleteProgress_EmptyListNoEmission)
{
    StubExt stub;
    stub.set_lamda(ADDR(AlbumControl, initMonitor), [](AlbumControl *) -> void {});
    stub.set_lamda(ADDR(AlbumControl, initDeviceMonitor), [](AlbumControl *) -> void {});

    AlbumControl *ac = AlbumControl::instance();
    ASSERT_NE(ac, nullptr);

    QSignalSpy spy(ac, &AlbumControl::sigDeleteProgress);

    DBImgInfoList infos;
    m_db->insertTrashImgInfos(infos, true);

    EXPECT_EQ(spy.count(), 0);
}
