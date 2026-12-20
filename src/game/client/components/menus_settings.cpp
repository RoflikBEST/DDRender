/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/str.h>

#include <engine/client.h>
#include <engine/graphics.h>

#include <game/client/gameclient.h>
#include <game/client/skin.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>

void CMenus::RenderSettings(CUIRect MainView)
{
	MainView.Draw(ColorRGBA(0.035f, 0.055f, 0.08f, 0.94f), IGraphics::CORNER_B, 10.0f);
	MainView.Margin(12.0f, &MainView);
	MainView.VMargin(std::max(0.0f, (MainView.w - 760.0f) * 0.5f), &MainView);

	if(m_NeedRestartGraphics || m_NeedRestartSound)
	{
		CUIRect Notice, RestartButton;
		MainView.HSplitBottom(26.0f, &MainView, &Notice);
		MainView.HSplitBottom(6.0f, &MainView, nullptr);
		Notice.VSplitRight(100.0f, &Notice, &RestartButton);
		Notice.VSplitRight(10.0f, &Notice, nullptr);
		Ui()->DoLabel(&Notice, Localize("Restart to apply your changes."), 14.0f, TEXTALIGN_ML, {.m_MaxWidth = Notice.w});
		static CButtonContainer s_RestartButton;
		if(DoButton_Menu(&s_RestartButton, Localize("Restart"), 0, &RestartButton))
			Client()->Restart();
	}

	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 56.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);

	const auto Group = [&](const char *pName, float Height, CUIRect &Options) {
		CUIRect Section, Title;
		MainView.HSplitTop(Height + 48.0f, &Section, &MainView);
		MainView.HSplitTop(8.0f, nullptr, &MainView);
		if(!s_ScrollRegion.AddRect(Section))
			return false;

		Section.Draw(ColorRGBA(0.10f, 0.15f, 0.21f, 0.88f), IGraphics::CORNER_ALL, 8.0f);
		Section.Margin(12.0f, &Section);
		Section.HSplitTop(24.0f, &Title, &Options);
		Ui()->DoLabel(&Title, pName, 16.0f, TEXTALIGN_ML);
		return true;
	};
	const auto CheckBox = [&](CUIRect &Options, const char *pLabel, int &Value) {
		DoButton_CheckBoxAutoVMarginAndSet(&Value, pLabel, &Value, &Options, 20.0f);
	};

	CUIRect Options;
	if(Group(Localize("Player", "Demo player settings"), 198.0f, Options))
	{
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

		const CBinds &Binds = GameClient()->m_Binds;
		char aSpectatorKey[64], aZoomInKey[64], aZoomOutKey[64], aZoomResetKey[64];
		Binds.GetKey("+spectate", aSpectatorKey, sizeof(aSpectatorKey));
		Binds.GetKey("zoom+", aZoomInKey, sizeof(aZoomInKey));
		Binds.GetKey("zoom-", aZoomOutKey, sizeof(aZoomOutKey));
		Binds.GetKey("zoom", aZoomResetKey, sizeof(aZoomResetKey));

		Options.HSplitTop(6.0f, nullptr, &Options);
		char aLabel[256];
		str_format(aLabel, sizeof(aLabel), Localize("Camera selector: %s"), aSpectatorKey[0] ? aSpectatorKey : "—");
		Options.HSplitTop(22.0f, &Row, &Options);
		Ui()->DoLabel(&Row, aLabel, 12.0f, TEXTALIGN_ML, {.m_MaxWidth = Row.w});
		str_format(aLabel, sizeof(aLabel), Localize("Zoom in / out / reset: %s / %s / %s"),
			aZoomInKey[0] ? aZoomInKey : "—", aZoomOutKey[0] ? aZoomOutKey : "—", aZoomResetKey[0] ? aZoomResetKey : "—");
		Options.HSplitTop(22.0f, &Row, &Options);
		Ui()->DoLabel(&Row, aLabel, 12.0f, TEXTALIGN_ML, {.m_MaxWidth = Row.w});
	}

	if(Group(Localize("Image"), 390.0f, Options))
	{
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
		Options.HSplitTop(8.0f, nullptr, &Options);
		RenderSettingsGraphics(Options);
	}

	if(Group(Localize("Sound"), 112.0f, Options))
		RenderSettingsSound(Options);

#if defined(CONF_VIDEORECORDER)
	if(Group(Localize("Export"), 80.0f, Options))
	{
		CheckBox(Options, Localize("Show ingame HUD"), g_Config.m_ClVideoShowhud);
		CheckBox(Options, Localize("Show chat"), g_Config.m_ClVideoShowChat);
		CheckBox(Options, Localize("Use sounds"), g_Config.m_ClVideoSndEnable);
		CheckBox(Options, Localize("Pause video rendering when demo playing pause"), g_Config.m_ClVideoPauseWithDemo);
	}
#endif

	if(Group(Localize("Interface"), 24.0f, Options))
		RenderLanguageSelection(Options);

	s_ScrollRegion.End();
}
