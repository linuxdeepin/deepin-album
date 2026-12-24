// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dbmanager.h"
#include "ddlog.h"
//#include "application.h"
//#include "controller/signalmanager.h"
#include "unionimage/baseutils.h"
#include "unionimage/imageutils.h"
#include "unionimage/unionimage.h"
#include "unionimage/unionimage_global.h"
#include "../albumControl.h"

#include <QDebug>
#include <QDir>
#include <QMutex>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrent>

//#include "imageengineapi.h"

static const int kSqlBatchSize = 500;

namespace {
// 返回比所有以 prefix 开头的字符串都大的最小上界，用于把前缀匹配改写为可走索引的范围查询：
// s 以 prefix 开头 <=> prefix <= s < prefixUpperBound(prefix)
QString prefixUpperBound(const QString &prefix)
{
    QString upper = prefix;
    while (!upper.isEmpty()) {
        const ushort last = upper.at(upper.size() - 1).unicode();
        if (last < 0xD7FF) {
            upper[upper.size() - 1] = QChar(last + 1);
            return upper;
        }
        upper.chop(1);
    }
    // 空前缀匹配所有字符串，用一个足够大的上界
    return QString(QChar(0xD7FF));
}
}

DBManager *DBManager::m_dbManager = nullptr;
std::once_flag DBManager::instanceFlag;
QReadWriteLock DBManager::m_fileMutex;

DBManager *DBManager::instance()
{
    // qCDebug(albumLog) << "DBManager::instance - Entry";
    //线程安全单例
    std::call_once(instanceFlag, []() {
        m_dbManager = new DBManager;
    });
    // qCDebug(albumLog) << "DBManager::instance - Exit";
    return m_dbManager;
}

DBManager::DBManager(QObject *parent)
    : QObject(parent)
{
    // qCDebug(albumLog) << "DBManager::DBManager - Entry";

    //指定路径
    DATABASE_PATH = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QDir::separator();
    qCInfo(albumLog) << "Database path:" << DATABASE_PATH;
    DATABASE_NAME = "deepinalbum.db";

    EMPTY_HASH_STR = LibUnionImage_NameSpace::hashByString(QString(" "));
    checkDatabase();
    // qCDebug(albumLog) << "DBManager::DBManager - Exit";
}

const QStringList DBManager::getAllPaths(const ItemType &filterType) const
{
    qCDebug(albumLog) << "DBManager::getAllPaths - Entry";
    QMutexLocker mutex(&m_dbMutex);
    QStringList paths;

    m_query->setForwardOnly(true);
    if (filterType == ItemTypePic || filterType == ItemTypeVideo) {
        bool b = m_query->prepare("SELECT FilePath FROM ImageTable3 WHERE FileType = :Type") ;
        m_query->bindValue(":Type", filterType);
        if (!b || ! m_query->exec()) {
            return paths;
        }
        while (m_query->next()) {
            paths << m_query->value(0).toString();
        }
    }

    else {
        if (!m_query->exec("SELECT FilePath FROM ImageTable3")) {
            return paths;
        } else {
            while (m_query->next()) {
                paths << m_query->value(0).toString();
            }
        }
    }


    qCDebug(albumLog) << "DBManager::getAllPaths - Exit, paths:" << paths;
    return paths;
}

QSet<QString> DBManager::getExistingPaths(const QStringList &paths) const
{
    QSet<QString> existing;
    if (paths.isEmpty())
        return existing;

    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);

    //分批查询，避免超过 SQLITE_MAX_VARIABLE_NUMBER（默认999）
    for (int batchStart = 0; batchStart < paths.size(); batchStart += kSqlBatchSize) {
        int batchEnd = std::min(batchStart + kSqlBatchSize, static_cast<int>(paths.size()));
        int batchCount = batchEnd - batchStart;

        QStringList placeholders;
        for (int i = 0; i < batchCount; ++i)
            placeholders << "?";

        QString sql = QString("SELECT DISTINCT FilePath FROM ImageTable3 WHERE PathHash IN (%1)").arg(placeholders.join(","));
        if (!m_query->prepare(sql))
            return existing;

        for (int i = batchStart; i < batchEnd; ++i)
            m_query->addBindValue(LibUnionImage_NameSpace::hashByString(paths.at(i)));

        if (!m_query->exec())
            return existing;

        while (m_query->next())
            existing << m_query->value(0).toString();
    }

    return existing;
}

const DBImgInfoList DBManager::getAllInfos(int loadCount)const
{
    qCDebug(albumLog) << "DBManager::getAllInfos - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);
    bool b = false;
    if (loadCount == 0) {
        b = m_query->prepare("SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, PathHash, ClassName FROM ImageTable3 order by Time desc");
    } else {
        b = m_query->prepare("SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, PathHash, ClassName FROM ImageTable3 order by Time desc limit 80");
    }
    if (!b || ! m_query->exec()) {
        return infos;
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.itemType = static_cast<ItemType>(m_query->value(6).toInt());
            info.pathHash = m_query->value(7).toString();
            info.className = m_query->value(8).toString();
            infos << info;
        }
    }
    qCDebug(albumLog) << "DBManager::getAllInfos - Exit";
    return infos;
}

const DBImgInfoList DBManager::getAllInfosSort(const ItemType &filterType) const
{
    qCDebug(albumLog) << "DBManager::getAllInfosSort - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);
    bool b = false;
    if (filterType == ItemTypeNull) {
        b = m_query->prepare("SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, PathHash, ClassName FROM ImageTable3 ORDER BY Time DESC");
    } else {
        b = m_query->prepare("SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, PathHash, ClassName FROM ImageTable3 WHERE FileType = :Type ORDER BY Time DESC");
        m_query->bindValue(":Type", filterType);
    }
    if (!b || ! m_query->exec()) {
        return infos;
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.itemType = static_cast<ItemType>(m_query->value(6).toInt());
            info.pathHash = m_query->value(7).toString();
            info.className = m_query->value(8).toString();
            infos << info;
        }
    }
    qCDebug(albumLog) << "DBManager::getAllInfosSort - Exit";
    return infos;
}

const DBImgInfoList DBManager::getAllInfosByUID(QString UID) const
{
    qCDebug(albumLog) << "DBManager::getAllInfosByUID - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);
    bool b = m_query->prepare("SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, UID, PathHash, ClassName FROM ImageTable3 WHERE UID = :UID order by Time desc");
    m_query->bindValue(":UID", UID);

    if (!b || ! m_query->exec()) {
        qCDebug(albumLog) << "DBManager::getAllInfosByUID - Exit, exec failed";
        return infos;
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.itemType = static_cast<ItemType>(m_query->value(6).toInt());
            info.albumUID = m_query->value(7).toString();
            info.pathHash = m_query->value(8).toString();
            info.className = m_query->value(9).toString();
            infos << info;
        }
    }
    qCDebug(albumLog) << "DBManager::getAllInfosByUID - Exit";
    return infos;
}

const QList<QDateTime> DBManager::getAllTimelines() const
{
    qCDebug(albumLog) << "DBManager::getAllTimelines - Entry";
    QMutexLocker mutex(&m_dbMutex);
    QList<QDateTime> times;
    m_query->setForwardOnly(true);
    if (!m_query->exec("SELECT DISTINCT Time FROM ImageTable3 ORDER BY Time DESC")) {
        qCDebug(albumLog) << "DBManager::getAllTimelines - Exit, exec failed";
        return times;
    } else {
        while (m_query->next()) {
            times << m_query->value(0).toDateTime();
        }
    }
    qCDebug(albumLog) << "DBManager::getAllTimelines - Exit";
    return times;
}

const DBImgInfoList DBManager::getInfosByTimeline(const QDateTime &timeline, const ItemType &filterType) const
{
    qCDebug(albumLog) << "DBManager::getInfosByTimeline - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);
    bool b = false;
    if (filterType == ItemTypePic || filterType == ItemTypeVideo) {
        b = m_query->prepare(QString("SELECT FilePath, FileType, ClassName FROM ImageTable3 "
                                     "WHERE Time = :Date AND FileType = :Type ORDER BY Time DESC"));
        m_query->bindValue(":Date", timeline);
        m_query->bindValue(":Type", filterType);
    } else {
        b = m_query->prepare(QString("SELECT FilePath, FileType, ClassName FROM ImageTable3 "
                                     "WHERE Time = :Date ORDER BY Time DESC"));
    }
    if (!b || !m_query->exec()) {
        qCDebug(albumLog) << "DBManager::getInfosByTimeline - Exit, exec failed";
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.itemType = static_cast<ItemType>(m_query->value(1).toInt());
            info.className = m_query->value(2).toString();
            infos << info;
        }
    }

    qCDebug(albumLog) << "DBManager::getInfosByTimeline - Exit";
    return infos;
}

const QList<QDateTime> DBManager::getImportTimelines() const
{
    qCDebug(albumLog) << "DBManager::getImportTimelines - Entry";
    QMutexLocker mutex(&m_dbMutex);
    QList<QDateTime> importtimes;

    m_query->setForwardOnly(true);
    if (!m_query->exec("SELECT DISTINCT STRFTIME(\"%Y-%m-%d %H:%M\", ImportTime) FROM ImageTable3 ORDER BY ImportTime DESC")) {
    } else {
        while (m_query->next()) {
            importtimes << m_query->value(0).toDateTime();
        }
    }
    qCDebug(albumLog) << "DBManager::getImportTimelines - Exit";
    return importtimes;
}

const DBImgInfoList DBManager::getInfosByImportTimeline(const QDateTime &timeline, const ItemType &filterType) const
{
    qCDebug(albumLog) << "DBManager::getInfosByImportTimeline - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);
    bool b = false;
    if (filterType == ItemTypePic || filterType == ItemTypeVideo) {
        b = m_query->prepare(QString("SELECT FilePath, FileType, ClassName FROM ImageTable3 "
                                     "WHERE STRFTIME(\"%Y-%m-%d %H:%M\", ImportTime) = STRFTIME(\"%Y-%m-%d %H:%M\", :Date) AND FileType = :Type ORDER BY Time DESC"));
        m_query->bindValue(":Date", timeline);
        m_query->bindValue(":Type", filterType);
    } else {
        b = m_query->prepare(QString("SELECT FilePath, FileType, ClassName FROM ImageTable3 "
                                     "WHERE STRFTIME(\"%Y-%m-%d %H:%M\", ImportTime) = STRFTIME(\"%Y-%m-%d %H:%M\", :Date) ORDER BY Time DESC"));
        m_query->bindValue(":Date", timeline);
    }

    if (!b || !m_query->exec()) {
        qCDebug(albumLog) << "DBManager::getInfosByImportTimeline - Exit, exec failed";
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.itemType = static_cast<ItemType>(m_query->value(1).toInt());
            info.className = m_query->value(2).toString();
            infos << info;
        }
    }

    qCDebug(albumLog) << "DBManager::getInfosByImportTimeline - Exit";
    return infos;
}

const DBImgInfo DBManager::getInfoByPath(const QString &path) const
{
    qCDebug(albumLog) << "DBManager::getInfoByPath - Entry";
    DBImgInfoList list = getImgInfos("FilePath", path, true);
    if (list.count() < 1) {
        return DBImgInfo();
    } else {
        return list.first();
    }
    qCDebug(albumLog) << "DBManager::getInfoByPath - Exit";
}

const DBImgInfoList DBManager::getInfosByPath(const QString &path) const
{
    qCDebug(albumLog) << "DBManager::getInfosByPath - Entry";
    return getImgInfos("FilePath", path, true);
}

int DBManager::getImgsCount(const ItemType &filterType) const
{
    qCDebug(albumLog) << "DBManager::getImgsCount - Entry";
    QMutexLocker mutex(&m_dbMutex);

    m_query->setForwardOnly(true);
    bool b = false;
    if (filterType == ItemTypePic || filterType == ItemTypeVideo) {
        b = m_query->prepare(QString("SELECT COUNT(*) FROM ImageTable3 "
                                     "WHERE FileType = :Type"));
        m_query->bindValue(":Type", filterType);
        if (!b || !m_query->exec()) {
            qCDebug(albumLog) << "DBManager::getImgsCount - Exit, exec failed";
        } else {
            int count = 0;
            while (m_query->next()) {
                DBImgInfo info;
                count =  m_query->value(0).toInt();
            }
            return count;
        }
    } else {
        if (m_query->exec("SELECT COUNT(*) FROM ImageTable3")) {
            m_query->first();
            int count = m_query->value(0).toInt();
            qCDebug(albumLog) << "DBManager::getImgsCount - Exit";
            return count;
        }
    }

    qCDebug(albumLog) << "DBManager::getImgsCount - Exit, count: 0";
    return 0;
}

void DBManager::insertImgInfos(const DBImgInfoList &infos)
{
    qCDebug(albumLog) << "DBManager::insertImgInfos - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        qCWarning(albumLog) << "Failed to begin transaction:" << m_query->lastError().text();
        return;
    }

    QString qs("REPLACE INTO ImageTable3 (PathHash, FilePath, FileName, Time, "
               "ChangeTime, ImportTime, FileType, UID, ClassName) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");

    if (!m_query->prepare(qs)) {
        qCWarning(albumLog) << "Failed to prepare insert statement:" << m_query->lastError().text();
        return;
    }

    for (const auto &info : infos) {
        m_query->addBindValue(LibUnionImage_NameSpace::hashByString(info.filePath));
        m_query->addBindValue(info.filePath);
        m_query->addBindValue(info.getFileNameFromFilePath());
        m_query->addBindValue(info.time);
        m_query->addBindValue(info.changeTime);
        m_query->addBindValue(info.importTime);
        m_query->addBindValue(info.itemType);
        m_query->addBindValue(info.albumUID);
        m_query->addBindValue(info.className);
        if (!m_query->exec()) {
            qCWarning(albumLog) << "Failed to insert image:" << info.filePath << m_query->lastError().text();
        }
    }

    if (!m_query->exec("COMMIT")) {
        qCWarning(albumLog) << "Failed to commit transaction:" << m_query->lastError().text();
    } else {
        qCInfo(albumLog) << "Successfully inserted" << infos.size() << "images";
    }
    qCDebug(albumLog) << "DBManager::insertImgInfos - Exit";
}

void DBManager::removeImgInfos(const QStringList &paths)
{
    qCDebug(albumLog) << "DBManager::removeImgInfos - Entry";
    if (paths.isEmpty()) {
        qCDebug(albumLog) << "No images to remove";
        return;
    }

    qCInfo(albumLog) << "Removing" << paths.size() << "images from database";

    // Collect info before removing data
    QStringList pathHashs;
    std::transform(paths.begin(), paths.end(), std::back_inserter(pathHashs), [](const QString & path) {
        return LibUnionImage_NameSpace::hashByString(path);
    });

    QMutexLocker mutex(&m_dbMutex);

    // Remove from albums table
    m_query->setForwardOnly(true);
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        qCWarning(albumLog) << "Failed to begin transaction:" << m_query->lastError().text();
        return;
    }

    QString qs("DELETE FROM AlbumTable3 WHERE PathHash=:hash");
    if (!m_query->prepare(qs)) {
        qCWarning(albumLog) << "Failed to prepare delete statement:" << m_query->lastError().text();
        return;
    }

    for (auto &eachHash : pathHashs) {
        m_query->bindValue(":hash", eachHash);
        if (!m_query->exec()) {
            qCWarning(albumLog) << "Failed to remove from AlbumTable3:" << m_query->lastError().text();
        }
    }

    if (!m_query->exec("COMMIT")) {
        qCWarning(albumLog) << "Failed to commit transaction:" << m_query->lastError().text();
    }

    // Remove from image table
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        qCWarning(albumLog) << "Failed to begin transaction:" << m_query->lastError().text();
        return;
    }

    qs = "DELETE FROM ImageTable3 WHERE PathHash=:hash";
    if (!m_query->prepare(qs)) {
        qCWarning(albumLog) << "Failed to prepare delete statement:" << m_query->lastError().text();
        return;
    }

    for (auto &eachHash : pathHashs) {
        m_query->bindValue(":hash", eachHash);
        if (!m_query->exec()) {
            qCWarning(albumLog) << "Failed to remove from ImageTable3:" << m_query->lastError().text();
        }
    }

    if (!m_query->exec("COMMIT")) {
        qCWarning(albumLog) << "Failed to commit transaction:" << m_query->lastError().text();
    } else {
        qCInfo(albumLog) << "Successfully removed" << paths.size() << "images";
    }
    qCDebug(albumLog) << "DBManager::removeImgInfos - Exit";
}

void DBManager::removeImgInfosNoSignal(const QStringList &paths)
{
    qCDebug(albumLog) << "DBManager::removeImgInfosNoSignal - Entry";
    QMutexLocker mutex(&m_dbMutex);
    if (paths.isEmpty()) {
        return;
    }

    // Collect info before removing data
    QStringList pathHashs;
    for (QString path : paths) {
        pathHashs << LibUnionImage_NameSpace::hashByString(path);
    }

    // Remove from albums table
    m_query->setForwardOnly(true);
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
//        qCDebug(albumLog) << "begin transaction failed.";
    }
    QString qs("DELETE FROM AlbumTable3 WHERE PathHash=\"%1\"");
    for (auto &eachHash : pathHashs) {
        if (!m_query->exec(qs.arg(eachHash))) {
            ;
        }
    }

    if (!m_query->exec("COMMIT")) {
        //        qCDebug(albumLog) << "COMMIT failed.";
    }

    // Remove from image table
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
    }
    qs = "DELETE FROM ImageTable3 WHERE PathHash=\"%1\"";
    for (auto &eachHash : pathHashs) {
        if (!m_query->exec(qs.arg(eachHash))) {
        }
    }

    if (!m_query->exec("COMMIT")) {
        qCDebug(albumLog) << "DBManager::removeImgInfosNoSignal - Exit, exec failed";
    }
    qCDebug(albumLog) << "DBManager::removeImgInfosNoSignal - Exit";
}

const DBImgInfoList DBManager::getInfosForClass(const QString &className) const
{
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);

    //切换到UID后，纯关键字搜索应该不受影响
    QString queryStr = "SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, ClassName, PathHash FROM ImageTable3 "
                       "WHERE ClassName='" + className + "' ORDER BY Time DESC";

    bool b = m_query->prepare(queryStr);

    if (!b || !m_query->exec()) {
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.itemType = ItemType(m_query->value(6).toInt());
            info.className = m_query->value(7).toString();
            info.pathHash = m_query->value(8).toString();
            infos << info;
        }
    }
    return infos;
}

const DBImgInfoList DBManager::getInfosForClassAndKeyword(const QString &className, const QString &keywords) const
{
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);

    //切换到UID后，纯关键字搜索应该不受影响
    QString queryStr = "SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, ClassName, PathHash FROM ImageTable3 "
                       "WHERE ClassName='" + className + "' AND FileName like '%" + keywords + "%' ORDER BY Time DESC";

    bool b = m_query->prepare(queryStr);

    if (!b || !m_query->exec()) {
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.itemType = ItemType(m_query->value(6).toInt());
            info.className = m_query->value(7).toString();
            info.pathHash = m_query->value(8).toString();
            infos << info;
        }
    }
    return infos;
}

const QList<std::pair<int, QString>> DBManager::getAllAlbumNames(AlbumDBType atype) const
{
    qCDebug(albumLog) << "DBManager::getAllAlbumNames - Entry";
    QMutexLocker mutex(&m_dbMutex);
    QList<std::pair<int, QString>> list;
    m_query->setForwardOnly(true);
    //以UID和相册名称同时作为筛选条件，名称作为UI显示用，UID作为UI和数据库通信的钥匙
    if (m_query->exec(QString("SELECT DISTINCT UID, AlbumName FROM AlbumTable3 WHERE AlbumDBType=%1 ORDER BY UID").arg(atype))) {
        while (m_query->next()) {
            list.push_back(std::make_pair(m_query->value(0).toInt(), m_query->value(1).toString()));
        }
    }

    qCDebug(albumLog) << "DBManager::getAllAlbumNames - Exit";
    return list;
}

bool DBManager::isDefaultAutoImportDB(int UID)
{
    qCDebug(albumLog) << "DBManager::isDefaultAutoImportDB - Entry";
    if (UID > u_Favorite && UID < u_CustomStart) {
        return true;
    } else {
        return false;
    }
}

std::tuple<QStringList, QStringList, QList<int>> DBManager::getDefaultNotifyPaths()
{
    qCDebug(albumLog) << "DBManager::getDefaultNotifyPaths - Entry";
    //图片路径
    QStringList monitorPaths;
    QStringList monitorAlbumNames;
    QList<int>  monitorAlbumUIDs;
    auto stdPicPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    if (!stdPicPaths.isEmpty()) {
        qCDebug(albumLog) << "DBManager::getDefaultNotifyPaths - stdPicPaths is not empty";
        auto stdPicPath = stdPicPaths[0];

        monitorPaths.push_back(stdPicPath + "/Screenshots");
        monitorPaths.push_back(stdPicPath + "/Camera");
        monitorPaths.push_back(stdPicPath + "/Draw");

        monitorAlbumNames.push_back(tr("Screen Capture"));
        monitorAlbumNames.push_back(tr("Camera"));
        monitorAlbumNames.push_back(tr("Draw"));

        monitorAlbumUIDs.push_back(DBManager::SpUID::u_ScreenCapture);
        monitorAlbumUIDs.push_back(DBManager::SpUID::u_Camera);
        monitorAlbumUIDs.push_back(DBManager::SpUID::u_Draw);
    }

    //视频路径
    auto stdMoviePaths = QStandardPaths::standardLocations(QStandardPaths::MoviesLocation);
    if (!stdMoviePaths.isEmpty()) {
        qCDebug(albumLog) << "DBManager::getDefaultNotifyPaths - stdMoviePaths is not empty";
        auto stdMoviePath = stdMoviePaths[0];

        monitorPaths.push_back(stdMoviePath + "/Screen Recordings");
        monitorPaths.push_back(stdMoviePath + "/Camera");

        monitorAlbumNames.push_back(tr("Screen Capture"));
        monitorAlbumNames.push_back(tr("Camera"));

        monitorAlbumUIDs.push_back(DBManager::SpUID::u_ScreenCapture);
        monitorAlbumUIDs.push_back(DBManager::SpUID::u_Camera);
    }

    //返回tuple数据
    qCDebug(albumLog) << "DBManager::getDefaultNotifyPaths - Exit";
    return std::make_tuple(monitorPaths, monitorAlbumNames, monitorAlbumUIDs);
}

std::tuple<QList<QStringList>, QStringList, QList<int>> DBManager::getDefaultNotifyPaths_group()
{
    qCDebug(albumLog) << "DBManager::getDefaultNotifyPaths_group - Entry";
    QList<QStringList> monitorPaths;
    QStringList monitorAlbumNames;
    QList<int>  monitorAlbumUIDs;

    //获取基础路径
    auto stdPicPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    auto stdPicPath = stdPicPaths[0];
    auto stdMoviePaths = QStandardPaths::standardLocations(QStandardPaths::MoviesLocation);
    auto stdMoviePath = stdMoviePaths[0];

    //截图录屏
    monitorPaths.push_back({stdPicPath + "/Screenshots", stdMoviePath + "/Screen Recordings"});
    monitorAlbumNames.push_back(tr("Screen Capture"));
    monitorAlbumUIDs.push_back(DBManager::SpUID::u_ScreenCapture);

    //相机
    monitorPaths.push_back({stdPicPath + "/Camera", stdMoviePath + "/Camera"});
    monitorAlbumNames.push_back(tr("Camera"));
    monitorAlbumUIDs.push_back(DBManager::SpUID::u_Camera);

    //画板
    monitorPaths.push_back({stdPicPath + "/Draw"});
    monitorAlbumNames.push_back(tr("Draw"));
    monitorAlbumUIDs.push_back(DBManager::SpUID::u_Draw);

    //返回tuple数据
    qCDebug(albumLog) << "DBManager::getDefaultNotifyPaths_group - Exit";
    return std::make_tuple(monitorPaths, monitorAlbumNames, monitorAlbumUIDs);
}

bool DBManager::defaultNotifyPathExists(int UID)
{
    qCDebug(albumLog) << "DBManager::defaultNotifyPathExists - Entry";
    if (!isDefaultAutoImportDB(UID)) { //如果连默认导入UID都不是，直接返回
        return false;
    }

    auto pathsListTuple = getDefaultNotifyPaths();
    auto uidList = std::get<2>(pathsListTuple);
    auto pathsList = std::get<0>(pathsListTuple);

    bool isExists = false;
    for (int i = 0; i != uidList.size(); ++i) {
        if (uidList[i] == UID) {
            QFileInfo currentPath(pathsList[i]);
            if (currentPath.exists() && currentPath.isDir()) {
                isExists = true;
                break;
            }
        }
    }
    qCDebug(albumLog) << "DBManager::defaultNotifyPathExists - Exit";
    return isExists;
}

const QStringList DBManager::getPathsByAlbum(int UID) const
{
    qCDebug(albumLog) << "DBManager::getPathsByAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);
    QStringList list;
    m_query->setForwardOnly(true);
    bool b = m_query->prepare("SELECT DISTINCT i.FilePath "
                              "FROM ImageTable3 AS i, AlbumTable3 AS a "
                              "WHERE i.PathHash=a.PathHash "
                              "AND a.UID=:UID ");
    m_query->bindValue(":UID", UID);
    if (!b || ! m_query->exec()) {
    } else {
        while (m_query->next()) {
            list << m_query->value(0).toString();
        }
    }

    qCDebug(albumLog) << "DBManager::getPathsByAlbum - Exit";
    return list;
}

const DBImgInfoList DBManager::getInfosByAlbum(int UID, bool needTimeData, ItemType itemType) const
{
    qCDebug(albumLog) << "DBManager::getInfosByAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);

    QString fileTypeQuery = "";
    if (itemType == ItemTypePic)
        fileTypeQuery = "AND i.FileType=3";
    else if (itemType == ItemTypeVideo)
        fileTypeQuery = "AND i.FileType=4";
    else
        fileTypeQuery = "";


    if (needTimeData) {
        bool b = m_query->prepare(QString("SELECT DISTINCT i.FilePath, i.FileType, i.Time, i.ChangeTime, i.ImportTime, i.ClassName "
                                          "FROM ImageTable3 AS i, AlbumTable3 AS a "
                                          "WHERE i.PathHash=a.PathHash "
                                          "AND a.UID=%1 %2 ORDER BY Time DESC").arg(UID).arg(fileTypeQuery));
        if (!b || ! m_query->exec()) {
        } else {
            while (m_query->next()) {
                DBImgInfo info;
                info.filePath = m_query->value(0).toString();
                info.itemType = static_cast<ItemType>(m_query->value(1).toInt());
                info.time = m_query->value(2).toDateTime();
                info.changeTime = m_query->value(3).toDateTime();
                info.importTime = m_query->value(4).toDateTime();
                info.className = m_query->value(5).toString();
                infos << info;
            }
        }
    } else {
        bool b = m_query->prepare(QString("SELECT DISTINCT i.FilePath, i.FileType, ClassName "
                                          "FROM ImageTable3 AS i, AlbumTable3 AS a "
                                          "WHERE i.PathHash=a.PathHash "
                                          "AND a.UID=%1 %2 ORDER BY Time DESC").arg(UID).arg(fileTypeQuery));
        if (!b || ! m_query->exec()) {
        } else {
            while (m_query->next()) {
                DBImgInfo info;
                info.filePath = m_query->value(0).toString();
                info.itemType = static_cast<ItemType>(m_query->value(1).toInt());
                info.className = m_query->value(2).toString();
                infos << info;
            }
        }
    }

    qCDebug(albumLog) << "DBManager::getInfosByAlbum - Exit";
    return infos;
}

int DBManager::getItemsCountByAlbum(int UID, const ItemType &type) const
{
    qCDebug(albumLog) << "DBManager::getItemsCountByAlbum - Entry";
    int count = 0;
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    bool b = m_query->prepare("SELECT i.FileType "
                              "FROM ImageTable3 AS i, AlbumTable3 AS a "
                              "WHERE i.PathHash=a.PathHash "
                              "AND a.UID=:UID ");
    m_query->bindValue(":UID", UID);
    if (!b || ! m_query->exec()) {
        //    qCWarning(albumLog) << "Get ImgInfo by album failed: " << query.lastError();
    } else {
        while (m_query->next()) {
            ItemType itemType = static_cast<ItemType>(m_query->value(0).toInt());
            if (type == ItemTypeNull || itemType == type) {
                count++;
            }
        }
    }
    qCDebug(albumLog) << __FUNCTION__ << "---count = " << count;
    return count;
}

//判断是否所有要查询的数据都在要查询的相册中
bool DBManager::isAllImgExistInAlbum(int UID, const QStringList &paths, AlbumDBType atype) const
{
    qCDebug(albumLog) << "DBManager::isAllImgExistInAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    QString sql("SELECT COUNT(*) FROM AlbumTable3 WHERE PathHash In ( %1 ) AND UID = :UID AND AlbumDBType =:atype ");

    QString hashList;
    for (int i = 0; i < paths.size(); i++) {
        QString path = paths.at(i);

        if (hashList.length() > 0) {
            hashList += ", ";
        }
        hashList += "'";
        hashList += LibUnionImage_NameSpace::hashByString(path);
        hashList += "'";
    }

    bool b = m_query->prepare(sql.arg(hashList));

    if (!b) {
        return false;
    }
    m_query->bindValue(":UID", UID);
    m_query->bindValue(":atype", atype);
    if (m_query->exec()) {
        m_query->first();
        if (m_query->value(0).toInt() == paths.size()) {
            return true;
        } else {
            return false;
        }
    } else {
        return false;
    }
    qCDebug(albumLog) << "DBManager::isAllImgExistInAlbum - Exit";
}

bool DBManager::isImgExistInAlbum(int UID, const QString &path) const
{
    qCDebug(albumLog) << "DBManager::isImgExistInAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    bool b = m_query->prepare("SELECT COUNT(*) FROM AlbumTable3 WHERE PathHash = :hash "
                              "AND UID = :UID ");
    if (!b) {
        return false;
    }
    m_query->bindValue(":hash", LibUnionImage_NameSpace::hashByString(path));
    m_query->bindValue(":UID", UID);
    if (m_query->exec()) {
        m_query->first();
        return (m_query->value(0).toInt() == 1);
    } else {
        return false;
    }
}

void DBManager::addCustomAlbumIdByPaths(int UID, const QStringList &paths)
{
    qCDebug(albumLog) << "DBManager::addCustomAlbumIdByPaths - Entry";
    //记录每个图片下关联的相册ID
    QMap<QString, QStringList> path2UidList;
    for (const auto &path : paths) {
        DBImgInfoList tempInfos = DBManager::instance()->getInfosByPath(path);
        if (tempInfos.size() > 0) {
            path2UidList.insert(path, tempInfos.first().albumUID.split(","));
        }
    }

    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);

    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
//        qCDebug(albumLog) << query.lastError();
    }
    QString qs("UPDATE ImageTable3 SET UID = :uid WHERE PathHash = :ph");

    if (!m_query->prepare(qs)) {
    }

    // 新的相册ID以逗号','隔开，追加到UID字段中
    for (const auto &path : paths) {
        QString uid = QString::number(UID);
        QStringList uidList = path2UidList[path];
        if (uidList.indexOf(uid) == -1) {
            uidList.push_back(uid);
            uidList.removeAll("-1");

            m_query->bindValue(":uid", uidList.join(","));
            m_query->bindValue(":ph", LibUnionImage_NameSpace::hashByString(path));
            if (!m_query->exec()) {
                //qCDebug(albumLog) << "update uid failed";
            }
        }
    }

    if (!m_query->exec("COMMIT")) {
        //qCDebug(albumLog) << m_query->lastError();
    }
    mutex.unlock();
    qCDebug(albumLog) << "DBManager::addCustomAlbumIdByPaths - Exit";
}

void DBManager::removeCustomAlbumIdByPaths(int UID, const QStringList &paths)
{
    qCDebug(albumLog) << "DBManager::removeCustomAlbumIdByPaths - Entry";
    //记录每个图片下关联的相册ID
    QMap<QString, QStringList> path2UidList;
    for (const auto &path : paths) {
        DBImgInfoList tempInfos = DBManager::instance()->getInfosByPath(path);
        if (tempInfos.size() > 0) {
            path2UidList.insert(path, tempInfos.first().albumUID.split(","));
        }
    }

    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);

    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
//        qCDebug(albumLog) << query.lastError();
    }
    QString qs("UPDATE ImageTable3 SET UID = :uid WHERE PathHash = :ph");

    if (!m_query->prepare(qs)) {
    }

    // 新的相册ID以逗号','隔开，追加到UID字段中
    for (const auto &path : paths) {
        QString uid = QString::number(UID);
        QStringList uidList = path2UidList[path];
        if (uidList.indexOf(uid) != -1) {
            uidList.removeAll(uid);
        }
        m_query->bindValue(":uid", uidList.size() == 0 ? "-1" : uidList.join(","));
        m_query->bindValue(":ph", LibUnionImage_NameSpace::hashByString(path));
        if (!m_query->exec()) {
            //qCDebug(albumLog) << "remove uid failed";
        }

    }

    if (!m_query->exec("COMMIT")) {
        //qCDebug(albumLog) << m_query->lastError();
    }
    mutex.unlock();
    qCDebug(albumLog) << "DBManager::removeCustomAlbumIdByPaths - Exit";
}

QString DBManager::getAlbumNameFromUID(int UID) const
{
    qCDebug(albumLog) << "DBManager::getAlbumNameFromUID - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    bool b = m_query->exec(QString("SELECT DISTINCT AlbumName FROM AlbumTable3 WHERE UID=%1").arg(UID));
    if (!b || !m_query->next()) {
        qCDebug(albumLog) << "DBManager::getAlbumNameFromUID - Exit, exec failed";
        return QString();
    }

    qCDebug(albumLog) << "DBManager::getAlbumNameFromUID - Exit";
    return m_query->value(0).toString();
}

AlbumDBType DBManager::getAlbumDBTypeFromUID(int UID) const
{
    qCDebug(albumLog) << "DBManager::getAlbumDBTypeFromUID - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    bool b = m_query->exec(QString("SELECT DISTINCT AlbumDBType FROM AlbumTable3 WHERE UID=%1").arg(UID));
    if (!b || !m_query->next()) {
        qCDebug(albumLog) << "DBManager::getAlbumDBTypeFromUID - Exit, exec failed";
        return TypeCount;
    }

    qCDebug(albumLog) << "DBManager::getAlbumDBTypeFromUID - Exit";
    return static_cast<AlbumDBType>(m_query->value(0).toInt());
}

bool DBManager::isAlbumExistInDB(int UID, AlbumDBType atype) const
{
    qCDebug(albumLog) << "DBManager::isAlbumExistInDB - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    bool b = m_query->prepare("SELECT COUNT(*) FROM AlbumTable3 WHERE UID = :UID AND AlbumDBType =:atype");
    if (!b) {
        qCDebug(albumLog) << "DBManager::isAlbumExistInDB - Exit, exec failed";
        return false;
    }
    m_query->bindValue(":UID", UID);
    m_query->bindValue(":atype", atype);
    if (m_query->exec()) {
        m_query->first();
        return (m_query->value(0).toInt() >= 1);
    } else {
        qCDebug(albumLog) << "DBManager::isAlbumExistInDB - Exit, exec failed";
        return false;
    }
}

int DBManager::createAlbum(const QString &album, const QStringList &paths, AlbumDBType atype)
{
    qCDebug(albumLog) << "DBManager::createAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);
    int currentUID = albumMaxUID++;
    QStringList pathHashs;
    for (QString path : paths) {
        pathHashs << LibUnionImage_NameSpace::hashByString(path);
    }
    m_query->setForwardOnly(true);
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
    }
    auto qs = QString("REPLACE INTO AlbumTable3 (AlbumId, AlbumName, PathHash, AlbumDBType, UID) VALUES (null, \"%1\", ?, %2, %3)").arg(album).arg(atype).arg(currentUID);
    bool b = m_query->prepare(qs);
    if (!b) {
        qCDebug(albumLog) << "DBManager::createAlbum - Exit, exec failed";
        return -1;
    }

    for (auto &eachHash : pathHashs) {
        m_query->addBindValue(eachHash);
        if (!m_query->exec()) {
        }
    }

    if (!m_query->exec("COMMIT")) {
        qCDebug(albumLog) << "DBManager::createAlbum - Exit, exec failed";
    }

    //FIXME: Don't insert the repeated filepath into the same album
    //Delete the same data
    QString ps = "DELETE FROM AlbumTable3 where AlbumId NOT IN"
                 "(SELECT min(AlbumId) FROM AlbumTable3 GROUP BY"
                 " UID, PathHash, AlbumDBType) AND PathHash != \"%1\""
                 " AND AlbumDBType =%2 ";
    if (!m_query->exec(ps.arg(EMPTY_HASH_STR).arg(atype))) {
        //   qCDebug(albumLog) << "delete same date failed!";
    }

    //把当前UID传出去
    qCDebug(albumLog) << "DBManager::createAlbum - Exit";
    return currentUID;
}

bool DBManager::insertIntoAlbum(int UID, const QStringList &paths, AlbumDBType atype)
{
    qCDebug(albumLog) << "DBManager::insertIntoAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);

    if (!m_query->exec(QString("SELECT DISTINCT AlbumName FROM AlbumTable3 WHERE UID=%1").arg(UID)) || !m_query->next()) {
        qCWarning(albumLog) << m_query->lastError().text();
        return false; //没找到这个UID，需要先执行创建
    }

    auto album = m_query->value(0).toString();

    m_query->setForwardOnly(true);
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
    }

    QString qs = QString("REPLACE INTO AlbumTable3 (AlbumId, AlbumName, AlbumDBType, UID, PathHash)"
                         " VALUES (null, \"%1\", %2, %3, ?)")
                 .arg(album).arg(atype).arg(UID);
    if (!m_query->prepare(qs)) {
    }
    for (auto &eachPath : paths) {
        if (QFile::exists(eachPath)) { //需要路径存在才能执行添加到相册
            m_query->addBindValue(LibUnionImage_NameSpace::hashByString(eachPath));
            if (!m_query->exec()) {
            }
        }
    }

    if (!m_query->exec("COMMIT")) {
    }

    //FIXME: Don't insert the repeated filepath into the same album
    //Delete the same data
    QString ps = "DELETE FROM AlbumTable3 where AlbumId NOT IN"
                 "(SELECT min(AlbumId) FROM AlbumTable3 GROUP BY"
                 " UID, PathHash, AlbumDBType) AND PathHash != \"%1\""
                 " AND AlbumDBType = %2 ";
    if (!m_query->exec(ps.arg(EMPTY_HASH_STR).arg(atype))) {
        //   qCDebug(albumLog) << "delete same date failed!";
    }

    mutex.unlock();

    //发信号通知上层
//    emit dApp->signalM->insertedIntoAlbum(UID, paths);

    qCDebug(albumLog) << "DBManager::insertIntoAlbum - Exit";
    return true;
}

void DBManager::removeAlbum(int UID)
{
    qCDebug(albumLog) << "DBManager::removeAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);
    if (!m_query->exec(QString("DELETE FROM AlbumTable3 WHERE UID=") + QString::number(UID))) {
    }
    qCDebug(albumLog) << "DBManager::removeAlbum - Exit";
}

void DBManager::removeFromAlbum(int UID, const QStringList &paths, AlbumDBType atype)
{
    qCDebug(albumLog) << "DBManager::removeFromAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);

    QStringList pathHashs;
    std::transform(paths.begin(), paths.end(), std::back_inserter(pathHashs), [](const QString & path) {
        return LibUnionImage_NameSpace::hashByString(path);
    });
    bool success = true;
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        ;
    }
    QString qs = QString("DELETE FROM AlbumTable3 WHERE UID=%1 AND PathHash=:hash AND AlbumDBType=%2").arg(UID).arg(atype);
    if (!m_query->prepare(qs)) {
    }
    for (auto &eachHashs : pathHashs) {
        m_query->bindValue(":hash", eachHashs);
        if (!m_query->exec()) {
            success = false;
        }
    }
    if (!m_query->exec("COMMIT")) {
        ;
    }
    mutex.unlock();
    qCDebug(albumLog) << "DBManager::removeFromAlbum - Exit";
//    if (success) {
//        emit dApp->signalM->removedFromAlbum(UID, paths);
//    }
}

bool DBManager::renameAlbum(int UID, const QString &newAlbum, AlbumDBType atype)
{
    qCDebug(albumLog) << "DBManager::renameAlbum - Entry";
    QMutexLocker mutex(&m_dbMutex);
    if (!m_query->exec(QString("UPDATE AlbumTable3 SET AlbumName=\"%1\" WHERE UID=%2 AND AlbumDBType=%3").arg(newAlbum).arg(UID).arg(atype))) {
        return false;
    }

    qCDebug(albumLog) << "DBManager::renameAlbum - Exit, return true";
    return true;
}

void DBManager::updateClassName2DB(const DBImgInfoList &infos)
{
    QMutexLocker mutex(&m_dbMutex);

    m_query->setForwardOnly(true);
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        //        qCDebug(albumLog) << m_query->lastError();
    }

    QString qs = QString("UPDATE ImageTable3 SET ClassName=:classname WHERE PathHash=:pathhash");
    if (!m_query->prepare(qs)) {
        //        qCDebug(albumLog) << m_query->lastError();
    }

    for (auto info : infos) {
        m_query->bindValue(":classname", info.className);
        m_query->bindValue(":pathhash", info.pathHash);
        if (!m_query->exec()) {
            //qCDebug(albumLog) << "update classname failed";
        }
    }

    if (!m_query->exec("COMMIT")) {
        //qCDebug(albumLog) << m_query->lastError();
    }
    mutex.unlock();
}

const DBImgInfoList DBManager::getInfosByNameTimeline(const QString &value) const
{
    qCDebug(albumLog) << "DBManager::getInfosByNameTimeline - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);

    QString queryStr = "SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, ClassName FROM ImageTable3 "
                       "WHERE FileName like '%" + value + "%' OR Time like '%" + value + "%' ORDER BY Time DESC";

    bool b = m_query->prepare(queryStr);

    if (!b || !m_query->exec()) {
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.itemType = static_cast<ItemType>(m_query->value(6).toInt());
            info.className = m_query->value(7).toString();
            infos << info;
        }
    }
    qCDebug(albumLog) << "DBManager::getInfosByNameTimeline - Exit";
    return infos;
}

const DBImgInfoList DBManager::getInfosForKeyword(const QString &keywords) const
{
    qCDebug(albumLog) << "DBManager::getInfosForKeyword - Entry";
    const DBImgInfoList list = getInfosByNameTimeline(keywords);
    if (list.count() < 1) {
        return DBImgInfoList();
    } else {
        qCDebug(albumLog) << "DBManager::getInfosForKeyword - Exit";
        return list;
    }
}

const DBImgInfoList DBManager::getTrashInfosForKeyword(const QString &keywords) const
{
    qCDebug(albumLog) << "DBManager::getTrashInfosForKeyword - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);

    //切换到UID后，纯关键字搜索应该不受影响
    QString queryStr = "SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, ClassName AlbumName FROM TrashTable3 "
                       "WHERE FileName like '%" + keywords + "%' OR Time like '%" + keywords + "%' ORDER BY Time DESC";

    bool b = m_query->prepare(queryStr);

    if (!b || !m_query->exec()) {
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.itemType = ItemType(m_query->value(6).toInt());
            info.className = m_query->value(7).toString();
            infos << info;
        }
    }
    qCDebug(albumLog) << "DBManager::getTrashInfosForKeyword - Exit";
    return infos;
}

const DBImgInfoList DBManager::getInfosForKeyword(int UID, const QString &keywords) const
{
    qCDebug(albumLog) << "DBManager::getInfosForKeyword - Entry";
    QMutexLocker mutex(&m_dbMutex);

    DBImgInfoList infos;

    QString queryStr = "SELECT DISTINCT i.FilePath, i.FileName, i.Dir, i.Time, i.ChangeTime, i.ImportTime, i.ClassName "
                       "FROM ImageTable3 AS i "
                       "inner join AlbumTable3 AS a on i.PathHash=a.PathHash AND a.UID=:UID "
                       "WHERE i.FileName like '%" + keywords + "%' ORDER BY Time DESC"; //OR Time like '%" + keywords + "%' 移除按时间搜索

    m_query->setForwardOnly(true);
    bool b = m_query->prepare(queryStr);
    m_query->bindValue(":UID", UID);

    if (!b || ! m_query->exec()) {
        qCDebug(albumLog) << "DBManager::getInfosForKeyword - Exit, exec failed";
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.className = m_query->value(7).toString();
            infos << info;
        }
    }
    qCDebug(albumLog) << "DBManager::getInfosForKeyword - Exit";
    return infos;
}

bool DBManager::updateImgPath(const QString &oldPath, const QString &newPath)
{
    qCDebug(albumLog) << "DBManager::updateImgPath - Entry";
    QString oldHash = LibUnionImage_NameSpace::hashByString(oldPath);
    QString newHash = LibUnionImage_NameSpace::hashByString(newPath);

    QMutexLocker mutex(&m_dbMutex);

    // 更新 AlbumTable3 表的 PathHash
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        qCDebug(albumLog) << m_query->lastError();
        return false;
    }
    QString updateAlbumQs = "UPDATE AlbumTable3 SET PathHash=:newHash WHERE PathHash=:oldHash";
    if (!m_query->prepare(updateAlbumQs)) {
        // 处理错误
    }
    m_query->bindValue(":newHash", newHash);
    m_query->bindValue(":oldHash", oldHash);
    if (!m_query->exec()) {
        return false;
    }
    if (!m_query->exec("COMMIT")) {
        qCDebug(albumLog) << m_query->lastError();
        return false;
    }

    // 更新 ImageTable3 表的 PathHash 和 filePath
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        qCDebug(albumLog) << m_query->lastError();
        return false;
    }
    QString updateImageQs = "UPDATE ImageTable3 SET PathHash=:newHash, filePath=:newPath WHERE PathHash=:oldHash";
    if (!m_query->prepare(updateImageQs)) {
        // 处理错误
    }
    m_query->bindValue(":newHash", newHash);
    m_query->bindValue(":newPath", newPath);
    m_query->bindValue(":oldHash", oldHash);
    if (!m_query->exec()) {
        // 处理错误
        return false;
    }
    if (!m_query->exec("COMMIT")) {
    //    qCDebug(albumLog) << m_query->lastError();
        return false;
    }
    qCDebug(albumLog) << "DBManager::updateImgPath - Exit, return true";
    return true;
}

const QMultiMap<QString, QString> DBManager::getAllPathAlbumNames() const
{
    qCDebug(albumLog) << "DBManager::getAllPathAlbumNames - Entry";
    QMutexLocker mutex(&m_dbMutex);

    QMultiMap<QString, QString> infos;

    QString queryStr = "SELECT DISTINCT i.FilePath, a.UID "
                       "FROM ImageTable3 AS i, AlbumTable3 AS a "
                       "inner join AlbumTable3 on i.PathHash=a.PathHash "
                       "where a.AlbumDBType = 1";

    m_query->setForwardOnly(true);
    bool b = m_query->prepare(queryStr);
    if (!b || ! m_query->exec()) {
//        qCWarning(albumLog) << "getAllPathAlbumNames failed: " << query.lastError();
    } else {
        while (m_query->next()) {
            infos.insert(m_query->value(0).toString(), m_query->value(1).toString());
        }
    }
    qCDebug(albumLog) << "DBManager::getAllPathAlbumNames - Exit";
    return infos;
}

const DBImgInfoList DBManager::getImgInfos(const QString &key, const QString &value, bool needTimeData) const
{
    qCDebug(albumLog) << "DBManager::getImgInfos - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);

    // FilePath 没有索引，而 PathHash = md5(FilePath) 属于主键索引。
    // 按路径查询时改用 PathHash 命中索引，同时保留 FilePath 比较以防哈希碰撞。
    // 取值一律绑定参数，避免路径中含有引号时 SQL 出错。
    const bool byPath = (key == QLatin1String("FilePath"));
    const QString whereClause = byPath ? QStringLiteral("WHERE PathHash = :hash AND FilePath = :value ")
                                       : QStringLiteral("WHERE %1 = :value ").arg(key);
    auto bindWhere = [&]() {
        if (byPath) {
            m_query->bindValue(":hash", LibUnionImage_NameSpace::hashByString(value));
        }
        m_query->bindValue(":value", value);
    };

    if (needTimeData) {
        bool b = m_query->prepare(QString("SELECT FilePath, Time, ChangeTime, ImportTime, FileType, UID, ClassName FROM ImageTable3 ")
                                  + whereClause + "ORDER BY Time DESC");
        if (b) {
            bindWhere();
        }
        if (!b || !m_query->exec()) {
        } else {
            while (m_query->next()) {
                DBImgInfo info;
                info.filePath = m_query->value(0).toString();
                info.time = m_query->value(1).toDateTime();
                info.changeTime = m_query->value(2).toDateTime();
                info.importTime = m_query->value(3).toDateTime();
                info.itemType = static_cast<ItemType>(m_query->value(4).toInt());
                info.albumUID = m_query->value(5).toString();
                info.className = m_query->value(6).toString();
                infos << info;
            }
        }
    } else { //取消读取时间数据以加速
        bool b = m_query->prepare(QString("SELECT FilePath, FileType, UID, ClassName FROM ImageTable3 ")
                                  + whereClause + "ORDER BY Time DESC");
        if (b) {
            bindWhere();
        }
        if (!b || !m_query->exec()) {
        } else {
            while (m_query->next()) {
                DBImgInfo info;
                info.filePath = m_query->value(0).toString();
                info.itemType = static_cast<ItemType>(m_query->value(1).toInt());
                info.albumUID = m_query->value(2).toString();
                info.className = m_query->value(3).toString();
                infos << info;
            }
        }
    }
    qCDebug(albumLog) << "DBManager::getImgInfos - Exit";
    return infos;
}

bool DBManager::checkCustomAutoImportPathIsNotified(const QString &path)
{
    qCDebug(albumLog) << "DBManager::checkCustomAutoImportPathIsNotified - Entry";
    //检查是否是默认路径，这一段不涉及数据库操作，不需要加锁
    auto defaultPath = getDefaultNotifyPaths();
    auto pathsList = std::get<0>(defaultPath);
    for (auto &eachPath : pathsList) {
        if (path.startsWith(eachPath) || eachPath.startsWith(path)) {
            if (path.size() > eachPath.size() && path.at(eachPath.size()) == '/') {
                return true;
            } else if (eachPath.size() > path.size() && eachPath.at(path.size()) == '/') {
                return true;
            } else if (eachPath.size() == path.size()) {
                return true;
            }
        }
    }

    QMutexLocker mutex(&m_dbMutex);

    //这里再去检查已有的数据库
    if (!m_query->exec("SELECT FullPath FROM CustomAutoImportPathTable3")) {
        return true;
    }

    while (m_query->next()) {
        auto eachPath = m_query->value(0).toString();
        if (path.startsWith(eachPath) || eachPath.startsWith(path)) {
            if (path.size() > eachPath.size() && path.at(eachPath.size()) == '/') {
                return true;
            } else if (eachPath.size() > path.size() && eachPath.at(path.size()) == '/') {
                return true;
            } else if (eachPath.size() == path.size()) {
                return true;
            }
        }
    }

    qCDebug(albumLog) << "DBManager::checkCustomAutoImportPathIsNotified - Exit, return false";
    return false;
}

int DBManager::createNewCustomAutoImportPath(const QString &path, const QString &albumName)
{
    qCDebug(albumLog) << "DBManager::createNewCustomAutoImportPath - Entry";
    QMutexLocker mutex(&m_dbMutex);

    //1.新建相册
    int UID = albumMaxUID++;

    if (!m_query->exec(QString("REPLACE INTO AlbumTable3 (AlbumId, AlbumName, PathHash, AlbumDBType, UID) VALUES (null, \"%1\", \"%2\", %3, %4)")
                       .arg(albumName).arg("7215ee9c7d9dc229d2921a40e899ec5f").arg(AutoImport).arg(UID))) {
        return -1;
    }

    //2.新建保存路径

    if (!m_query->exec(QString("INSERT INTO CustomAutoImportPathTable3 (UID, FullPath, AlbumName) VALUES (%1, \"%2\", \"%3\")")
                       .arg(UID).arg(path).arg(albumName))) {
        return -1;
    }

    qCDebug(albumLog) << "DBManager::createNewCustomAutoImportPath - Exit, return UID";
    return UID;
}

void DBManager::removeCustomAutoImportPath(int UID)
{
    qCDebug(albumLog) << "DBManager::removeCustomAutoImportPath - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);

    //0.查询在该监控路径下的图片
    if (!m_query->exec(QString("SELECT PathHash FROM AlbumTable3 WHERE UID=") + QString::number(UID))) {
    }
    QStringList hashs;
    while (m_query->next()) {
        hashs.push_back(m_query->value(0).toString());
    }

    //移除占位hash
    auto removeIter = std::remove_if(hashs.begin(), hashs.end(), [](const QString & hash) {
        return hash == "7215ee9c7d9dc229d2921a40e899ec5f";
    });
    hashs.erase(removeIter, hashs.end());

    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
    }

    //1.删除图片

    //1.1查询要删除的图片的路径，后面用于通知上层UI进行改变
    QStringList paths;
    if (!m_query->prepare("SELECT FilePath FROM ImageTable3 WHERE PathHash=:hash")) {
    }
    for (auto &eachHash : hashs) {
        m_query->bindValue(":hash", eachHash);
        if (!m_query->exec() || !m_query->next()) {
        }
        paths.push_back(m_query->value(0).toString());
    }

    //1.2执行删除
    if (!m_query->prepare("DELETE FROM ImageTable3 WHERE PathHash=:hash")) {
    }
    for (auto &eachHash : hashs) {
        m_query->bindValue(":hash", eachHash);
        if (!m_query->exec()) {
        }
    }

    //2.删除路径
    if (!m_query->exec(QString("DELETE FROM CustomAutoImportPathTable3 WHERE UID=") + QString::number(UID))) {
    }

    //3.删除相册
    if (!m_query->prepare("DELETE FROM AlbumTable3 WHERE PathHash=:hash")) {
    }
    for (auto &eachHash : hashs) {
        m_query->bindValue(":hash", eachHash);
        if (!m_query->exec()) {
        }
    }

    //补个刀以清除占位hash
    if (!m_query->exec(QString("DELETE FROM AlbumTable3 WHERE UID=") + QString::number(UID))) {
    }

    if (!m_query->exec("COMMIT")) {
    }

    //发送信号通知上层
    mutex.unlock();
    qCDebug(albumLog) << "DBManager::removeCustomAutoImportPath - Exit";
//    emit dApp->signalM->imagesRemoved();
//    emit dApp->signalM->imagesRemovedPar(paths);
}

QMap <int, QString> DBManager::getAllCustomAutoImportUIDAndPath()
{
    qCDebug(albumLog) << "DBManager::getAllCustomAutoImportUIDAndPath - Entry";
    QMap <int, QString> result;

    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);

    if (!m_query->exec("SELECT UID, FullPath FROM CustomAutoImportPathTable3")) {
        return result;
    }

    while (m_query->next()) {
        result.insert(m_query->value(0).toInt(), m_query->value(1).toString());
    }

    qCDebug(albumLog) << "DBManager::getAllCustomAutoImportUIDAndPath - Exit";
    return result;
}

QStringList DBManager::getAllCustomAutoImportNames()
{
    qCDebug(albumLog) << "DBManager::getAllCustomAutoImportNames - Entry";
    QStringList result;

    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);

    if (!m_query->exec("SELECT AlbumName FROM CustomAutoImportPathTable3")) {
        return result;
    }

    while (m_query->next()) {
        result.push_back(m_query->value(0).toString());
    }

    qCDebug(albumLog) << "DBManager::getAllCustomAutoImportNames - Exit";
    return result;
}

void DBManager::checkDatabase()
{
    qCDebug(albumLog) << "DBManager::checkDatabase - Entry";
    //先建文件夹，再建数据库
    QDir dd(DATABASE_PATH);
    if (! dd.exists()) {
        dd.mkpath(DATABASE_PATH);
        qCDebug(albumLog) << "Created database directory:" << DATABASE_PATH;
    }

    auto db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(DATABASE_PATH + DATABASE_NAME);
    if (!db.open()) {
        qCCritical(albumLog) << "Failed to open database:" << db.lastError().text();
    } else {
        qCInfo(albumLog) << "Database opened successfully";
    }
    m_query = new QSqlQuery(db);

    // 创建Table的语句都是加了IF NOT EXISTS的，直接运行就可以了
    // 注释里面的是实际我们希望的类型，而下面的SQL语句是SQLite3接受的类型

    // ImageTable3
    /////////////////////////////////////////////////////////////////////////////////////////////////////
    //PathHash                    | FilePath | FileName   | Dir  | Time      | ChangeTime | ImportTime //
    //CHARACTER(32) primari key   | TEXT     | TEXT       | TEXT | TIMESTAMP | TIMESTAMP  | TIMESTAMP  //
    /////////////////////////////////////////////////////////////////////////////////////////////////////
    bool b = m_query->exec(QString("CREATE TABLE IF NOT EXISTS ImageTable3 ( "
                                   "PathHash TEXT, "
                                   "FilePath TEXT, "
                                   "FileName TEXT, "
                                   "Dir TEXT, "
                                   "Time TEXT, "
                                   "ChangeTime TEXT, "
                                   "ImportTime TEXT, "
                                   "FileType INTEGER, "
                                   "DataHash TEXT, "
                                   "UID TEXT, "
                                   "ClassName TEXT, "
                                   "primary key(PathHash, UID))"));
    if (!b) {
        qCWarning(albumLog) << "Failed to create ImageTable3:" << m_query->lastError().text();
    }

    // AlbumTable3
    ///////////////////////////////////////////////////////////////////////////////////////
    //AlbumId               | AlbumName    | PathHash        |AlbumDBType    |UID        //
    //INTEGER primari key   | TEXT         | CHARACTER(32)   |TEXT           |INTEGER    //
    ///////////////////////////////////////////////////////////////////////////////////////
    bool c = m_query->exec(QString("CREATE TABLE IF NOT EXISTS AlbumTable3 ( "
                                   "AlbumId INTEGER primary key, "
                                   "AlbumName TEXT, "
                                   "PathHash TEXT, "
                                   "AlbumDBType INTEGER,"
                                   "UID INTEGER)"));
    if (!c) {
        qCWarning(albumLog) << "Failed to create AlbumTable3:" << m_query->lastError().text();
    }
    // TrashTable3
    /////////////////////////////////////////////////////////////////////////////////////////////////////
    //PathHash                    | FilePath | FileName   | Dir  | Time      | ChangeTime | ImportTime //
    //CHARACTER(32) primari key   | TEXT     | TEXT       | TEXT | TIMESTAMP | TIMESTAMP  | TIMESTAMP  //
    /////////////////////////////////////////////////////////////////////////////////////////////////////
    bool d = m_query->exec(QString("CREATE TABLE IF NOT EXISTS TrashTable3 ( "
                                   "PathHash TEXT primary key, "
                                   "FilePath TEXT, "
                                   "FileName TEXT, "
                                   "Dir TEXT, "
                                   "Time TEXT, "
                                   "ChangeTime TEXT, "
                                   "ImportTime TEXT, "
                                   "FileType INTEGER, "
                                   "UID TEXT, "
                                   "ClassName TEXT)"));
    if (!d) {
        qCWarning(albumLog) << "Failed to create TrashTable3:" << m_query->lastError().text();
    }

    // 自定义导入路径表
    // CustomAutoImportPathTable3
    //////////////////////////////////////////////////////////////
    //UID                 | FullPath | AlbumName
    //INTEGER primari key | TEXT     | TEXT
    //////////////////////////////////////////////////////////////
    bool e = m_query->exec(QString("CREATE TABLE IF NOT EXISTS CustomAutoImportPathTable3 ( "
                                   "UID INTEGER primary key, "
                                   "FullPath TEXT, "
                                   "AlbumName TEXT)"));
    if (!e) {
        qCWarning(albumLog) << "Failed to create CustomAutoImportPathTable3:" << m_query->lastError().text();
    }

    // 判断ImageTable3中是否有ChangeTime字段
    QString strSqlImage = QString::fromLocal8Bit("select sql from sqlite_master where name = \"ImageTable3\" and sql like \"%ChangeTime%\"");
    bool q = m_query->exec(strSqlImage);
    if (!q && m_query->next()) {
        // 无ChangeTime字段,则增加ChangeTime字段,赋值当前时间
        QString strDate = QDateTime::currentDateTime().toString(DATETIME_FORMAT_DATABASE);
        if (m_query->exec(QString("ALTER TABLE \"ImageTable3\" ADD COLUMN \"ChangeTime\" TEXT"))) {
            qCDebug(albumLog) << "add ChangeTime success";
        }
    }

    // 判断ImageTable3中是否有ImportTime字段
    QString strSqlImportTime = "select sql from sqlite_master where name = 'ImageTable3' and sql like '%ImportTime%'";
    if (!m_query->exec(strSqlImportTime)) {
        qCDebug(albumLog) << m_query->lastError();
    }
    if (!m_query->next()) {
        // 无ImportTime字段,则增加ImportTime字段
        QString strDate = QDateTime::currentDateTime().toString(DATETIME_FORMAT_DATABASE);
        if (m_query->exec(QString("ALTER TABLE \"ImageTable3\" ADD COLUMN \"ImportTime\" TEXT"))) {
            qCDebug(albumLog) << "add ImportTime success";
        }
    }

    // 判断ImageTable3中是否有FileType字段，区分是图片还是视频
    if (!m_query->exec("select * from sqlite_master where name = 'ImageTable3' and sql like '%FileType%'")) {
        qCDebug(albumLog) << "add FileType failed";
    }
    if (!m_query->next()) {
        // 无FileType字段,则增加FileType字段,赋值1,默认是图片
        if (m_query->exec(QString("ALTER TABLE \"ImageTable3\" ADD COLUMN \"FileType\" INTEGER default \"%1\"")
                          .arg(QString::number(ItemTypePic)))) {
            qCDebug(albumLog) << "add FileType success";
        }
    }

    // 判断ImageTable3中是否有DataHash字段，根据文件内容产生的hash
    QString strDataHash = QString::fromLocal8Bit(
                              "select * from sqlite_master where name = 'ImageTable3' and sql like '%DataHash%'");
    if (m_query->exec(strDataHash)) {
        if (!m_query->next()) {
            // DataHash,则增加DataHash字段
            if (m_query->exec(QString("ALTER TABLE \"ImageTable3\" ADD COLUMN \"DataHash\" TEXT default \"%1\"")
                              .arg(""))) {
                qCDebug(albumLog) << "add FileType success";
            }
        }
    }

    // 判断ImageTable3中是否有UID字段，区分相册id
    QString strUID = QString::fromLocal8Bit(
                         "select * from sqlite_master where name = 'ImageTable3' and sql like '%UID%'");
    if (m_query->exec(strUID)) {
        if (!m_query->next()) {
            // 无UID,则增加UID字段
            if (m_query->exec(QString("ALTER TABLE \"ImageTable3\" ADD COLUMN \"UID\" TEXT default \"%1\"")
                              .arg(""))) {
                qCDebug(albumLog) << "add UID success";
            }
        }
    }

    // 判断AlbumTable3中是否有AlbumDBType字段
    QString strSqlDBType = QString::fromLocal8Bit("select * from sqlite_master where name = \"AlbumTable3\" and sql like \"%AlbumDBType%\"");
    if (m_query->exec(strSqlDBType) && !m_query->next()) {
        // 无AlbumDBType字段,则增加AlbumDBType字段, 全部赋值为个人相册
        if (m_query->exec(QString("ALTER TABLE \"AlbumTable3\" ADD COLUMN \"AlbumDBType\" INTEGER default %1")
                          .arg("1"))) {
            qCDebug(albumLog) << "add AlbumDBType success";
        }
        if (m_query->exec(QString("update AlbumTable3 SET AlbumDBType = 0 Where AlbumName = \"%1\" ")
                          .arg(COMMON_STR_FAVORITES))) {
        }
    }

    // 判断AlbumTable3中是否有UID字段
    // UID初始化标记
    bool uidIsInited = false;
    QString strSqlUID = QString::fromLocal8Bit("select * from sqlite_master where name = \"AlbumTable3\" and sql like \"%UID%\"");
    bool q3 = m_query->exec(strSqlUID);
    if (q3 && !m_query->next()) {
        // 无UID字段，则需要主动添加
        if (m_query->exec(QString("ALTER TABLE \"AlbumTable3\" ADD COLUMN \"UID\" INTEGER default %1")
                          .arg("0"))) {
            qCDebug(albumLog) << "add UID success";
        }

        // UID字段添加完成后，还需要主动为其进行赋值
        //1.获取当前已存在的album name，但要确保不能影响到收藏相册
        if (m_query->exec(QString("SELECT DISTINCT \"AlbumName\" FROM \"AlbumTable3\" WHERE AlbumDBType <> %1 ").arg(Favourite))) {
            qCDebug(albumLog) << "search album name success";
        }

        //2.在内存中为其进行编号
        QStringList nameList;
        while (m_query->next()) {
            auto currentName = m_query->value(0).toString();
            nameList.push_back(currentName);
        }

        //3.初始化max uid
        albumMaxUID = u_CustomStart;

        //4.写入数据库
        for (auto &currentName : nameList) {
            if (!m_query->exec(QString("UPDATE AlbumTable3 SET UID = %1 WHERE AlbumName = \"%2\"").arg(albumMaxUID++).arg(currentName))) {
                qCDebug(albumLog) << "update AlbumTable3 UID failed";
            }
        }

        uidIsInited = true;
    }

    //插入特殊UID
    insertSpUID("Favorite", Favourite, u_Favorite);
    insertSpUID("Screen Capture", AutoImport, u_ScreenCapture);//使用album name的SQL语句注意加冒号
    insertSpUID("Camera", AutoImport, u_Camera);
    insertSpUID("Draw", AutoImport, u_Draw);

    if (!uidIsInited) {
        //搜索当前最大ID值
        if (!m_query->exec("SELECT max(UID) FROM AlbumTable3") || !m_query->next()) {
            albumMaxUID = u_CustomStart; //没找到
        } else {
            albumMaxUID = m_query->value(0).toInt();
            if (albumMaxUID < u_CustomStart - 1) { //如果当前的UID过小，后面+1后仍然在特殊UID范围内
                albumMaxUID = u_CustomStart - 1;
            }
            albumMaxUID++; //+1以避开已有相册
        }
    }

    // 判断TrashTable的版本
    QString strSqlTrashTable = QString::fromLocal8Bit("select * from sqlite_master where name = \"TrashTable3\"");
    bool build = m_query->exec(strSqlTrashTable);
    if (!build) {
        qCDebug(albumLog) << m_query->lastError();
    }
    if (!m_query->next()) {
        //无新版TrashTable，则创建新表，导入旧表数据
        if (!m_query->exec(QString("CREATE TABLE IF NOT EXISTS TrashTable3 ( "
                                   "PathHash TEXT primary key, "
                                   "FilePath TEXT, "
                                   "FileName TEXT, "
                                   "Dir TEXT, "
                                   "Time TEXT, "
                                   "ChangeTime TEXT, "
                                   "ImportTime TEXT, "
                                   "FileType INTEGER, "
                                   "UID TEXT, "
                                   "ClassName TEXT)"))) {
            qCDebug(albumLog) << m_query->lastError();
        }
    } else {
        //判断TrashTable3是否包含FileType
        if (!m_query->exec("select * from sqlite_master where name = \"TrashTable3\" and sql like \"%FileType%\"")) {
            qCDebug(albumLog) << m_query->lastError();
        }
        if (!m_query->next()) {
            // 无FileType字段,则增加FileType字段, 全部赋值为图片
            if (m_query->exec(QString("ALTER TABLE \"TrashTable3\" ADD COLUMN \"FileType\" INTEGER default %1")
                              .arg(QString::number(ItemType::ItemTypePic)))) {
                qCDebug(albumLog) << "add AlbumDBType success";
            }
        }

        //判断TrashTable3是否包含UID
        if (!m_query->exec("select * from sqlite_master where name = \"TrashTable3\" and sql like \"%UID%\"")) {
            qCDebug(albumLog) << m_query->lastError();
        }
        if (!m_query->next()) {
            // 无UID字段,则增加UID字段
            if (m_query->exec(QString("ALTER TABLE \"TrashTable3\" ADD COLUMN \"UID\" INTEGER default %1")
                              .arg("-1"))) {
                qCDebug(albumLog) << "add AlbumDBType success";
            }
        }
    }

    QString strSqlTrashTableUpdate = QString::fromLocal8Bit("select * from sqlite_master where name = \"TrashTable\"");
    bool update = m_query->exec(strSqlTrashTableUpdate);
    if (!update) {
        qCDebug(albumLog) << m_query->lastError();
    }
    if (m_query->next()) {
        if (!m_query->exec("REPLACE INTO TrashTable3 (PathHash, FilePath, FileName, Dir, Time, ChangeTime)"
                           " SELECT PathHash, FilePath, FileName, Dir, Time, ChangeTime From TrashTable ")) {
            qCDebug(albumLog) << m_query->lastError();
        }
        if (!m_query->exec(QString("DROP TABLE TrashTable"))) {
            qCDebug(albumLog) << m_query->lastError();
        }
    }

    //创建索引以加速
    if (!m_query->exec("CREATE INDEX IF NOT EXISTS album_hash_index ON AlbumTable3 (PathHash)")) {
        qCWarning(albumLog) << "Failed to create album_hash_index:" << m_query->lastError().text();
    }

    if (!m_query->exec("CREATE INDEX IF NOT EXISTS image_hash_index ON ImageTable3 (PathHash)")) {
        qCWarning(albumLog) << "Failed to create image_hash_index:" << m_query->lastError().text();
    }

    if (!m_query->exec("CREATE INDEX IF NOT EXISTS album_hash_uid_index ON AlbumTable3 (PathHash, UID)")) {
        qCWarning(albumLog) << "Failed to create album_hash_uid_index:" << m_query->lastError().text();
    }

    if (!m_query->exec("CREATE INDEX IF NOT EXISTS image_hash_uid_index ON ImageTable3 (PathHash, UID)")) {
        qCWarning(albumLog) << "Failed to create image_hash_uid_index:" << m_query->lastError().text();
    }

    if (!m_query->exec("CREATE INDEX IF NOT EXISTS trash_hash_index ON TrashTable3 (PathHash)")) {
        qCWarning(albumLog) << "Failed to create trash_hash_index:" << m_query->lastError().text();
    }

    // 几乎所有视图都按 Time 排序或筛选（时间线、年/月/日视图、首屏 LIMIT 80），
    // 没有索引时每次都要全表扫描加排序
    if (!m_query->exec("CREATE INDEX IF NOT EXISTS image_time_index ON ImageTable3 (Time)")) {
        qCWarning(albumLog) << "Failed to create image_time_index:" << m_query->lastError().text();
    }

    // 导入时间线按"分钟"分组查询（getInfosByImportTimeline 中的 STRFTIME 表达式），
    // 普通的 ImportTime 列索引无法用于该条件，这里建立与查询表达式一致的表达式索引
    if (!m_query->exec("CREATE INDEX IF NOT EXISTS image_importminute_index ON ImageTable3 "
                       "(STRFTIME('%Y-%m-%d %H:%M', ImportTime))")) {
        qCWarning(albumLog) << "Failed to create image_importminute_index:" << m_query->lastError().text();
    }

    //新版删除需求的数据表策略
    //1.沿用老版的TrashTable3表，不做任何改变
    //2.PathHash作为存放在deepin-album-delete下的文件名，但是为了方便用户维修电脑，把原始文件名带在后面
    //3.数据库里面存的是标准的PathHash，不带文件名
    //4.如果PathHash所代表的文件没有在deepin-album-delete下找到，则表示是老版本的删除策略，恢复的时候以此为依据

    //创建删除缓存路径
    QDir deleteCacheDir(albumGlobal::DELETE_PATH);
    if (!deleteCacheDir.exists()) {
        deleteCacheDir.mkpath(albumGlobal::DELETE_PATH);
    }

    //检查时间数据，以相册版本表为准
    if (!m_query->exec("SELECT * FROM AlbumVersion")) {
        //创建表（新数据库）
        if (!m_query->exec("CREATE TABLE AlbumVersion (version TEXT primary key)")) {
        }
        if (!m_query->exec("INSERT INTO AlbumVersion (version) VALUES (\"6.0\")")) {
        }
        checkTimeColumn("ImageTable3");
        checkTimeColumn("TrashTable3");
    } else {
        // 检查版本并升级（已存在的数据库）
        if (m_query->next()) {
            QString currentVersion = m_query->value(0).toString();
            qCDebug(albumLog) << "Current database version:" << currentVersion;
            
            // 如果是5.9或更早版本，升级到6.0
            if (currentVersion == "5.9" || currentVersion < "6.0") {
                qCDebug(albumLog) << "Upgrading database from" << currentVersion << "to 6.0";
                
                // 添加 ClassName 字段
                checkClassNameColumn("ImageTable3");
                checkClassNameColumn("TrashTable3");
                
                // 更新版本号
                if (!m_query->exec("UPDATE AlbumVersion SET version = \"6.0\"")) {
                    qCWarning(albumLog) << "Failed to update version:" << m_query->lastError().text();
                } else {
                    qCDebug(albumLog) << "Database upgraded to version 6.0 successfully";
                }
            }
        }
    }

    //每次启动后释放一次文件空间，防止占用过多无效空间
    if (!m_query->exec("VACUUM")) {
    }

    //在清理数据库本体的同时，还需要清理一下delete目录
    QFileInfoList deleteInfos;
    LibUnionImage_NameSpace::getAllFileInDir(deleteCacheDir, deleteInfos);
    if (!deleteInfos.isEmpty()) {
        auto fullTrashInfos = getAllTrashInfos(false);
        QStringList trashPaths;
        std::transform(fullTrashInfos.begin(), fullTrashInfos.end(), std::back_inserter(trashPaths), [](const DBImgInfo & info) {
            return LibUnionImage_NameSpace::getDeleteFullPath(info.pathHash, info.getFileNameFromFilePath());
        });

        auto watcher = QtConcurrent::map(deleteInfos, [trashPaths](const QFileInfo & info) {
            auto currentPath = info.absoluteFilePath();
            if (!trashPaths.contains(currentPath)) {
                QFile::remove(currentPath);
            }
        });
        watcher.waitForFinished();
    }
    qCDebug(albumLog) << "DBManager::checkDatabase - Exit";
}

void DBManager::checkTimeColumn(const QString &tableName)
{
    qCDebug(albumLog) << "DBManager::checkTimeColumn - Entry";
    //检查并切换所有时间数据
    if (m_query->exec(QString("SELECT Time, ChangeTime, ImportTime, PathHash FROM %1").arg(tableName))) {
        std::vector<std::tuple<QString, QDateTime, QDateTime, QDateTime>> needUpdate;
        while (m_query->next()) {
            auto time = LibUnionImage_NameSpace::analyzeDateTime(m_query->value(0));
            auto changeTime = LibUnionImage_NameSpace::analyzeDateTime(m_query->value(1));
            auto importTime = LibUnionImage_NameSpace::analyzeDateTime(m_query->value(2));
            if (time.second || changeTime.second || importTime.second) {
                needUpdate.push_back(std::make_tuple(m_query->value(3).toString(), time.first, changeTime.first, importTime.first));
            }
        }
        if (!needUpdate.empty()) {
            if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
            }

            for (const auto &eachData : needUpdate) {
                if (!m_query->prepare("UPDATE ImageTable3 SET Time = :t, ChangeTime = :ct, ImportTime = :it WHERE PathHash = :ph")) {
                }
                m_query->bindValue(":t", std::get<1>(eachData));
                m_query->bindValue(":ct", std::get<2>(eachData));
                m_query->bindValue(":it", std::get<3>(eachData));
                m_query->bindValue(":ph", std::get<0>(eachData));
                if (m_query->exec()) {
                }
            }

            if (m_query->exec("COMMIT")) {
            }
        }
    }
    qCDebug(albumLog) << "DBManager::checkTimeColumn - Exit";
}

void DBManager::checkClassNameColumn(const QString &tableName)
{
    qCDebug(albumLog) << "DBManager::checkClassNameColumn - Entry";
    // 检查表中是否已存在 ClassName 字段
    QString checkSql = QString("SELECT sql FROM sqlite_master WHERE type='table' AND name='%1'").arg(tableName);
    if (m_query->exec(checkSql) && m_query->next()) {
        QString tableSql = m_query->value(0).toString();
        // 如果表定义中不包含 ClassName，则添加该字段
        if (!tableSql.contains("ClassName", Qt::CaseInsensitive)) {
            qCDebug(albumLog) << "Adding ClassName column to" << tableName;
            QString alterSql = QString("ALTER TABLE %1 ADD COLUMN ClassName TEXT").arg(tableName);
            if (!m_query->exec(alterSql)) {
                qCWarning(albumLog) << "Failed to add ClassName column to" << tableName << ":" << m_query->lastError().text();
            } else {
                qCDebug(albumLog) << "Successfully added ClassName column to" << tableName;
            }
        } else {
            qCDebug(albumLog) << tableName << "already has ClassName column";
        }
    } else {
        qCWarning(albumLog) << "Failed to check table" << tableName << ":" << m_query->lastError().text();
    }
    qCDebug(albumLog) << "DBManager::checkClassNameColumn - Exit";
}

void DBManager::insertSpUID(const QString &albumName, AlbumDBType astype, SpUID UID)
{
    qCDebug(albumLog) << "DBManager::insertSpUID - Entry";
    //0.路径不存在，BUG#111917，只检查默认路径，不要把收藏也搞进来了，否则会导致后续收藏失败
    if (UID != u_Favorite && !defaultNotifyPathExists(UID)) {
        //路径不存在则删除已有的相册
        removeCustomAutoImportPath(UID);
        return;
    }

    //1.检查当前需要新建的sp相册是否存在
    if (!m_query->exec(QString("SELECT UID FROM AlbumTable3 WHERE UID=%1").arg(UID)) || m_query->next()) {
        return;
    }

    //2.不存在则插入数据
    if (!m_query->exec(QString("REPLACE INTO AlbumTable3 (AlbumId, AlbumName, PathHash, AlbumDBType, UID) VALUES (null, \"%1\", \"%2\", %3, %4)")
                       .arg(albumName).arg("7215ee9c7d9dc229d2921a40e899ec5f").arg(astype).arg(UID))) {
        qCWarning(albumLog) << "insertSpUID failed" << m_query->lastError().text();
    }

    //2.1.如果是收藏的话，需要对历史收藏的图片进行迁移
    if (UID == u_Favorite) {
        if (!m_query->exec(QString("UPDATE AlbumTable3 SET UID = %1 WHERE AlbumDBType = %2").arg(UID).arg(Favourite))) {
            qCDebug(albumLog) << "update Favorite failed";
        }
    }
    qCDebug(albumLog) << "DBManager::insertSpUID - Exit";
}

const DBImgInfoList DBManager::getAllTrashInfos(bool needTimeData) const
{
    qCDebug(albumLog) << "DBManager::getAllTrashInfos - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);

    if (needTimeData) {
        bool b = m_query->prepare("SELECT FilePath, Time, ChangeTime, ImportTime, FileType, PathHash, ClassName "
                                  "FROM TrashTable3 ORDER BY ImportTime DESC");
        if (!b || ! m_query->exec()) {
            return infos;
        } else {
            while (m_query->next()) {
                DBImgInfo info;
                info.filePath = m_query->value(0).toString();
                if (info.filePath.isEmpty()) //如果路径为空
                    continue;
                info.time = m_query->value(1).toDateTime();
                info.changeTime = m_query->value(2).toDateTime();
                info.importTime = m_query->value(3).toDateTime();
                info.itemType = ItemType(m_query->value(4).toInt());
                info.pathHash = m_query->value(5).toString();
                info.className = m_query->value(6).toString();
                infos << info;
            }
        }
    } else {
        bool b = m_query->prepare("SELECT FilePath, FileType, PathHash, ClassName "
                                  "FROM TrashTable3 ORDER BY ImportTime DESC");
        if (!b || ! m_query->exec()) {
            return infos;
        } else {
            while (m_query->next()) {
                DBImgInfo info;
                info.filePath = m_query->value(0).toString();
                if (info.filePath.isEmpty()) //如果路径为空
                    continue;
                info.itemType = ItemType(m_query->value(1).toInt());
                info.pathHash = m_query->value(2).toString();
                info.className = m_query->value(3).toString();
                infos << info;
            }
        }
    }
    qCDebug(albumLog) << "DBManager::getAllTrashInfos - Exit";
    return infos;
}

const DBImgInfoList DBManager::getAllTrashInfos_getRemainDays() const
{
    qCDebug(albumLog) << "DBManager::getAllTrashInfos_getRemainDays - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);

    //中间那坨东西就是现在距离导入的时候过了多久
    bool b = m_query->prepare("SELECT FilePath, julianday('now') - julianday(STRFTIME(\"%Y-%m-%d\", ImportTime)), FileType, PathHash, ClassName FROM TrashTable3 ORDER BY ImportTime DESC");
    if (!b || ! m_query->exec()) {
        return infos;
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            if (info.filePath.isEmpty()) //如果路径为空
                continue;
            info.remainDays = 30 - static_cast<int>(m_query->value(1).toDouble());
            info.itemType = ItemType(m_query->value(2).toInt());
            info.pathHash = m_query->value(3).toString();
            info.className = m_query->value(4).toString();
            infos << info;
        }
    }
    qCDebug(albumLog) << "DBManager::getAllTrashInfos_getRemainDays - Exit";
    return infos;
}

void DBManager::insertTrashImgInfos(const DBImgInfoList &infos, bool showWaitDialog)
{
    qCDebug(albumLog) << "DBManager::insertTrashImgInfos - Entry";
    if (infos.isEmpty()) {
        qCDebug(albumLog) << "DBManager::insertTrashImgInfos - Exit, infos is empty";
        return;
    }

    //图片删除步骤

    //0.锁定文件操作权限
    m_fileMutex.lockForWrite();

    //1.生成路径hash，复制图片到deepin-album-delete，删除原图至回收站
    QStringList pathHashs;
    int i = 1;
    for (const auto &info : infos) {
        //计算路径hash
        //要支持同文件导入到不同相册，并且可以恢复，需要将hash赋值由下面if中拿出
        QString hash = LibUnionImage_NameSpace::hashByString(info.filePath);
        if (QFile::exists(info.filePath)) {
            //hash = LibUnionImage_NameSpace::hashByString(info.filePath);

            //复制操作，上面那个QFile::copy是异步拷贝，下面那个LibUnionImage_NameSpace::syncCopy是会阻塞的同步拷贝
            //QFile::copy(info.filePath, LibUnionImage_NameSpace::getDeleteFullPath(hash, info.getFileNameFromFilePath()));
            LibUnionImage_NameSpace::syncCopy(info.filePath, LibUnionImage_NameSpace::getDeleteFullPath(hash, info.getFileNameFromFilePath()));

            //判断文件路径来自于哪里
            QString path = info.filePath;
            if (path.startsWith("/media/") || path.startsWith("/run/media/") || path.startsWith("/mnt/") || //U盘
                    path.contains("smb-share:server=") || //smb地址
                    path.contains("gphoto2:host=Apple") || //apple phone
                    path.contains("ftp:host=") || //ftp路径
                    path.contains("gphoto2:host=") || //ptp路径
                    path.contains("mtp:host=") || //mtp路径
                    path.contains(QDir::homePath() + "/.local/share/Trash") || //垃圾箱
                    LibUnionImage_NameSpace::isVaultFile(path)) { //保险箱
                hash.clear();
            } else {
                LibUnionImage_NameSpace::trashFile(info.filePath);
            }
        }
        pathHashs.push_back(hash); //不能丢进if，否则下面会炸

        if (showWaitDialog) {
            emit AlbumControl::instance()->sigDeleteProgress(i++, infos.size());
            // 这里由于是密集型任务,每处理十个文件,就处理一下UI事件,
            // 否则进度条会积累到所有删除动作完成之后才会一次性更新进度条
            // 造成UI卡死的假象
            if(i % 10 == 0)
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
        }
    }

    //文件操作完毕，释放锁
    m_fileMutex.unlock();

    QMutexLocker mutex(&m_dbMutex);

    //2.向数据库插入数据
    m_query->setForwardOnly(true);
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        qCDebug(albumLog) << "begin transaction failed.";
    }

    QString qs("REPLACE INTO TrashTable3 "
               "(PathHash, FilePath, FileName, Time, ChangeTime, ImportTime, FileType, UID, ClassName) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!m_query->prepare(qs)) {
    }
    const QString favoriteUidStr = QString::number(u_Favorite);
    const QString notInAnyAlbumStr = QString::number(u_NotInAnyAlbum);
    QStringList albumUIDs;
    for (const auto &info : infos) {
        QStringList uidList = info.albumUID.split(",");
        uidList.removeAll(favoriteUidStr);
        albumUIDs << (uidList.isEmpty() ? notInAnyAlbumStr : uidList.join(","));
    }
    for (int i = 0; i != infos.size(); ++i) {
        if (pathHashs[i].isEmpty()) {
            continue;
        }
        m_query->addBindValue(pathHashs[i]); //复用上面生成的hash
        m_query->addBindValue(infos[i].filePath);
        m_query->addBindValue(infos[i].getFileNameFromFilePath());
        m_query->addBindValue(infos[i].time);
        m_query->addBindValue(infos[i].changeTime);
        m_query->addBindValue(infos[i].importTime);
        m_query->addBindValue(infos[i].itemType);
        m_query->addBindValue(albumUIDs[i]);
        m_query->addBindValue(infos[i].className);
        if (!m_query->exec()) {
        }
    }

    if (!m_query->exec("COMMIT")) {
        qCDebug(albumLog) << "COMMIT failed.";
    }

    mutex.unlock();

    qCDebug(albumLog) << "DBManager::insertTrashImgInfos - Exit";
//    //3.通知UI模块有图片删除
//    emit dApp->signalM->imagesTrashInserted();
}

void DBManager::removeTrashImgInfos(const QStringList &paths)
{
    qCDebug(albumLog) << "DBManager::removeTrashImgInfos - Entry";
    if (paths.isEmpty()) {
        qCDebug(albumLog) << "DBManager::removeTrashImgInfos - Exit, paths is empty";
        return;
    }

    //计算路径hash
    QStringList pathHashs;
    for (QString path : paths) {
        pathHashs << LibUnionImage_NameSpace::hashByString(path);
    }

    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);

    // Remove from image table
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
//        qCDebug(albumLog) << "begin transaction failed.";
    }
    QString qs("DELETE FROM TrashTable3 WHERE PathHash=:hash");
    if (!m_query->prepare(qs)) {
    }
    for (const auto &path : paths) {
        m_query->bindValue(":hash", LibUnionImage_NameSpace::hashByString(path));
        if (!m_query->exec()) {
        }
    }

    if (!m_query->exec("COMMIT")) {
//            qCDebug(albumLog) << "COMMIT failed.";
    }

    //删除deepin-album-delete下的缓存文件
    for (int i = 0; i != paths.size(); ++i) {
        auto deletePath = LibUnionImage_NameSpace::getDeleteFullPath(pathHashs[i], DBImgInfo::getFileNameFromFilePath(paths[i]));
        QFile::remove(deletePath);
    }

    mutex.unlock();
//    emit dApp->signalM->imagesTrashRemoved();
    qCDebug(albumLog) << "DBManager::removeTrashImgInfos - Exit";
}

QStringList DBManager::recoveryImgFromTrash(const QStringList &paths)
{
    qCDebug(albumLog) << "DBManager::recoveryImgFromTrash - Entry";
    if (paths.isEmpty()) {
        qCDebug(albumLog) << "No images to recover from trash";
        return QStringList();
    }

    qCInfo(albumLog) << "Attempting to recover" << paths.size() << "images from trash";

    //1.计算路径hash
    QStringList pathHashs;
    for (QString path : paths) {
        pathHashs << LibUnionImage_NameSpace::hashByString(path);
    }

    //2.尝试恢复文件

    QMutexLocker mutex(&m_dbMutex);

    //获取内部恢复路径
    auto stdPicPaths = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
    QString internalRecoveryPath;
    QDir internalRecoveryDir;
    if (!stdPicPaths.isEmpty()) {
        internalRecoveryPath = stdPicPaths[0] + "/" + "Albums";
        internalRecoveryDir.setPath(internalRecoveryPath);
    }

    QStringList successedHashs; //恢复成功的hash
    QStringList failedFiles;    //恢复失败的文件名
    std::vector<std::tuple<QString, QString, QString>> changedPaths;//恢复成功但路径变了，0：原始路径hash，1：当前路径，2：当前路径的hash
    QMap <QString, QString> succesedPaths;//保存成功的hash key,路径为value
    //执行恢复步骤
    for (int i = 0; i != paths.size(); ++i) {
        auto deletePath = LibUnionImage_NameSpace::getDeleteFullPath(pathHashs[i], DBImgInfo::getFileNameFromFilePath(paths[i])); //获取删除缓存路径
        if (!QFile::exists(deletePath)) { //文件不存在，表示要么是老版相册，要么是缓存文件已被破坏，此时需要判定文件恢复成功
            successedHashs.push_back(pathHashs[i]);
            continue;
        }
        QString recoveryName = paths[i];
        if (QFile::exists(recoveryName)) { //文件已存在，加副本标记
            if (recoveryName.startsWith("/media/") || // U盘
                    recoveryName.contains("smb-share:server=") || //smb地址
                    recoveryName.contains("gphoto2:host=Apple") || //apple phone
                    recoveryName.contains("ftp:host=") || //ftp路径
                    recoveryName.contains("gphoto2:host=") || //ptp路径
                    recoveryName.contains("mtp:host=") || //mtp路径
                    recoveryName.contains(QDir::homePath() + "/.local/share/Trash") || //垃圾箱
                    LibUnionImage_NameSpace::isVaultFile(recoveryName)) { //保险箱

            } else {
                QFileInfo info(recoveryName);
                QString name = info.completeBaseName();
                name.append(tr("(copy)"));
                recoveryName = info.dir().path() + "/" + name + "." + info.completeSuffix();
            }
            if (recoveryName.size() > 255) {
                failedFiles.push_back(paths[i]); //文件名过长，恢复失败
                continue;
            }
        }

        if (QFile::rename(deletePath, recoveryName)) { //尝试正常恢复
            successedHashs.push_back(pathHashs[i]); //正常恢复成功
            succesedPaths.insert(pathHashs[i], recoveryName);
        } else { //正常恢复失败，尝试恢复至内部路径
            if (!internalRecoveryDir.exists()) { //检查文件夹是否存在，不存在则创建
                internalRecoveryDir.mkpath(internalRecoveryPath);
            }
            recoveryName = internalRecoveryPath + "/" + DBImgInfo::getFileNameFromFilePath(paths[i]);
            if (QFile::exists(recoveryName)) { //文件已存在，加副本标记
                QFileInfo info(recoveryName);
                QString name = info.completeBaseName();
                recoveryName = info.dir().path() + "/" + name + tr("(copy)") + "." + info.completeSuffix();
                int number = 1;
                //防止
                while (QFile::exists(recoveryName)) {
                    recoveryName = info.dir().path() + "/" + name + tr("(copy)") + QString::number(number++) + "." + info.completeSuffix();
                }
                QString strName = name + tr("(copy)") + QString::number(number++);
                if (strName.size() > 255) {
//                    failedFiles.push_back(paths[i]); //文件名过长，恢复失败
//                    continue;
                    //文件过长,修改名称
                    while (QFile::exists(recoveryName)) {
                        recoveryName = info.dir().path() + "/" +  tr("(copy)") + QString::number(number++) + "." + info.completeSuffix();
                    }
                }
            }
            //尝试恢复至内部路径
            if (QFile::rename(deletePath, recoveryName)) {
                successedHashs.push_back(pathHashs[i]); //恢复至内部路径
                succesedPaths.insert(pathHashs[i], recoveryName);
            } else { //TODO：极端特殊情况：使用内部恢复路径恢复失败
                continue;
            }
        }

        //文件名改变，需要刷新另外两个表的文件名和hash数据
        if (recoveryName != paths[i]) {
            changedPaths.push_back(std::make_tuple(pathHashs[i], recoveryName, LibUnionImage_NameSpace::hashByString(recoveryName)));
        }
    }

    //3.数据库操作
    if (!successedHashs.isEmpty()) { //如果没有成功恢复的文件，则以下操作全部不会执行
        m_query->setForwardOnly(true);

        //3.1获取恢复成功的文件数据
        DBImgInfoList infos;
        QString qs("SELECT FilePath, Time, ChangeTime, ImportTime, FileType, UID, ClassName FROM TrashTable3 WHERE PathHash=:value");
        if (!m_query->prepare(qs)) {
        }

        for (const auto &hash : successedHashs) {
            m_query->bindValue(":value", hash);
            if (m_query->exec() && m_query->next()) {
                //数据读取
                DBImgInfo info;
                info.filePath = m_query->value(0).toString();

                //此处需要额外判断路径是否存在，如果不存在则表示是缓存文件已破坏，只能无视
                if (!QFile::exists(info.filePath)) {
                    if (QFile::exists(succesedPaths.value(hash))) {
                        info.filePath = succesedPaths.value(hash);
                    } else {
                        continue;
                    }

                }

                info.time = m_query->value(1).toDateTime();
                info.changeTime = m_query->value(2).toDateTime();
                info.importTime = QDateTime::currentDateTime();
                info.itemType = ItemType(m_query->value(4).toInt());
                info.albumUID = m_query->value(5).toString();
                info.className = m_query->value(6).toString();

                //如果文件名改变则刷新数据
                auto iter = std::find_if(changedPaths.begin(), changedPaths.end(), [hash](const auto & item) {
                    return hash == std::get<0>(item);
                });

                if (iter != changedPaths.end()) { //改变了就写入新的hash和路径
                    info.filePath = std::get<1>(*iter);
                    info.pathHash = std::get<2>(*iter);
                } else { //没变就写入原来的hash
                    info.pathHash = hash;
                }

                infos.push_back(info);
            }
        }

        //3.2把恢复成功的文件数据清理掉
        if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        }
        qs = "DELETE FROM TrashTable3 WHERE PathHash=:hash";
        if (!m_query->prepare(qs)) {
        }
        for (const auto &hash : successedHashs) {
            m_query->bindValue(":hash", hash);
            if (!m_query->exec()) {
            }
        }
        if (!m_query->exec("COMMIT")) {
        }

        //恢复前对数据拆分
        DBImgInfoList recoverInfos;
        for (DBImgInfo info : infos) {
            QStringList uids = info.albumUID.split(",");
            for (QString uid : uids) {
                DBImgInfo insertInfo = info;
                insertInfo.albumUID = uid;
                recoverInfos << insertInfo;
            }
        }

        //3.3把恢复成功的文件数据刷回ImageTable3，这里需要重复利用已经计算好的hash，所以不调用已有的API
        if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
        }
        qs = "REPLACE INTO ImageTable3 (PathHash, FilePath, FileName, Time, "
             "ChangeTime, ImportTime, FileType, UID, ClassName) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)";
        if (!m_query->prepare(qs)) {
        }
        for (const auto &info : infos) {
            m_query->addBindValue(info.pathHash);
            m_query->addBindValue(info.filePath);
            m_query->addBindValue(info.getFileNameFromFilePath());
            m_query->addBindValue(info.time);
            m_query->addBindValue(info.changeTime);
            m_query->addBindValue(info.importTime);
            m_query->addBindValue(info.itemType);
            m_query->addBindValue(info.albumUID);
            m_query->addBindValue(info.className);
            if (!m_query->exec()) {
            }
        }

        //3.4把恢复成功的文件数据刷回AlbumTable3
        for (const auto &info : recoverInfos) {
            //查询相册名、相册数据库类型
            int UID = info.albumUID.toInt();
            if (UID < 0) {
                continue;
            }

            m_query->setForwardOnly(true);
            if (!m_query->exec(QString("SELECT DISTINCT AlbumName, AlbumDBType FROM AlbumTable3 WHERE UID=%1").arg(UID)) || !m_query->next()) {
                qCWarning(albumLog) << m_query->lastError().text();
                //没找到这个UID，执行下一条
                continue;
            }

            QString album = m_query->value(0).toString();
            AlbumDBType atype = AlbumDBType(m_query->value(1).toInt());

            //插入数据
            qs = QString("REPLACE INTO AlbumTable3 (AlbumId, AlbumName, PathHash, AlbumDBType, UID) VALUES (null, \"%1\", \"%2\", %3, %4)").arg(album).arg(info.pathHash).arg(atype).arg(UID);
            if (!m_query->exec(qs)) {
                qCWarning(albumLog) << "insert AlbumTable3 failed" << m_query->lastError().text();
                continue;
            }
        }

        if (!m_query->exec("COMMIT")) {
            //        qCDebug(albumLog) << "COMMIT failed.";
        }

        mutex.unlock();

//        //4.发送信号通知外层控件有最近删除的文件被恢复
//        emit dApp->signalM->imagesTrashRemoved();
//        emit dApp->signalM->imagesInserted();
    }

    qCDebug(albumLog) << "DBManager::recoveryImgFromTrash - Exit, return failedFiles";
    //5.返回失败的文件
    return failedFiles;
}

void DBManager::removeTrashImgInfosNoSignal(const QStringList &paths)
{
    qCDebug(albumLog) << "DBManager::removeTrashImgInfosNoSignal - Entry";
    if (paths.isEmpty()) {
        qCDebug(albumLog) << "DBManager::removeTrashImgInfosNoSignal - Exit, paths is empty";
        return;
    }

    QMutexLocker mutex(&m_dbMutex);

    //计算路径hash
    QStringList pathHashs;
    for (QString path : paths) {
        pathHashs << LibUnionImage_NameSpace::hashByString(path);
    }

    //从AlbumTable3删除
    m_query->setForwardOnly(true);
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
//        qCDebug(albumLog) << "begin transaction failed.";
    }
    QString qs("DELETE FROM AlbumTable3 WHERE PathHash=:hash");
    if (!m_query->prepare(qs)) {
        qCDebug(albumLog) << "DBManager::removeTrashImgInfosNoSignal - Exit, prepare failed";
    }
    for (const auto &hash : pathHashs) {
        m_query->bindValue(":hash", hash);
        if (!m_query->exec()) {
        }
    }
    if (!m_query->exec("COMMIT")) {
//        qCDebug(albumLog) << "COMMIT failed.";
    }

    //从TrashTable3删除
    if (!m_query->exec("BEGIN IMMEDIATE TRANSACTION")) {
//        qCDebug(albumLog) << "begin transaction failed.";
    }
    qs = "DELETE FROM TrashTable3 WHERE PathHash=:hash";
    if (!m_query->prepare(qs)) {
    }
    for (const auto &hash : pathHashs) {
        m_query->bindValue(":hash", hash);
        if (!m_query->exec()) {
        }
    }
    if (!m_query->exec("COMMIT")) {
//        qCDebug(albumLog) << "COMMIT failed.";
    }

    //删除deepin-album-delete下的缓存文件
    for (int i = 0; i != paths.size(); ++i) {
        auto deletePath = LibUnionImage_NameSpace::getDeleteFullPath(pathHashs[i], DBImgInfo::getFileNameFromFilePath(paths[i]));
        QFile::remove(deletePath);
    }
    qCDebug(albumLog) << "DBManager::removeTrashImgInfosNoSignal - Exit";
}

const DBImgInfo DBManager::getTrashInfoByPath(const QString &path) const
{
    qCDebug(albumLog) << "DBManager::getTrashInfoByPath - Entry";
    DBImgInfoList list = getTrashImgInfos("FilePath", path);
    if (list.count() != 1) {
        return DBImgInfo();
    } else {
        return list.first();
    }
}

const DBImgInfoList DBManager::getTrashImgInfos(const QString &key, const QString &value) const
{
    qCDebug(albumLog) << "DBManager::getTrashImgInfos - Entry";
    QMutexLocker mutex(&m_dbMutex);
    DBImgInfoList infos;
    m_query->setForwardOnly(true);
    bool b = m_query->prepare(QString("SELECT FilePath, FileName, Dir, Time, ChangeTime, ImportTime, FileType, ClassName FROM TrashTable3 "
                                      "WHERE %1= :value ORDER BY Time DESC").arg(key));

    m_query->bindValue(":value", value);

    if (!b || !m_query->exec()) {
        //  qCWarning(albumLog) << "Get Image from database failed: " << query.lastError();
    } else {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            if (info.filePath.isEmpty()) //如果路径为空
                continue;
            info.time = m_query->value(3).toDateTime();
            info.changeTime = m_query->value(4).toDateTime();
            info.importTime = m_query->value(5).toDateTime();
            info.itemType = ItemType(m_query->value(6).toInt());
            info.className = m_query->value(7).toString();

            infos << info;
        }
    }
    qCDebug(albumLog) << "DBManager::getTrashImgInfos - Exit";
    return infos;
}

int DBManager::getTrashImgsCount() const
{
    qCDebug(albumLog) << "DBManager::getTrashImgsCount - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    if (m_query->exec("SELECT COUNT(*) FROM TrashTable3")) {
        m_query->first();
        int count = m_query->value(0).toInt();
        return count;
    }
    qCDebug(albumLog) << "DBManager::getTrashImgsCount - Exit, return 0";
    return 0;
}

int DBManager::getAlbumImgsCount(int UID) const
{
    qCDebug(albumLog) << "DBManager::getAlbumImgsCount - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    if (m_query->exec(QString("SELECT COUNT(*) FROM AlbumTable3 WHERE UID=%1 AND PathHash<>\"%2\"")
                      .arg(UID).arg("7215ee9c7d9dc229d2921a40e899ec5f"))) {
        m_query->first();
        int count = m_query->value(0).toInt();
        return count;
    }
    qCDebug(albumLog) << "DBManager::getAlbumImgsCount - Exit, return 0";
    return 0;
}

QDateTime DBManager::getFileImportTime(const QString &path)
{
    qCDebug(albumLog) << "DBManager::getFileImportTime - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    QDateTime result;
    // 通过有索引的 PathHash 查找，避免按 FilePath 全表扫描
    bool ok = m_query->prepare("SELECT Time FROM ImageTable3 WHERE PathHash = :hash AND FilePath = :path");
    if (ok) {
        m_query->bindValue(":hash", LibUnionImage_NameSpace::hashByString(path));
        m_query->bindValue(":path", path);
    }
    if (ok && m_query->exec()) {
        m_query->first();
        result = m_query->value(0).toDateTime();
    }
    qCDebug(albumLog) << "DBManager::getFileImportTime - Exit, return result";
    return result;
}

QStringList DBManager::getYearPaths(const QString &year, int maxCount)
{
    qCDebug(albumLog) << "DBManager::getYearPaths - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    QStringList result;
    QString str = QString("SELECT FilePath FROM ImageTable3 WHERE Time between \"%1-01-01T00:00:00.000\" AND \"%1-12-31T23:59:59.999\" limit %2").arg(year).arg(maxCount);
    if (m_query->exec(str)) {
        while (m_query->next()) {
            result.push_back(m_query->value(0).toString());
        }
    }
    qCDebug(albumLog) << "DBManager::getYearPaths - Exit, return result";
    return result;
}

QStringList DBManager::getYears()
{
    qCDebug(albumLog) << "DBManager::getYears - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    QStringList result;
    QString str = QString("SELECT DISTINCT substr(Time, 0, 5) FROM ImageTable3 ORDER BY Time DESC");
    if (m_query->exec(str)) {
        while (m_query->next()) {
            result.push_back(m_query->value(0).toString());
        }
    }
    qCDebug(albumLog) << "DBManager::getYears - Exit, return result";
    return result;
}

int DBManager::getYearCount(const QString &year)
{
    qCDebug(albumLog) << "DBManager::getYearCount - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    int result = 0;
    QString str = QString("SELECT COUNT(*) FROM ImageTable3 WHERE Time between \"%1-01-01T00:00:00.000\" AND \"%1-12-31T23:59:59.999\"").arg(year);
    if (m_query->exec(str)) {
        m_query->first();
        result = m_query->value(0).toInt();
    }
    qCDebug(albumLog) << "DBManager::getYearCount - Exit, return result";
    return result;
}

QStringList DBManager::getMonthPaths(const QString &year, const QString &month, int maxCount)
{
    qCDebug(albumLog) << "DBManager::getMonthPaths - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    QStringList result;
    QString str = QString("SELECT FilePath FROM ImageTable3 WHERE Time between \"%1-%2-01\" AND \"%1-%2-32\" limit %3").arg(year).arg(month).arg(maxCount);
    if (m_query->exec(str)) {
        while (m_query->next()) {
            result.push_back(m_query->value(0).toString());
        }
    }
    qCDebug(albumLog) << "DBManager::getMonthPaths - Exit, return result";
    return result;
}

QStringList DBManager::getMonths()
{
    qCDebug(albumLog) << "DBManager::getMonths - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    QStringList result;
    QString str = QString("SELECT DISTINCT substr(Time, 0, 8) FROM ImageTable3 ORDER BY Time DESC");
    if (m_query->exec(str)) {
        while (m_query->next()) {
            result.push_back(m_query->value(0).toString());
        }
    }
    qCDebug(albumLog) << "DBManager::getMonths - Exit, return result";
    return result;
}

int DBManager::getMonthCount(const QString &year, const QString &month)
{
    qCDebug(albumLog) << "DBManager::getMonthCount - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    int result = 0;
    QString str = QString("SELECT COUNT(*) FROM ImageTable3 WHERE Time between \"%1-%2-01\" AND \"%1-%2-32\"").arg(year).arg(month);
    if (m_query->exec(str)) {
        m_query->first();
        result = m_query->value(0).toInt();
    }
    qCDebug(albumLog) << "DBManager::getMonthCount - Exit, return result";
    return result;
}

DBImgInfoList DBManager::getInfosByDay(const QString &day)
{
    qCDebug(albumLog) << "DBManager::getInfosByDay - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    DBImgInfoList infos;
    // substr() 无法使用索引；附加一个等价的前缀范围条件，让 SQLite 走 Time 索引
    bool ok = m_query->prepare("SELECT FilePath, Time, ChangeTime, ImportTime, FileType FROM ImageTable3 "
                               "WHERE Time >= :low AND Time < :high AND substr(Time, 0, 11) = :day "
                               "ORDER BY rowid"); // 保持与原先全表扫描相同的返回顺序
    if (ok) {
        m_query->bindValue(":low", day);
        m_query->bindValue(":high", prefixUpperBound(day));
        m_query->bindValue(":day", day);
    }
    if (ok && m_query->exec()) {
        while (m_query->next()) {
            DBImgInfo info;
            info.filePath = m_query->value(0).toString();
            info.time = m_query->value(1).toDateTime();
            info.changeTime = m_query->value(2).toDateTime();
            info.importTime = m_query->value(3).toDateTime();
            info.itemType = static_cast<ItemType>(m_query->value(4).toInt());
            infos << info;
        }
    }

    qCDebug(albumLog) << "DBManager::getInfosByDay - Exit, return infos";
    return infos;
}

QStringList DBManager::getDayPaths(const QString &day)
{
    qCDebug(albumLog) << "DBManager::getDayPaths - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    QStringList result;
    bool ok = m_query->prepare("SELECT FilePath FROM ImageTable3 "
                               "WHERE Time >= :low AND Time < :high AND substr(Time, 0, 11) = :day "
                               "ORDER BY rowid"); // 保持与原先全表扫描相同的返回顺序
    if (ok) {
        m_query->bindValue(":low", day);
        m_query->bindValue(":high", prefixUpperBound(day));
        m_query->bindValue(":day", day);
    }
    if (ok && m_query->exec()) {
        while (m_query->next()) {
            result.push_back("file://" + m_query->value(0).toString());
        }
    }
    qCDebug(albumLog) << "DBManager::getDayPaths - Exit, return result";
    return result;
}

QStringList DBManager::getDays()
{
    qCDebug(albumLog) << "DBManager::getDays - Entry";
    QMutexLocker mutex(&m_dbMutex);
    m_query->setForwardOnly(true);
    QStringList result;
    QString str = QString("SELECT DISTINCT substr(Time, 0, 11) FROM ImageTable3 ORDER BY Time DESC");
    if (m_query->exec(str)) {
        while (m_query->next()) {
            result.push_back(m_query->value(0).toString());
        }
    }
    qCDebug(albumLog) << "DBManager::getDays - Exit, return result";
    return result;
}
