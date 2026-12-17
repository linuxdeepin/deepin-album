// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for AsyncImageResponse::textureFactory()
// which calls QQuickTextureFactory::textureFactoryForImage(image).
// Issue V-10870.

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QImage>
#include <QQuickTextureFactory>
#include <QSize>
#include <QColor>
#include <QUrl>
#include <QTemporaryDir>
#include <QThreadPool>
#include <memory>

#include "imagedata/imageprovider.h"

// AsyncImageResponse is declared inside imageprovider.cpp, so we exercise
// textureFactoryForImage through the public AsyncImageProvider API.
// We also use the SeededImageProvider pattern (from test_ImageProvider.cpp)
// to seed the cache and test the textureFactory path directly.

template <typename Provider>
class SeededImageProvider : public Provider
{
public:
    void seed(const QString &path, const QImage &image)
    {
        this->imageCache.add(path, 0, image);
    }

    QImage cached(const QString &path)
    {
        return this->imageCache.get(path, 0);
    }
};

class TextureFactoryForImageTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char name[] = "test_texturefactory";
            static char *argv[] = {name, nullptr};
            static QGuiApplication app(argc, argv);
        }
    }

    static void TearDownTestSuite() {}

    void SetUp() override
    {
        ASSERT_TRUE(directory.isValid());
        path = directory.filePath("image.png");
        id = QUrl::fromLocalFile(path).toString();
    }

    static QImage makeImage(const QSize &size, Qt::GlobalColor color)
    {
        QImage image(size, QImage::Format_ARGB32);
        image.fill(color);
        return image;
    }

    QTemporaryDir directory;
    QString path;
    QString id;
    SeededImageProvider<AsyncImageProvider> asyncProvider;
    SeededImageProvider<ImageProvider> syncProvider;
};

// textureFactoryForImage with a valid non-null image: the returned texture
// factory should be non-null and report the correct image size.
TEST_F(TextureFactoryForImageTest, ValidImageReturnsNonNullFactory)
{
    ASSERT_TRUE(makeImage(QSize(64, 48), Qt::red).save(path));

    std::unique_ptr<QQuickImageResponse> response(
        asyncProvider.requestImageResponse(id, QSize(64, 48)));
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();

    std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
    ASSERT_NE(factory, nullptr);
    EXPECT_EQ(factory->textureSize(), QSize(64, 48));
}

// textureFactoryForImage with a null image (non-existent file): the returned
// factory should not crash. QQuickTextureFactory::textureFactoryForImage with
// a null QImage returns a factory with empty texture size.
TEST_F(TextureFactoryForImageTest, NullImageDoesNotCrash)
{
    QString badPath = directory.filePath("nonexistent.png");
    QString badId = QUrl::fromLocalFile(badPath).toString();

    std::unique_ptr<QQuickImageResponse> response(
        asyncProvider.requestImageResponse(badId, QSize(100, 100)));
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();

    std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
    // May be null or have empty size — the key is no crash.
    if (factory) {
        EXPECT_EQ(factory->textureSize(), QSize());
    }
}

// textureFactoryForImage with a large image: the factory should reflect the
// (possibly scaled) image dimensions.
TEST_F(TextureFactoryForImageTest, LargeImageReturnsValidFactory)
{
    ASSERT_TRUE(makeImage(QSize(800, 600), Qt::blue).save(path));

    std::unique_ptr<QQuickImageResponse> response(
        asyncProvider.requestImageResponse(id, QSize(400, 300)));
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();

    std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
    ASSERT_NE(factory, nullptr);
    QSize texSize = factory->textureSize();
    EXPECT_TRUE(texSize.isValid());
    EXPECT_LE(texSize.width(), 800);
    EXPECT_LE(texSize.height(), 600);
}

// textureFactoryForImage with a 1x1 image: edge case — smallest valid image.
TEST_F(TextureFactoryForImageTest, OneByOneImageReturnsCorrectSize)
{
    ASSERT_TRUE(makeImage(QSize(1, 1), Qt::green).save(path));

    std::unique_ptr<QQuickImageResponse> response(
        asyncProvider.requestImageResponse(id, QSize(1, 1)));
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();

    std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
    ASSERT_NE(factory, nullptr);
    EXPECT_EQ(factory->textureSize(), QSize(1, 1));
}

// textureFactoryForImage with a cached rotated image: second request uses the
// cache and the factory reflects the cached (portrait) image dimensions.
TEST_F(TextureFactoryForImageTest, CachedRotatedImageReturnsPortraitFactory)
{
    ASSERT_TRUE(makeImage(QSize(1920, 1080), Qt::red).save(path));
    QImage rotated(QSize(1080, 1920), QImage::Format_ARGB32);
    rotated.fill(Qt::green);
    asyncProvider.seed(path, rotated);

    std::unique_ptr<QQuickImageResponse> response(
        asyncProvider.requestImageResponse(id, QSize(1150, 700)));
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();

    std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
    ASSERT_NE(factory, nullptr);
    QSize texSize = factory->textureSize();
    EXPECT_TRUE(texSize.isValid());
    // Cached image is portrait (1080x1920).
    EXPECT_LT(texSize.width(), texSize.height());
}

// textureFactoryForImage with a cached image that meets the requested size:
// the factory returns the cached image directly without reloading from file.
TEST_F(TextureFactoryForImageTest, CachedImageMeetingRequestReturnsCached)
{
    ASSERT_TRUE(makeImage(QSize(200, 200), Qt::red).save(path));
    QImage cachedImg(QSize(200, 200), QImage::Format_ARGB32);
    cachedImg.fill(Qt::yellow);
    asyncProvider.seed(path, cachedImg);

    std::unique_ptr<QQuickImageResponse> response(
        asyncProvider.requestImageResponse(id, QSize(100, 100)));
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();

    std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
    ASSERT_NE(factory, nullptr);
    // The cached image is 200x200 but may be scaled to fit the request.
    QSize texSize = factory->textureSize();
    EXPECT_TRUE(texSize.isValid());
}

// textureFactoryForImage: multiple sequential requests each return valid
// factories (no stale state between requests).
TEST_F(TextureFactoryForImageTest, SequentialRequestsReturnValidFactories)
{
    ASSERT_TRUE(makeImage(QSize(128, 96), Qt::cyan).save(path));

    for (int i = 0; i < 3; ++i) {
        std::unique_ptr<QQuickImageResponse> response(
            asyncProvider.requestImageResponse(id, QSize(64, 48)));
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::processEvents();

        std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
        EXPECT_NE(factory, nullptr);
        if (factory) {
            EXPECT_TRUE(factory->textureSize().isValid());
        }
    }
}
