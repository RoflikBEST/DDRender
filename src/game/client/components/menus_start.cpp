/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus_start.h"

#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/textrender.h>

#include <game/client/components/console.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/localization.h>

#include <algorithm>

void CMenusStart::RenderStartMenu(CUIRect MainView)
{
	MainView.Draw(ColorRGBA(0.03f, 0.05f, 0.08f, 0.48f), IGraphics::CORNER_NONE, 0.0f);

	const float Width = std::min(MainView.w, 350.0f);
	const float Height = 250.0f;
	CUIRect Card{MainView.x + (MainView.w - Width) * 0.5f, MainView.y + (MainView.h - Height) * 0.5f, Width, Height};
	Card.Draw(ColorRGBA(0.03f, 0.06f, 0.10f, 0.96f), IGraphics::CORNER_ALL, 14.0f);
	Card.Margin(24.0f, &Card);

	CUIRect Title, Demos, Settings, Hint;
	Card.HSplitTop(48.0f, &Title, &Card);
	Ui()->DoLabel(&Title, "DDRender", 39.0f, TEXTALIGN_MC, {.m_MaxWidth = Title.w});
	Card.HSplitTop(20.0f, nullptr, &Card);
	Card.HSplitTop(48.0f, &Demos, &Card);
	Card.HSplitTop(8.0f, nullptr, &Card);
	Card.HSplitTop(34.0f, &Settings, &Card);
	Card.HSplitTop(12.0f, nullptr, &Hint);

	const bool Hotkeys = !GameClient()->m_GameConsole.IsActive() && !Input()->ModifierIsPressed();
	CMenus &Menus = GameClient()->m_Menus;
	static CButtonContainer s_DemosButton;
	if(Menus.DoButton_Menu(&s_DemosButton, Localize("Demos"), 0, &Demos, 0.18f, ColorRGBA(0.13f, 0.37f, 0.61f, 1.0f)) ||
		(Hotkeys && (Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) || Input()->KeyPress(KEY_D))))
	{
		Menus.SetMenuPage(CMenus::PAGE_DEMOS);
		return;
	}
	Ui()->DoToolTip(&s_DemosButton, &Demos, Localize("Enter or D"));

	static CButtonContainer s_SettingsButton;
	if(Menus.DoButton_Menu(&s_SettingsButton, Localize("Settings"), 0, &Settings, 0.24f, ColorRGBA(0.18f, 0.24f, 0.32f, 1.0f)) ||
		(Hotkeys && Input()->KeyPress(KEY_S)))
	{
		Menus.SetMenuPage(CMenus::PAGE_SETTINGS);
		return;
	}
	Ui()->DoToolTip(&s_SettingsButton, &Settings, Localize("S"));

	SLabelProperties HintProperties;
	HintProperties.SetColor(ColorRGBA(0.76f, 0.83f, 0.92f, 1.0f));
	Ui()->DoLabel(&Hint, Localize("Esc to quit"), 11.0f, TEXTALIGN_MC, HintProperties);
	if(Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
		Menus.PopupConfirm(Localize("Quit"), Localize("Are you sure that you want to quit?"), Localize("Yes"), Localize("No"), &CMenus::ConfirmQuit);
}
