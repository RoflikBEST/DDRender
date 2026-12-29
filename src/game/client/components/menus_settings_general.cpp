/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/str.h>

#include <engine/shared/config.h>
#include <engine/storage.h>

#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/components/menu_background.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/localization.h>

#include <algorithm>

void CMenus::RenderSettingsGeneral(CUIRect MainView)
{
	constexpr float Gap = 10.0f;
	constexpr float Padding = 8.0f;
	constexpr float HeaderHeight = 24.0f;
	constexpr float PanelInset = 2.0f * Padding + HeaderHeight;

	CUIRect Left, Right, Footer;
	MainView.HSplitBottom(24.0f, &MainView, &Footer);
	MainView.HSplitBottom(Gap, &MainView, nullptr);
	MainView.VSplitMid(&Left, &Right, Gap);

	// Fit all controls at maximum UI scale. Keep both lists independently scrollable.
	const float RowHeight = std::min(23.0f, (MainView.h - Gap - 2.0f * PanelInset) / 15.0f);
	auto Panel = [&](CUIRect Rect, const char *pTitle) {
		BestClientUiTheme::DrawUiBlock(&Rect, IGraphics::CORNER_ALL, 8.0f);
		Rect.Margin(Padding, &Rect);
		CUIRect Header;
		Rect.HSplitTop(HeaderHeight, &Header, &Rect);
		Ui()->DoLabel(&Header, pTitle, 16.0f, TEXTALIGN_ML);
		return Rect;
	};

	CUIRect Camera, Demos, Background, Language, Theme;
	Left.HSplitTop(PanelInset + 8.0f * RowHeight, &Camera, &Left);
	Left.HSplitTop(Gap, nullptr, &Demos);
	Right.HSplitTop(PanelInset + 6.0f * RowHeight, &Background, &Right);
	Right.HSplitTop(Gap, nullptr, &Right);
	Right.HSplitMid(&Language, &Theme, Gap);

	Camera = Panel(Camera, Localize("Camera"));
	CUIRect Button;
	Camera.HSplitTop(RowHeight, &Button, &Camera);
	const bool Dyncam = g_Config.m_ClDyncam || g_Config.m_ClMouseFollowfactor > 0;
	if(DoButton_CheckBox(&g_Config.m_ClDyncam, Localize("Dynamic Camera"), Dyncam, &Button))
	{
		g_Config.m_ClDyncam = !Dyncam;
		if(Dyncam)
			g_Config.m_ClMouseFollowfactor = 0;
	}

	Camera.HSplitTop(RowHeight, &Button, &Camera);
	if(DoButton_CheckBox(&g_Config.m_ClDyncamSmoothness, Localize("Smooth Dynamic Camera"), g_Config.m_ClDyncamSmoothness, &Button))
	{
		g_Config.m_ClDyncamSmoothness = g_Config.m_ClDyncamSmoothness ? 0 : 50;
		if(g_Config.m_ClDyncamSmoothness)
			g_Config.m_ClDyncamStabilizing = 50;
	}
	DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_BcDynamicCamera, Localize("Camera tilt"), &g_Config.m_BcDynamicCamera, &Camera, RowHeight);
	Camera.HSplitTop(RowHeight, &Button, &Camera);
	Ui()->DoScrollbarOption(&g_Config.m_BcDynamicCameraStrength, &g_Config.m_BcDynamicCameraStrength, &Button, BcLocalize("Tilt strength"), 1, 30);
	Camera.HSplitTop(RowHeight, &Button, &Camera);
	Ui()->DoScrollbarOption(&g_Config.m_BcDynamicCameraSpeed, &g_Config.m_BcDynamicCameraSpeed, &Button, BcLocalize("Tilt speed"), 1, 10);
	Camera.HSplitTop(RowHeight, &Button, &Camera);
	if(Ui()->DoScrollbarOption(&g_Config.m_ClDefaultZoom, &g_Config.m_ClDefaultZoom, &Button, Localize("Zoom level"), -13, 34))
		GameClient()->m_Camera.SetZoom(CCamera::ZoomStepsToValue(g_Config.m_ClDefaultZoom - 10), g_Config.m_ClSmoothZoomTime, true);
	Camera.HSplitTop(RowHeight, &Button, &Camera);
	Ui()->DoScrollbarOption(&g_Config.m_ClSmoothZoomTime, &g_Config.m_ClSmoothZoomTime, &Button, Localize("Zoom duration"), 0, 5000, &CUi::ms_LinearScrollbarScale, 0u, " ms");
	Camera.HSplitTop(RowHeight, &Button, &Camera);
	Ui()->DoScrollbarOption(&g_Config.m_ClMouseMaxDistance, &g_Config.m_ClMouseMaxDistance, &Button, Localize("Cursor range"), 1, 1000);

	RenderDemoOptions(Panel(Demos, Localize("Demos")), RowHeight);
	RenderBackgroundOptions(Panel(Background, Localize("Background")), RowHeight);
	RenderLanguageSelection(Panel(Language, Localize("Language")));
	RenderThemeSelection(Panel(Theme, Localize("Theme")));

	CUIRect Scale, Import;
	Footer.VSplitMid(&Scale, &Import, Gap);
	Scale.VMargin(Padding, &Scale);
	Ui()->DoScrollbarOption(&g_Config.m_UiScale, &g_Config.m_UiScale, &Scale, BcLocalize("UI scale"), 50, 110, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_DELAYUPDATE, "%");
	static CButtonContainer s_Import;
	if(DoButton_Menu(&s_Import, Localize("Import settings"), 0, &Import))
		ShowSettingsImport(false);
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
	const float RowHeight = MainView.h / std::max(1, round_to_int(MainView.h / 20.0f));
	s_ListBox.DoStart(RowHeight, vThemes.size(), 1, 3, SelectedTheme, &MainView);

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
			str_copy(aName, Localize("No theme"));
		else if(str_comp(Theme.m_Name.c_str(), "auto") == 0)
			str_copy(aName, Localize("Seasons"));
		else if(str_comp(Theme.m_Name.c_str(), "rand") == 0)
			str_copy(aName, Localize("Random theme"));
		else if(Theme.m_HasDay && Theme.m_HasNight)
			str_copy(aName, Theme.m_Name.c_str());
		else if(Theme.m_HasDay && !Theme.m_HasNight)
			str_format(aName, sizeof(aName), "%s (day)", Theme.m_Name.c_str());
		else if(!Theme.m_HasDay && Theme.m_HasNight)
			str_format(aName, sizeof(aName), "%s (night)", Theme.m_Name.c_str());
		else // generic
			str_copy(aName, Theme.m_Name.c_str());

		Ui()->DoLabel(&Label, aName, 16.0f * CUi::ms_FontmodHeight, TEXTALIGN_ML, {.m_MaxWidth = Label.w, .m_EllipsisAtEnd = true});
	}

	SelectedTheme = s_ListBox.DoEnd();

	if(OldSelected != SelectedTheme && SelectedTheme >= 0 && SelectedTheme < (int)vThemes.size())
	{
		const CTheme &Theme = vThemes[SelectedTheme];
		str_copy(g_Config.m_ClMenuMap, Theme.m_Name.c_str());
		GameClient()->m_MenuBackground.LoadMenuBackground(Theme.m_HasDay, Theme.m_HasNight);
	}
}
