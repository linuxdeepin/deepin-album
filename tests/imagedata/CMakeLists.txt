# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
# SPDX-License-Identifier: GPL-3.0-or-later

add_album_gtest(test_imagedata
    test_ImageSourceModel.cpp
    test_ImageProvider.cpp
    test_PathViewProxyModel.cpp
    test_ImageInfo.cpp
    test_imagefilewatcher.cpp
    test_AsyncImageProvider.cpp
    test_ProviderCache.cpp
    test_PathViewProxyModelExtended.cpp
    test_ImageInfoExtended.cpp
    test_ImageInfoCache.cpp
    test_PathViewProxyModelDeep.cpp
    test_TextureFactoryForImage.cpp
    test_PathViewProxyModelPrivate.cpp
    test_PathViewProxyModelIndexInfo.cpp
    test_LoadImageInfoRunnable.cpp
)
