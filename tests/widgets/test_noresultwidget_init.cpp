// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Supplementary unit tests for NoResultWidget:
// - initNoSearchResultView(): layout, text, font, palette alpha for Light/Dark themes

#include <gtest/gtest.h>
#include <QApplication>
#include <QHBoxLayout>
#include <QFont>
#include <memory>

#include <DLabel>
#include <DGuiApplicationHelper>
#include <DPaletteHelper>
#include <DFontSizeManager>

#include "widgets/widgtes/noresultwidget.h"

#include "stubext.h"
#include "addr_pri.h"

using namespace stub_ext;

ACCESS_PRIVATE_FIELD(NoResultWidget, DLabel *, pNoResult)
ACCESS_PRIVATE_FUN(NoResultWidget, void(), initNoSearchResultView)

class NoResultWidgetInitTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        // Must be set before QApplication is created so the offscreen platform plugin is picked up.
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "offscreen");

        if (!QApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "test";
            static char *argv[] = {arg0, nullptr};
            new QApplication(argc, argv);
        }
    }

    static void TearDownTestSuite() {}

    void SetUp() override {}

    void TearDown() override
    {
        stub.clear();
    }

    // Stub DGuiApplicationHelper::themeType so the widget resolves the given palette branch.
    void setThemeType(DGuiApplicationHelper::ColorType type)
    {
        stub.set_lamda(ADDR(DGuiApplicationHelper, themeType),
            [type]() { return type; });
    }

    StubExt stub;
};

// ============ initNoSearchResultView: layout structure ============

// Constructor calls initNoSearchResultView — verify layout is QHBoxLayout
TEST_F(NoResultWidgetInitTest, Init_HasHBoxLayout)
{
    setThemeType(DGuiApplicationHelper::LightType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    auto *layout = widget->layout();
    ASSERT_NE(layout, nullptr);
    EXPECT_NE(qobject_cast<QHBoxLayout *>(layout), nullptr);
}

// ============ initNoSearchResultView: label text and alignment ============

TEST_F(NoResultWidgetInitTest, Init_LabelTextCorrect)
{
    setThemeType(DGuiApplicationHelper::LightType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(label, nullptr);
    EXPECT_EQ(label->text(), QStringLiteral("No results"));
}

TEST_F(NoResultWidgetInitTest, Init_LabelAlignmentCenter)
{
    setThemeType(DGuiApplicationHelper::LightType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(label, nullptr);
    EXPECT_EQ(label->alignment(), Qt::AlignCenter);
}

// ============ initNoSearchResultView: font ============

TEST_F(NoResultWidgetInitTest, Init_LabelFontIsT4)
{
    setThemeType(DGuiApplicationHelper::LightType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(label, nullptr);

    QFont t4Font = DFontSizeManager::instance()->get(DFontSizeManager::T4);
    EXPECT_EQ(label->font().family(), t4Font.family());
    EXPECT_EQ(label->font().pointSize(), t4Font.pointSize());
}

// ============ initNoSearchResultView: Light theme palette ============

TEST_F(NoResultWidgetInitTest, Init_LightTheme_PaletteAlphaPoint3)
{
    setThemeType(DGuiApplicationHelper::LightType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(label, nullptr);

    DPalette palette = label->palette();
    QColor textColor = palette.color(DPalette::Text);
    EXPECT_NEAR(textColor.alphaF(), 0.3f, 0.01f);
}

TEST_F(NoResultWidgetInitTest, Init_LightTheme_ForegroundRoleIsText)
{
    setThemeType(DGuiApplicationHelper::LightType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(label, nullptr);

    EXPECT_EQ(label->foregroundRole(), DPalette::Text);
}

// ============ initNoSearchResultView: Dark theme palette ============

TEST_F(NoResultWidgetInitTest, Init_DarkTheme_PaletteAlphaPoint4)
{
    setThemeType(DGuiApplicationHelper::DarkType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(label, nullptr);

    DPalette palette = label->palette();
    QColor textColor = palette.color(DPalette::Text);
    EXPECT_NEAR(textColor.alphaF(), 0.4f, 0.01f);
}

TEST_F(NoResultWidgetInitTest, Init_DarkTheme_ForegroundRoleIsText)
{
    setThemeType(DGuiApplicationHelper::DarkType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(label, nullptr);

    EXPECT_EQ(label->foregroundRole(), DPalette::Text);
}

// ============ initNoSearchResultView: Light vs Dark alpha difference ============

TEST_F(NoResultWidgetInitTest, Init_LightVsDark_AlphaDiffers)
{
    float lightAlpha = 0.0f;
    float darkAlpha = 0.0f;

    {
        setThemeType(DGuiApplicationHelper::LightType);
        auto widget = std::make_unique<NoResultWidget>(nullptr);
        DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
        ASSERT_NE(label, nullptr);
        lightAlpha = label->palette().color(DPalette::Text).alphaF();
    }

    {
        setThemeType(DGuiApplicationHelper::DarkType);
        auto widget = std::make_unique<NoResultWidget>(nullptr);
        DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
        ASSERT_NE(label, nullptr);
        darkAlpha = label->palette().color(DPalette::Text).alphaF();
    }

    EXPECT_NEAR(lightAlpha, 0.3f, 0.01f);
    EXPECT_NEAR(darkAlpha, 0.4f, 0.01f);
    EXPECT_NE(lightAlpha, darkAlpha);
}

// ============ initNoSearchResultView: direct call via private accessor ============

// Calling initNoSearchResultView again creates a fresh label and updates pNoResult.
// The widget already has a layout, so setLayout() fails and the old layout/label remain
// installed; the new label is configured but not reparented to the widget.
TEST_F(NoResultWidgetInitTest, Init_DirectCall_LightTheme_ReplacesLabel)
{
    setThemeType(DGuiApplicationHelper::LightType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *oldLabel = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(oldLabel, nullptr);
    QLayout *oldLayout = widget->layout();
    ASSERT_NE(oldLayout, nullptr);

    // Second initialization must not crash and must install a new label.
    call_private_fun::NoResultWidgetinitNoSearchResultView(*widget);

    DLabel *newLabel = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(newLabel, nullptr);
    EXPECT_NE(newLabel, oldLabel);
    EXPECT_EQ(newLabel->text(), QStringLiteral("No results"));
    EXPECT_EQ(newLabel->alignment(), Qt::AlignCenter);
    EXPECT_EQ(widget->layout(), oldLayout);
    EXPECT_NEAR(newLabel->palette().color(DPalette::Text).alphaF(), 0.3f, 0.01f);
    // The old label stays owned by the widget's installed layout.
    EXPECT_EQ(oldLabel->parentWidget(), widget.get());
}

TEST_F(NoResultWidgetInitTest, Init_DirectCall_DarkTheme_ReplacesLabel)
{
    setThemeType(DGuiApplicationHelper::DarkType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *oldLabel = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(oldLabel, nullptr);
    QLayout *oldLayout = widget->layout();
    ASSERT_NE(oldLayout, nullptr);

    call_private_fun::NoResultWidgetinitNoSearchResultView(*widget);

    DLabel *newLabel = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(newLabel, nullptr);
    EXPECT_NE(newLabel, oldLabel);
    EXPECT_EQ(widget->layout(), oldLayout);
    EXPECT_EQ(newLabel->text(), QStringLiteral("No results"));
    EXPECT_EQ(newLabel->alignment(), Qt::AlignCenter);
    EXPECT_NEAR(newLabel->palette().color(DPalette::Text).alphaF(), 0.4f, 0.01f);
    EXPECT_EQ(oldLabel->parentWidget(), widget.get());
}

// ============ initNoSearchResultView: label parent ============

TEST_F(NoResultWidgetInitTest, Init_LabelHasParent)
{
    setThemeType(DGuiApplicationHelper::LightType);

    auto widget = std::make_unique<NoResultWidget>(nullptr);
    DLabel *label = access_private_field::NoResultWidgetpNoResult(*widget);
    ASSERT_NE(label, nullptr);
    EXPECT_NE(label->parentWidget(), nullptr);
}
