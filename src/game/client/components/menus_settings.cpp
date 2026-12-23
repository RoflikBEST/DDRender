/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/str.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/shared/localization.h>

#include <game/client/gameclient.h>
#include <game/client/skin.h>
#include <game/client/ui_listbox.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>
#include <array>
#include <map>

void CMenus::RenderSettings(CUIRect MainView)
{
	enum
	{
		GENERAL,
		GRAPHICS,
		SOUND,
		CONTROLS,
		LANGUAGE,
#if defined(CONF_VIDEORECORDER)
		EXPORT,
#endif
		NUM_TABS
	};
	static int s_ActiveTab = GENERAL;
	static CButtonContainer s_aTabs[NUM_TABS], s_BackButton;
	const char *apTabs[] = {
		Localize("General"),
		Localize("Graphics"),
		Localize("Sound"),
		Localize("Controls"),
		Localize("Language"),
#if defined(CONF_VIDEORECORDER)
		Localize("Export"),
#endif
	};

	CUIRect TabBar, BackPanel, Back;
	MainView.VSplitRight(std::clamp(MainView.w * 0.22f, 80.0f, 120.0f), &MainView, &TabBar);
	MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);
	MainView.Margin(10.0f, &MainView);

	TabBar.HSplitTop(50.0f, &BackPanel, &TabBar);
	BackPanel.Draw(ms_ColorTabbarActive, IGraphics::CORNER_BR, 10.0f);
	BackPanel.Margin(10.0f, &Back);
	if(DoButton_Menu(&s_BackButton, Localize("Back"), 0, &Back, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		GameClient()->m_KeyBinder.AbortPendingKey();
		SetMenuPage(PAGE_HOME);
		return;
	}

	for(int i = 0; i < NUM_TABS; ++i)
	{
		CUIRect Tab, Label;
		TabBar.HSplitTop(10.0f, nullptr, &TabBar);
		TabBar.HSplitTop(26.0f, &Tab, &TabBar);
		Tab.Draw(i == s_ActiveTab ? ms_ColorTabbarActive : ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f * Ui()->ButtonColorMul(&s_aTabs[i])), IGraphics::CORNER_R, 10.0f);
		Tab.VMargin(4.0f, &Label);
		Ui()->DoLabel(&Label, apTabs[i], 14.0f, TEXTALIGN_MC, {.m_MaxWidth = Label.w});
		if(Ui()->DoButtonLogic(&s_aTabs[i], s_ActiveTab == i, &Tab, BUTTONFLAG_LEFT) && s_ActiveTab != i)
		{
			GameClient()->m_KeyBinder.AbortPendingKey();
			s_ActiveTab = i;
		}
	}

	if(m_NeedRestartGraphics || m_NeedRestartSound)
	{
		CUIRect Notice, RestartButton;
		MainView.HSplitBottom(24.0f, &MainView, &Notice);
		MainView.HSplitBottom(6.0f, &MainView, nullptr);
		Notice.VSplitRight(100.0f, &Notice, &RestartButton);
		Notice.VSplitRight(10.0f, &Notice, nullptr);
		Ui()->DoLabel(&Notice, Localize("Restart to apply your changes."), 14.0f, TEXTALIGN_ML, {.m_MaxWidth = Notice.w});
		static CButtonContainer s_RestartButton;
		if(DoButton_Menu(&s_RestartButton, Localize("Restart"), 0, &RestartButton))
			Client()->Restart();
	}

	const auto CheckBox = [&](CUIRect &Options, const char *pLabel, int &Value) {
		DoButton_CheckBoxAutoVMarginAndSet(&Value, pLabel, &Value, &Options, 20.0f);
	};

	CUIRect Options = MainView;
	switch(s_ActiveTab)
	{
	case GENERAL:
	{
		CUIRect Theme;
		if(MainView.w >= 700.0f)
			MainView.VSplitMid(&Options, &Theme, 16.0f);
		else
			MainView.HSplitTop(160.0f, &Options, &Theme);
		CheckBox(Options, Localize("Keyboard shortcuts in demo player"), g_Config.m_ClDemoKeyboardShortcuts);
		CheckBox(Options, Localize("Show pause/play indicator on change"), g_Config.m_ClDemoShowPause);
		CheckBox(Options, Localize("Show speed meter on change"), g_Config.m_ClDemoShowSpeed);
		CheckBox(Options, Localize("Click to switch between following a player and free camera"), g_Config.m_ClSpectatorMouseclicks);
		CheckBox(Options, Localize("Limit max zoom level"), g_Config.m_ClLimitMaxZoomLevel);

		CUIRect Row;
		Options.HSplitTop(24.0f, &Row, &Options);
		Ui()->DoScrollbarOption(&g_Config.m_ClDefaultZoom, &g_Config.m_ClDefaultZoom, &Row, Localize("Default zoom"), 0, 20);
		Options.HSplitTop(24.0f, &Row, &Options);
		Ui()->DoScrollbarOption(&g_Config.m_ClSmoothZoomTime, &g_Config.m_ClSmoothZoomTime, &Row, Localize("Smooth zoom"), 0, 5000, &CUi::ms_LinearScrollbarScale, 0u, " ms");

		RenderThemeSelection(Theme);
		break;
	}
	case GRAPHICS:
	{
		if(MainView.w >= 600.0f)
			MainView.VSplitMid(&Options, &MainView, 16.0f);
		else
			MainView.HSplitTop(136.0f, &Options, &MainView);
		CheckBox(Options, Localize("Show ingame HUD"), g_Config.m_ClShowhud);
		CheckBox(Options, Localize("Show name plates"), g_Config.m_ClNamePlates);
		CUIRect Chat;
		Options.HSplitTop(20.0f, &Chat, &Options);
		if(DoButton_CheckBox(&g_Config.m_ClShowChat, Localize("Show chat"), g_Config.m_ClShowChat != 0, &Chat))
			g_Config.m_ClShowChat = g_Config.m_ClShowChat == 0 ? 1 : 0;

		if(DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_ClVanillaSkinsOnly, Localize("Vanilla skins only"), &g_Config.m_ClVanillaSkinsOnly, &Options, 20.0f))
			GameClient()->RefreshSkins(CSkinDescriptor::FLAG_SIX);
		CheckBox(Options, Localize("Fat skins (DDFat)"), g_Config.m_ClFatSkins);

		CUIRect Overlay;
		Options.HSplitTop(24.0f, &Overlay, &Options);
		Ui()->DoScrollbarOption(&g_Config.m_ClOverlayEntities, &g_Config.m_ClOverlayEntities, &Overlay, Localize("Overlay entities"), 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
		RenderSettingsGraphics(MainView);
		break;
	}
	case SOUND:
		if(MainView.w >= 600.0f)
			MainView.VSplitMid(&Options, nullptr, 16.0f);
		RenderSettingsSound(Options);
		break;
	case CONTROLS:
		RenderSettingsControls(MainView);
		break;
	case LANGUAGE:
		RenderLanguageSelection(MainView);
		break;
#if defined(CONF_VIDEORECORDER)
	case EXPORT:
		CheckBox(Options, Localize("Show ingame HUD"), g_Config.m_ClVideoShowhud);
		CheckBox(Options, Localize("Show chat"), g_Config.m_ClVideoShowChat);
		CheckBox(Options, Localize("Use sounds"), g_Config.m_ClVideoSndEnable);
		CheckBox(Options, Localize("Pause video rendering when demo playing pause"), g_Config.m_ClVideoPauseWithDemo);
		break;
#endif
	}
}

void CMenus::RenderSettingsControls(CUIRect MainView)
{
	static const struct
	{
		const char *m_pLabel;
		const char *m_pCommand;
	} s_aActions[] = {
		{Localizable("Console"), "toggle_local_console"},
		{Localizable("Scoreboard"), "+scoreboard"},
		{Localizable("Statboard"), "+statboard"},
		{Localizable("Screenshot"), "screenshot"},
		{Localizable("Show chat"), "+show_chat"},
		{Localizable("Spectator mode"), "+spectate"},
		{Localizable("Spectate previous"), "spectate_previous"},
		{Localizable("Spectate next"), "spectate_next"},
		{Localizable("Zoom in"), "zoom+"},
		{Localizable("Zoom out"), "zoom-"},
		{Localizable("Default zoom"), "zoom"},
	};
	static std::map<int, std::array<CButtonContainer, 2>> s_aReaders[std::size(s_aActions)];
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams Params;
	Params.m_ScrollUnit = 48.0f;
	s_ScrollRegion.Begin(&MainView, &Params);

	CBinds &Binds = GameClient()->m_Binds;
	std::array<std::vector<CBindSlot>, std::size(s_aActions)> avSlots;
	for(int Modifier = 0; Modifier < KeyModifier::COMBINATION_COUNT; ++Modifier)
	{
		for(int Key = KEY_UNKNOWN + 1; Key < KEY_LAST; ++Key)
		{
			const char *pCommand = Binds.Get(Key, Modifier);
			if(!*pCommand)
				continue;
			for(size_t Action = 0; Action < std::size(s_aActions); ++Action)
			{
				if(str_comp(pCommand, s_aActions[Action].m_pCommand) == 0)
				{
					avSlots[Action].emplace_back(Key, Modifier);
					break;
				}
			}
		}
	}

	const size_t SlotsPerRow = std::clamp(static_cast<int>(MainView.w * 0.73f / 88.0f), 1, 4);
	for(size_t Action = 0; Action < std::size(s_aActions); ++Action)
	{
		const auto &Option = s_aActions[Action];
		auto &vSlots = avSlots[Action];
		vSlots.push_back(EMPTY_BIND_SLOT);

		for(size_t First = 0; First < vSlots.size(); First += SlotsPerRow)
		{
			CUIRect Row, Label, Readers;
			MainView.HSplitTop(24.0f, &Row, &MainView);
			MainView.HSplitTop(4.0f, nullptr, &MainView);
			if(!s_ScrollRegion.AddRect(Row))
				continue;

			Row.VSplitLeft(Row.w * 0.27f, &Label, &Readers);
			if(First == 0)
				Ui()->DoLabel(&Label, Localize(Option.m_pLabel), 14.0f, TEXTALIGN_ML, {.m_MaxWidth = Label.w - 5.0f});

			const float Width = Readers.w / SlotsPerRow;
			const size_t End = std::min(First + SlotsPerRow, vSlots.size());
			for(size_t i = First; i < End; ++i)
			{
				CUIRect Reader;
				Readers.VSplitLeft(Width, &Reader, &Readers);
				Reader.VSplitRight(4.0f, &Reader, nullptr);
				const CBindSlot &Slot = vSlots[i];
				auto &Buttons = s_aReaders[Action][Slot.m_ModifierMask * KEY_LAST + Slot.m_Key];
				const auto Result = GameClient()->m_KeyBinder.DoKeyReader(&Buttons[0], &Buttons[1], &Reader, Slot, false);
				if(Result.m_Aborted || Result.m_Bind == Slot)
					continue;
				if(Slot != EMPTY_BIND_SLOT)
					Binds.Bind(Slot.m_Key, "", false, Slot.m_ModifierMask);
				if(Result.m_Bind != EMPTY_BIND_SLOT)
					Binds.Bind(Result.m_Bind.m_Key, Option.m_pCommand, false, Result.m_Bind.m_ModifierMask);
			}
		}
	}
	s_ScrollRegion.End();
}

void CMenus::RenderThemeSelection(CUIRect MainView)
{
	const std::vector<CTheme> &vThemes = GameClient()->m_MenuBackground.GetThemes();

	int SelectedTheme = -1;
	for(int i = 0; i < (int)vThemes.size(); i++)
	{
		if(str_comp(vThemes[i].m_Name.c_str(), g_Config.m_ClMenuMap) == 0)
		{
			SelectedTheme = i;
			break;
		}
	}
	const int OldSelected = SelectedTheme;

	static CListBox s_ListBox;
	s_ListBox.DoHeader(&MainView, Localize("Theme"), 20.0f);
	s_ListBox.DoStart(20.0f, vThemes.size(), 1, 3, SelectedTheme);

	for(int i = 0; i < (int)vThemes.size(); i++)
	{
		const CTheme &Theme = vThemes[i];
		const CListboxItem Item = s_ListBox.DoNextItem(&Theme.m_Name, i == SelectedTheme);

		if(!Item.m_Visible)
			continue;

		CUIRect Icon, Label;
		Item.m_Rect.VSplitLeft(Item.m_Rect.h * 2.0f, &Icon, &Label);

		// draw icon if it exists
		if(Theme.m_IconTexture.IsValid())
		{
			Icon.VMargin(6.0f, &Icon);
			Icon.HMargin(3.0f, &Icon);
			Graphics()->TextureSet(Theme.m_IconTexture);
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
			IGraphics::CQuadItem QuadItem(Icon.x, Icon.y, Icon.w, Icon.h);
			Graphics()->QuadsDrawTL(&QuadItem, 1);
			Graphics()->QuadsEnd();
		}

		char aName[128];
		if(Theme.m_Name.empty())
			str_copy(aName, Localize("(none)"));
		else if(str_comp(Theme.m_Name.c_str(), "auto") == 0)
			str_copy(aName, Localize("(seasons)"));
		else if(str_comp(Theme.m_Name.c_str(), "rand") == 0)
			str_copy(aName, Localize("(random)"));
		else if(Theme.m_HasDay && Theme.m_HasNight)
			str_copy(aName, Theme.m_Name.c_str());
		else if(Theme.m_HasDay && !Theme.m_HasNight)
			str_format(aName, sizeof(aName), "%s (day)", Theme.m_Name.c_str());
		else if(!Theme.m_HasDay && Theme.m_HasNight)
			str_format(aName, sizeof(aName), "%s (night)", Theme.m_Name.c_str());
		else // generic
			str_copy(aName, Theme.m_Name.c_str());

		Ui()->DoLabel(&Label, aName, 16.0f * CUi::ms_FontmodHeight, TEXTALIGN_ML);
	}

	SelectedTheme = s_ListBox.DoEnd();

	if(SelectedTheme >= 0 && SelectedTheme != OldSelected)
	{
		const CTheme &Theme = vThemes[SelectedTheme];
		str_copy(g_Config.m_ClMenuMap, Theme.m_Name.c_str());
		GameClient()->m_MenuBackground.LoadMenuBackground(Theme.m_HasDay, Theme.m_HasNight);
	}
}
