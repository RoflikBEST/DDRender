/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/str.h>

#include <game/client/gameclient.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

void CMenus::RenderLanguageSelection(CUIRect MainView)
{
	const auto &vLanguages = g_Localization.Languages();
	if(vLanguages.empty())
		return;

	CUIRect Label, DropDown;
	MainView.VSplitMid(&Label, &DropDown, 8.0f);
	Ui()->DoLabel(&Label, Localize("Language"), 14.0f, TEXTALIGN_ML);

	static std::vector<const char *> s_vpLanguages;
	s_vpLanguages.clear();
	int SelectedLanguage = 0;
	for(const auto &Language : vLanguages)
	{
		if(str_comp(g_Config.m_ClLanguagefile, Language.m_Filename.c_str()) == 0)
			SelectedLanguage = s_vpLanguages.size();
		s_vpLanguages.push_back(Language.m_Name.c_str());
	}
	static CUi::SDropDownState s_State;
	static CScrollRegion s_PopupScrollRegion;
	s_State.m_SelectionPopupContext.m_pScrollRegion = &s_PopupScrollRegion;
	const int NewLanguage = Ui()->DoDropDown(&DropDown, SelectedLanguage, s_vpLanguages.data(), s_vpLanguages.size(), s_State);
	if(NewLanguage != SelectedLanguage)
	{
		str_copy(g_Config.m_ClLanguagefile, vLanguages[NewLanguage].m_Filename.c_str());
		GameClient()->OnLanguageChange();
	}
}
