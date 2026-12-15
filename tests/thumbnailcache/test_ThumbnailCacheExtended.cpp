// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <QImage>
#include <QString>
#include <QList>
#include <QPair>

#include "imagedata/thumbnailcache.h"

class ThumbnailCacheExtTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        cache = ThumbnailCache::instance();
        ASSERT_NE(cache, nullptr);
        cache->clear();
    }

    void TearDown() override
    {
        cache->clear();
        cache->setMaxCost(240);
    }

    ThumbnailCache *cache = nullptr;

    static QImage makeImage(int width, int height)
    {
        QImage img(width, height, QImage::Format_ARGB32);
        img.fill(Qt::red);
        return img;
    }
};

// ---- setMaxCost ----

TEST_F(ThumbnailCacheExtTest, SetMaxCost_EvictsOldestEntriesWhenExceeded)
{
    cache->setMaxCost(2);
    cache->add("/a.jpg", 0, makeImage(10, 10));
    cache->add("/b.jpg", 0, makeImage(10, 10));
    cache->add("/c.jpg", 0, makeImage(10, 10));

    EXPECT_FALSE(cache->contains("/a.jpg", 0));
    EXPECT_TRUE(cache->contains("/b.jpg", 0));
    EXPECT_TRUE(cache->contains("/c.jpg", 0));
}

TEST_F(ThumbnailCacheExtTest, SetMaxCost_ToOneKeepsOnlyLatest)
{
    cache->setMaxCost(1);
    cache->add("/first.jpg", 0, makeImage(10, 10));
    cache->add("/second.jpg", 0, makeImage(10, 10));

    EXPECT_FALSE(cache->contains("/first.jpg", 0));
    EXPECT_TRUE(cache->contains("/second.jpg", 0));
}

TEST_F(ThumbnailCacheExtTest, SetMaxCost_LargerValueDoesNotEvict)
{
    cache->setMaxCost(2);
    cache->add("/a.jpg", 0, makeImage(10, 10));
    cache->add("/b.jpg", 0, makeImage(10, 10));
    cache->setMaxCost(10);

    EXPECT_TRUE(cache->contains("/a.jpg", 0));
    EXPECT_TRUE(cache->contains("/b.jpg", 0));
}

TEST_F(ThumbnailCacheExtTest, SetMaxCost_ReducesCapacityAndEvicts)
{
    cache->setMaxCost(5);
    for (int i = 0; i < 5; ++i)
        cache->add(QString("/img%1.jpg").arg(i), 0, makeImage(10, 10));

    ASSERT_EQ(cache->keys().size(), 5);
    cache->setMaxCost(2);
    EXPECT_LE(cache->keys().size(), 2);
}

TEST_F(ThumbnailCacheExtTest, SetMaxCost_DoesNotAffectOtherFrameIndices)
{
    cache->setMaxCost(2);
    cache->add("/video.mp4", 0, makeImage(10, 10));
    cache->add("/video.mp4", 1, makeImage(10, 10));
    cache->add("/video.mp4", 2, makeImage(10, 10));

    EXPECT_FALSE(cache->contains("/video.mp4", 0));
    EXPECT_TRUE(cache->contains("/video.mp4", 1));
    EXPECT_TRUE(cache->contains("/video.mp4", 2));
}

// ---- toFindKey ----

TEST_F(ThumbnailCacheExtTest, ToFindKey_ReturnsPairWithPathAndFrameIndex)
{
    ThumbnailCache::Key key = ThumbnailCache::toFindKey("/test/path.jpg", 3);
    EXPECT_EQ(key.first, QString("/test/path.jpg"));
    EXPECT_EQ(key.second, 3);
}

TEST_F(ThumbnailCacheExtTest, ToFindKey_DefaultFrameIndexIsZero)
{
    ThumbnailCache::Key key = ThumbnailCache::toFindKey("/photo.png");
    EXPECT_EQ(key.first, QString("/photo.png"));
    EXPECT_EQ(key.second, 0);
}

TEST_F(ThumbnailCacheExtTest, ToFindKey_EmptyPathProducesEmptyFirst)
{
    ThumbnailCache::Key key = ThumbnailCache::toFindKey("", 0);
    EXPECT_TRUE(key.first.isEmpty());
    EXPECT_EQ(key.second, 0);
}

TEST_F(ThumbnailCacheExtTest, ToFindKey_NegativeFrameIndexPreserved)
{
    ThumbnailCache::Key key = ThumbnailCache::toFindKey("/video.mp4", -1);
    EXPECT_EQ(key.first, QString("/video.mp4"));
    EXPECT_EQ(key.second, -1);
}

TEST_F(ThumbnailCacheExtTest, ToFindKey_ConsistentWithContainsAndGet)
{
    QString path = "/consistency/test.jpg";
    int frame = 7;
    ThumbnailCache::Key key = ThumbnailCache::toFindKey(path, frame);

    cache->add(path, frame, makeImage(16, 16));
    EXPECT_TRUE(cache->contains(path, frame));

    QImage img = cache->get(path, frame);
    EXPECT_FALSE(img.isNull());
    EXPECT_EQ(img.size(), QSize(16, 16));
}

TEST_F(ThumbnailCacheExtTest, ToFindKey_DifferentPathsProduceDifferentKeys)
{
    ThumbnailCache::Key key1 = ThumbnailCache::toFindKey("/path/a.jpg", 0);
    ThumbnailCache::Key key2 = ThumbnailCache::toFindKey("/path/b.jpg", 0);
    EXPECT_NE(key1, key2);
}

TEST_F(ThumbnailCacheExtTest, ToFindKey_DifferentFrameIndicesProduceDifferentKeys)
{
    ThumbnailCache::Key key1 = ThumbnailCache::toFindKey("/video.mp4", 0);
    ThumbnailCache::Key key2 = ThumbnailCache::toFindKey("/video.mp4", 1);
    EXPECT_NE(key1, key2);
}
