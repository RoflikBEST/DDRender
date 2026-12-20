/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/str.h>

#include <engine/shared/config.h>
#include <engine/sound.h>

#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <SDL.h>

#include <string>

void CMenus::RenderSettingsSound(CUIRect MainView)
{
	static const std::string s_InitialDevice = g_Config.m_SndDevice;

	CUIRect Button;
	MainView.HSplitTop(20.0f, &Button, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SndPlaybackEnable, Localize("Enable playback audio"), g_Config.m_SndPlaybackEnable, &Button))
		g_Config.m_SndPlaybackEnable ^= 1;

	MainView.HSplitTop(26.0f, &Button, &MainView);
	Ui()->DoScrollbarOption(&g_Config.m_SndVolume, &g_Config.m_SndVolume, &Button, Localize("Sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, 0u, "%");
	MainView.HSplitTop(26.0f, &Button, &MainView);
	Ui()->DoScrollbarOption(&g_Config.m_SndMapVolume, &g_Config.m_SndMapVolume, &Button, Localize("Map sound volume"), 0, 100, &CUi::ms_LogarithmicScrollbarScale, 0u, "%");

	CUIRect Label, DropDown;
	MainView.HSplitTop(24.0f, &Button, &MainView);
	Button.VSplitMid(&Label, &DropDown, 8.0f);
	Ui()->DoLabel(&Label, Localize("Playback device"), 14.0f, TEXTALIGN_ML);

	static std::vector<std::string> s_vDevices;
	s_vDevices.clear();
	s_vDevices.emplace_back("");
	int SelectedDevice = 0;
	if(SDL_WasInit(SDL_INIT_AUDIO))
	{
		const int NumDevices = SDL_GetNumAudioDevices(0);
		for(int DeviceIndex = 0; DeviceIndex < NumDevices; ++DeviceIndex)
		{
			const char *pName = SDL_GetAudioDeviceName(DeviceIndex, 0);
			if(pName && *pName)
			{
				if(str_comp(pName, g_Config.m_SndDevice) == 0)
					SelectedDevice = s_vDevices.size();
				s_vDevices.emplace_back(pName);
			}
		}
	}
	if(SelectedDevice == 0 && g_Config.m_SndDevice[0])
	{
		SelectedDevice = s_vDevices.size();
		s_vDevices.emplace_back(g_Config.m_SndDevice);
	}

	static std::vector<const char *> s_vpDevices;
	s_vpDevices.clear();
	s_vpDevices.push_back(Localize("System default"));
	for(size_t i = 1; i < s_vDevices.size(); ++i)
		s_vpDevices.push_back(s_vDevices[i].c_str());

	static CUi::SDropDownState s_State;
	static CScrollRegion s_PopupScrollRegion;
	s_State.m_SelectionPopupContext.m_pScrollRegion = &s_PopupScrollRegion;
	const int NewDevice = Ui()->DoDropDown(&DropDown, SelectedDevice, s_vpDevices.data(), s_vpDevices.size(), s_State);
	if(NewDevice >= 0 && NewDevice < static_cast<int>(s_vDevices.size()) && NewDevice != SelectedDevice)
		str_copy(g_Config.m_SndDevice, s_vDevices[NewDevice].c_str());

	m_NeedRestartSound = Sound()->IsSoundEnabled() && s_InitialDevice != g_Config.m_SndDevice;
}
