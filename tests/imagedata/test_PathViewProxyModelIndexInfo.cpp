// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 用例计数声明（self-check-structural 验证此块）：
// | method | level | factors | min | actual |
// |--------|-------|---------|-----|--------|
// | PathViewProxyModel::IndexInfo::IndexInfo(copy) | low | complexity:1 | 1 | 4 |
// ─── 生成后填入 actual 列，低于 min 即违规 ───

// 最小清单完成情况（test-code-gen §最小清单）：
// 1. 每个公开方法 ≥ 1 用例: [x]（private 嵌套类型经 #define private public 直接覆盖）
// 2. 每个输入维度按等价类划分 ≥ 1 用例/类: [x]（默认值/自定义值/多帧值）
// 3. 每个等价类的边界值显式覆盖: [x]（默认构造为边界）
// 4. 同质 ≥ 3 组用 TEST_P: N/A（非同质输入，字段数差异大）
// 5. 分支清单 → 用例映射已列出: [x]（拷贝构造无分支，4 字段赋值）
// 6. 每条 if/switch/throw/early-return 有触发用例: N/A（无分支）
// 7. 异常路径 EXPECT_THROW 精确匹配: N/A（无异常路径）
// 8. 负面场景有专门用例: [x]（默认构造后拷贝为空值场景）
// 9. 负面用例验证强异常安全: [x]（副本独立性验证）
// 10. stub_ext vs gMock 选择正确: [x]（纯数据结构拷贝，无需 stub）

// 分支清单映射（IndexInfo copy ctor complexity=1）：
// 无分支：4 字段直接初始化列表赋值
// 用例映射: CopyAllFields→全字段一致, Independence→修改源副本不变,
//           DefaultThenCopy→默认值拷贝, MultiFrame→多帧信息完整复制

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QUrl>
#include <QSharedPointer>

#include "types.h"
#include "imagedata/imagesourcemodel.h"

// Access private nested struct IndexInfo of PathViewProxyModel
#define private public
#include "imagedata/pathviewproxymodel.h"
#undef private

class IndexInfoCopyTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "test_indexinfo_copy";
            static char *argv[] = {arg0, nullptr};
            new QGuiApplication(argc, argv);
        }
    }

    static void TearDownTestSuite() {}
};

// Copy all 4 fields: url, index, frameCount, frameIndex
TEST_F(IndexInfoCopyTest, CopyAllFields_AllFieldsMatchSource)
{
    // Arrange
    PathViewProxyModel::IndexInfo source;
    source.url = QUrl("file:///test/path/image.png");
    source.index = 42;
    source.frameCount = 10;
    source.frameIndex = 3;

    // Act
    PathViewProxyModel::IndexInfo copy(source);

    // Assert
    EXPECT_EQ(copy.url, source.url);
    EXPECT_EQ(copy.index, source.index);
    EXPECT_EQ(copy.frameCount, source.frameCount);
    EXPECT_EQ(copy.frameIndex, source.frameIndex);
}

// Independence: modifying source after copy does not affect the copy
TEST_F(IndexInfoCopyTest, Independence_ModifySourceCopyUnchanged)
{
    // Arrange
    PathViewProxyModel::IndexInfo source;
    source.url = QUrl("file:///original.png");
    source.index = 5;
    source.frameCount = 3;
    source.frameIndex = 1;

    PathViewProxyModel::IndexInfo copy(source);

    // Act — modify the source
    source.url = QUrl("file:///changed.png");
    source.index = 99;
    source.frameCount = 20;
    source.frameIndex = 15;

    // Assert — copy retains original values
    EXPECT_EQ(copy.url, QUrl("file:///original.png"));
    EXPECT_EQ(copy.index, 5);
    EXPECT_EQ(copy.frameCount, 3);
    EXPECT_EQ(copy.frameIndex, 1);
}

// Default-constructed then copied: all fields are default values
TEST_F(IndexInfoCopyTest, DefaultThenCopy_AllFieldsAreDefaults)
{
    // Arrange
    PathViewProxyModel::IndexInfo source;  // default: url={}, index=0, frameCount=1, frameIndex=0

    // Act
    PathViewProxyModel::IndexInfo copy(source);

    // Assert
    EXPECT_EQ(copy.url, QUrl());
    EXPECT_EQ(copy.index, 0);
    EXPECT_EQ(copy.frameCount, 1);
    EXPECT_EQ(copy.frameIndex, 0);
}

// Multi-frame info: frameCount > 1 and frameIndex > 0 are fully copied
TEST_F(IndexInfoCopyTest, MultiFrameInfo_FullyCopied)
{
    // Arrange
    PathViewProxyModel::IndexInfo source;
    source.url = QUrl("file:///multi/frame.gif");
    source.index = 100;
    source.frameCount = 50;
    source.frameIndex = 25;

    // Act
    PathViewProxyModel::IndexInfo copy(source);

    // Assert
    EXPECT_EQ(copy.frameCount, 50);
    EXPECT_EQ(copy.frameIndex, 25);
    EXPECT_EQ(copy.index, 100);
    EXPECT_EQ(copy.url, QUrl("file:///multi/frame.gif"));
}
