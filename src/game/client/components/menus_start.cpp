/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus_start.h"

#include <engine/gfx/image_manipulation.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/storage.h>

#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/localization.h>

#include <algorithm>

void CMenusStart::LoadButtonImage(const char *pPath, CButtonImage &Image)
{
	CImageInfo Pixels;
	if(!Graphics()->LoadPng(Pixels, pPath, IStorage::TYPE_ALL))
		return;

	Image.m_Color = Graphics()->LoadTextureRaw(Pixels, 0, pPath);
	ConvertToGrayscale(Pixels);
	Image.m_Gray = Graphics()->LoadTextureRawMove(Pixels, 0, pPath);
}

void CMenusStart::LoadButtonImages()
{
	LoadButtonImage("menuimages/demos.png", m_DemoImage);
	LoadButtonImage("menuimages/settings.png", m_SettingsImage);
}

bool CMenusStart::DoButton(CButtonContainer &Button, const char *pLabel, const CUIRect &Rect, const CButtonImage *pImage)
{
	Rect.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f * Ui()->ButtonColorMul(&Button)), IGraphics::CORNER_ALL, 10.0f);

	CUIRect Label = Rect;
	if(pImage && pImage->m_Color.IsValid() && pImage->m_Gray.IsValid())
	{
		CUIRect Image;
		Rect.VSplitRight(std::min(Rect.h * 4.0f, Rect.w * 0.5f), &Label, &Image);
		Graphics()->TextureSet(Ui()->HotItem() == &Button ? pImage->m_Color : pImage->m_Gray);
		Graphics()->WrapClamp();
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
		IGraphics::CQuadItem Quad(Image.x, Image.y, Image.w, Image.h);
		Graphics()->QuadsDrawTL(&Quad, 1);
		Graphics()->QuadsEnd();
		Graphics()->WrapNormal();
	}

	Label.HMargin(2.0f, &Label);
	Label.HMargin(Label.h * 0.25f, &Label);
	Ui()->DoLabel(&Label, pLabel, Label.h * CUi::ms_FontmodHeight, TEXTALIGN_MC, {.m_MaxWidth = Label.w});
	return Ui()->DoButtonLogic(&Button, 0, &Rect, BUTTONFLAG_LEFT);
}

void CMenusStart::RenderStartMenu(CUIRect MainView)
{
	CUIRect Menu, Demos, Settings, Quit;
	MainView.VMargin(std::max(0.0f, (MainView.w - 380.0f) * 0.5f), &Menu);
	Menu.HSplitBottom(15.0f, &Menu, nullptr);
	Menu.HSplitBottom(40.0f, &Menu, &Quit);
	Menu.HSplitBottom(100.0f, &Menu, nullptr);
	Menu.HSplitBottom(40.0f, &Menu, &Settings);
	Menu.HSplitBottom(5.0f, &Menu, nullptr);
	Menu.HSplitBottom(40.0f, nullptr, &Demos);

	const bool Hotkeys = !GameClient()->m_GameConsole.IsActive() && !Input()->ShiftIsPressed() && !Input()->ModifierIsPressed() && !Input()->AltIsPressed();
	CMenus &Menus = GameClient()->m_Menus;
	static CButtonContainer s_DemosButton, s_SettingsButton, s_QuitButton;

	if(DoButton(s_DemosButton, Localize("Demos"), Demos, &m_DemoImage) ||
		(Hotkeys && (Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) || Input()->KeyPress(KEY_D))))
		Menus.SetMenuPage(CMenus::PAGE_DEMOS);
	else if(DoButton(s_SettingsButton, Localize("Settings"), Settings, &m_SettingsImage) || (Hotkeys && Input()->KeyPress(KEY_S)))
		Menus.SetMenuPage(CMenus::PAGE_SETTINGS);
	else if(DoButton(s_QuitButton, Localize("Quit"), Quit) ||
		Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE) || (Hotkeys && Input()->KeyPress(KEY_Q)))
		Menus.PopupConfirm(Localize("Quit"), Localize("Are you sure that you want to quit?"), Localize("Yes"), Localize("No"), &CMenus::ConfirmQuit);
}
