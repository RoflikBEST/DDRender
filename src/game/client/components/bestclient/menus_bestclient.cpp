/* Copyright © 2026 BestProject Team */
#include <base/io.h>
#include <base/math.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>
#include <engine/updater.h>

#include <generated/client_data.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/bc_menu_badges.h>
#include <game/client/bc_ui_animations.h>
#include <game/client/components/bestclient/bestclient.h>
#include <game/client/components/bestclient/cursor_trail.h>
#include <game/client/components/bestclient/gradient.h>
#include <game/client/components/bestclient/media_decoder.h>
#include <game/client/components/bestclient/menu_media_background.h>
#include <game/client/components/bestclient/settings_search.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/components/bestclient/ui_theme/widgets.h>
#include <game/client/components/hud_layout.h>
#include <game/client/components/menus.h>
#include <game/client/gameclient.h>
#include <game/client/lineinput.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

float CMenus::FrozenSkinSettingsHeight()
{
	return 2.0f + 20.0f + 20.0f + 2.0f + 20.0f;
}

void CMenus::RenderFrozenSkinSettings(CUIRect &View)
{
	constexpr int MaxDarken = 70;
	CUIRect Label, Button;

	bool UnknownSkin = false;
	if(g_Config.m_BcFrozenSkin[0] != '\0')
	{
		const CSkins::CSkinContainer *pSkinContainer = GameClient()->m_Skins.FindContainerOrNullptr(g_Config.m_BcFrozenSkin);
		UnknownSkin = pSkinContainer == nullptr ||
			      pSkinContainer->State() == CSkins::CSkinContainer::EState::NOT_FOUND ||
			      pSkinContainer->State() == CSkins::CSkinContainer::EState::ERROR;
	}

	View.HSplitTop(2.0f, nullptr, &View);
	View.HSplitTop(20.0f, &Label, &View);
	if(UnknownSkin)
		TextRender()->TextColor(ColorRGBA(1.0f, 0.35f, 0.35f, 1.0f));
	Ui()->DoLabel(&Label, Localize("Frozen skin"), 14.0f, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	View.HSplitTop(20.0f, &Button, &View);
	static CLineInput s_FrozenSkinInput(g_Config.m_BcFrozenSkin, sizeof(g_Config.m_BcFrozenSkin));
	Ui()->DoClearableEditBox(&s_FrozenSkinInput, &Button, 14.0f);
	Ui()->DoToolTip(&s_FrozenSkinInput, &Button, Localize("Skin to show on frozen players, empty keeps the default behavior"));

	View.HSplitTop(2.0f, nullptr, &View);
	CUIRect ScrollBar, ValueLabel;
	View.HSplitTop(20.0f, &ScrollBar, &View);

	const bool NewScrollbar = BestClientUiTheme::IsNewScrollbar();
	if(!NewScrollbar)
		ScrollBar.VSplitRight(35.0f, &ScrollBar, &ValueLabel);

	char aValueBuf[32];
	str_format(aValueBuf, sizeof(aValueBuf), "%d%%", g_Config.m_BcFrozenSkinDarken);
	g_Config.m_BcFrozenSkinDarken = CUi::ms_LinearScrollbarScale.ToAbsolute(
		Ui()->DoScrollbarH(&g_Config.m_BcFrozenSkinDarken, &ScrollBar, CUi::ms_LinearScrollbarScale.ToRelative(g_Config.m_BcFrozenSkinDarken, 0, MaxDarken), nullptr, NewScrollbar ? aValueBuf : nullptr),
		0, MaxDarken);

	if(!NewScrollbar)
	{
		str_format(aValueBuf, sizeof(aValueBuf), "%d%%", g_Config.m_BcFrozenSkinDarken);
		Ui()->DoLabel(&ValueLabel, aValueBuf, ValueLabel.h * CUi::ms_FontmodHeight * 0.8f, TEXTALIGN_MR);
	}
}

void CMenus::RenderClientSideSkinSettings(const CUIRect &View)
{
	static CLineInput s_PlayerSkinInput(g_Config.m_BcPlayerClientSideSkin, sizeof(g_Config.m_BcPlayerClientSideSkin));
	static CLineInput s_DummySkinInput(g_Config.m_BcDummyClientSideSkin, sizeof(g_Config.m_BcDummyClientSideSkin));
	CLineInput &SkinInput = m_Dummy ? s_DummySkinInput : s_PlayerSkinInput;

	CUIRect Label, Input;
	View.HSplitMid(&Label, &Input);
	BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_BcPlayerClientSideSkin, &View);
	Ui()->DoLabel(&Label, BcLocalize("Client-side skin"), 14.0f, TEXTALIGN_ML);
	Ui()->DoClearableEditBox(&SkinInput, &Input, 14.0f);
}

static unsigned BcUiThemeParseHex(const char *pValue)
{
	if(pValue[0] == '$')
		++pValue;
	return (unsigned)str_toulong_base(pValue, 16);
}

static bool BcUiThemeParseKvInt(const char *pToken, const char *pKey, int *pOut)
{
	const int KeyLen = str_length(pKey);
	if(str_comp_nocase_num(pToken, pKey, KeyLen) != 0 || pToken[KeyLen] != '=')
		return false;
	*pOut = str_toint(pToken + KeyLen + 1);
	return true;
}

static bool BcUiThemeParseKvColor(const char *pToken, const char *pKey, unsigned *pOut)
{
	const int KeyLen = str_length(pKey);
	if(str_comp_nocase_num(pToken, pKey, KeyLen) != 0 || pToken[KeyLen] != '=')
		return false;
	*pOut = BcUiThemeParseHex(pToken + KeyLen + 1);
	return true;
}

struct SBcUiThemeElem
{
	const char *m_pName;
	int *m_pEnable;
	unsigned *m_pColor;
	int *m_pGradient;
	unsigned *m_pGradientColor;
	int *m_pAccent;
	unsigned *m_pAccentColor;
	int *m_pAnimate;
	int *m_pOpacity;
	int m_DefEnable;
	unsigned m_DefColor;
	int m_DefGradient;
	unsigned m_DefGradientColor;
	int m_DefAccent;
	unsigned m_DefAccentColor;
	int m_DefAnimate;
	int m_DefOpacity;
};

static SBcUiThemeElem *BcUiThemeElems(int &Count)
{
	static SBcUiThemeElem s_aElems[] = {
		{"text", &g_Config.m_BcCustomUiText, &g_Config.m_BcCustomUiTextColor, &g_Config.m_BcCustomUiTextGradient, &g_Config.m_BcCustomUiTextGradientColor, &g_Config.m_BcCustomUiTextUseAccent, &g_Config.m_BcCustomUiTextAccentColor, &g_Config.m_BcCustomUiTextAnimateSpeed, nullptr, DefaultConfig::BcCustomUiText, DefaultConfig::BcCustomUiTextColor, DefaultConfig::BcCustomUiTextGradient, DefaultConfig::BcCustomUiTextGradientColor, DefaultConfig::BcCustomUiTextUseAccent, DefaultConfig::BcCustomUiTextAccentColor, DefaultConfig::BcCustomUiTextAnimateSpeed, -1},
		{"checkbox", &g_Config.m_BcCustomUiCheckbox, &g_Config.m_BcCustomUiCheckboxColor, &g_Config.m_BcCustomUiCheckboxGradient, &g_Config.m_BcCustomUiCheckboxGradientColor, &g_Config.m_BcCustomUiCheckboxUseAccent, &g_Config.m_BcCustomUiCheckboxAccentColor, &g_Config.m_BcCustomUiCheckboxAnimateSpeed, nullptr, DefaultConfig::BcCustomUiCheckbox, DefaultConfig::BcCustomUiCheckboxColor, DefaultConfig::BcCustomUiCheckboxGradient, DefaultConfig::BcCustomUiCheckboxGradientColor, DefaultConfig::BcCustomUiCheckboxUseAccent, DefaultConfig::BcCustomUiCheckboxAccentColor, DefaultConfig::BcCustomUiCheckboxAnimateSpeed, -1},
		{"scrollbar", &g_Config.m_BcCustomUiScrollbar, &g_Config.m_BcCustomUiScrollbarColor, &g_Config.m_BcCustomUiScrollbarGradient, &g_Config.m_BcCustomUiScrollbarGradientColor, &g_Config.m_BcCustomUiScrollbarUseAccent, &g_Config.m_BcCustomUiScrollbarAccentColor, &g_Config.m_BcCustomUiScrollbarAnimateSpeed, nullptr, DefaultConfig::BcCustomUiScrollbar, DefaultConfig::BcCustomUiScrollbarColor, DefaultConfig::BcCustomUiScrollbarGradient, DefaultConfig::BcCustomUiScrollbarGradientColor, DefaultConfig::BcCustomUiScrollbarUseAccent, DefaultConfig::BcCustomUiScrollbarAccentColor, DefaultConfig::BcCustomUiScrollbarAnimateSpeed, -1},
		{"button", &g_Config.m_BcCustomUiButton, &g_Config.m_BcCustomUiButtonColor, &g_Config.m_BcCustomUiButtonGradient, &g_Config.m_BcCustomUiButtonGradientColor, &g_Config.m_BcCustomUiButtonUseAccent, &g_Config.m_BcCustomUiButtonAccentColor, &g_Config.m_BcCustomUiButtonAnimateSpeed, nullptr, DefaultConfig::BcCustomUiButton, DefaultConfig::BcCustomUiButtonColor, DefaultConfig::BcCustomUiButtonGradient, DefaultConfig::BcCustomUiButtonGradientColor, DefaultConfig::BcCustomUiButtonUseAccent, DefaultConfig::BcCustomUiButtonAccentColor, DefaultConfig::BcCustomUiButtonAnimateSpeed, -1},
		{"droplist", &g_Config.m_BcCustomUiDropdown, &g_Config.m_BcCustomUiDropdownColor, &g_Config.m_BcCustomUiDropdownGradient, &g_Config.m_BcCustomUiDropdownGradientColor, &g_Config.m_BcCustomUiDropdownUseAccent, &g_Config.m_BcCustomUiDropdownAccentColor, &g_Config.m_BcCustomUiDropdownAnimateSpeed, nullptr, DefaultConfig::BcCustomUiDropdown, DefaultConfig::BcCustomUiDropdownColor, DefaultConfig::BcCustomUiDropdownGradient, DefaultConfig::BcCustomUiDropdownGradientColor, DefaultConfig::BcCustomUiDropdownUseAccent, DefaultConfig::BcCustomUiDropdownAccentColor, DefaultConfig::BcCustomUiDropdownAnimateSpeed, -1},
		{"input", &g_Config.m_BcCustomUiEditBox, &g_Config.m_BcCustomUiEditBoxColor, &g_Config.m_BcCustomUiEditBoxGradient, &g_Config.m_BcCustomUiEditBoxGradientColor, &g_Config.m_BcCustomUiEditBoxUseAccent, &g_Config.m_BcCustomUiEditBoxAccentColor, &g_Config.m_BcCustomUiEditBoxAnimateSpeed, nullptr, DefaultConfig::BcCustomUiEditBox, DefaultConfig::BcCustomUiEditBoxColor, DefaultConfig::BcCustomUiEditBoxGradient, DefaultConfig::BcCustomUiEditBoxGradientColor, DefaultConfig::BcCustomUiEditBoxUseAccent, DefaultConfig::BcCustomUiEditBoxAccentColor, DefaultConfig::BcCustomUiEditBoxAnimateSpeed, -1},
		{"block", &g_Config.m_BcCustomUiBlock, &g_Config.m_BcCustomUiBlockColor, &g_Config.m_BcCustomUiBlockGradient, &g_Config.m_BcCustomUiBlockGradientColor, &g_Config.m_BcCustomUiBlockUseAccent, &g_Config.m_BcCustomUiBlockAccentColor, &g_Config.m_BcCustomUiBlockAnimateSpeed, &g_Config.m_BcCustomUiBlockOpacity, DefaultConfig::BcCustomUiBlock, DefaultConfig::BcCustomUiBlockColor, DefaultConfig::BcCustomUiBlockGradient, DefaultConfig::BcCustomUiBlockGradientColor, DefaultConfig::BcCustomUiBlockUseAccent, DefaultConfig::BcCustomUiBlockAccentColor, DefaultConfig::BcCustomUiBlockAnimateSpeed, DefaultConfig::BcCustomUiBlockOpacity},
		{"panel", &g_Config.m_BcCustomUiMainPanel, &g_Config.m_BcCustomUiMainPanelColor, &g_Config.m_BcCustomUiMainPanelGradient, &g_Config.m_BcCustomUiMainPanelGradientColor, &g_Config.m_BcCustomUiMainPanelUseAccent, &g_Config.m_BcCustomUiMainPanelAccentColor, &g_Config.m_BcCustomUiMainPanelAnimateSpeed, &g_Config.m_BcCustomUiMainPanelOpacity, DefaultConfig::BcCustomUiMainPanel, DefaultConfig::BcCustomUiMainPanelColor, DefaultConfig::BcCustomUiMainPanelGradient, DefaultConfig::BcCustomUiMainPanelGradientColor, DefaultConfig::BcCustomUiMainPanelUseAccent, DefaultConfig::BcCustomUiMainPanelAccentColor, DefaultConfig::BcCustomUiMainPanelAnimateSpeed, DefaultConfig::BcCustomUiMainPanelOpacity},
		{"nav", &g_Config.m_BcCustomUiNavTab, &g_Config.m_BcCustomUiNavTabColor, &g_Config.m_BcCustomUiNavTabGradient, &g_Config.m_BcCustomUiNavTabGradientColor, &g_Config.m_BcCustomUiNavTabUseAccent, &g_Config.m_BcCustomUiNavTabAccentColor, &g_Config.m_BcCustomUiNavTabAnimateSpeed, &g_Config.m_BcCustomUiNavTabOpacity, DefaultConfig::BcCustomUiNavTab, DefaultConfig::BcCustomUiNavTabColor, DefaultConfig::BcCustomUiNavTabGradient, DefaultConfig::BcCustomUiNavTabGradientColor, DefaultConfig::BcCustomUiNavTabUseAccent, DefaultConfig::BcCustomUiNavTabAccentColor, DefaultConfig::BcCustomUiNavTabAnimateSpeed, DefaultConfig::BcCustomUiNavTabOpacity},
		{"badge", &g_Config.m_BcCustomUiBadge, &g_Config.m_BcCustomUiBadgeColor, &g_Config.m_BcCustomUiBadgeGradient, &g_Config.m_BcCustomUiBadgeGradientColor, &g_Config.m_BcCustomUiBadgeUseAccent, &g_Config.m_BcCustomUiBadgeAccentColor, &g_Config.m_BcCustomUiBadgeAnimateSpeed, nullptr, DefaultConfig::BcCustomUiBadge, DefaultConfig::BcCustomUiBadgeColor, DefaultConfig::BcCustomUiBadgeGradient, DefaultConfig::BcCustomUiBadgeGradientColor, DefaultConfig::BcCustomUiBadgeUseAccent, DefaultConfig::BcCustomUiBadgeAccentColor, DefaultConfig::BcCustomUiBadgeAnimateSpeed, -1},
		{"binds", &g_Config.m_BcCustomUiBind, &g_Config.m_BcCustomUiBindColor, &g_Config.m_BcCustomUiBindGradient, &g_Config.m_BcCustomUiBindGradientColor, &g_Config.m_BcCustomUiBindUseAccent, &g_Config.m_BcCustomUiBindAccentColor, &g_Config.m_BcCustomUiBindAnimateSpeed, nullptr, DefaultConfig::BcCustomUiBind, DefaultConfig::BcCustomUiBindColor, DefaultConfig::BcCustomUiBindGradient, DefaultConfig::BcCustomUiBindGradientColor, DefaultConfig::BcCustomUiBindUseAccent, DefaultConfig::BcCustomUiBindAccentColor, DefaultConfig::BcCustomUiBindAnimateSpeed, -1},
	};
	Count = (int)std::size(s_aElems);
	return s_aElems;
}

static void BcUiThemeSetAllAnimateSpeeds(int Speed)
{
	Speed = std::clamp(Speed, 0, 100);
	g_Config.m_BcCustomUiGradientAnimateSpeed = Speed;
	int Count = 0;
	SBcUiThemeElem *pElems = BcUiThemeElems(Count);
	for(int i = 0; i < Count; ++i)
		*pElems[i].m_pAnimate = Speed;
}

static void BcUiThemeApplyDefaults()
{
	g_Config.m_BcCustomUiBackground = DefaultConfig::BcCustomUiBackground;
	int Count = 0;
	SBcUiThemeElem *pElems = BcUiThemeElems(Count);
	for(int i = 0; i < Count; ++i)
	{
		const SBcUiThemeElem &Elem = pElems[i];
		*Elem.m_pEnable = Elem.m_DefEnable;
		*Elem.m_pColor = Elem.m_DefColor;
		*Elem.m_pGradient = Elem.m_DefGradient;
		*Elem.m_pGradientColor = Elem.m_DefGradientColor;
		*Elem.m_pAccent = Elem.m_DefAccent;
		*Elem.m_pAccentColor = Elem.m_DefAccentColor;
		*Elem.m_pAnimate = Elem.m_DefAnimate;
		if(Elem.m_pOpacity)
			*Elem.m_pOpacity = Elem.m_DefOpacity;
	}
	g_Config.m_BcCustomUiGradientAnimateSpeed = DefaultConfig::BcCustomUiGradientAnimateSpeed;
}

static bool BcUiThemeParseElemLine(const char *pLine, int *pEnable, unsigned *pColor, int *pGradient, unsigned *pGradientColor, int *pAccent, unsigned *pAccentColor, int *pAnimate, int *pOpacity)
{
	char aTok[128];
	const char *pCursor = pLine;
	bool First = true;
	while((pCursor = str_next_token(pCursor, " \t", aTok, sizeof(aTok))))
	{
		if(First)
		{
			First = false;
			continue;
		}
		BcUiThemeParseKvInt(aTok, "enable", pEnable) ||
			BcUiThemeParseKvColor(aTok, "color", pColor) ||
			BcUiThemeParseKvInt(aTok, "gradient", pGradient) ||
			BcUiThemeParseKvColor(aTok, "gradient_color", pGradientColor) ||
			BcUiThemeParseKvInt(aTok, "accent", pAccent) ||
			BcUiThemeParseKvColor(aTok, "accent_color", pAccentColor) ||
			(pAnimate && BcUiThemeParseKvInt(aTok, "animate", pAnimate)) ||
			(pOpacity && BcUiThemeParseKvInt(aTok, "opacity", pOpacity));
	}
	return true;
}

static bool BcUiThemeImportFromText(const char *pText)
{
	if(!pText || !str_startswith(pText, "BC_UI_THEME_EXPORT"))
		return false;

	const char *p = pText;
	while(*p)
	{
		char aLine[512] = {};
		int i = 0;
		while(*p && *p != '\n' && *p != '\r' && i < (int)sizeof(aLine) - 1)
			aLine[i++] = *p++;
		aLine[i] = '\0';
		while(*p == '\n' || *p == '\r')
			++p;
		if(aLine[0] == '\0' || str_startswith(aLine, "BC_UI_THEME_EXPORT"))
			continue;

		if(str_startswith(aLine, "animate_speed="))
		{
			BcUiThemeSetAllAnimateSpeeds(str_toint(aLine + 14));
			continue;
		}
		if(str_startswith(aLine, "background="))
		{
			g_Config.m_BcCustomUiBackground = str_toint(aLine + 11) != 0 ? 1 : 0;
			continue;
		}
		if(str_startswith(aLine, "ui_color="))
		{
			g_Config.m_UiColor = BcUiThemeParseHex(aLine + 9);
			continue;
		}

		int Count = 0;
		SBcUiThemeElem *pElems = BcUiThemeElems(Count);
		for(int Elem = 0; Elem < Count; ++Elem)
		{
			const int NameLen = str_length(pElems[Elem].m_pName);
			if(str_startswith(aLine, pElems[Elem].m_pName) && (aLine[NameLen] == ' ' || aLine[NameLen] == '\t'))
				BcUiThemeParseElemLine(aLine, pElems[Elem].m_pEnable, pElems[Elem].m_pColor, pElems[Elem].m_pGradient, pElems[Elem].m_pGradientColor, pElems[Elem].m_pAccent, pElems[Elem].m_pAccentColor, pElems[Elem].m_pAnimate, pElems[Elem].m_pOpacity);
		}
	}
	int Count = 0;
	SBcUiThemeElem *pElems = BcUiThemeElems(Count);
	for(int Elem = 0; Elem < Count; ++Elem)
	{
		*pElems[Elem].m_pAnimate = std::clamp(*pElems[Elem].m_pAnimate, 0, 100);
		if(pElems[Elem].m_pOpacity)
			*pElems[Elem].m_pOpacity = std::clamp(*pElems[Elem].m_pOpacity, 0, 100);
	}
	return true;
}

namespace BestClientUiTheme
{

	void AppendExport(char *pBuf, int Size, bool SkipDefaults)
	{
		pBuf[0] = '\0';
		auto AppendLine = [&](const char *pLine) {
			str_append(pBuf, pLine, Size);
			str_append(pBuf, "\n", Size);
		};
		AppendLine("BC_UI_THEME_EXPORT v1");
		const int HeaderLen = str_length(pBuf);

		if(!SkipDefaults || g_Config.m_BcCustomUiBackground != DefaultConfig::BcCustomUiBackground)
		{
			char aLine[128];
			str_format(aLine, sizeof(aLine), "background=%d", g_Config.m_BcCustomUiBackground);
			AppendLine(aLine);
		}
		if(!SkipDefaults || g_Config.m_UiColor != DefaultConfig::UiColor)
		{
			char aLine[128];
			str_format(aLine, sizeof(aLine), "ui_color=$%08X", g_Config.m_UiColor);
			AppendLine(aLine);
		}

		int Count = 0;
		const SBcUiThemeElem *pElems = BcUiThemeElems(Count);
		for(int Elem = 0; Elem < Count; ++Elem)
		{
			const SBcUiThemeElem &Field = pElems[Elem];
			const int Opacity = Field.m_pOpacity ? *Field.m_pOpacity : -1;
			const int DefOpacity = Field.m_pOpacity ? Field.m_DefOpacity : -1;
			if(SkipDefaults && *Field.m_pEnable == Field.m_DefEnable && *Field.m_pColor == Field.m_DefColor && *Field.m_pGradient == Field.m_DefGradient && *Field.m_pGradientColor == Field.m_DefGradientColor && *Field.m_pAccent == Field.m_DefAccent && *Field.m_pAccentColor == Field.m_DefAccentColor && *Field.m_pAnimate == Field.m_DefAnimate && Opacity == DefOpacity)
				continue;
			char aLine[320];
			if(Opacity >= 0)
				str_format(aLine, sizeof(aLine), "%s enable=%d color=$%08X gradient=%d gradient_color=$%08X accent=%d accent_color=$%08X opacity=%d animate=%d", Field.m_pName, *Field.m_pEnable, *Field.m_pColor, *Field.m_pGradient, *Field.m_pGradientColor, *Field.m_pAccent, *Field.m_pAccentColor, Opacity, *Field.m_pAnimate);
			else
				str_format(aLine, sizeof(aLine), "%s enable=%d color=$%08X gradient=%d gradient_color=$%08X accent=%d accent_color=$%08X animate=%d", Field.m_pName, *Field.m_pEnable, *Field.m_pColor, *Field.m_pGradient, *Field.m_pGradientColor, *Field.m_pAccent, *Field.m_pAccentColor, *Field.m_pAnimate);
			AppendLine(aLine);
		}

		if(SkipDefaults && str_length(pBuf) == HeaderLen)
			pBuf[0] = '\0';
	}

} // namespace BestClientUiTheme

void CMenus::RenderSettingsBestClient(CUIRect MainView)
{
	RenderSettingsBestClientVisuals(MainView);
}


namespace
{
	constexpr float ANIMATED_SKIN_SETTINGS_HEIGHT = 24.0f + 5.0f + 110.0f + 22.0f + 5.0f * 20.0f;

	struct SQolSettingsPopup
	{
		using FRender = void (*)(CMenus *pMenus, CUIRect View);

		SPopupMenuId m_Id;
		CButtonContainer m_Gear;
		CMenus *m_pMenus = nullptr;
		CUi *m_pUi = nullptr;
		FRender m_pfnRender = nullptr;
		vec2 m_Anchor;
		bool m_AnchorVisible = false;

		static CUi::EPopupMenuFunctionResult Render(void *pContext, CUIRect View, bool Active)
		{
			auto *pPopup = static_cast<SQolSettingsPopup *>(pContext);
			if(!std::exchange(pPopup->m_AnchorVisible, false) || (Active && pPopup->m_pUi->ConsumeHotkey(CUi::HOTKEY_ESCAPE)))
				return CUi::POPUP_CLOSE_CURRENT_AND_DESCENDANTS;

			pPopup->m_pfnRender(pPopup->m_pMenus, View);
			return CUi::POPUP_KEEP_OPEN;
		}

		void DoGear(CMenus *pMenus, CUi *pUi, CUIRect &Row, bool Enabled, const void *pSettingId, float ControlHeight, FRender pfnRender)
		{
			if(!Enabled)
				return;

			CUIRect Gear;
			Row.VSplitRight(Row.h + 8.0f, &Row, &Gear);
			Row.VSplitRight(5.0f, &Row, nullptr);
			const bool Open = pUi->IsPopupOpen(&m_Id);
			if(pUi->DoButton_FontIcon(&m_Gear, FontIcon::GEAR, Open, &Gear, BUTTONFLAG_LEFT, IGraphics::CORNER_ALL, true, ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f)) && !Open)
			{
				constexpr float PopupMargin = 5.0f;
				const float PopupHeight = 2.0f * PopupMargin + ControlHeight;
				const CUIRect *pScreen = pUi->Screen();
				const float PopupWidth = std::min({320.0f, Gear.x + Gear.w - Row.x, pScreen->w - 2.0f * PopupMargin});
				const float PopupX = std::clamp(Gear.x + Gear.w - PopupWidth, PopupMargin, std::max(PopupMargin, pScreen->w - PopupWidth - PopupMargin));
				const float PopupBelow = Gear.y + Gear.h + 2.0f;
				const float PopupY = PopupBelow + PopupHeight <= pScreen->h - PopupMargin ? PopupBelow : std::max(PopupMargin, Gear.y - PopupHeight - 2.0f);
				m_Anchor = Gear.TopLeft();
				m_AnchorVisible = true;
				m_pMenus = pMenus;
				m_pUi = pUi;
				m_pfnRender = pfnRender;
				pUi->DoPopupMenu(&m_Id, PopupX, PopupY, PopupWidth, PopupHeight, this, Render);
			}
			else if(Open && distance(m_Anchor, Gear.TopLeft()) < 0.5f && (!pUi->IsClipped() || pUi->ClipArea()->Inside(Gear.Center())))
			{
				m_AnchorVisible = true;
			}
			BestClientSettingsSearch::DrawItemHighlight(pSettingId, &Gear);
		}
	};
}

void CMenus::RenderAnimatedSkinSettings(CUIRect View)
{
	auto &Media = GameClient()->m_BestClient.AnimatedSkin();
	CUIRect Row, Preview, Refresh, Folder;
	View.HSplitTop(24.0f, &Row, &View);
	Row.VSplitRight(24.0f, &Row, &Folder);
	Row.VSplitRight(4.0f, &Row, nullptr);
	Row.VSplitRight(24.0f, &Row, &Refresh);
	Row.VSplitRight(4.0f, &Row, nullptr);
	static CButtonContainer s_Folder, s_Refresh;
	static bool s_FolderError = false;
	if(Ui()->DoButton_FontIcon(&s_Folder, FontIcon::FOLDER, 0, &Folder, BUTTONFLAG_LEFT))
		s_FolderError = !Media.OpenFolder(*Client());
	Ui()->DoToolTip(&s_Folder, &Folder, BcLocalize("Open media folder"));
	if(Ui()->DoButton_FontIcon(&s_Refresh, FontIcon::ARROW_ROTATE_RIGHT, 0, &Refresh, BUTTONFLAG_LEFT))
	{
		s_FolderError = false;
		Media.RefreshFiles();
	}
	Ui()->DoToolTip(&s_Refresh, &Refresh, BcLocalize("Refresh media list"));

	const auto &vFiles = Media.Files();
	std::vector<const char *> vpFiles;
	vpFiles.reserve(vFiles.size() + 1);
	vpFiles.push_back(BcLocalize("Select a media file"));
	int Selected = g_Config.m_BcAnimatedSkinFile[0] ? -1 : 0;
	for(const auto &Filename : vFiles)
	{
		if(Filename == g_Config.m_BcAnimatedSkinFile)
			Selected = static_cast<int>(vpFiles.size());
		vpFiles.push_back(Filename.c_str());
	}
	static CUi::SDropDownState s_MediaList;
	static CScrollRegion s_MediaScroll;
	s_MediaList.m_SelectionPopupContext.m_pScrollRegion = &s_MediaScroll;
	BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_BcAnimatedSkinFile, &Row);
	const int Choice = Ui()->DoDropDown(&Row, Selected, vpFiles.data(), vpFiles.size(), s_MediaList);
	if(Choice != Selected && Choice >= 0 && Choice < static_cast<int>(vpFiles.size()))
		str_copy(g_Config.m_BcAnimatedSkinFile, Choice == 0 ? "" : vpFiles[Choice]);
	View.HSplitTop(5.0f, nullptr, &View);
	View.HSplitTop(110.0f, &Preview, &View);
	Preview.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.30f), IGraphics::CORNER_ALL, 5.0f);

	CTeeRenderInfo Tee;
	const int MainId = GameClient()->m_aLocalIds[0];
	if(Client()->State() == IClient::STATE_ONLINE && in_range(MainId, MAX_CLIENTS - 1) && GameClient()->m_aClients[MainId].m_Active)
		Tee = GameClient()->m_BestClient.TeeRenderInfoForClient(MainId);
	else
	{
		Tee.Apply(GameClient()->m_Skins.Find(g_Config.m_ClPlayerSkin));
		Tee.ApplyColors(g_Config.m_ClPlayerUseCustomColor, g_Config.m_ClPlayerColorBody, g_Config.m_ClPlayerColorFeet);
		GameClient()->m_BestClient.ApplyClientSideSkinForSlot(Tee, 0);
	}
	Tee.m_Size = 86.0f;
	static char s_DragId;
	static vec2 s_DragStart;
	static CAnimatedSkin::SPlacement s_StartPlacement;
	const auto *pIdle = CAnimState::GetIdle();
	auto Placement = Media.Placement();
	if(Choice != Selected && Ui()->CheckActiveItem(&s_DragId))
		Ui()->SetActiveItem(nullptr);
	const bool HasMedia = CAnimatedSkin::Available(g_Config.m_BcAnimatedSkinFile);
	if(HasMedia && !Ui()->IsPopupOpen(&s_MediaList.m_SelectionPopupContext))
	{
		const bool WasDragging = Ui()->ActiveItem() == &s_DragId;
		const bool Released = Ui()->DoButtonLogic(&s_DragId, 0, &Preview, BUTTONFLAG_LEFT) != 0;
		const bool Dragging = Ui()->ActiveItem() == &s_DragId;
		if(Dragging && !WasDragging)
		{
			s_DragStart = Ui()->MousePos();
			s_StartPlacement = Placement;
		}
		if(Dragging || (WasDragging && Released))
		{
			const bool Sixup = Tee.m_aSixup[g_Config.m_ClDummy].PartTexture(protocol7::SKINPART_BODY).IsValid();
			const float BodySide = Tee.m_Size * (g_Config.m_TcTinyTees ? 0.7f * g_Config.m_TcTinyTeeSize / 100.0f : 1.0f) * (!Sixup && g_Config.m_ClFatSkins ? 1.3f : 1.0f);
			const auto Delta = (Ui()->MousePos() - s_DragStart) * (100.0f / BodySide);
			Placement.m_X = std::clamp(s_StartPlacement.m_X + round_to_int(Delta.x), -100, 100);
			Placement.m_Y = std::clamp(s_StartPlacement.m_Y + round_to_int(Delta.y), -100, 100);
		}
	}

	View.HSplitTop(22.0f, &Row, &View);
	Ui()->DoLabel(&Row, BcLocalize(s_FolderError ? "Cannot open media folder." : Media.Status()), 10.0f, TEXTALIGN_MC);
	View.HSplitTop(20.0f, &Row, &View);
	BestClientSettingsSearch::DrawItemHighlight(&BestClientSettingsSearch::ANIMATED_SKIN_X, &Row);
	Ui()->DoScrollbarOption(&BestClientSettingsSearch::ANIMATED_SKIN_X, &Placement.m_X, &Row, BcLocalize("Horizontal offset"), -100, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	View.HSplitTop(20.0f, &Row, &View);
	BestClientSettingsSearch::DrawItemHighlight(&BestClientSettingsSearch::ANIMATED_SKIN_Y, &Row);
	Ui()->DoScrollbarOption(&BestClientSettingsSearch::ANIMATED_SKIN_Y, &Placement.m_Y, &Row, BcLocalize("Vertical offset"), -100, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
	View.HSplitTop(20.0f, &Row, &View);
	BestClientSettingsSearch::DrawItemHighlight(&BestClientSettingsSearch::ANIMATED_SKIN_SCALE, &Row);
	Ui()->DoScrollbarOption(&BestClientSettingsSearch::ANIMATED_SKIN_SCALE, &Placement.m_Scale, &Row, BcLocalize("Media scale"), 10, 300, &CUi::ms_LinearScrollbarScale, 0, "%");
	View.HSplitTop(20.0f, &Row, &View);
	BestClientSettingsSearch::DrawItemHighlight(&BestClientSettingsSearch::ANIMATED_SKIN_OUTLINE, &Row);
	Ui()->DoScrollbarOption(&BestClientSettingsSearch::ANIMATED_SKIN_OUTLINE, &Placement.m_OutlineWidth, &Row, BcLocalize("Outline width"), 0, CAnimatedSkin::MAX_OUTLINE_WIDTH, &CUi::ms_LinearScrollbarScale, 0, "%");
	View.HSplitTop(20.0f, &Row, &View);
	DoButton_CheckBoxAutoVMarginAndSet(&BestClientSettingsSearch::ANIMATED_SKIN_EYES, BcLocalize("Show eyes"), &Placement.m_Eyes, &Row, 20.0f);
	Media.SetPlacement(Placement);
	if(Ui()->IsClipped())
	{
		const CUIRect *pClip = Ui()->ClipArea();
		if(Preview.y + Preview.h <= pClip->y || Preview.y >= pClip->y + pClip->h)
			return;
	}
	Media.Attach(Tee, true);
	vec2 Offset;
	CRenderTools::GetRenderTeeOffsetToRenderedTee(pIdle, &Tee, Offset);
	RenderTools()->RenderTee(pIdle, &Tee, EMOTE_NORMAL, vec2(1.0f, 0.0f), Preview.Center() + Offset, 1.0f, true);
}

void CMenus::RenderSettingsBestClientVisuals(CUIRect MainView)
{
	const float LineSize = 20.0f;
	const float MarginSmall = 5.0f;
	const float HeadlineFontSize = 20.0f;
	const float MarginBetweenViews = 30.0f;
	const float BlockPadding = MarginBetweenViews * 0.6666f;
	const auto DoHighFpsIntakeTooltip = [&](const void *pId, const CUIRect &Row) {
		Ui()->DoToolTip(pId, &Row, BcLocalize("high fps intake"));
		Ui()->SetTooltipFadeTime(pId, 0.0f);
		Ui()->SetTooltipTextColor(pId, ColorRGBA(1.0f, 0.55f, 0.16f, 1.0f));
	};

	static CScrollRegion s_VisualsScrollRegion;
	CScrollRegionParams VisualsScrollParams;
	VisualsScrollParams.m_ScrollUnit = 60.0f;
	VisualsScrollParams.m_ScrollbarMargin = 5.0f;
	s_VisualsScrollRegion.Begin(&MainView, &VisualsScrollParams);
	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);
	const float VisualsScrollContentX = MainView.x;
	const float VisualsScrollContentW = MainView.w;

	CUIRect Content, Label, Button, LeftView, RightView, Column;

	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(MarginSmall, nullptr, &LeftView);
	RightView.VSplitRight(MarginSmall, &RightView, nullptr);

	Column = LeftView;
	Column.HSplitTop(10.0f, nullptr, &Column);

	const float VisualsQoLBlockHeight = LineSize + MarginSmall + 6.0f * LineSize;
	CUIRect VisualsQoLBlock;
	Column.HSplitTop(VisualsQoLBlockHeight, &VisualsQoLBlock, &Column);

	CUIRect VisualsQoLBlockBg = VisualsQoLBlock;
	VisualsQoLBlockBg.w += BlockPadding;
	VisualsQoLBlockBg.h += BlockPadding;
	VisualsQoLBlockBg.x -= BlockPadding * 0.5f;
	VisualsQoLBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&VisualsQoLBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcServerMapPreview, &VisualsQoLBlockBg);

	VisualsQoLBlock.HSplitTop(LineSize, &Label, &VisualsQoLBlock);
	Ui()->DoLabel(&Label, BcLocalize("Visuals QoL"), HeadlineFontSize, TEXTALIGN_ML);
	VisualsQoLBlock.HSplitTop(MarginSmall, nullptr, &VisualsQoLBlock);

	{
		CUIRect TeeCoordsRow;
		VisualsQoLBlock.HSplitTop(LineSize, &TeeCoordsRow, &VisualsQoLBlock);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcShowTeeCoords, BcLocalize("Show coordinates above tees"), &g_Config.m_BcShowTeeCoords, &TeeCoordsRow, LineSize);
	}
	{
		CUIRect Row;
		VisualsQoLBlock.HSplitTop(LineSize, &Row, &VisualsQoLBlock);
		const char *pLabel = BcLocalize("Show real hitbox");
		static SQolSettingsPopup s_RealHitboxPopup;
		s_RealHitboxPopup.DoGear(this, Ui(), Row, g_Config.m_BcShowRealHitbox, &g_Config.m_BcShowRealHitboxColor, 25.0f, [](CMenus *pMenus, CUIRect View) {
			static CButtonContainer s_RealHitboxDotColorButton;
			pMenus->DoLine_ColorPicker(&s_RealHitboxDotColorButton, View.h, 13.0f, 0.0f, &View, BcLocalize("Real hitbox dot color"), &g_Config.m_BcShowRealHitboxColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcShowRealHitboxColor, true)), false, nullptr, true);
		});
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcShowRealHitbox, pLabel, &g_Config.m_BcShowRealHitbox, &Row, LineSize);
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcShowhudDummyCoordIndicator, BcLocalize("Show player below indicator"), &g_Config.m_BcShowhudDummyCoordIndicator, &VisualsQoLBlock, LineSize);
	VisualsQoLBlock.HSplitTop(LineSize, &Button, &VisualsQoLBlock);
	Ui()->DoScrollbarOption(&g_Config.m_BcWheelScale, &g_Config.m_BcWheelScale, &Button, BcLocalize("Bind/Emote wheel scale"), 50, 100, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE, "%");
	VisualsQoLBlock.HSplitTop(LineSize, &Button, &VisualsQoLBlock);
	Ui()->DoScrollbarOption(&g_Config.m_BcScoreboardScale, &g_Config.m_BcScoreboardScale, &Button, BcLocalize("Scoreboard scale"), 50, 100, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE, "%");
	VisualsQoLBlock.HSplitTop(LineSize, &Button, &VisualsQoLBlock);
	Ui()->DoScrollbarOption(&g_Config.m_UiScale, &g_Config.m_UiScale, &Button, BcLocalize("UI scale"), 50, 110, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE, "%");

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	const float WatermarkExpandedHeight = BC_MODULE_REVEAL(g_Config.m_BcWatermark != 0, MarginSmall + 4.0f * LineSize, Client()->RenderFrameTime());
	CUIRect WatermarkBlock;
	Column.HSplitTop(LineSize + MarginSmall + LineSize + WatermarkExpandedHeight, &WatermarkBlock, &Column);
	CUIRect WatermarkBlockBg{WatermarkBlock.x - BlockPadding * 0.5f, WatermarkBlock.y - BlockPadding * 0.5f, WatermarkBlock.w + BlockPadding, WatermarkBlock.h + BlockPadding};
	BestClientUiTheme::DrawUiBlock(&WatermarkBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcWatermark, &WatermarkBlockBg);

	WatermarkBlock.HSplitTop(LineSize, &Label, &WatermarkBlock);
	BcMenuBadges::DrawNew(Graphics(), Ui(), TextRender(), &Label, MarginSmall);
	Ui()->DoLabel(&Label, BcLocalize("Watermark"), HeadlineFontSize, TEXTALIGN_ML);
	WatermarkBlock.HSplitTop(MarginSmall, nullptr, &WatermarkBlock);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcWatermark, BcLocalize("Enable watermark"), &g_Config.m_BcWatermark, &WatermarkBlock, LineSize);
	if(WatermarkExpandedHeight > 0.5f)
	{
		Ui()->ClipEnable(&WatermarkBlock);
		WatermarkBlock.HSplitTop(MarginSmall, nullptr, &WatermarkBlock);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcWatermarkShowName, BcLocalize("Show nickname"), &g_Config.m_BcWatermarkShowName, &WatermarkBlock, LineSize);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcWatermarkShowPing, BcLocalize("Show ping"), &g_Config.m_BcWatermarkShowPing, &WatermarkBlock, LineSize);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcWatermarkShowFps, BcLocalize("Show FPS"), &g_Config.m_BcWatermarkShowFps, &WatermarkBlock, LineSize);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcWatermarkShowTime, BcLocalize("Show local time"), &g_Config.m_BcWatermarkShowTime, &WatermarkBlock, LineSize);
		Ui()->ClipDisable();
	}

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	const bool JellyExpanded = g_Config.m_BcJellyTee != 0;
	const float JellyHeaderHeight = LineSize + MarginSmall + LineSize;
	const float JellyExpandedTargetHeight = MarginSmall + LineSize + MarginSmall + LineSize + MarginSmall + LineSize;
	const float JellyExpandedHeight = BC_MODULE_REVEAL(JellyExpanded, JellyExpandedTargetHeight, Client()->RenderFrameTime());
	const float JellyBlockHeight = JellyHeaderHeight + JellyExpandedHeight;

	CUIRect JellyBlock;
	Column.HSplitTop(JellyBlockHeight, &JellyBlock, &Column);

	CUIRect JellyBlockBg = JellyBlock;
	JellyBlockBg.w += BlockPadding;
	JellyBlockBg.h += BlockPadding;
	JellyBlockBg.x -= BlockPadding * 0.5f;
	JellyBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&JellyBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcJellyTee, &JellyBlockBg);

	MainView = JellyBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect JellyTitleLabel, JellyResetButton;
	Label.VSplitRight(LineSize + 8.0f, &JellyTitleLabel, &JellyResetButton);
	static CButtonContainer s_JellyTeeResetButton;
	const bool JellyTeeResetClicked = Ui()->DoButton_FontIcon(&s_JellyTeeResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &JellyResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_JellyTeeResetButton, &JellyResetButton, BcLocalize("Reset to defaults"));
	if(JellyTeeResetClicked)
	{
		g_Config.m_BcJellyTeeOthers = DefaultConfig::BcJellyTeeOthers;
		g_Config.m_BcJellyTeeStrength = DefaultConfig::BcJellyTeeStrength;
		g_Config.m_BcJellyTeeDuration = DefaultConfig::BcJellyTeeDuration;
	}
	Ui()->DoLabel(&JellyTitleLabel, BcLocalize("Jelly Tee"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcJellyTee, BcLocalize("Enable Jelly Tee"), &g_Config.m_BcJellyTee, &Content, LineSize);

	if(JellyExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = JellyExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcJellyTeeOthers, BcLocalize("Jelly Others"), &g_Config.m_BcJellyTeeOthers, &Content, LineSize);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcJellyTeeStrength, &g_Config.m_BcJellyTeeStrength, &Button, BcLocalize("Jelly strength"), 1, 500);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcJellyTeeDuration, &g_Config.m_BcJellyTeeDuration, &Button, BcLocalize("Jelly duration"), 1, 80);

		Ui()->ClipDisable();
	}

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	RenderSettingsBestClientWeaponGlow(Column);

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	const bool ChatBubblesExpanded = g_Config.m_BcChatBubbles != 0;
	const bool ChatBubblesShowCustomColors = ChatBubblesExpanded && g_Config.m_BcChatBubbleCustomColors != 0;
	const float ChatBubbleColorPickerLineSize = 25.0f;
	const float ChatBubbleColorPickerSpacing = 5.0f;
	const float ChatBubblesExpandedTargetHeight =
		9.0f * (MarginSmall + LineSize) +
		(ChatBubblesShowCustomColors ? 3.0f * (ChatBubbleColorPickerSpacing + ChatBubbleColorPickerLineSize) : 0.0f);
	const float ChatBubblesExpandedHeight = BC_MODULE_REVEAL(ChatBubblesExpanded, ChatBubblesExpandedTargetHeight, Client()->RenderFrameTime());
	const float ChatBubblesBlockHeight = LineSize + MarginSmall + LineSize + ChatBubblesExpandedHeight;

	CUIRect ChatBubblesBlock;
	Column.HSplitTop(ChatBubblesBlockHeight, &ChatBubblesBlock, &Column);

	CUIRect ChatBubblesBlockBg = ChatBubblesBlock;
	ChatBubblesBlockBg.w += BlockPadding;
	ChatBubblesBlockBg.h += BlockPadding;
	ChatBubblesBlockBg.x -= BlockPadding * 0.5f;
	ChatBubblesBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&ChatBubblesBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcChatBubbles, &ChatBubblesBlockBg);

	MainView = ChatBubblesBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect ChatBubblesTitleLabel, ChatBubblesResetButton;
	Label.VSplitRight(LineSize + 8.0f, &ChatBubblesTitleLabel, &ChatBubblesResetButton);
	static CButtonContainer s_ChatBubblesResetButton;
	const bool ChatBubblesResetClicked = Ui()->DoButton_FontIcon(&s_ChatBubblesResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &ChatBubblesResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_ChatBubblesResetButton, &ChatBubblesResetButton, BcLocalize("Reset to defaults"));
	if(ChatBubblesResetClicked)
	{
		g_Config.m_BcChatBubblesSelf = DefaultConfig::BcChatBubblesSelf;
		g_Config.m_BcChatBubblesDemo = DefaultConfig::BcChatBubblesDemo;
		g_Config.m_BcChatBubbleSize = DefaultConfig::BcChatBubbleSize;
		g_Config.m_BcChatBubbleShowTime = DefaultConfig::BcChatBubbleShowTime;
		g_Config.m_BcChatBubbleFadeOut = DefaultConfig::BcChatBubbleFadeOut;
		g_Config.m_BcChatBubbleFadeIn = DefaultConfig::BcChatBubbleFadeIn;
		g_Config.m_BcChatBubbleAnimation = DefaultConfig::BcChatBubbleAnimation;
		g_Config.m_BcChatBubbleCustomColors = DefaultConfig::BcChatBubbleCustomColors;
		g_Config.m_BcChatBubbleBgColor = DefaultConfig::BcChatBubbleBgColor;
		g_Config.m_BcChatBubbleTextColor = DefaultConfig::BcChatBubbleTextColor;
		g_Config.m_BcChatBubbleOutlineColor = DefaultConfig::BcChatBubbleOutlineColor;
		g_Config.m_BcChatBubbleRounding = DefaultConfig::BcChatBubbleRounding;
	}
	ChatBubblesTitleLabel.VSplitRight(MarginSmall, &ChatBubblesTitleLabel, nullptr);
	BcMenuBadges::DrawEClient(Graphics(), Ui(), TextRender(), &ChatBubblesTitleLabel, MarginSmall);
	Ui()->DoLabel(&ChatBubblesTitleLabel, BcLocalize("Chat Bubbles"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcChatBubbles, BcLocalize("Show chat bubbles above players"), &g_Config.m_BcChatBubbles, &Content, LineSize);

	if(ChatBubblesExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = ChatBubblesExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcChatBubblesSelf, BcLocalize("Show chat bubbles above you"), &g_Config.m_BcChatBubblesSelf, &Content, LineSize);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcChatBubblesDemo, BcLocalize("Show chat bubbles in demo"), &g_Config.m_BcChatBubblesDemo, &Content, LineSize);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcChatBubbleSize, &g_Config.m_BcChatBubbleSize, &Button, BcLocalize("Chat bubble size"), 20, 30);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcChatBubbleShowTime, &g_Config.m_BcChatBubbleShowTime, &Button, BcLocalize("Show for"), 100, 1000);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcChatBubbleFadeIn, &g_Config.m_BcChatBubbleFadeIn, &Button, BcLocalize("Fade in"), 15, 100);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcChatBubbleFadeOut, &g_Config.m_BcChatBubbleFadeOut, &Button, BcLocalize("Fade out"), 15, 100);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcChatBubbleAnimation, BcLocalize("Stack animation"), &g_Config.m_BcChatBubbleAnimation, &Content, LineSize);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcChatBubbleRounding, &g_Config.m_BcChatBubbleRounding, &Button, BcLocalize("Corner rounding"), 0, 30);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcChatBubbleCustomColors, BcLocalize("Custom colors"), &g_Config.m_BcChatBubbleCustomColors, &Content, LineSize);

		if(ChatBubblesShowCustomColors)
		{
			static CButtonContainer s_ChatBubbleBgColorButton;
			DoLine_ColorPicker(&s_ChatBubbleBgColorButton, ChatBubbleColorPickerLineSize, 13.0f, ChatBubbleColorPickerSpacing, &MainView, BcLocalize("Background"), &g_Config.m_BcChatBubbleBgColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcChatBubbleBgColor, true)), false, nullptr, true);

			static CButtonContainer s_ChatBubbleTextColorButton;
			DoLine_ColorPicker(&s_ChatBubbleTextColorButton, ChatBubbleColorPickerLineSize, 13.0f, ChatBubbleColorPickerSpacing, &MainView, BcLocalize("Text"), &g_Config.m_BcChatBubbleTextColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcChatBubbleTextColor, true)), false, nullptr, true);

			static CButtonContainer s_ChatBubbleOutlineColorButton;
			DoLine_ColorPicker(&s_ChatBubbleOutlineColorButton, ChatBubbleColorPickerLineSize, 13.0f, ChatBubbleColorPickerSpacing, &MainView, BcLocalize("Outline"), &g_Config.m_BcChatBubbleOutlineColor, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcChatBubbleOutlineColor, true)), false, nullptr, true);
		}

		Ui()->ClipDisable();
	}

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	const bool GradientNicknames = g_Config.m_BcNameplateGradient != 0;
	const bool GradientClans = g_Config.m_BcNameplateGradientClan != 0;
	const bool GradientSkin = g_Config.m_BcNameplateGradientSkin != 0;
	const bool GradientEverything = g_Config.m_BcNameplateGradientEverything != 0;
	const bool GradientExpanded = GradientNicknames || GradientClans || GradientSkin || GradientEverything;
	const bool GradientShowCustomColors = GradientExpanded && g_Config.m_BcNameplateGradientMode == BC_GRADIENT_MODE_CUSTOM;
	const float GradientColorPickerLineSize = 25.0f;
	const float GradientColorPickerSpacing = 5.0f;
	const int GradientCustomColorCount = std::clamp(g_Config.m_BcNameplateGradientColorCount, 2, 4);
	const float GradientHeaderHeight = LineSize + MarginSmall + 4.0f * LineSize;
	const float GradientTargetRadioHeight = 2.0f + LineSize;
	const float GradientExpandedTargetHeight = MarginSmall + LineSize + MarginSmall + LineSize + LineSize + MarginSmall + GradientTargetRadioHeight + (GradientShowCustomColors ? MarginSmall + LineSize + LineSize + MarginSmall + GradientCustomColorCount * (GradientColorPickerLineSize + GradientColorPickerSpacing) : 0.0f);
	const float GradientExpandedHeight = BC_MODULE_REVEAL(GradientExpanded, GradientExpandedTargetHeight, Client()->RenderFrameTime());
	const float GradientBlockHeight = GradientHeaderHeight + GradientExpandedHeight;

	CUIRect GradientBlock;
	Column.HSplitTop(GradientBlockHeight, &GradientBlock, &Column);

	CUIRect GradientBlockBg = GradientBlock;
	GradientBlockBg.w += BlockPadding;
	GradientBlockBg.h += BlockPadding;
	GradientBlockBg.x -= BlockPadding * 0.5f;
	GradientBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&GradientBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcNameplateGradient, &GradientBlockBg);

	MainView = GradientBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect GradientTitleLabel, GradientResetButton;
	Label.VSplitRight(LineSize + 8.0f, &GradientTitleLabel, &GradientResetButton);
	static CButtonContainer s_GradientResetButton;
	const bool GradientResetClicked = Ui()->DoButton_FontIcon(&s_GradientResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &GradientResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_GradientResetButton, &GradientResetButton, BcLocalize("Reset to defaults"));
	if(GradientResetClicked)
	{
		g_Config.m_BcNameplateGradient = DefaultConfig::BcNameplateGradient;
		g_Config.m_BcNameplateGradientClan = DefaultConfig::BcNameplateGradientClan;
		g_Config.m_BcNameplateGradientMode = DefaultConfig::BcNameplateGradientMode;
		g_Config.m_BcNameplateGradientColorCount = DefaultConfig::BcNameplateGradientColorCount;
		g_Config.m_BcNameplateGradientColor1 = DefaultConfig::BcNameplateGradientColor1;
		g_Config.m_BcNameplateGradientColor2 = DefaultConfig::BcNameplateGradientColor2;
		g_Config.m_BcNameplateGradientColor3 = DefaultConfig::BcNameplateGradientColor3;
		g_Config.m_BcNameplateGradientColor4 = DefaultConfig::BcNameplateGradientColor4;
		g_Config.m_BcNameplateGradientSkin = DefaultConfig::BcNameplateGradientSkin;
		g_Config.m_BcNameplateGradientEverything = DefaultConfig::BcNameplateGradientEverything;
		g_Config.m_BcNameplateGradientAnimateSpeed = DefaultConfig::BcNameplateGradientAnimateSpeed;
		g_Config.m_BcNameplateGradientTarget = DefaultConfig::BcNameplateGradientTarget;
	}
	GradientTitleLabel.VSplitRight(MarginSmall, &GradientTitleLabel, nullptr);
	Ui()->DoLabel(&GradientTitleLabel, BcLocalize("Gradient"), HeadlineFontSize, TEXTALIGN_ML);

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcNameplateGradient, BcLocalize("Gradient nicknames"), &g_Config.m_BcNameplateGradient, &Content, LineSize);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcNameplateGradientClan, BcLocalize("Gradient clans"), &g_Config.m_BcNameplateGradientClan, &Content, LineSize);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcNameplateGradientSkin, BcLocalize("Gradient skin"), &g_Config.m_BcNameplateGradientSkin, &Content, LineSize);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcNameplateGradientEverything, BcLocalize("Gradient everything"), &g_Config.m_BcNameplateGradientEverything, &Content, LineSize);

	if(GradientExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = GradientExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcNameplateGradientAnimateSpeed, &g_Config.m_BcNameplateGradientAnimateSpeed, &Button, BcLocalize("Animate speed"), 1, 100, &CUi::ms_LinearScrollbarScale, 0, "%");

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		CUIRect GradientModeLabel, GradientModeRow;
		MainView.HSplitTop(LineSize, &GradientModeLabel, &MainView);
		Ui()->DoLabel(&GradientModeLabel, BcLocalize("Mode"), 14.0f, TEXTALIGN_ML);

		MainView.HSplitTop(LineSize, &GradientModeRow, &MainView);
		{
			static CButtonContainer s_GradientModeSkin, s_GradientModeCustom, s_GradientModeRainbow;
			CUIRect SkinButton, CustomButton, RainbowButton;
			GradientModeRow.VSplitLeft(GradientModeRow.w / 3.0f, &SkinButton, &GradientModeRow);
			GradientModeRow.VSplitLeft(GradientModeRow.w / 2.0f, &CustomButton, &RainbowButton);
			g_Config.m_BcNameplateGradientMode = std::clamp(g_Config.m_BcNameplateGradientMode, 0, 2);
			if(DoButton_Menu(&s_GradientModeSkin, BcLocalize("Skin"), g_Config.m_BcNameplateGradientMode == BC_GRADIENT_MODE_SKIN, &SkinButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
				g_Config.m_BcNameplateGradientMode = BC_GRADIENT_MODE_SKIN;
			if(DoButton_Menu(&s_GradientModeCustom, BcLocalize("Custom"), g_Config.m_BcNameplateGradientMode == BC_GRADIENT_MODE_CUSTOM, &CustomButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
				g_Config.m_BcNameplateGradientMode = BC_GRADIENT_MODE_CUSTOM;
			if(DoButton_Menu(&s_GradientModeRainbow, BcLocalize("Rainbow"), g_Config.m_BcNameplateGradientMode == BC_GRADIENT_MODE_RAINBOW, &RainbowButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
				g_Config.m_BcNameplateGradientMode = BC_GRADIENT_MODE_RAINBOW;
		}

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		static std::vector<CButtonContainer> s_vGradientTargetButtons = {{}, {}, {}};
		DoLine_RadioMenu(MainView, Localize("Apply to", "Gradient"),
			s_vGradientTargetButtons,
			{Localize("Own", "Gradient"), Localize("Others", "Gradient"), Localize("All", "Gradient")},
			{BC_GRADIENT_TARGET_OWN, BC_GRADIENT_TARGET_OTHERS, BC_GRADIENT_TARGET_ALL},
			g_Config.m_BcNameplateGradientTarget);

		if(GradientShowCustomColors)
		{
			MainView.HSplitTop(MarginSmall, nullptr, &MainView);
			CUIRect GradientColorCountLabel, GradientColorCountRow;
			MainView.HSplitTop(LineSize, &GradientColorCountLabel, &MainView);
			Ui()->DoLabel(&GradientColorCountLabel, BcLocalize("Color count"), 14.0f, TEXTALIGN_ML);

			MainView.HSplitTop(LineSize, &GradientColorCountRow, &MainView);
			{
				static CButtonContainer s_GradientColorCount2, s_GradientColorCount3, s_GradientColorCount4;
				CUIRect Count2Button, Count3Button, Count4Button;
				GradientColorCountRow.VSplitLeft(GradientColorCountRow.w / 3.0f, &Count2Button, &GradientColorCountRow);
				GradientColorCountRow.VSplitLeft(GradientColorCountRow.w / 2.0f, &Count3Button, &Count4Button);
				g_Config.m_BcNameplateGradientColorCount = std::clamp(g_Config.m_BcNameplateGradientColorCount, 2, 4);
				if(DoButton_Menu(&s_GradientColorCount2, "2", g_Config.m_BcNameplateGradientColorCount == 2, &Count2Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
					g_Config.m_BcNameplateGradientColorCount = 2;
				if(DoButton_Menu(&s_GradientColorCount3, "3", g_Config.m_BcNameplateGradientColorCount == 3, &Count3Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
					g_Config.m_BcNameplateGradientColorCount = 3;
				if(DoButton_Menu(&s_GradientColorCount4, "4", g_Config.m_BcNameplateGradientColorCount == 4, &Count4Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
					g_Config.m_BcNameplateGradientColorCount = 4;
			}

			static CButtonContainer s_GradientColor1Button;
			static CButtonContainer s_GradientColor2Button;
			static CButtonContainer s_GradientColor3Button;
			static CButtonContainer s_GradientColor4Button;
			MainView.HSplitTop(MarginSmall, nullptr, &MainView);
			DoLine_ColorPicker(&s_GradientColor1Button, GradientColorPickerLineSize, 13.0f, GradientColorPickerSpacing, &MainView, BcLocalize("Color 1"), &g_Config.m_BcNameplateGradientColor1, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcNameplateGradientColor1, true)), false);
			DoLine_ColorPicker(&s_GradientColor2Button, GradientColorPickerLineSize, 13.0f, GradientColorPickerSpacing, &MainView, BcLocalize("Color 2"), &g_Config.m_BcNameplateGradientColor2, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcNameplateGradientColor2, true)), false);
			if(GradientCustomColorCount >= 3)
				DoLine_ColorPicker(&s_GradientColor3Button, GradientColorPickerLineSize, 13.0f, GradientColorPickerSpacing, &MainView, BcLocalize("Color 3"), &g_Config.m_BcNameplateGradientColor3, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcNameplateGradientColor3, true)), false);
			if(GradientCustomColorCount >= 4)
				DoLine_ColorPicker(&s_GradientColor4Button, GradientColorPickerLineSize, 13.0f, GradientColorPickerSpacing, &MainView, BcLocalize("Color 4"), &g_Config.m_BcNameplateGradientColor4, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcNameplateGradientColor4, true)), false);
		}

		Ui()->ClipDisable();
	}

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	const bool FlyingNamePlatesExpanded = g_Config.m_BcFlyingNamePlates != 0;
	const float FlyingNamePlatesHeaderHeight = LineSize + MarginSmall + LineSize;
	const float FlyingNamePlatesExpandedTargetHeight = MarginSmall + LineSize + MarginSmall + LineSize + MarginSmall + LineSize + MarginSmall + LineSize;
	const float FlyingNamePlatesExpandedHeight = BC_MODULE_REVEAL(FlyingNamePlatesExpanded, FlyingNamePlatesExpandedTargetHeight, Client()->RenderFrameTime());
	const float FlyingNamePlatesBlockHeight = FlyingNamePlatesHeaderHeight + FlyingNamePlatesExpandedHeight;

	CUIRect FlyingNamePlatesBlock;
	Column.HSplitTop(FlyingNamePlatesBlockHeight, &FlyingNamePlatesBlock, &Column);

	CUIRect FlyingNamePlatesBlockBg = FlyingNamePlatesBlock;
	FlyingNamePlatesBlockBg.w += BlockPadding;
	FlyingNamePlatesBlockBg.h += BlockPadding;
	FlyingNamePlatesBlockBg.x -= BlockPadding * 0.5f;
	FlyingNamePlatesBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&FlyingNamePlatesBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcFlyingNamePlates, &FlyingNamePlatesBlockBg);

	MainView = FlyingNamePlatesBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect FlyingNamePlatesTitleLabel, FlyingNamePlatesResetButton;
	Label.VSplitRight(LineSize + 8.0f, &FlyingNamePlatesTitleLabel, &FlyingNamePlatesResetButton);
	static CButtonContainer s_FlyingNamePlatesResetButton;
	const bool FlyingNamePlatesResetClicked = Ui()->DoButton_FontIcon(&s_FlyingNamePlatesResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &FlyingNamePlatesResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_FlyingNamePlatesResetButton, &FlyingNamePlatesResetButton, BcLocalize("Reset to defaults"));
	if(FlyingNamePlatesResetClicked)
	{
		g_Config.m_BcFlyingNamePlatesHideLine = DefaultConfig::BcFlyingNamePlatesHideLine;
		g_Config.m_BcFlyingNamePlatesLift = DefaultConfig::BcFlyingNamePlatesLift;
		g_Config.m_BcFlyingNamePlatesDrag = DefaultConfig::BcFlyingNamePlatesDrag;
		g_Config.m_BcFlyingNamePlatesFollow = DefaultConfig::BcFlyingNamePlatesFollow;
	}
	FlyingNamePlatesTitleLabel.VSplitRight(MarginSmall, &FlyingNamePlatesTitleLabel, nullptr);
	Ui()->DoLabel(&FlyingNamePlatesTitleLabel, BcLocalize("Flying Name Plates"), HeadlineFontSize, TEXTALIGN_ML);

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcFlyingNamePlates, BcLocalize("Enable flying name plates"), &g_Config.m_BcFlyingNamePlates, &Content, LineSize);

	if(FlyingNamePlatesExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = FlyingNamePlatesExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcFlyingNamePlatesHideLine, BcLocalize("Hide line"), &g_Config.m_BcFlyingNamePlatesHideLine, &Content, LineSize);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcFlyingNamePlatesLift, &g_Config.m_BcFlyingNamePlatesLift, &Button, BcLocalize("Lift above player"), 0, 120);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcFlyingNamePlatesDrag, &g_Config.m_BcFlyingNamePlatesDrag, &Button, BcLocalize("Movement drag"), 0, 200);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcFlyingNamePlatesFollow, &g_Config.m_BcFlyingNamePlatesFollow, &Button, BcLocalize("Follow speed"), 1, 100);

		Ui()->ClipDisable();
	}

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	const float Particles3DColorPickerLineSize = 25.0f;
	const float Particles3DColorPickerLabelSize = 13.0f;
	const float Particles3DColorPickerSpacing = 5.0f;
	const bool Particles3DEnabled = g_Config.m_Bc3dParticles != 0;
	const bool Particles3DShowCustomColor = Particles3DEnabled && g_Config.m_Bc3dParticlesColorMode == 1;
	const float Particles3DExpandedTargetHeight =
		(MarginSmall + LineSize) * 5.0f + (Particles3DShowCustomColor ? MarginSmall + Particles3DColorPickerLineSize + Particles3DColorPickerSpacing : 0.0f);
	const float Particles3DExpandedHeight = BC_MODULE_REVEAL(Particles3DEnabled, Particles3DExpandedTargetHeight, Client()->RenderFrameTime());
	const float Particles3DContentHeight = LineSize + MarginSmall + LineSize + Particles3DExpandedHeight;

	CUIRect Particles3DBlock;
	Column.HSplitTop(Particles3DContentHeight, &Particles3DBlock, &Column);

	CUIRect Particles3DBlockBg = Particles3DBlock;
	Particles3DBlockBg.w += BlockPadding;
	Particles3DBlockBg.h += BlockPadding;
	Particles3DBlockBg.x -= BlockPadding * 0.5f;
	Particles3DBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&Particles3DBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_Bc3dParticles, &Particles3DBlockBg);

	MainView = Particles3DBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect Particles3DTitleLabel, Particles3DResetButton;
	Label.VSplitRight(LineSize + 8.0f, &Particles3DTitleLabel, &Particles3DResetButton);
	static CButtonContainer s_3DParticlesResetButton;
	if(Ui()->DoButton_FontIcon(&s_3DParticlesResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &Particles3DResetButton, BUTTONFLAG_LEFT))
	{
		g_Config.m_Bc3dParticlesType = DefaultConfig::Bc3dParticlesType;
		g_Config.m_Bc3dParticlesDensity = DefaultConfig::Bc3dParticlesDensity;
		g_Config.m_Bc3dParticlesSizeMax = DefaultConfig::Bc3dParticlesSizeMax;
		g_Config.m_Bc3dParticlesSpeed = DefaultConfig::Bc3dParticlesSpeed;
		g_Config.m_Bc3dParticlesDepth = DefaultConfig::Bc3dParticlesDepth;
		g_Config.m_Bc3dParticlesAlpha = DefaultConfig::Bc3dParticlesAlpha;
		g_Config.m_Bc3dParticlesPushRadius = DefaultConfig::Bc3dParticlesPushRadius;
		g_Config.m_Bc3dParticlesPushStrength = DefaultConfig::Bc3dParticlesPushStrength;
		g_Config.m_Bc3dParticlesCollide = DefaultConfig::Bc3dParticlesCollide;
		g_Config.m_Bc3dParticlesViewMargin = DefaultConfig::Bc3dParticlesViewMargin;
		g_Config.m_Bc3dParticlesColorMode = DefaultConfig::Bc3dParticlesColorMode;
		g_Config.m_Bc3dParticlesColor = DefaultConfig::Bc3dParticlesColor;
		g_Config.m_Bc3dParticlesGlow = DefaultConfig::Bc3dParticlesGlow;
	}
	Ui()->DoToolTip(&s_3DParticlesResetButton, &Particles3DResetButton, BcLocalize("Reset to defaults"));
	Ui()->DoLabel(&Particles3DTitleLabel, BcLocalize("3D Particles"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_Bc3dParticles, BcLocalize("Enable 3D Particles"), &g_Config.m_Bc3dParticles, &Content, LineSize);

	if(Particles3DExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = Particles3DExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_Bc3dParticlesDensity, &g_Config.m_Bc3dParticlesDensity, &Button, BcLocalize("Density"), 1, 600);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		CUIRect Particles3DTypeLabel, Particles3DTypeSelect;
		Button.VSplitLeft(150.0f, &Particles3DTypeLabel, &Particles3DTypeSelect);
		Ui()->DoLabel(&Particles3DTypeLabel, BcLocalize("Particle type"), 14.0f, TEXTALIGN_ML);

		static CUi::SDropDownState s_3DParticlesTypeState;
		static CScrollRegion s_3DParticlesTypeScrollRegion;
		s_3DParticlesTypeState.m_SelectionPopupContext.m_pScrollRegion = &s_3DParticlesTypeScrollRegion;
		const char *Ap3DParticleTypes[3] = {
			BcLocalize("Cube"),
			BcLocalize("Heart"),
			BcLocalize("Mixed"),
		};
		g_Config.m_Bc3dParticlesType = Ui()->DoDropDown(&Particles3DTypeSelect, g_Config.m_Bc3dParticlesType - 1, Ap3DParticleTypes, (int)std::size(Ap3DParticleTypes), s_3DParticlesTypeState) + 1;

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_Bc3dParticlesSizeMax, &g_Config.m_Bc3dParticlesSizeMax, &Button, BcLocalize("Size"), 2, 200);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		CUIRect Particles3DColorModeLabel, Particles3DColorModeSelect;
		Button.VSplitLeft(150.0f, &Particles3DColorModeLabel, &Particles3DColorModeSelect);
		Ui()->DoLabel(&Particles3DColorModeLabel, BcLocalize("Color mode"), 14.0f, TEXTALIGN_ML);

		static CUi::SDropDownState s_3DParticlesColorModeState;
		static CScrollRegion s_3DParticlesColorModeScrollRegion;
		s_3DParticlesColorModeState.m_SelectionPopupContext.m_pScrollRegion = &s_3DParticlesColorModeScrollRegion;
		const char *Ap3DParticleColorModes[2] = {
			BcLocalize("Custom"),
			BcLocalize("Random"),
		};
		g_Config.m_Bc3dParticlesColorMode = Ui()->DoDropDown(&Particles3DColorModeSelect, g_Config.m_Bc3dParticlesColorMode - 1, Ap3DParticleColorModes, (int)std::size(Ap3DParticleColorModes), s_3DParticlesColorModeState) + 1;

		if(Particles3DShowCustomColor)
		{
			static CButtonContainer s_3DParticlesColorButton;
			MainView.HSplitTop(MarginSmall, nullptr, &MainView);
			DoLine_ColorPicker(&s_3DParticlesColorButton, Particles3DColorPickerLineSize, Particles3DColorPickerLabelSize, Particles3DColorPickerSpacing, &MainView, BcLocalize("Color"), &g_Config.m_Bc3dParticlesColor, ColorRGBA(1.0f, 1.0f, 1.0f), false);
		}

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_Bc3dParticlesGlow, BcLocalize("Glow"), &g_Config.m_Bc3dParticlesGlow, &Content, LineSize);

		Ui()->ClipDisable();
	}

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	const float MediaBackgroundBlockHeight = LineSize + MarginSmall + LineSize + MarginSmall + LineSize + MarginSmall + LineSize + MarginSmall + LineSize + MarginSmall + LineSize;

	CUIRect MediaBackgroundBlock;
	Column.HSplitTop(MediaBackgroundBlockHeight, &MediaBackgroundBlock, &Column);

	CUIRect MediaBackgroundBlockBg = MediaBackgroundBlock;
	MediaBackgroundBlockBg.w += BlockPadding;
	MediaBackgroundBlockBg.h += BlockPadding;
	MediaBackgroundBlockBg.x -= BlockPadding * 0.5f;
	MediaBackgroundBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&MediaBackgroundBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcMenuMediaBackground, &MediaBackgroundBlockBg);

	MainView = MediaBackgroundBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	Ui()->DoLabel(&Label, BcLocalize("Media Background"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.HSplitTop(LineSize, &Content, &MainView);
	const bool MenuMediaChanged = DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMenuMediaBackground, BcLocalize("Enable to main menu"), &g_Config.m_BcMenuMediaBackground, &Content, LineSize);

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	const bool GameMediaChanged = DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcGameMediaBackground, BcLocalize("Enable to game background"), &g_Config.m_BcGameMediaBackground, &Content, LineSize);

	auto ReloadMenuMediaFromConfig = [&]() {
		CMenuMediaBackground &MediaBackground = GameClient()->m_BestClient.MenuMediaBackground();
		const bool MediaStatusInGame = Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK;
		if(MediaStatusInGame)
			MediaBackground.ReloadFromConfig(g_Config.m_BcGameMediaBackground, g_Config.m_BcMenuMediaBackgroundPath);
		else
			MediaBackground.ReloadFromConfig(g_Config.m_BcMenuMediaBackground, g_Config.m_BcMenuMediaBackgroundPath);
	};

	if(MenuMediaChanged || GameMediaChanged)
		ReloadMenuMediaFromConfig();

	struct SMenuMediaFileListContext
	{
		std::vector<std::string> *m_pLabels;
		std::vector<std::string> *m_pPaths;
	};

	auto MenuMediaFileListScan = [](const char *pName, int IsDir, int StorageType, void *pUser) {
		(void)StorageType;
		if(IsDir)
			return 0;

		auto *pContext = static_cast<SMenuMediaFileListContext *>(pUser);
		const std::string Ext = MediaDecoder::ExtractExtensionLower(pName);
		const bool SupportedImage = Ext == "png" || Ext == "jpg" || Ext == "jpeg" || Ext == "webp" || Ext == "bmp" || Ext == "avif" || Ext == "gif";
		const bool SupportedVideo = Ext == "mp4" || Ext == "webm" || Ext == "mov" || Ext == "m4v" || Ext == "mkv" || Ext == "avi";
		if(!SupportedImage && !SupportedVideo)
			return 0;

		pContext->m_pLabels->emplace_back(pName);
		pContext->m_pPaths->emplace_back(std::string("BestClient/backgrounds/") + pName);
		return 0;
	};

	Storage()->CreateFolder("BestClient", IStorage::TYPE_SAVE);
	Storage()->CreateFolder("BestClient/backgrounds", IStorage::TYPE_SAVE);

	static std::vector<std::string> s_vMenuMediaFileLabels;
	static std::vector<std::string> s_vMenuMediaFilePaths;
	s_vMenuMediaFileLabels.clear();
	s_vMenuMediaFilePaths.clear();
	SMenuMediaFileListContext MenuMediaContext{&s_vMenuMediaFileLabels, &s_vMenuMediaFilePaths};
	Storage()->ListDirectory(IStorage::TYPE_SAVE, "BestClient/backgrounds", MenuMediaFileListScan, &MenuMediaContext);

	std::vector<int> vSortedIndices(s_vMenuMediaFileLabels.size());
	for(size_t i = 0; i < vSortedIndices.size(); ++i)
		vSortedIndices[i] = (int)i;
	std::sort(vSortedIndices.begin(), vSortedIndices.end(), [&](int Left, int Right) {
		return str_comp_nocase(s_vMenuMediaFileLabels[Left].c_str(), s_vMenuMediaFileLabels[Right].c_str()) < 0;
	});

	static std::vector<std::string> s_vMenuMediaDropDownLabels;
	static std::vector<const char *> s_vMenuMediaDropDownLabelPtrs;
	s_vMenuMediaDropDownLabels.clear();
	s_vMenuMediaDropDownLabelPtrs.clear();
	for(int SortedIndex : vSortedIndices)
		s_vMenuMediaDropDownLabels.push_back(s_vMenuMediaFileLabels[SortedIndex]);
	for(const std::string &LabelString : s_vMenuMediaDropDownLabels)
		s_vMenuMediaDropDownLabelPtrs.push_back(LabelString.c_str());

	int SelectedMediaFile = -1;
	for(size_t i = 0; i < vSortedIndices.size(); ++i)
	{
		const int SortedIndex = vSortedIndices[i];
		if(str_comp(g_Config.m_BcMenuMediaBackgroundPath, s_vMenuMediaFilePaths[SortedIndex].c_str()) == 0)
		{
			SelectedMediaFile = (int)i;
			break;
		}
	}

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	CUIRect MediaPathRow, MediaFileDropDown, MediaReloadButton, MediaFolderButton;
	MainView.HSplitTop(LineSize, &MediaPathRow, &MainView);
	MediaPathRow.VSplitRight(20.0f, &MediaPathRow, &MediaFolderButton);
	MediaPathRow.VSplitRight(MarginSmall, &MediaPathRow, nullptr);
	MediaPathRow.VSplitRight(20.0f, &MediaPathRow, &MediaReloadButton);
	MediaPathRow.VSplitRight(MarginSmall, &MediaPathRow, nullptr);
	MediaFileDropDown = MediaPathRow;

	if(s_vMenuMediaDropDownLabelPtrs.empty())
	{
		static CButtonContainer s_MenuMediaEmptyButton;
		DoButton_Menu(&s_MenuMediaEmptyButton, BcLocalize("No media files in backgrounds folder"), -1, &MediaFileDropDown);
	}
	else
	{
		static CUi::SDropDownState s_MenuMediaFileDropDownState;
		static CScrollRegion s_MenuMediaFileDropDownScrollRegion;
		s_MenuMediaFileDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_MenuMediaFileDropDownScrollRegion;
		const int NewSelectedMediaFile = Ui()->DoDropDown(&MediaFileDropDown, SelectedMediaFile, s_vMenuMediaDropDownLabelPtrs.data(), s_vMenuMediaDropDownLabelPtrs.size(), s_MenuMediaFileDropDownState);
		if(NewSelectedMediaFile != SelectedMediaFile && NewSelectedMediaFile >= 0 && NewSelectedMediaFile < (int)vSortedIndices.size())
		{
			const int SortedIndex = vSortedIndices[NewSelectedMediaFile];
			str_copy(g_Config.m_BcMenuMediaBackgroundPath, s_vMenuMediaFilePaths[SortedIndex].c_str(), sizeof(g_Config.m_BcMenuMediaBackgroundPath));
			ReloadMenuMediaFromConfig();
		}
	}

	static CButtonContainer s_MenuMediaReloadButton;
	if(Ui()->DoButton_FontIcon(&s_MenuMediaReloadButton, FontIcon::ARROW_ROTATE_RIGHT, 0, &MediaReloadButton, BUTTONFLAG_LEFT))
		ReloadMenuMediaFromConfig();

	static CButtonContainer s_MenuMediaFolderButton;
	if(Ui()->DoButton_FontIcon(&s_MenuMediaFolderButton, FontIcon::FOLDER, 0, &MediaFolderButton, BUTTONFLAG_LEFT))
	{
		Storage()->CreateFolder("BestClient", IStorage::TYPE_SAVE);
		Storage()->CreateFolder("BestClient/backgrounds", IStorage::TYPE_SAVE);
		char aBuf[IO_MAX_PATH_LENGTH];
		Storage()->GetCompletePath(IStorage::TYPE_SAVE, "BestClient/backgrounds", aBuf, sizeof(aBuf));
		Client()->ViewFile(aBuf);
	}

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Button, &MainView);
	Ui()->DoScrollbarOption(&g_Config.m_BcGameMediaBackgroundOffset, &g_Config.m_BcGameMediaBackgroundOffset, &Button, BcLocalize("Map offset"), 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
	Ui()->DoToolTip(&g_Config.m_BcGameMediaBackgroundOffset, &Button, BcLocalize("0 keeps the image fixed to the screen. Higher values add camera parallax. Move the camera to see the effect."));

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Button, &MainView);
	const bool MediaStatusInGame = Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK;
	const CMenuMediaBackground &MediaStatusSource = GameClient()->m_BestClient.MenuMediaBackground();
	const char *pMediaStatusText = MediaStatusSource.StatusText();
	char aMediaStatusBuf[256];
	if(MediaStatusInGame && MediaStatusSource.IsLoaded() && g_Config.m_BcGameMediaBackground && g_Config.m_ClOverlayEntities == 0)
	{
		str_format(aMediaStatusBuf, sizeof(aMediaStatusBuf), "%s %s", pMediaStatusText, BcLocalize("Hidden: overlay entities is 0."));
		pMediaStatusText = aMediaStatusBuf;
		TextRender()->TextColor(ColorRGBA(1.0f, 0.85f, 0.45f, 1.0f));
	}
	else if(MediaStatusSource.HasError())
		TextRender()->TextColor(ColorRGBA(1.0f, 0.45f, 0.45f, 1.0f));
	else if(MediaStatusSource.IsLoaded())
		TextRender()->TextColor(ColorRGBA(0.55f, 1.0f, 0.55f, 1.0f));
	Ui()->DoLabel(&Button, pMediaStatusText, 11.0f, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	Column.HSplitTop(MarginBetweenViews, nullptr, &Column);

	const bool CursorTrailExpanded = g_Config.m_BcCursorTrail != 0;
	const bool CursorTrailCustom = CursorTrailExpanded && g_Config.m_BcCursorTrailMode == 1;
	const float CursorTrailTargetHeight = 6.0f * (MarginSmall + LineSize) + (CursorTrailCustom ? MarginSmall + LineSize : 0.0f);
	const float CursorTrailExpandedHeight = BC_MODULE_REVEAL(CursorTrailExpanded, CursorTrailTargetHeight, Client()->RenderFrameTime());
	const float CursorTrailBlockHeight = 2.0f * LineSize + MarginSmall + CursorTrailExpandedHeight;
	CUIRect CursorTrailBlock;
	Column.HSplitTop(CursorTrailBlockHeight, &CursorTrailBlock, &Column);
	CUIRect CursorTrailBlockBg = CursorTrailBlock;
	CursorTrailBlockBg.w += BlockPadding;
	CursorTrailBlockBg.h += BlockPadding;
	CursorTrailBlockBg.x -= BlockPadding * 0.5f;
	CursorTrailBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&CursorTrailBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcCursorTrail, &CursorTrailBlockBg);
	MainView = CursorTrailBlock;
	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect CursorTrailTitleLabel, CursorTrailResetButton;
	Label.VSplitRight(LineSize + 8.0f, &CursorTrailTitleLabel, &CursorTrailResetButton);
	static CButtonContainer s_CursorTrailResetButton;
	if(Ui()->DoButton_FontIcon(&s_CursorTrailResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &CursorTrailResetButton, BUTTONFLAG_LEFT))
	{
		g_Config.m_BcCursorTrailMode = DefaultConfig::BcCursorTrailMode;
		g_Config.m_BcCursorTrailTrailImage[0] = '\0';
		g_Config.m_BcCursorTrailTrailSize = DefaultConfig::BcCursorTrailTrailSize;
		g_Config.m_BcCursorTrailNumberOfFrames = DefaultConfig::BcCursorTrailNumberOfFrames;
		g_Config.m_BcCursorTrailOpacity = DefaultConfig::BcCursorTrailOpacity;
		g_Config.m_BcCursorTrailSamplingFps = DefaultConfig::BcCursorTrailSamplingFps;
		g_Config.m_BcCursorTrailDisableMovement = DefaultConfig::BcCursorTrailDisableMovement;
		GameClient()->m_CursorTrail.Reload();
	}
	CUIRect CursorTrailAuthorBadge;
	static CButtonContainer s_CursorTrailAuthorBadge;
	CursorTrailTitleLabel.VSplitRight(MarginSmall, &CursorTrailTitleLabel, nullptr);
	BcMenuBadges::DrawAuthor(Graphics(), Ui(), TextRender(), &CursorTrailTitleLabel, 4.0f, &CursorTrailAuthorBadge);
	Ui()->DoButtonLogic(&s_CursorTrailAuthorBadge, 0, &CursorTrailAuthorBadge, BUTTONFLAG_NONE);
	Ui()->DoToolTip(&s_CursorTrailAuthorBadge, &CursorTrailAuthorBadge, "sneznyyy");
	Ui()->SetTooltipFadeTime(&s_CursorTrailAuthorBadge, 0.0f);
	Ui()->DoLabel(&CursorTrailTitleLabel, BcLocalize("Cursor Trail"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcCursorTrail, BcLocalize("Enable"), &g_Config.m_BcCursorTrail, &Content, LineSize);

	if(CursorTrailExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = CursorTrailExpandedHeight;
		Ui()->ClipEnable(&Visible);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		static CUi::SDropDownState s_CursorTrailModeState;
		static CScrollRegion s_CursorTrailModeScrollRegion;
		s_CursorTrailModeState.m_SelectionPopupContext.m_pScrollRegion = &s_CursorTrailModeScrollRegion;
		const char *apCursorTrailModes[] = {BcLocalize("Cursor"), BcLocalize("Custom")};
		CUIRect ModeLabel, ModeRow;
		Content.VSplitLeft(110.0f, &ModeLabel, &ModeRow);
		Ui()->DoLabel(&ModeLabel, BcLocalize("Mode"), 12.0f, TEXTALIGN_ML);
		g_Config.m_BcCursorTrailMode = Ui()->DoDropDown(&ModeRow, g_Config.m_BcCursorTrailMode, apCursorTrailModes, std::size(apCursorTrailModes), s_CursorTrailModeState);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcCursorTrailTrailSize, &g_Config.m_BcCursorTrailTrailSize, &Button, BcLocalize("Trail size"), 10, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcCursorTrailNumberOfFrames, &g_Config.m_BcCursorTrailNumberOfFrames, &Button, BcLocalize("Number of frames"), 1, 10);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcCursorTrailOpacity, &g_Config.m_BcCursorTrailOpacity, &Button, BcLocalize("Opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcCursorTrailSamplingFps, &g_Config.m_BcCursorTrailSamplingFps, &Button, BcLocalize("Sampling FPS"), 24, 120);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcCursorTrailDisableMovement, BcLocalize("Disable movement"), &g_Config.m_BcCursorTrailDisableMovement, &Content, LineSize);
		if(CursorTrailCustom)
		{
			MainView.HSplitTop(MarginSmall, nullptr, &MainView);
			struct SCursorTrailFileListContext
			{
				std::vector<std::string> *m_pLabels;
				std::vector<std::string> *m_pPaths;
			};
			auto CursorTrailFileListScan = [](const char *pName, int IsDir, int StorageType, void *pUser) {
				(void)StorageType;
				if(IsDir)
					return 0;
				const std::string Ext = MediaDecoder::ExtractExtensionLower(pName);
				if(Ext != "png" && Ext != "jpg" && Ext != "jpeg" && Ext != "webp" && Ext != "bmp" && Ext != "avif")
					return 0;
				auto *pContext = static_cast<SCursorTrailFileListContext *>(pUser);
				pContext->m_pLabels->emplace_back(pName);
				pContext->m_pPaths->emplace_back(std::string("BestClient/CTrails/") + pName);
				return 0;
			};
			Storage()->CreateFolder("BestClient", IStorage::TYPE_SAVE);
			Storage()->CreateFolder("BestClient/CTrails", IStorage::TYPE_SAVE);
			static std::vector<std::string> s_vCursorTrailFileLabels, s_vCursorTrailFilePaths;
			s_vCursorTrailFileLabels.clear();
			s_vCursorTrailFilePaths.clear();
			SCursorTrailFileListContext CursorTrailFileContext{&s_vCursorTrailFileLabels, &s_vCursorTrailFilePaths};
			Storage()->ListDirectory(IStorage::TYPE_SAVE, "BestClient/CTrails", CursorTrailFileListScan, &CursorTrailFileContext);
			std::vector<int> vSortedCursorTrailIndices(s_vCursorTrailFileLabels.size());
			for(size_t i = 0; i < vSortedCursorTrailIndices.size(); ++i)
				vSortedCursorTrailIndices[i] = (int)i;
			std::sort(vSortedCursorTrailIndices.begin(), vSortedCursorTrailIndices.end(), [&](int Left, int Right) {
				return str_comp_nocase(s_vCursorTrailFileLabels[Left].c_str(), s_vCursorTrailFileLabels[Right].c_str()) < 0;
			});
			static std::vector<std::string> s_vCursorTrailDropDownLabels;
			static std::vector<const char *> s_vCursorTrailDropDownLabelPtrs;
			s_vCursorTrailDropDownLabels.clear();
			s_vCursorTrailDropDownLabelPtrs.clear();
			for(int Index : vSortedCursorTrailIndices)
				s_vCursorTrailDropDownLabels.push_back(s_vCursorTrailFileLabels[Index]);
			for(const std::string &LabelString : s_vCursorTrailDropDownLabels)
				s_vCursorTrailDropDownLabelPtrs.push_back(LabelString.c_str());
			int SelectedCursorTrailFile = -1;
			for(size_t i = 0; i < vSortedCursorTrailIndices.size(); ++i)
				if(str_comp(g_Config.m_BcCursorTrailTrailImage, s_vCursorTrailFilePaths[vSortedCursorTrailIndices[i]].c_str()) == 0)
					SelectedCursorTrailFile = (int)i;
			CUIRect CursorTrailPathRow, CursorTrailFolderButton, CursorTrailReloadButton;
			MainView.HSplitTop(LineSize, &CursorTrailPathRow, &MainView);
			CursorTrailPathRow.VSplitRight(20.0f, &CursorTrailPathRow, &CursorTrailFolderButton);
			CursorTrailPathRow.VSplitRight(MarginSmall, &CursorTrailPathRow, nullptr);
			CursorTrailPathRow.VSplitRight(20.0f, &CursorTrailPathRow, &CursorTrailReloadButton);
			CursorTrailPathRow.VSplitRight(MarginSmall, &CursorTrailPathRow, nullptr);
			if(s_vCursorTrailDropDownLabelPtrs.empty())
			{
				static CButtonContainer s_CursorTrailEmptyButton;
				CUIRect CursorTrailPathLabel, CursorTrailEmptyRow;
				CursorTrailPathRow.VSplitLeft(110.0f, &CursorTrailPathLabel, &CursorTrailEmptyRow);
				Ui()->DoLabel(&CursorTrailPathLabel, BcLocalize("Trail image"), 12.0f, TEXTALIGN_ML);
				DoButton_Menu(&s_CursorTrailEmptyButton, BcLocalize("No images in CTrails folder"), -1, &CursorTrailEmptyRow);
			}
			else
			{
				static CUi::SDropDownState s_CursorTrailFileDropDownState;
				static CScrollRegion s_CursorTrailFileDropDownScrollRegion;
				s_CursorTrailFileDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_CursorTrailFileDropDownScrollRegion;
				CUIRect CursorTrailPathLabel, CursorTrailDropDown;
				CursorTrailPathRow.VSplitLeft(110.0f, &CursorTrailPathLabel, &CursorTrailDropDown);
				Ui()->DoLabel(&CursorTrailPathLabel, BcLocalize("Trail image"), 12.0f, TEXTALIGN_ML);
				const int NewSelectedCursorTrailFile = Ui()->DoDropDown(&CursorTrailDropDown, SelectedCursorTrailFile, s_vCursorTrailDropDownLabelPtrs.data(), s_vCursorTrailDropDownLabelPtrs.size(), s_CursorTrailFileDropDownState);
				if(NewSelectedCursorTrailFile != SelectedCursorTrailFile && NewSelectedCursorTrailFile >= 0 && NewSelectedCursorTrailFile < (int)vSortedCursorTrailIndices.size())
				{
					const int SortedIndex = vSortedCursorTrailIndices[NewSelectedCursorTrailFile];
					str_copy(g_Config.m_BcCursorTrailTrailImage, s_vCursorTrailFilePaths[SortedIndex].c_str(), sizeof(g_Config.m_BcCursorTrailTrailImage));
					GameClient()->m_CursorTrail.Reload();
				}
			}
			static CButtonContainer s_CursorTrailFolderButton, s_CursorTrailReloadButton;
			if(Ui()->DoButton_FontIcon(&s_CursorTrailReloadButton, FontIcon::ARROW_ROTATE_RIGHT, 0, &CursorTrailReloadButton, BUTTONFLAG_LEFT))
				GameClient()->m_CursorTrail.Reload();
			if(Ui()->DoButton_FontIcon(&s_CursorTrailFolderButton, FontIcon::FOLDER, 0, &CursorTrailFolderButton, BUTTONFLAG_LEFT))
			{
				Storage()->CreateFolder("BestClient", IStorage::TYPE_SAVE);
				Storage()->CreateFolder("BestClient/CTrails", IStorage::TYPE_SAVE);
				char aBuf[IO_MAX_PATH_LENGTH];
				Storage()->GetCompletePath(IStorage::TYPE_SAVE, "BestClient/CTrails", aBuf, sizeof(aBuf));
				Client()->ViewFile(aBuf);
			}
		}
		Ui()->ClipDisable();
	}

	const float LeftColumnEndY = Column.y;

	CUIRect RightColumn = RightView;
	RightColumn.HSplitTop(10.0f, nullptr, &RightColumn);

	{
		CUIRect Block, Row;
		const bool Enabled = g_Config.m_BcAnimatedSkin != 0;
		const float ExpandedTargetHeight = MarginSmall + ANIMATED_SKIN_SETTINGS_HEIGHT;
		const float ExpandedHeight = BC_MODULE_REVEAL(Enabled, ExpandedTargetHeight, Client()->RenderFrameTime());
		RightColumn.HSplitTop(2.0f * LineSize + MarginSmall + ExpandedHeight, &Block, &RightColumn);
		CUIRect Background{Block.x - BlockPadding * 0.5f, Block.y - BlockPadding * 0.5f, Block.w + BlockPadding, Block.h + BlockPadding};
		BestClientUiTheme::DrawUiBlock(&Background, IGraphics::CORNER_ALL, 10.0f);
		BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcAnimatedSkin, &Background);

		auto &Media = GameClient()->m_BestClient.AnimatedSkin();
		Block.HSplitTop(LineSize, &Label, &Block);
		CUIRect Reset;
		Label.VSplitRight(LineSize + 8.0f, &Label, &Reset);
		Label.VSplitRight(2.0f, &Label, nullptr);
		static CButtonContainer s_ResetPlacement;
		if(Ui()->DoButton_FontIcon(&s_ResetPlacement, FontIcon::ARROW_ROTATE_LEFT, 0, &Reset, BUTTONFLAG_LEFT))
		{
			CAnimatedSkin::SPlacement Placement;
			Placement.m_Eyes = Media.Placement().m_Eyes;
			Media.SetPlacement(Placement);
		}
		Ui()->DoToolTip(&s_ResetPlacement, &Reset, BcLocalize("Reset placement"));
		BcMenuBadges::DrawNew(Graphics(), Ui(), TextRender(), &Label, MarginSmall);
		Ui()->DoLabel(&Label, BcLocalize("Animated Skin"), HeadlineFontSize, TEXTALIGN_ML);
		Block.HSplitTop(MarginSmall, nullptr, &Block);
		Block.HSplitTop(LineSize, &Row, &Block);
		if(DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcAnimatedSkin, BcLocalize("Enable"), &g_Config.m_BcAnimatedSkin, &Row, LineSize))
			Ui()->ClosePopupMenus();

		static bool s_FilesListed = false;
		if(!g_Config.m_BcAnimatedSkin)
			s_FilesListed = false;
		else if(!s_FilesListed)
		{
			Media.RefreshFiles(false);
			s_FilesListed = true;
		}
		if(ExpandedHeight > 0.5f)
		{
			Ui()->ClipEnable(&Block);
			Block.h = ExpandedTargetHeight;
			Block.HSplitTop(MarginSmall, nullptr, &Block);
			RenderAnimatedSkinSettings(Block);
			Ui()->ClipDisable();
		}
	}
	RightColumn.HSplitTop(MarginBetweenViews, nullptr, &RightColumn);

	{
		static int s_Profile = 0;
		static float s_aRevealPhase[2] = {};
		const bool EnchantmentEnabled = g_Config.m_BcEnchantment != 0;
		static float s_GlobalRevealPhase = 0.0f;
		const int Profile = s_Profile;
		const bool Weapon = Profile == 1;
		int &Enabled = Weapon ? g_Config.m_BcEnchantmentWeapon : g_Config.m_BcEnchantmentSkin;
		const float ChoiceHeight = LineSize + 2.0f;
		const float PickerHeight = 25.0f;
		const float SettingsHeight = 2 * ChoiceHeight + 5 * LineSize + 4 * MarginSmall + PickerHeight;
		const float VisibleHeight = BCUiAnimations::ModuleReveal(s_aRevealPhase[Profile], Enabled, SettingsHeight, Client()->RenderFrameTime());
		const float ProfileHeight = MarginSmall + ChoiceHeight + LineSize + VisibleHeight;
		const float VisibleProfileHeight = BCUiAnimations::ModuleReveal(s_GlobalRevealPhase, EnchantmentEnabled, ProfileHeight, Client()->RenderFrameTime());
		const float Height = 2 * LineSize + MarginSmall + VisibleProfileHeight;
		CUIRect Block;
		RightColumn.HSplitTop(Height, &Block, &RightColumn);
		RightColumn.HSplitTop(MarginBetweenViews, nullptr, &RightColumn);
		CUIRect Background;
		Block.Margin(-BlockPadding * 0.5f, &Background);
		BestClientUiTheme::DrawUiBlock(&Background, IGraphics::CORNER_ALL, 10.0f);
		BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcEnchantment, &Background);
		Block.HSplitTop(LineSize, &Label, &Block);
		CUIRect Reset;
		Label.VSplitRight(LineSize + 8.0f, &Label, &Reset);
		Label.VSplitRight(2.0f, &Label, nullptr);
		BcMenuBadges::DrawNew(Graphics(), Ui(), TextRender(), &Label, MarginSmall);
		Ui()->DoLabel(&Label, BcLocalize("Enchantment"), HeadlineFontSize, TEXTALIGN_ML);

		int &Players = Weapon ? g_Config.m_BcEnchantmentWeaponPlayers : g_Config.m_BcEnchantmentPlayers;
		int &Pattern = Weapon ? g_Config.m_BcEnchantmentWeaponPattern : g_Config.m_BcEnchantmentPattern;
		unsigned &Color = Weapon ? g_Config.m_BcEnchantmentWeaponColor : g_Config.m_BcEnchantmentColor;
		int &Density = Weapon ? g_Config.m_BcEnchantmentWeaponDensity : g_Config.m_BcEnchantmentDensity;
		int &Angle = Weapon ? g_Config.m_BcEnchantmentWeaponAngle : g_Config.m_BcEnchantmentAngle;
		int &Size = Weapon ? g_Config.m_BcEnchantmentWeaponSize : g_Config.m_BcEnchantmentSize;
		int &Speed = Weapon ? g_Config.m_BcEnchantmentWeaponSpeed : g_Config.m_BcEnchantmentSpeed;
		int &Blur = Weapon ? g_Config.m_BcEnchantmentWeaponBlur : g_Config.m_BcEnchantmentBlur;
		static CButtonContainer s_ResetAppearance;
		const bool ResetClicked = Ui()->DoButton_FontIcon(&s_ResetAppearance, FontIcon::ARROW_ROTATE_LEFT, 0, &Reset, BUTTONFLAG_LEFT);
		Ui()->DoToolTip(&s_ResetAppearance, &Reset, BcLocalize("Reset to defaults"));

		Block.HSplitTop(MarginSmall, nullptr, &Block);
		if(DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcEnchantment, BcLocalize("Enable enchantment"), &g_Config.m_BcEnchantment, &Block, LineSize))
			Ui()->ClosePopupMenus();
		if(VisibleProfileHeight > 0.5f)
		{
			Ui()->ClipEnable(&Block);
			Block.h = ProfileHeight;
			const auto DrawChoices = [&](CUIRect Row, CButtonContainer *pButtons, const char *const *ppNames, int Count, int &Selected) {
				const float Spacing = 2.0f;
				const float Width = (Row.w - (Count - 1) * Spacing) / Count;
				for(int i = 0; i < Count; ++i)
				{
					CUIRect Choice = Row;
					Choice.x += i * (Width + Spacing);
					Choice.w = Width;
					Choice.HMargin(1.0f, &Choice);
					const int Corners = i == 0 ? IGraphics::CORNER_L : i == Count - 1 ? IGraphics::CORNER_R :
													    IGraphics::CORNER_NONE;
					if(DoButton_Menu(&pButtons[i], ppNames[i], Selected == i, &Choice, BUTTONFLAG_LEFT, nullptr, Corners, 5.0f, 0.0f))
						Selected = i;
				}
			};

			static CButtonContainer s_aProfiles[2];
			const char *apProfiles[] = {BcLocalize("Skins"), BcLocalize("Weapons")};
			Block.HSplitTop(MarginSmall, nullptr, &Block);
			CUIRect ProfileRow;
			Block.HSplitTop(ChoiceHeight, &ProfileRow, &Block);
			DrawChoices(ProfileRow, s_aProfiles, apProfiles, std::size(apProfiles), s_Profile);
			if(DoButton_CheckBoxAutoVMarginAndSet(&Enabled, Weapon ? BcLocalize("Enchant weapon") : BcLocalize("Enchant skin"), &Enabled, &Block, LineSize))
				Ui()->ClosePopupMenus();

			if(VisibleHeight > 0.5f)
			{
				Ui()->ClipEnable(&Block);
				Block.h = SettingsHeight;
				Block.HSplitTop(MarginSmall, nullptr, &Block);
				const auto DrawChoiceRow = [&](CButtonContainer *pButtons, const char *const *ppNames, int Count, int &Selected) {
					CUIRect Row;
					Block.HSplitTop(ChoiceHeight, &Row, &Block);
					DrawChoices(Row, pButtons, ppNames, Count, Selected);
				};

				static CButtonContainer s_aaTargets[2][3];
				const char *apTargets[] = {Localize("Me", "Enchantment"), Localize("Others", "Enchantment"), Localize("All", "Enchantment")};
				Block.HSplitTop(MarginSmall, nullptr, &Block);
				DrawChoiceRow(s_aaTargets[Profile], apTargets, std::size(apTargets), Players);
				static CButtonContainer s_aaPatterns[2][4];
				const char *apPatterns[] = {BcLocalize("Classic"), BcLocalize("Stripes"), BcLocalize("Waves"), BcLocalize("Sparks")};
				Block.HSplitTop(MarginSmall, nullptr, &Block);
				DrawChoiceRow(s_aaPatterns[Profile], apPatterns, std::size(apPatterns), Pattern);

				static CButtonContainer s_aGlintColor[2];
				Block.HSplitTop(MarginSmall, nullptr, &Block);
				DoLine_ColorPicker(&s_aGlintColor[Profile], 25.0f, 13.0f, 0.0f, &Block, BcLocalize("Glint color"), &Color, color_cast<ColorRGBA>(ColorHSLA(DefaultConfig::BcEnchantmentColor, true)), false, nullptr, true);
				Block.HSplitTop(LineSize, &Button, &Block);
				Ui()->DoScrollbarOption(&Density, &Density, &Button, BcLocalize("Pattern density"), 1, 4);
				Block.HSplitTop(LineSize, &Button, &Block);
				Ui()->DoScrollbarOption(&Angle, &Angle, &Button, BcLocalize("Pattern angle"), 0, 180, &CUi::ms_LinearScrollbarScale, 0, "°");
				Block.HSplitTop(LineSize, &Button, &Block);
				Ui()->DoScrollbarOption(&Size, &Size, &Button, BcLocalize("Pattern size"), 50, 180, &CUi::ms_LinearScrollbarScale, 0, "%");
				Block.HSplitTop(LineSize, &Button, &Block);
				Ui()->DoScrollbarOption(&Speed, &Speed, &Button, BcLocalize("Glint speed"), 0, 200, &CUi::ms_LinearScrollbarScale, 0, "%");
				Block.HSplitTop(LineSize, &Button, &Block);
				Ui()->DoScrollbarOption(&Blur, &Blur, &Button, BcLocalize("Glint blur"), 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
				Ui()->ClipDisable();
			}
			Ui()->ClipDisable();
		}
		if(ResetClicked)
		{
			constexpr int aEnabledDefaults[] = {DefaultConfig::BcEnchantmentSkin, DefaultConfig::BcEnchantmentWeapon};
			Enabled = aEnabledDefaults[Weapon];
			Players = DefaultConfig::BcEnchantmentPlayers;
			Color = DefaultConfig::BcEnchantmentColor;
			Pattern = DefaultConfig::BcEnchantmentPattern;
			Density = DefaultConfig::BcEnchantmentDensity;
			Angle = DefaultConfig::BcEnchantmentAngle;
			Size = DefaultConfig::BcEnchantmentSize;
			Speed = DefaultConfig::BcEnchantmentSpeed;
			Blur = DefaultConfig::BcEnchantmentBlur;
			Ui()->ClosePopupMenus();
		}
	}

	const bool NewUiExpanded = g_Config.m_BcMenuUiStyle != 0;
	const bool TabOptionExpanded = NewUiExpanded && g_Config.m_BcMenuUiNewTabOption != 0;
	const float ColorPickerLineSize = 25.0f;
	const float ColorPickerSpacing = 5.0f;
	const float NewUiHeaderHeight = LineSize + MarginSmall + LineSize;
	const float NewUiExpandedTargetHeight = 5.0f * (MarginSmall + LineSize) + (TabOptionExpanded ? (MarginSmall + LineSize) : 0.0f);
	const float NewUiExpandedHeight = BC_MODULE_REVEAL(NewUiExpanded, NewUiExpandedTargetHeight, Client()->RenderFrameTime());
	const float NewUiBlockHeight = NewUiHeaderHeight + NewUiExpandedHeight;
	CUIRect NewUiBlock;
	RightColumn.HSplitTop(NewUiBlockHeight, &NewUiBlock, &RightColumn);

	CUIRect NewUiBlockBg = NewUiBlock;
	NewUiBlockBg.w += BlockPadding;
	NewUiBlockBg.h += BlockPadding;
	NewUiBlockBg.x -= BlockPadding * 0.5f;
	NewUiBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&NewUiBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcMenuUiStyle, &NewUiBlockBg);

	MainView = NewUiBlock;
	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect NewUiTitleLabel, NewUiResetButton;
	Label.VSplitRight(LineSize + 8.0f, &NewUiTitleLabel, &NewUiResetButton);
	static CButtonContainer s_NewUiResetButton;
	const bool NewUiResetClicked = Ui()->DoButton_FontIcon(&s_NewUiResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &NewUiResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_NewUiResetButton, &NewUiResetButton, BcLocalize("Reset to defaults"));
	if(NewUiResetClicked)
	{
		g_Config.m_BcMenuUiStyle = 0;
		g_Config.m_BcMenuUiNewCheckbox = 1;
		g_Config.m_BcMenuUiNewScrollbar = 1;
		g_Config.m_BcMenuUiNewTabOption = 1;
		g_Config.m_BcMenuUiTabSide = 1;
		g_Config.m_BcMenuUiNewColorPicker = 1;
		g_Config.m_BcMenuUiBetterFont = 0;
		BestClientRefreshMenuFont(GameClient());
	}
	NewUiTitleLabel.VSplitRight(MarginSmall, &NewUiTitleLabel, nullptr);
	Ui()->DoLabel(&NewUiTitleLabel, BcLocalize("Better UI"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	const int BetterUiOld = g_Config.m_BcMenuUiStyle;
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMenuUiStyle, BcLocalize("Enable better UI"), &g_Config.m_BcMenuUiStyle, &Content, LineSize);
	if(BetterUiOld != g_Config.m_BcMenuUiStyle)
	{
		g_Config.m_BcMenuUiBetterFont = g_Config.m_BcMenuUiStyle != 0 ? 1 : 0;
		BestClientRefreshMenuFont(GameClient());
	}

	if(NewUiExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = NewUiExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMenuUiNewCheckbox, BcLocalize("Better checkbox"), &g_Config.m_BcMenuUiNewCheckbox, &Content, LineSize);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMenuUiNewScrollbar, BcLocalize("Better scrollbar"), &g_Config.m_BcMenuUiNewScrollbar, &Content, LineSize);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMenuUiNewTabOption, BcLocalize("Better tab option"), &g_Config.m_BcMenuUiNewTabOption, &Content, LineSize);

		if(TabOptionExpanded)
		{
			MainView.HSplitTop(MarginSmall, nullptr, &MainView);
			MainView.HSplitTop(LineSize, &Button, &MainView);
			static CButtonContainer s_TabSideLeft;
			static CButtonContainer s_TabSideRight;
			CUIRect LeftSideButton, RightSideButton;
			Button.VSplitMid(&LeftSideButton, &RightSideButton, 2.0f);
			LeftSideButton.HMargin(2.0f, &LeftSideButton);
			RightSideButton.HMargin(2.0f, &RightSideButton);
			if(DoButton_Menu(&s_TabSideLeft, BcLocalize("Left"), g_Config.m_BcMenuUiTabSide == 0, &LeftSideButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
				g_Config.m_BcMenuUiTabSide = 0;
			if(DoButton_Menu(&s_TabSideRight, BcLocalize("Right"), g_Config.m_BcMenuUiTabSide == 1, &RightSideButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
				g_Config.m_BcMenuUiTabSide = 1;
		}

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMenuUiNewColorPicker, BcLocalize("Better color picker"), &g_Config.m_BcMenuUiNewColorPicker, &Content, LineSize);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		const int BetterFontOld = g_Config.m_BcMenuUiBetterFont;
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMenuUiBetterFont, BcLocalize("Better font"), &g_Config.m_BcMenuUiBetterFont, &Content, LineSize);
		if(BetterFontOld != g_Config.m_BcMenuUiBetterFont)
			BestClientRefreshMenuFont(GameClient());

		Ui()->ClipDisable();
	}

	RightColumn.HSplitTop(MarginBetweenViews, nullptr, &RightColumn);

	const bool UiThemesExpanded = g_Config.m_BcUiThemes != 0;
	const float UiThemesHeaderHeight = LineSize + 2.0f * (MarginSmall + LineSize);
	const float UiThemesBackgroundHeight = MarginSmall + LineSize + (g_Config.m_BcCustomUiBackground ? (ColorPickerSpacing + ColorPickerLineSize) : 0.0f);
	const float UiThemesExportImportHeight = MarginSmall + LineSize;
	float UiThemesCustomHeight = 0.0f;
	if(UiThemesExpanded)
	{
		g_Config.m_BcUiThemeElement = std::clamp(g_Config.m_BcUiThemeElement, 0, BestClientUiTheme::UI_THEME_ELEM_NUM - 1);
		const int Elem = g_Config.m_BcUiThemeElement;
		const int aEnabled[] = {
			g_Config.m_BcCustomUiText, g_Config.m_BcCustomUiCheckbox, g_Config.m_BcCustomUiScrollbar, g_Config.m_BcCustomUiButton,
			g_Config.m_BcCustomUiDropdown, g_Config.m_BcCustomUiEditBox, g_Config.m_BcCustomUiBlock, g_Config.m_BcCustomUiMainPanel,
			g_Config.m_BcCustomUiNavTab, g_Config.m_BcCustomUiBadge, g_Config.m_BcCustomUiBind};
		const int aGradient[] = {
			g_Config.m_BcCustomUiTextGradient, g_Config.m_BcCustomUiCheckboxGradient, g_Config.m_BcCustomUiScrollbarGradient, g_Config.m_BcCustomUiButtonGradient,
			g_Config.m_BcCustomUiDropdownGradient, g_Config.m_BcCustomUiEditBoxGradient, g_Config.m_BcCustomUiBlockGradient, g_Config.m_BcCustomUiMainPanelGradient,
			g_Config.m_BcCustomUiNavTabGradient, g_Config.m_BcCustomUiBadgeGradient, g_Config.m_BcCustomUiBindGradient};
		const int aUseAccent[] = {
			g_Config.m_BcCustomUiTextUseAccent, g_Config.m_BcCustomUiCheckboxUseAccent, g_Config.m_BcCustomUiScrollbarUseAccent, g_Config.m_BcCustomUiButtonUseAccent,
			g_Config.m_BcCustomUiDropdownUseAccent, g_Config.m_BcCustomUiEditBoxUseAccent, g_Config.m_BcCustomUiBlockUseAccent, g_Config.m_BcCustomUiMainPanelUseAccent,
			g_Config.m_BcCustomUiNavTabUseAccent, g_Config.m_BcCustomUiBadgeUseAccent, g_Config.m_BcCustomUiBindUseAccent};
		UiThemesCustomHeight = MarginSmall + LineSize;
		UiThemesCustomHeight += MarginSmall + (aEnabled[Elem] ? ColorPickerLineSize : LineSize);
		if(aEnabled[Elem])
		{
			UiThemesCustomHeight += MarginSmall + (aGradient[Elem] ? ColorPickerLineSize : LineSize);
			if(aGradient[Elem])
				UiThemesCustomHeight += MarginSmall + LineSize;
			UiThemesCustomHeight += MarginSmall + (aUseAccent[Elem] ? ColorPickerLineSize : LineSize);
			if(Elem == BestClientUiTheme::UI_THEME_ELEM_BLOCK || Elem == BestClientUiTheme::UI_THEME_ELEM_PANEL || Elem == BestClientUiTheme::UI_THEME_ELEM_NAV)
				UiThemesCustomHeight += MarginSmall + LineSize;
		}
	}
	const float UiThemesExpandedTargetHeight = UiThemesCustomHeight + UiThemesBackgroundHeight + UiThemesExportImportHeight;
	const float UiThemesExpandedHeight = BC_MODULE_REVEAL(UiThemesExpanded, UiThemesExpandedTargetHeight, Client()->RenderFrameTime());
	const float UiThemesBlockHeight = UiThemesHeaderHeight + UiThemesExpandedHeight;
	CUIRect UiThemesBlock;
	RightColumn.HSplitTop(UiThemesBlockHeight, &UiThemesBlock, &RightColumn);

	CUIRect UiThemesBlockBg = UiThemesBlock;
	UiThemesBlockBg.w += BlockPadding;
	UiThemesBlockBg.h += BlockPadding;
	UiThemesBlockBg.x -= BlockPadding * 0.5f;
	UiThemesBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&UiThemesBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcUiThemes, &UiThemesBlockBg);

	MainView = UiThemesBlock;
	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect UiThemesTitleLabel, UiThemesResetButton;
	Label.VSplitRight(LineSize + 8.0f, &UiThemesTitleLabel, &UiThemesResetButton);
	static CButtonContainer s_UiThemesResetButton;
	const bool UiThemesResetClicked = Ui()->DoButton_FontIcon(&s_UiThemesResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &UiThemesResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_UiThemesResetButton, &UiThemesResetButton, BcLocalize("Reset to defaults"));
	if(UiThemesResetClicked)
	{
		g_Config.m_BcUiThemeElement = DefaultConfig::BcUiThemeElement;
		BcUiThemeApplyDefaults();
		g_Config.m_UiColor = DefaultConfig::UiColor;
	}
	UiThemesTitleLabel.VSplitRight(MarginSmall, &UiThemesTitleLabel, nullptr);
	Ui()->DoLabel(&UiThemesTitleLabel, BcLocalize("UI Themes"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcUiThemes, BcLocalize("Enable"), &g_Config.m_BcUiThemes, &Content, LineSize);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Content, &MainView);
	BcMenuBadges::DrawNew(Graphics(), Ui(), TextRender(), &Content, MarginSmall);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcSeasonalDecorations, BcLocalize("Seasonal decorations"), &g_Config.m_BcSeasonalDecorations, &Content, LineSize);

	if(UiThemesExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = UiThemesExpandedHeight;
		Ui()->ClipEnable(&Visible);

		int *apEnable[] = {
			&g_Config.m_BcCustomUiText, &g_Config.m_BcCustomUiCheckbox, &g_Config.m_BcCustomUiScrollbar, &g_Config.m_BcCustomUiButton,
			&g_Config.m_BcCustomUiDropdown, &g_Config.m_BcCustomUiEditBox, &g_Config.m_BcCustomUiBlock, &g_Config.m_BcCustomUiMainPanel,
			&g_Config.m_BcCustomUiNavTab, &g_Config.m_BcCustomUiBadge, &g_Config.m_BcCustomUiBind};
		unsigned *apColor[] = {
			&g_Config.m_BcCustomUiTextColor, &g_Config.m_BcCustomUiCheckboxColor, &g_Config.m_BcCustomUiScrollbarColor, &g_Config.m_BcCustomUiButtonColor,
			&g_Config.m_BcCustomUiDropdownColor, &g_Config.m_BcCustomUiEditBoxColor, &g_Config.m_BcCustomUiBlockColor, &g_Config.m_BcCustomUiMainPanelColor,
			&g_Config.m_BcCustomUiNavTabColor, &g_Config.m_BcCustomUiBadgeColor, &g_Config.m_BcCustomUiBindColor};
		int *apGradient[] = {
			&g_Config.m_BcCustomUiTextGradient, &g_Config.m_BcCustomUiCheckboxGradient, &g_Config.m_BcCustomUiScrollbarGradient, &g_Config.m_BcCustomUiButtonGradient,
			&g_Config.m_BcCustomUiDropdownGradient, &g_Config.m_BcCustomUiEditBoxGradient, &g_Config.m_BcCustomUiBlockGradient, &g_Config.m_BcCustomUiMainPanelGradient,
			&g_Config.m_BcCustomUiNavTabGradient, &g_Config.m_BcCustomUiBadgeGradient, &g_Config.m_BcCustomUiBindGradient};
		unsigned *apGradientColor[] = {
			&g_Config.m_BcCustomUiTextGradientColor, &g_Config.m_BcCustomUiCheckboxGradientColor, &g_Config.m_BcCustomUiScrollbarGradientColor, &g_Config.m_BcCustomUiButtonGradientColor,
			&g_Config.m_BcCustomUiDropdownGradientColor, &g_Config.m_BcCustomUiEditBoxGradientColor, &g_Config.m_BcCustomUiBlockGradientColor, &g_Config.m_BcCustomUiMainPanelGradientColor,
			&g_Config.m_BcCustomUiNavTabGradientColor, &g_Config.m_BcCustomUiBadgeGradientColor, &g_Config.m_BcCustomUiBindGradientColor};
		int *apAnimate[] = {
			&g_Config.m_BcCustomUiTextAnimateSpeed, &g_Config.m_BcCustomUiCheckboxAnimateSpeed, &g_Config.m_BcCustomUiScrollbarAnimateSpeed, &g_Config.m_BcCustomUiButtonAnimateSpeed,
			&g_Config.m_BcCustomUiDropdownAnimateSpeed, &g_Config.m_BcCustomUiEditBoxAnimateSpeed, &g_Config.m_BcCustomUiBlockAnimateSpeed, &g_Config.m_BcCustomUiMainPanelAnimateSpeed,
			&g_Config.m_BcCustomUiNavTabAnimateSpeed, &g_Config.m_BcCustomUiBadgeAnimateSpeed, &g_Config.m_BcCustomUiBindAnimateSpeed};
		int *apUseAccent[] = {
			&g_Config.m_BcCustomUiTextUseAccent, &g_Config.m_BcCustomUiCheckboxUseAccent, &g_Config.m_BcCustomUiScrollbarUseAccent, &g_Config.m_BcCustomUiButtonUseAccent,
			&g_Config.m_BcCustomUiDropdownUseAccent, &g_Config.m_BcCustomUiEditBoxUseAccent, &g_Config.m_BcCustomUiBlockUseAccent, &g_Config.m_BcCustomUiMainPanelUseAccent,
			&g_Config.m_BcCustomUiNavTabUseAccent, &g_Config.m_BcCustomUiBadgeUseAccent, &g_Config.m_BcCustomUiBindUseAccent};
		unsigned *apAccentColor[] = {
			&g_Config.m_BcCustomUiTextAccentColor, &g_Config.m_BcCustomUiCheckboxAccentColor, &g_Config.m_BcCustomUiScrollbarAccentColor, &g_Config.m_BcCustomUiButtonAccentColor,
			&g_Config.m_BcCustomUiDropdownAccentColor, &g_Config.m_BcCustomUiEditBoxAccentColor, &g_Config.m_BcCustomUiBlockAccentColor, &g_Config.m_BcCustomUiMainPanelAccentColor,
			&g_Config.m_BcCustomUiNavTabAccentColor, &g_Config.m_BcCustomUiBadgeAccentColor, &g_Config.m_BcCustomUiBindAccentColor};
		const ColorRGBA aDefaults[] = {
			ColorRGBA(1, 1, 1, 1), ColorRGBA(1, 1, 1, 1), ColorRGBA(1, 1, 1, 1), ColorRGBA(1, 1, 1, 1),
			ColorRGBA(1, 1, 1, 1), ColorRGBA(1, 1, 1, 1), ColorRGBA(0, 0, 0, 1), ColorRGBA(0, 0, 0, 1),
			ColorRGBA(0, 0, 0, 1), ColorRGBA(1, 1, 1, 1), ColorRGBA(1, 1, 1, 1)};

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		const char *apUiThemeElements[] = {
			BcLocalize("Text"), BcLocalize("Checkbox"), BcLocalize("Scrollbar"), BcLocalize("Button"), BcLocalize("Droplist"),
			BcLocalize("Input field"), BcLocalize("Function block"), BcLocalize("UI background"), BcLocalize("Settings tabs"),
			BcLocalize("Badge"), BcLocalize("Binds")};
		static CUi::SDropDownState s_UiThemeElementDropDownState;
		static CScrollRegion s_UiThemeElementDropDownScrollRegion;
		s_UiThemeElementDropDownState.m_SelectionPopupContext.m_pScrollRegion = &s_UiThemeElementDropDownScrollRegion;
		g_Config.m_BcUiThemeElement = Ui()->DoDropDown(&Content, g_Config.m_BcUiThemeElement, apUiThemeElements, (int)std::size(apUiThemeElements), s_UiThemeElementDropDownState);
		g_Config.m_BcUiThemeElement = std::clamp(g_Config.m_BcUiThemeElement, 0, BestClientUiTheme::UI_THEME_ELEM_NUM - 1);
		const int Elem = g_Config.m_BcUiThemeElement;

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		{
			const float EnableRowH = *apEnable[Elem] ? ColorPickerLineSize : LineSize;
			MainView.HSplitTop(EnableRowH, &Content, &MainView);
			CUIRect CheckArea, ColorPicker;
			Content.VSplitRight(*apEnable[Elem] ? ColorPickerLineSize : 0.0f, &CheckArea, &ColorPicker);
			CUIRect CheckLine = CheckArea;
			CheckLine.HMargin((CheckArea.h - LineSize) * 0.5f, &CheckLine);
			DoButton_CheckBoxAutoVMarginAndSet(apEnable[Elem], BcLocalize("Enable"), apEnable[Elem], &CheckLine, LineSize);
			if(*apEnable[Elem])
			{
				DoButton_ColorPicker(&ColorPicker, apColor[Elem], true, aDefaults[Elem], true);
				BestClientSettingsSearch::DrawItemHighlight(apColor[Elem], &ColorPicker);
			}
		}

		if(*apEnable[Elem])
		{
			MainView.HSplitTop(MarginSmall, nullptr, &MainView);
			{
				const float GradientRowH = *apGradient[Elem] ? ColorPickerLineSize : LineSize;
				MainView.HSplitTop(GradientRowH, &Content, &MainView);
				CUIRect CheckArea, GradientPicker;
				Content.VSplitRight(*apGradient[Elem] ? ColorPickerLineSize : 0.0f, &CheckArea, &GradientPicker);
				CUIRect CheckLine = CheckArea;
				CheckLine.HMargin((CheckArea.h - LineSize) * 0.5f, &CheckLine);
				const int PrevGradient = *apGradient[Elem];
				DoButton_CheckBoxAutoVMarginAndSet(apGradient[Elem], BcLocalize("Gradient"), apGradient[Elem], &CheckLine, LineSize);
				if(PrevGradient == 0 && *apGradient[Elem] != 0)
					*apGradientColor[Elem] = BestClientUiTheme::DarkenConfigColor(*apColor[Elem]);
				if(*apGradient[Elem])
				{
					DoButton_ColorPicker(&GradientPicker, apGradientColor[Elem], true, aDefaults[Elem], true);
					BestClientSettingsSearch::DrawItemHighlight(apGradientColor[Elem], &GradientPicker);
				}
			}

			if(*apGradient[Elem])
			{
				MainView.HSplitTop(MarginSmall, nullptr, &MainView);
				MainView.HSplitTop(LineSize, &Button, &MainView);
				Ui()->DoScrollbarOption(apAnimate[Elem], apAnimate[Elem], &Button, BcLocalize("Animate speed"), 0, 100, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE, "%");
			}

			MainView.HSplitTop(MarginSmall, nullptr, &MainView);
			{
				const float AccentRowH = *apUseAccent[Elem] ? ColorPickerLineSize : LineSize;
				MainView.HSplitTop(AccentRowH, &Content, &MainView);
				CUIRect CheckArea, AccentPicker;
				Content.VSplitRight(*apUseAccent[Elem] ? ColorPickerLineSize : 0.0f, &CheckArea, &AccentPicker);
				CUIRect CheckLine = CheckArea;
				CheckLine.HMargin((CheckArea.h - LineSize) * 0.5f, &CheckLine);
				DoButton_CheckBoxAutoVMarginAndSet(apUseAccent[Elem], BcLocalize("Accent"), apUseAccent[Elem], &CheckLine, LineSize);
				if(*apUseAccent[Elem])
				{
					DoButton_ColorPicker(&AccentPicker, apAccentColor[Elem], true, aDefaults[Elem], true);
					BestClientSettingsSearch::DrawItemHighlight(apAccentColor[Elem], &AccentPicker);
				}
			}

			if(Elem == BestClientUiTheme::UI_THEME_ELEM_BLOCK)
			{
				MainView.HSplitTop(MarginSmall, nullptr, &MainView);
				MainView.HSplitTop(LineSize, &Button, &MainView);
				Ui()->DoScrollbarOption(&g_Config.m_BcCustomUiBlockOpacity, &g_Config.m_BcCustomUiBlockOpacity, &Button, BcLocalize("Opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE, "%");
			}
			else if(Elem == BestClientUiTheme::UI_THEME_ELEM_PANEL)
			{
				MainView.HSplitTop(MarginSmall, nullptr, &MainView);
				MainView.HSplitTop(LineSize, &Button, &MainView);
				Ui()->DoScrollbarOption(&g_Config.m_BcCustomUiMainPanelOpacity, &g_Config.m_BcCustomUiMainPanelOpacity, &Button, BcLocalize("Opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE, "%");
			}
			else if(Elem == BestClientUiTheme::UI_THEME_ELEM_NAV)
			{
				MainView.HSplitTop(MarginSmall, nullptr, &MainView);
				MainView.HSplitTop(LineSize, &Button, &MainView);
				Ui()->DoScrollbarOption(&g_Config.m_BcCustomUiNavTabOpacity, &g_Config.m_BcCustomUiNavTabOpacity, &Button, BcLocalize("Opacity"), 0, 100, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE, "%");
			}
		}

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		static char s_aSavedMenuMap[sizeof(g_Config.m_ClMenuMap)] = "";
		static bool s_HasSavedMenuMap = false;
		const int PrevBackground = g_Config.m_BcCustomUiBackground;
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcCustomUiBackground, BcLocalize("Enable colorable background"), &g_Config.m_BcCustomUiBackground, &Content, LineSize);
		if(PrevBackground == 0 && g_Config.m_BcCustomUiBackground != 0)
		{
			str_copy(s_aSavedMenuMap, g_Config.m_ClMenuMap);
			s_HasSavedMenuMap = true;
			str_copy(g_Config.m_ClMenuMap, "");
			GameClient()->m_MenuBackground.LoadMenuBackground(false, false);
		}
		if(PrevBackground != 0 && g_Config.m_BcCustomUiBackground == 0)
		{
			if(s_HasSavedMenuMap)
			{
				str_copy(g_Config.m_ClMenuMap, s_aSavedMenuMap);
				s_HasSavedMenuMap = false;
			}
			GameClient()->m_MenuBackground.LoadMenuBackground();
		}
		if(g_Config.m_BcCustomUiBackground)
		{
			MainView.HSplitTop(ColorPickerSpacing, nullptr, &MainView);
			static CButtonContainer s_BackgroundColorResetId;
			DoLine_ColorPicker(&s_BackgroundColorResetId, ColorPickerLineSize, 13.0f, 0.0f, &MainView, BcLocalize("Background color"), &g_Config.m_UiColor, color_cast<ColorRGBA>(ColorHSLA(0xE4A046AFU, true)), false, nullptr, true);
		}

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		CUIRect ExportButton, ImportButton;
		Button.VSplitMid(&ExportButton, &ImportButton, MarginSmall);
		static CButtonContainer s_UiThemeExportButton;
		static CButtonContainer s_UiThemeImportButton;
		static int64_t s_UiThemeExportFeedbackTime = 0;
		static int64_t s_UiThemeImportFeedbackTime = 0;
		const int64_t Now = time_get();
		const int64_t FeedbackDuration = time_freq();
		const char *pExportLabel = (s_UiThemeExportFeedbackTime != 0 && Now - s_UiThemeExportFeedbackTime < FeedbackDuration) ? BcLocalize("Exported!") : BcLocalize("Export");
		const char *pImportLabel = (s_UiThemeImportFeedbackTime != 0 && Now - s_UiThemeImportFeedbackTime < FeedbackDuration) ? BcLocalize("Imported!") : BcLocalize("Import");
		if(DoButton_Menu(&s_UiThemeExportButton, pExportLabel, 0, &ExportButton, BUTTONFLAG_LEFT))
		{
			char aBuf[8192];
			BestClientUiTheme::AppendExport(aBuf, sizeof(aBuf), false);
			Input()->SetClipboardText(aBuf);
			s_UiThemeExportFeedbackTime = Now;
		}
		Ui()->DoToolTip(&s_UiThemeExportButton, &ExportButton, BcLocalize("Copy theme to clipboard"));
		if(DoButton_Menu(&s_UiThemeImportButton, pImportLabel, 0, &ImportButton, BUTTONFLAG_LEFT))
		{
			const std::string Clipboard = Input()->GetClipboardText();
			if(BcUiThemeImportFromText(Clipboard.c_str()))
			{
				if(g_Config.m_BcCustomUiBackground)
				{
					str_copy(g_Config.m_ClMenuMap, "");
					GameClient()->m_MenuBackground.LoadMenuBackground(false, false);
				}
				s_UiThemeImportFeedbackTime = Now;
			}
		}
		Ui()->DoToolTip(&s_UiThemeImportButton, &ImportButton, BcLocalize("Paste theme from clipboard"));

		Ui()->ClipDisable();
	}

	RightColumn.HSplitTop(MarginBetweenViews, nullptr, &RightColumn);

	RenderSettingsBestClientFx(RightColumn, true);

	const bool MotionBlurExpanded = g_Config.m_BcMotionBlur != 0;
	const float MotionBlurExpandedTargetHeight = MarginSmall + LineSize;
	const float MotionBlurExpandedHeight = BC_MODULE_REVEAL(MotionBlurExpanded, MotionBlurExpandedTargetHeight, Client()->RenderFrameTime());
	const float MotionBlurBlockHeight = LineSize + MarginSmall + LineSize + MotionBlurExpandedHeight;

	CUIRect MotionBlurBlock;
	RightColumn.HSplitTop(MotionBlurBlockHeight, &MotionBlurBlock, &RightColumn);

	CUIRect MotionBlurBlockBg = MotionBlurBlock;
	MotionBlurBlockBg.w += BlockPadding;
	MotionBlurBlockBg.h += BlockPadding;
	MotionBlurBlockBg.x -= BlockPadding * 0.5f;
	MotionBlurBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&MotionBlurBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcMotionBlur, &MotionBlurBlockBg);

	MainView = MotionBlurBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect MotionBlurTitleLabel, MotionBlurResetButton;
	Label.VSplitRight(LineSize + 8.0f, &MotionBlurTitleLabel, &MotionBlurResetButton);
	static CButtonContainer s_MotionBlurResetButton;
	const bool MotionBlurResetClicked = Ui()->DoButton_FontIcon(&s_MotionBlurResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &MotionBlurResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_MotionBlurResetButton, &MotionBlurResetButton, BcLocalize("Reset to defaults"));
	if(MotionBlurResetClicked)
		g_Config.m_BcMotionBlurStrength = DefaultConfig::BcMotionBlurStrength;
	MotionBlurTitleLabel.VSplitRight(MarginSmall, &MotionBlurTitleLabel, nullptr);
	BcMenuBadges::DrawBeta(Graphics(), Ui(), TextRender(), &MotionBlurTitleLabel, MarginSmall);
	Ui()->DoLabel(&MotionBlurTitleLabel, BcLocalize("Motion Blur"), HeadlineFontSize, TEXTALIGN_ML);

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMotionBlur, BcLocalize("Enable motion blur"), &g_Config.m_BcMotionBlur, &Content, LineSize);

	if(MotionBlurExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = MotionBlurExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		DoSliderWithScaledValue(&g_Config.m_BcMotionBlurStrength, &g_Config.m_BcMotionBlurStrength, &Button, BcLocalize("Blend strength"), 0, 95, 1, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, "%");

		Ui()->ClipDisable();
	}

	RightColumn.HSplitTop(MarginBetweenViews, nullptr, &RightColumn);

	const bool AnimationsExpanded = g_Config.m_BcAnimations != 0;
	const float AnimationsExpandedTargetHeight = 10.0f * (MarginSmall + LineSize);
	const float AnimationsExpandedHeight = BC_MODULE_REVEAL(AnimationsExpanded, AnimationsExpandedTargetHeight, Client()->RenderFrameTime());
	const float AnimationsBlockHeight = LineSize + MarginSmall + LineSize + AnimationsExpandedHeight;

	CUIRect AnimationsBlock;
	RightColumn.HSplitTop(AnimationsBlockHeight, &AnimationsBlock, &RightColumn);

	CUIRect AnimationsBlockBg = AnimationsBlock;
	AnimationsBlockBg.w += BlockPadding;
	AnimationsBlockBg.h += BlockPadding;
	AnimationsBlockBg.x -= BlockPadding * 0.5f;
	AnimationsBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&AnimationsBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcAnimations, &AnimationsBlockBg);

	MainView = AnimationsBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	CUIRect AnimationsTitleLabel, AnimationsResetButton;
	Label.VSplitRight(LineSize + 8.0f, &AnimationsTitleLabel, &AnimationsResetButton);
	static CButtonContainer s_AnimationsResetButton;
	const bool AnimationsResetClicked = Ui()->DoButton_FontIcon(&s_AnimationsResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &AnimationsResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_AnimationsResetButton, &AnimationsResetButton, BcLocalize("Reset to defaults"));
	if(AnimationsResetClicked)
	{
		g_Config.m_BcAnimations = DefaultConfig::BcAnimations;
		g_Config.m_BcModuleUiRevealAnimation = DefaultConfig::BcModuleUiRevealAnimation;
		g_Config.m_BcModuleUiRevealAnimationMs = DefaultConfig::BcModuleUiRevealAnimationMs;
		g_Config.m_BcChatAnimation = DefaultConfig::BcChatAnimation;
		g_Config.m_BcChatAnimationMs = DefaultConfig::BcChatAnimationMs;
		g_Config.m_BcChatOpenAnimation = DefaultConfig::BcChatOpenAnimation;
		g_Config.m_BcChatOpenAnimationMs = DefaultConfig::BcChatOpenAnimationMs;
		g_Config.m_BcChatTypingAnimation = DefaultConfig::BcChatTypingAnimation;
		g_Config.m_BcChatTypingAnimationMs = DefaultConfig::BcChatTypingAnimationMs;
		g_Config.m_BcKillfeedAnimation = DefaultConfig::BcKillfeedAnimation;
		g_Config.m_BcKillfeedAnimationMs = DefaultConfig::BcKillfeedAnimationMs;
		g_Config.m_BcChatAnimationType = DefaultConfig::BcChatAnimationType;
		g_Config.m_BcMainMenuAnimation = DefaultConfig::BcMainMenuAnimation;
		g_Config.m_BcMainMenuAnimationSpeed = DefaultConfig::BcMainMenuAnimationSpeed;
	}
	Ui()->DoLabel(&AnimationsTitleLabel, BcLocalize("Animations"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	MainView.HSplitTop(LineSize, &Content, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcAnimations, BcLocalize("Enable animations"), &g_Config.m_BcAnimations, &Content, LineSize);

	if(AnimationsExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainView;
		Visible.h = AnimationsExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcModuleUiRevealAnimation, BcLocalize("Settings animation"), &g_Config.m_BcModuleUiRevealAnimation, &Content, LineSize);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcModuleUiRevealAnimationMs, &g_Config.m_BcModuleUiRevealAnimationMs, &Button, BcLocalize("Settings (ms)"), 1, 500);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcChatAnimation, BcLocalize("Chat message animations"), &g_Config.m_BcChatAnimation, &Content, LineSize);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcChatAnimationMs, &g_Config.m_BcChatAnimationMs, &Button, BcLocalize("Chat message (ms)"), 1, 500);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcChatOpenAnimation, BcLocalize("Chat open animation"), &g_Config.m_BcChatOpenAnimation, &Content, LineSize);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcChatOpenAnimationMs, &g_Config.m_BcChatOpenAnimationMs, &Button, BcLocalize("Chat open (ms)"), 1, 500);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcChatTypingAnimation, BcLocalize("Chat typing animation"), &g_Config.m_BcChatTypingAnimation, &Content, LineSize);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcChatTypingAnimationMs, &g_Config.m_BcChatTypingAnimationMs, &Button, BcLocalize("Chat typing (ms)"), 1, 500);

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Content, &MainView);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcKillfeedAnimation, BcLocalize("Killfeed animation"), &g_Config.m_BcKillfeedAnimation, &Content, LineSize);
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_BcKillfeedAnimationMs, &g_Config.m_BcKillfeedAnimationMs, &Button, BcLocalize("Killfeed (ms)"), 1, 500);

		Ui()->ClipDisable();
	}

	RightColumn.HSplitTop(MarginBetweenViews, nullptr, &RightColumn);

	const bool AspectBlocked = GameClient()->m_AspectRatio.IsAspectBlocked();
	const int AspectMode = g_Config.m_BcCustomAspectRatioMode >= 0 ? g_Config.m_BcCustomAspectRatioMode : (g_Config.m_BcCustomAspectRatio > 0 ? 1 : 0);
	const bool AspectCustomMode = AspectMode == 2;
	const float AspectHeaderHeight = LineSize + MarginSmall + LineSize + MarginSmall + LineSize + MarginSmall + LineSize;
	const float AspectExpandedHeight = AspectCustomMode ? (MarginSmall + LineSize + MarginSmall + LineSize) : 0.0f;
	const float AspectBlockedHintHeight = AspectBlocked ? (MarginSmall + LineSize) : 0.0f;
	const float AspectBlockHeight = AspectHeaderHeight + AspectExpandedHeight + AspectBlockedHintHeight;

	CUIRect AspectBlock;
	RightColumn.HSplitTop(AspectBlockHeight, &AspectBlock, &RightColumn);

	CUIRect AspectBlockBg = AspectBlock;
	AspectBlockBg.w += BlockPadding;
	AspectBlockBg.h += BlockPadding;
	AspectBlockBg.x -= BlockPadding * 0.5f;
	AspectBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&AspectBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcCustomAspectRatioMode, &AspectBlockBg);

	MainView = AspectBlock;

	MainView.HSplitTop(LineSize, &Label, &MainView);
	Ui()->DoLabel(&Label, BcLocalize("Aspect Ratio"), HeadlineFontSize, TEXTALIGN_ML);
	MainView.HSplitTop(MarginSmall, nullptr, &MainView);

	const auto SplitRowLabelControl = [&](CUIRect &InRow, CUIRect &OutLabel, CUIRect &OutControl) {
		const float LabelWidth = std::clamp(InRow.w * 0.40f, 90.0f, 170.0f);
		InRow.VSplitLeft(LabelWidth, &OutLabel, &OutControl);
	};

	const char *apAspectPresetNames[] = {
		BcLocalize("Off (default)"),
		"5:4",
		"4:3",
		"3:2",
		BcLocalize("Custom"),
	};
	static const int s_aAspectPresetValues[] = {0, 125, 133, 150};
	static CUi::SDropDownState s_AspectPresetState;
	static CScrollRegion s_AspectPresetScrollRegion;
	s_AspectPresetState.m_SelectionPopupContext.m_pScrollRegion = &s_AspectPresetScrollRegion;

	auto GetAspectPresetIndex = [&]() -> int {
		const int CustomPresetIndex = (int)std::size(apAspectPresetNames) - 1;
		if(AspectMode <= 0 || g_Config.m_BcCustomAspectRatio == 0)
			return 0;
		if(AspectMode == 2)
			return CustomPresetIndex;

		int BestIndex = 1;
		int BestDiff = absolute(g_Config.m_BcCustomAspectRatio - s_aAspectPresetValues[BestIndex]);
		for(size_t i = 1; i < std::size(s_aAspectPresetValues); ++i)
		{
			const int CurDiff = absolute(g_Config.m_BcCustomAspectRatio - s_aAspectPresetValues[i]);
			if(CurDiff < BestDiff)
			{
				BestDiff = CurDiff;
				BestIndex = (int)i;
			}
		}
		return BestIndex;
	};

	const int CurrentPreset = GetAspectPresetIndex();
	CUIRect PresetLabel, PresetDropDown;
	MainView.HSplitTop(LineSize, &Button, &MainView);
	SplitRowLabelControl(Button, PresetLabel, PresetDropDown);
	Ui()->DoLabel(&PresetLabel, BcLocalize("Preset"), 14.0f, TEXTALIGN_ML);
	const int NewPreset = Ui()->DoDropDown(&PresetDropDown, CurrentPreset, apAspectPresetNames, (int)std::size(apAspectPresetNames), s_AspectPresetState);
	const int CustomPresetIndex = (int)std::size(apAspectPresetNames) - 1;
	if(NewPreset != CurrentPreset)
	{
		if(NewPreset == 0)
		{
			g_Config.m_BcCustomAspectRatioMode = 0;
			g_Config.m_BcCustomAspectRatio = 0;
		}
		else if(NewPreset == CustomPresetIndex)
		{
			g_Config.m_BcCustomAspectRatioMode = 2;
			if(g_Config.m_BcCustomAspectRatio < 100)
				g_Config.m_BcCustomAspectRatio = 178;
			if(g_Config.m_BcCustomAspectRatioNum <= 0 || g_Config.m_BcCustomAspectRatioDen <= 0)
			{
				g_Config.m_BcCustomAspectRatioNum = 16;
				g_Config.m_BcCustomAspectRatioDen = 9;
				g_Config.m_BcCustomAspectRatio = 178;
			}
		}
		else
		{
			g_Config.m_BcCustomAspectRatioMode = 1;
			g_Config.m_BcCustomAspectRatio = s_aAspectPresetValues[NewPreset];
		}
		GameClient()->m_TClient.SetForcedAspect();
	}

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	CUIRect ApplyLabel, ApplyDropDown;
	MainView.HSplitTop(LineSize, &Button, &MainView);
	SplitRowLabelControl(Button, ApplyLabel, ApplyDropDown);
	Ui()->DoLabel(&ApplyLabel, BcLocalize("Apply"), 14.0f, TEXTALIGN_ML);
	const char *apAspectApplyNames[3] = {
		BcLocalize("Game only"),
		BcLocalize("Full"),
		BcLocalize("Game no HUD"),
	};
	static CUi::SDropDownState s_AspectApplyState;
	static CScrollRegion s_AspectApplyScrollRegion;
	s_AspectApplyState.m_SelectionPopupContext.m_pScrollRegion = &s_AspectApplyScrollRegion;
	const int CurrentApplyMode = g_Config.m_BcCustomAspectRatioApplyMode;
	const int NewApplyMode = Ui()->DoDropDown(&ApplyDropDown, CurrentApplyMode, apAspectApplyNames, (int)std::size(apAspectApplyNames), s_AspectApplyState);
	if(NewApplyMode != CurrentApplyMode)
	{
		g_Config.m_BcCustomAspectRatioApplyMode = NewApplyMode;
		GameClient()->m_TClient.SetForcedAspect();
	}

	MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	MainView.HSplitTop(LineSize, &Button, &MainView);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcCustomAspectRatioCursorNative, BcLocalize("Cursor as without stretch"), &g_Config.m_BcCustomAspectRatioCursorNative, &Button, LineSize);

	const int EffectiveAspectMode = g_Config.m_BcCustomAspectRatioMode >= 0 ? g_Config.m_BcCustomAspectRatioMode : (g_Config.m_BcCustomAspectRatio > 0 ? 1 : 0);
	static CLineInputNumber s_CustomAspectNumeratorInput;
	static CLineInputNumber s_CustomAspectDenominatorInput;
	static bool s_CustomAspectInitialized = false;
	static int s_LastSyncedNum = -1;
	static int s_LastSyncedDen = -1;
	if(EffectiveAspectMode == 2)
	{
		const int CfgNum = g_Config.m_BcCustomAspectRatioNum > 0 ? g_Config.m_BcCustomAspectRatioNum : 16;
		const int CfgDen = g_Config.m_BcCustomAspectRatioDen > 0 ? g_Config.m_BcCustomAspectRatioDen : 9;
		if(!s_CustomAspectNumeratorInput.IsActive() && !s_CustomAspectDenominatorInput.IsActive() &&
			(!s_CustomAspectInitialized || s_LastSyncedNum != CfgNum || s_LastSyncedDen != CfgDen))
		{
			s_CustomAspectNumeratorInput.SetInteger(CfgNum);
			s_CustomAspectDenominatorInput.SetInteger(CfgDen);
			s_LastSyncedNum = CfgNum;
			s_LastSyncedDen = CfgDen;
			s_CustomAspectInitialized = true;
		}

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		CUIRect RatioLabel, RatioControls;
		MainView.HSplitTop(LineSize, &Button, &MainView);
		SplitRowLabelControl(Button, RatioLabel, RatioControls);
		Ui()->DoLabel(&RatioLabel, BcLocalize("Custom size"), 14.0f, TEXTALIGN_ML);

		CUIRect NumeratorRect, SeparatorRect, DenominatorRect;
		const float Gap = std::min(6.0f, RatioControls.w * 0.08f);
		const float SeparatorWidth = std::min(12.0f, RatioControls.w * 0.18f);
		const float FieldWidth = std::max(1.0f, (RatioControls.w - SeparatorWidth - 2.0f * Gap) / 2.0f);
		RatioControls.VSplitLeft(FieldWidth, &NumeratorRect, &RatioControls);
		RatioControls.VSplitLeft(Gap, nullptr, &RatioControls);
		RatioControls.VSplitLeft(SeparatorWidth, &SeparatorRect, &RatioControls);
		RatioControls.VSplitLeft(Gap, nullptr, &RatioControls);
		RatioControls.VSplitLeft(FieldWidth, &DenominatorRect, nullptr);

		Ui()->DoEditBox(&s_CustomAspectNumeratorInput, &NumeratorRect, 14.0f);
		Ui()->DoLabel(&SeparatorRect, ":", 14.0f, TEXTALIGN_MC);
		Ui()->DoEditBox(&s_CustomAspectDenominatorInput, &DenominatorRect, 14.0f);

		const int InputNum = std::max(1, s_CustomAspectNumeratorInput.GetInteger());
		const int InputDen = std::max(1, s_CustomAspectDenominatorInput.GetInteger());
		const bool HasPendingCustomChange = InputNum != g_Config.m_BcCustomAspectRatioNum || InputDen != g_Config.m_BcCustomAspectRatioDen;

		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		CUIRect ButtonSpace, ApplyButton;
		MainView.HSplitTop(LineSize, &Button, &MainView);
		SplitRowLabelControl(Button, ButtonSpace, ApplyButton);
		(void)ButtonSpace;
		static CButtonContainer s_AspectApplyButton;
		if(DoButton_Menu(&s_AspectApplyButton, BcLocalize("Apply"), HasPendingCustomChange ? 0 : -1, &ApplyButton) && HasPendingCustomChange)
		{
			g_Config.m_BcCustomAspectRatioNum = InputNum;
			g_Config.m_BcCustomAspectRatioDen = InputDen;
			g_Config.m_BcCustomAspectRatio = std::clamp((int)std::lround((double)InputNum * 100.0 / (double)InputDen), 100, 1000);
			s_LastSyncedNum = InputNum;
			s_LastSyncedDen = InputDen;
			GameClient()->m_TClient.SetForcedAspect();
		}
	}
	else
	{
		s_CustomAspectInitialized = false;
		s_LastSyncedNum = -1;
		s_LastSyncedDen = -1;
	}

	if(AspectBlocked)
	{
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
		MainView.HSplitTop(LineSize, &Label, &MainView);
		TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
		Ui()->DoLabel(&Label, BcLocalize("Unavailable while camera zoom is disabled"), 14.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	RightColumn.HSplitTop(MarginBetweenViews, nullptr, &RightColumn);

	const bool OptimizerExpanded = g_Config.m_BcOptimizer != 0;
	const bool OptimizerFpsFogExpanded = OptimizerExpanded && g_Config.m_BcOptimizerFpsFog != 0;
	const float OptimizerHeaderHeight = LineSize + MarginSmall + LineSize;
	const float OptimizerFpsFogTargetHeight = 4.0f * (MarginSmall + LineSize);
	const float OptimizerFpsFogExpandedHeight = BC_MODULE_REVEAL_DUR(OptimizerFpsFogExpanded, OptimizerFpsFogTargetHeight, Client()->RenderFrameTime(), 0.16f);
	const float OptimizerExpandedTargetHeight = 4.0f * (MarginSmall + LineSize);
	const float OptimizerExpandedHeight = BC_MODULE_REVEAL(OptimizerExpanded, OptimizerExpandedTargetHeight, Client()->RenderFrameTime()) + OptimizerFpsFogExpandedHeight;
	const float OptimizerBlockHeight = OptimizerHeaderHeight + OptimizerExpandedHeight;

	CUIRect OptimizerBlock;
	RightColumn.HSplitTop(OptimizerBlockHeight, &OptimizerBlock, &RightColumn);

	CUIRect OptimizerBlockBg = OptimizerBlock;
	OptimizerBlockBg.w += BlockPadding;
	OptimizerBlockBg.h += BlockPadding;
	OptimizerBlockBg.x -= BlockPadding * 0.5f;
	OptimizerBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&OptimizerBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcOptimizer, &OptimizerBlockBg);

	CUIRect MainLeft = OptimizerBlock;
	MainLeft.HSplitTop(LineSize, &Label, &MainLeft);
	Ui()->DoLabel(&Label, BcLocalize("Optimizer"), HeadlineFontSize, TEXTALIGN_ML);
	MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);

	MainLeft.HSplitTop(LineSize, &Content, &MainLeft);
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcOptimizer, BcLocalize("Enable optimizer"), &g_Config.m_BcOptimizer, &Content, LineSize);

	if(OptimizerExpandedHeight > 0.5f)
	{
		CUIRect Visible = MainLeft;
		Visible.h = OptimizerExpandedHeight;
		Ui()->ClipEnable(&Visible);

		MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);
		MainLeft.HSplitTop(LineSize, &Content, &MainLeft);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcOptimizerDisableParticles, BcLocalize("Disable all particles render"), &g_Config.m_BcOptimizerDisableParticles, &Content, LineSize);

		MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);
		MainLeft.HSplitTop(LineSize, &Content, &MainLeft);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcOptimizerDisableQuads, BcLocalize("Disable map quads render"), &g_Config.m_BcOptimizerDisableQuads, &Content, LineSize);

		MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);
		MainLeft.HSplitTop(LineSize, &Content, &MainLeft);
		if(DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcOptimizerDisableHighDetail, BcLocalize("Disable high detail"), &g_Config.m_BcOptimizerDisableHighDetail, &Content, LineSize))
			GameClient()->m_Optimizer.OnOptimizerDisableHighDetailToggled();

		MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);
		MainLeft.HSplitTop(LineSize, &Content, &MainLeft);
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcOptimizerFpsFog, BcLocalize("FPS fog (cull outside limit)"), &g_Config.m_BcOptimizerFpsFog, &Content, LineSize);

		if(OptimizerFpsFogExpandedHeight > 0.5f)
		{
			CUIRect FogVisible = MainLeft;
			FogVisible.h = OptimizerFpsFogExpandedHeight;
			Ui()->ClipEnable(&FogVisible);

			MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);
			MainLeft.HSplitTop(LineSize, &Content, &MainLeft);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcOptimizerFpsFogRenderRect, BcLocalize("Render FPS fog rectangle"), &g_Config.m_BcOptimizerFpsFogRenderRect, &Content, LineSize);

			MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);
			MainLeft.HSplitTop(LineSize, &Content, &MainLeft);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcOptimizerFpsFogCullMapTiles, BcLocalize("Cull map tiles outside FPS fog"), &g_Config.m_BcOptimizerFpsFogCullMapTiles, &Content, LineSize);

			MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);
			MainLeft.HSplitTop(LineSize, &Button, &MainLeft);
			static CButtonContainer s_OptimizerFogModeRadius;
			static CButtonContainer s_OptimizerFogModeZoom;
			CUIRect RadiusButton, ZoomButton;
			Button.VSplitMid(&RadiusButton, &ZoomButton, 2.0f);
			RadiusButton.HMargin(2.0f, &RadiusButton);
			ZoomButton.HMargin(2.0f, &ZoomButton);
			if(DoButton_Menu(&s_OptimizerFogModeRadius, BcLocalize("Radius"), g_Config.m_BcOptimizerFpsFogMode == 0, &RadiusButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
				g_Config.m_BcOptimizerFpsFogMode = 0;
			if(DoButton_Menu(&s_OptimizerFogModeZoom, BcLocalize("Zoom %"), g_Config.m_BcOptimizerFpsFogMode == 1, &ZoomButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
				g_Config.m_BcOptimizerFpsFogMode = 1;

			MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);
			MainLeft.HSplitTop(LineSize, &Button, &MainLeft);
			if(g_Config.m_BcOptimizerFpsFogMode == 0)
				Ui()->DoScrollbarOption(&g_Config.m_BcOptimizerFpsFogRadiusTiles, &g_Config.m_BcOptimizerFpsFogRadiusTiles, &Button, BcLocalize("Radius (tiles)"), 5, 300);
			else
				Ui()->DoScrollbarOption(&g_Config.m_BcOptimizerFpsFogZoomPercent, &g_Config.m_BcOptimizerFpsFogZoomPercent, &Button, BcLocalize("Visible area (%)"), 10, 120, &CUi::ms_LinearScrollbarScale, 0u, "%");

			Ui()->ClipDisable();
		}

		Ui()->ClipDisable();
	}

#if defined(CONF_FAMILY_WINDOWS)
	RightColumn.HSplitTop(MarginBetweenViews, nullptr, &RightColumn);

	const float PerformanceBlockHeight = LineSize + MarginSmall + LineSize;
	CUIRect PerformanceBlock;
	RightColumn.HSplitTop(PerformanceBlockHeight, &PerformanceBlock, &RightColumn);

	CUIRect PerformanceBlockBg = PerformanceBlock;
	PerformanceBlockBg.w += BlockPadding;
	PerformanceBlockBg.h += BlockPadding;
	PerformanceBlockBg.x -= BlockPadding * 0.5f;
	PerformanceBlockBg.y -= BlockPadding * 0.5f;
	BestClientUiTheme::DrawUiBlock(&PerformanceBlockBg, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcHighProcessPriority, &PerformanceBlockBg);

	MainLeft = PerformanceBlock;
	MainLeft.HSplitTop(LineSize, &Label, &MainLeft);
	Ui()->DoLabel(&Label, BcLocalize("Performance"), HeadlineFontSize, TEXTALIGN_ML);
	MainLeft.HSplitTop(MarginSmall, nullptr, &MainLeft);

	MainLeft.HSplitTop(LineSize, &Content, &MainLeft);
	if(DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcHighProcessPriority, BcLocalize("High DDRender Process Priority"), &g_Config.m_BcHighProcessPriority, &Content, LineSize))
		GameClient()->m_ProcessPriority.SetDDNetProcessPriority(g_Config.m_BcHighProcessPriority);
#endif

	const float RightColumnEndY = RightColumn.y;
	CUIRect VisualsScrollContentRect;
	VisualsScrollContentRect.x = VisualsScrollContentX;
	VisualsScrollContentRect.y = std::max(LeftColumnEndY, RightColumnEndY) + MarginSmall * 2.0f;
	VisualsScrollContentRect.w = VisualsScrollContentW;
	VisualsScrollContentRect.h = 0.0f;
	s_VisualsScrollRegion.AddRect(VisualsScrollContentRect);
	s_VisualsScrollRegion.End();
}

void CMenus::RenderSettingsBestClientWeaponGlow(CUIRect &Column)
{
	constexpr float LineSize = 20.0f;
	constexpr float MarginSmall = 5.0f;
	constexpr float PreviewHeight = 106.0f;
	static int s_Weapon = 0;
	static CButtonContainer s_aWeaponButtons[3];
	static CButtonContainer s_aModeButtons[4];
	static CButtonContainer s_aResetColor[3];
	static CButtonContainer s_ResetButton;
	static CButtonContainer s_WeaponGlowAuthorBadge;
	const char *apTitles[] = {BcLocalize("Laser Glow"), BcLocalize("Shotgun Glow"), BcLocalize("Rocket Glow")};
	const char *apWeapons[] = {BcLocalize("Laser"), BcLocalize("Shotgun"), BcLocalize("Rocket")};
	const char *apModes[] = {BcLocalize("Classic"), BcLocalize("Prism"), BcLocalize("Pulse"), BcLocalize("Crystal")};
	int *apEnabled[] = {&g_Config.m_BcLaserGlow, &g_Config.m_BcShotgunGlow, &g_Config.m_BcRocketGlow};
	int *apPower[] = {&g_Config.m_BcLaserGlowPower, &g_Config.m_BcShotgunGlowPower, &g_Config.m_BcRocketGlowPower};
	int *apMode[] = {&g_Config.m_BcLaserGlowMode, &g_Config.m_BcShotgunGlowMode, &g_Config.m_BcRocketGlowMode};
	unsigned *apColor[] = {&g_Config.m_BcLaserGlowColor, &g_Config.m_BcShotgunGlowColor, &g_Config.m_BcRocketGlowColor};
	const unsigned aDefaultColors[] = {DefaultConfig::BcLaserGlowColor, DefaultConfig::BcShotgunGlowColor, DefaultConfig::BcRocketGlowColor};
	const float NukeHeight = s_Weapon == 2 ? (g_Config.m_BcMemeNukeExplosion ? 4 : 2) * (LineSize + MarginSmall) : 0.0f;
	const float Height = 6 * (LineSize + MarginSmall) + PreviewHeight + MarginSmall + NukeHeight;
	CUIRect Block;
	Column.HSplitTop(Height, &Block, &Column);
	CUIRect Background = Block;
	Background.Margin(-10.0f, &Background);
	BestClientUiTheme::DrawUiBlock(&Background, IGraphics::CORNER_ALL, 10.0f);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcLaserGlow, &Background);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcShotgunGlow, &Background);
	BestClientSettingsSearch::DrawBlockHighlight(&g_Config.m_BcRocketGlow, &Background);
	CUIRect Row, Button;
	Block.HSplitTop(LineSize, &Row, &Block);
	CUIRect ResetButton;
	Row.VSplitRight(LineSize + 8.0f, &Row, &ResetButton);
	const bool ResetClicked = Ui()->DoButton_FontIcon(&s_ResetButton, FontIcon::ARROW_ROTATE_LEFT, 0, &ResetButton, BUTTONFLAG_LEFT);
	Ui()->DoToolTip(&s_ResetButton, &ResetButton, BcLocalize("Reset to defaults"));
	CUIRect AuthorBadge;
	Row.VSplitRight(MarginSmall, &Row, nullptr);
	BcMenuBadges::DrawAuthor(Graphics(), Ui(), TextRender(), &Row, 8.0f, &AuthorBadge);
	Ui()->DoButtonLogic(&s_WeaponGlowAuthorBadge, 0, &AuthorBadge, BUTTONFLAG_NONE);
	Ui()->DoToolTip(&s_WeaponGlowAuthorBadge, &AuthorBadge, "motya");
	Ui()->SetTooltipFadeTime(&s_WeaponGlowAuthorBadge, 0.0f);
	Ui()->DoLabel(&Row, apTitles[s_Weapon], 20.0f, TEXTALIGN_ML);
	Block.HSplitTop(MarginSmall, nullptr, &Block);
	Block.HSplitTop(LineSize, &Row, &Block);
	const float WeaponWidth = Row.w / 3.0f;
	int NextWeapon = s_Weapon;
	for(int i = 0; i < 3; ++i)
	{
		Row.VSplitLeft(WeaponWidth, &Button, &Row);
		Button.HMargin(2.0f, &Button);
		const int Corners = i == 0 ? IGraphics::CORNER_L : (i == 2 ? IGraphics::CORNER_R : IGraphics::CORNER_NONE);
		if(DoButton_Menu(&s_aWeaponButtons[i], apWeapons[i], s_Weapon == i, &Button, BUTTONFLAG_LEFT, nullptr, Corners))
			NextWeapon = i;
	}
	Block.HSplitTop(MarginSmall, nullptr, &Block);
	Block.HSplitTop(LineSize, &Row, &Block);
	DoButton_CheckBoxAutoVMarginAndSet(apEnabled[s_Weapon], BcLocalize("Enable"), apEnabled[s_Weapon], &Row, LineSize);
	Block.HSplitTop(MarginSmall, nullptr, &Block);
	Block.HSplitTop(LineSize, &Row, &Block);
	Ui()->DoScrollbarOption(apPower[s_Weapon], apPower[s_Weapon], &Row, BcLocalize("Power"), 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
	Block.HSplitTop(MarginSmall, nullptr, &Block);
	DoLine_ColorPicker(&s_aResetColor[s_Weapon], LineSize, 15.0f, MarginSmall, &Block, BcLocalize("Color"), apColor[s_Weapon],
		color_cast<ColorRGBA>(ColorHSLA(aDefaultColors[s_Weapon])), false, nullptr, false);
	CUIRect Preview;
	Block.HSplitTop(PreviewHeight, &Preview, &Block);
	Ui()->ClipEnable(&Preview);
	if(s_Weapon == 0)
		DoLaserPreview(&Preview, ColorHSLA(g_Config.m_ClLaserRifleOutlineColor), ColorHSLA(g_Config.m_ClLaserRifleInnerColor), LASERTYPE_RIFLE);
	else if(s_Weapon == 1)
		DoLaserPreview(&Preview, ColorHSLA(g_Config.m_ClLaserShotgunOutlineColor), ColorHSLA(g_Config.m_ClLaserShotgunInnerColor), LASERTYPE_SHOTGUN);
	else
		DoRocketPreview(&Preview);
	Ui()->ClipDisable();
	Block.HSplitTop(MarginSmall, nullptr, &Block);
	Block.HSplitTop(LineSize, &Row, &Block);
	const float ModeWidth = Row.w / 4.0f;
	for(int i = 0; i < 4; ++i)
	{
		Row.VSplitLeft(ModeWidth, &Button, &Row);
		Button.HMargin(2.0f, &Button);
		const int Corners = i == 0 ? IGraphics::CORNER_L : (i == 3 ? IGraphics::CORNER_R : IGraphics::CORNER_NONE);
		if(DoButton_Menu(&s_aModeButtons[i], apModes[i], *apMode[s_Weapon] == i, &Button, BUTTONFLAG_LEFT, nullptr, Corners))
			*apMode[s_Weapon] = i;
	}
	if(s_Weapon == 2)
	{
		Block.HSplitTop(MarginSmall, nullptr, &Block);
		Block.HSplitTop(LineSize, &Row, &Block);
		Ui()->DoLabel(&Row, BcLocalize("Nuke effects"), 16.0f, TEXTALIGN_ML);
		Block.HSplitTop(MarginSmall, nullptr, &Block);
		Block.HSplitTop(LineSize, &Row, &Block);
		const bool NukeExpanded = g_Config.m_BcMemeNukeExplosion != 0;
		DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcMemeNukeExplosion, BcLocalize("Enable Nuke effects"), &g_Config.m_BcMemeNukeExplosion, &Row, LineSize);
		if(NukeExpanded)
		{
			Block.HSplitTop(MarginSmall, nullptr, &Block);
			Block.HSplitTop(LineSize, &Row, &Block);
			Ui()->DoScrollbarOption(&g_Config.m_BcMemeNukeShake, &g_Config.m_BcMemeNukeShake, &Row, BcLocalize("Screen shake"), 0, 200, &CUi::ms_LinearScrollbarScale, 0u, "%");
			Block.HSplitTop(MarginSmall, nullptr, &Block);
			Block.HSplitTop(LineSize, &Row, &Block);
			Ui()->DoScrollbarOption(&g_Config.m_BcMemeNukeScale, &g_Config.m_BcMemeNukeScale, &Row, BcLocalize("Nuke size"), 20, 300, &CUi::ms_LinearScrollbarScale, 0u, "%");
		}
	}
	if(ResetClicked)
	{
		const int aDefaultEnabled[] = {DefaultConfig::BcLaserGlow, DefaultConfig::BcShotgunGlow, DefaultConfig::BcRocketGlow};
		const int aDefaultPower[] = {DefaultConfig::BcLaserGlowPower, DefaultConfig::BcShotgunGlowPower, DefaultConfig::BcRocketGlowPower};
		const int aDefaultModes[] = {DefaultConfig::BcLaserGlowMode, DefaultConfig::BcShotgunGlowMode, DefaultConfig::BcRocketGlowMode};
		*apEnabled[s_Weapon] = aDefaultEnabled[s_Weapon];
		*apPower[s_Weapon] = aDefaultPower[s_Weapon];
		*apMode[s_Weapon] = aDefaultModes[s_Weapon];
		*apColor[s_Weapon] = aDefaultColors[s_Weapon];
		if(s_Weapon == 2)
		{
			g_Config.m_BcMemeNukeExplosion = DefaultConfig::BcMemeNukeExplosion;
			g_Config.m_BcMemeNukeShake = DefaultConfig::BcMemeNukeShake;
			g_Config.m_BcMemeNukeScale = DefaultConfig::BcMemeNukeScale;
		}
	}
	s_Weapon = NextWeapon;
}

void CMenus::DoRocketPreview(const CUIRect *pRect)
{
	CUIRect Section = *pRect;

	const vec2 From = vec2(Section.x + 36.0f, Section.y + Section.h * 0.5f);
	const vec2 Pos = vec2(Section.x + Section.w - 36.0f, Section.y + Section.h * 0.5f);

	if(g_Config.m_BcRocketGlow)
	{
		const float Power = (float)g_Config.m_BcRocketGlowPower;
		const int Mode = std::clamp(g_Config.m_BcRocketGlowMode, 0, 3);
		const int NumPoints = 16;
		vec2 aPoints[16];
		float aAlphas[16];
		const float GlobalTime = Client()->GlobalTime();

		for(int i = 0; i < NumPoints; ++i)
		{
			float t = (float)i / (float)(NumPoints - 1);
			float Arc = std::sin(t * pi) * 10.0f * std::sin(GlobalTime * 3.0f + t * 2.0f);
			aPoints[i] = mix(Pos, From, t) + vec2(0.0f, Arc);
			aAlphas[i] = 1.0f;
		}
		GameClient()->m_WeaponVfx.RenderRocketTrajectory(aPoints, aAlphas, NumPoints, Mode, Power);
	}

	Graphics()->TextureSet(GameClient()->m_GameSkin.m_SpriteWeaponGrenade);
	Graphics()->SelectSprite(SPRITE_WEAPON_GRENADE_BODY);
	Graphics()->QuadsBegin();
	Graphics()->QuadsSetSubset(0, 0, 1, 1);
	Graphics()->DrawSprite(From.x, From.y, 48.0f);
	Graphics()->QuadsEnd();

	if(GameClient()->m_GameSkin.m_aSpriteWeaponProjectiles[WEAPON_GRENADE].IsValid())
	{
		Graphics()->TextureSet(GameClient()->m_GameSkin.m_aSpriteWeaponProjectiles[WEAPON_GRENADE]);
		Graphics()->SelectSprite(SPRITE_WEAPON_GRENADE_PROJ);
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetSubset(0, 0, 1, 1);
		Graphics()->DrawSprite(Pos.x, Pos.y, 24.0f);
		Graphics()->QuadsEnd();
	}
}
