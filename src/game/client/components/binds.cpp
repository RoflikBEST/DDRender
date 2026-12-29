/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "binds.h"

#include <base/dbg.h>
#include <base/fs.h>
#include <base/io.h>
#include <engine/shared/linereader.h>
#include <charconv>
#include <string>
#include <base/log.h>
#include <base/mem.h>
#include <base/str.h>

#include <engine/client/keyboard.h>
#include <engine/config.h>
#include <engine/console.h>
#include <engine/shared/config.h>

#include <game/client/components/chat.h>
#include <game/client/components/console.h>
#include <game/client/gameclient.h>

static constexpr LOG_COLOR BIND_PRINT_COLOR{255, 255, 204};

bool CBinds::CBindsSpecial::OnInput(const IInput::CEvent &Event)
{
	if((Event.m_Flags & (IInput::FLAG_PRESS | IInput::FLAG_RELEASE)) == 0)
		return false;

	// only handle F and composed F binds
	// do not handle F5 bind while menu is active
	if(((Event.m_Key >= KEY_F1 && Event.m_Key <= KEY_F12) || (Event.m_Key >= KEY_F13 && Event.m_Key <= KEY_F24)) &&
		(Event.m_Key != KEY_F5 || !GameClient()->m_Menus.IsActive()))
	{
		return m_pBinds->OnInput(Event);
	}

	return false;
}

CBinds::CBinds()
{
	mem_zero(m_aapKeyBindings, sizeof(m_aapKeyBindings));
	m_SpecialBinds.m_pBinds = this;
	m_HandlingNewBind = false;
}

CBinds::~CBinds()
{
	UnbindAll();
}

void CBinds::Bind(int KeyId, const char *pStr, bool FreeOnly, int ModifierCombination)
{
	dbg_assert(KeyId >= KEY_FIRST && KeyId < KEY_LAST, "KeyId invalid");
	dbg_assert(ModifierCombination >= KeyModifier::NONE && ModifierCombination < KeyModifier::COMBINATION_COUNT, "ModifierCombination invalid");

	if(FreeOnly && Get(KeyId, ModifierCombination)[0])
		return;

	free(m_aapKeyBindings[ModifierCombination][KeyId]);
	m_aapKeyBindings[ModifierCombination][KeyId] = nullptr;

	char aBindName[128];
	GetKeyBindName(KeyId, ModifierCombination, aBindName, sizeof(aBindName));
	if(!pStr[0])
	{
		log_info_color(BIND_PRINT_COLOR, "binds", "unbound %s", aBindName);
	}
	else
	{
		int Size = str_length(pStr) + 1;
		m_aapKeyBindings[ModifierCombination][KeyId] = (char *)malloc(Size);
		str_copy(m_aapKeyBindings[ModifierCombination][KeyId], pStr, Size);
		log_info_color(BIND_PRINT_COLOR, "binds", "bound %s = %s", aBindName, m_aapKeyBindings[ModifierCombination][KeyId]);
	}
}

int CBinds::GetModifierMask(IInput *pInput)
{
	int Mask = 0;
	static const auto s_aModifierKeys = {
		KEY_LSHIFT,
		KEY_RSHIFT,
		KEY_LCTRL,
		KEY_RCTRL,
		KEY_LALT,
		KEY_RALT,
		KEY_LGUI,
		KEY_RGUI,
	};
	for(const auto Key : s_aModifierKeys)
	{
		if(pInput->KeyIsPressed(Key))
		{
			Mask |= GetModifierMaskOfKey(Key);
		}
	}

	return Mask;
}

int CBinds::GetModifierMaskOfKey(int Key)
{
	switch(Key)
	{
	case KEY_LSHIFT:
	case KEY_RSHIFT:
		return 1 << KeyModifier::SHIFT;
	case KEY_LCTRL:
	case KEY_RCTRL:
		return 1 << KeyModifier::CTRL;
	case KEY_LALT:
	case KEY_RALT:
		return 1 << KeyModifier::ALT;
	case KEY_LGUI:
	case KEY_RGUI:
		return 1 << KeyModifier::GUI;
	default:
		return KeyModifier::NONE;
	}
}

bool CBinds::OnInput(const IInput::CEvent &Event)
{
	if((Event.m_Flags & (IInput::FLAG_PRESS | IInput::FLAG_RELEASE)) == 0)
		return false;

	const int KeyModifierMask = GetModifierMaskOfKey(Event.m_Key);
	const int ModifierMask = GetModifierMask(Input()) & ~KeyModifierMask;

	bool Handled = false;

	if(Event.m_Flags & IInput::FLAG_PRESS)
	{
		// bestclient
		if(Input()->ShiftIsPressed() && !Input()->ModifierIsPressed() && (Event.m_Key == KEY_S || Event.m_Key == KEY_P))
		{
			const bool Chord = Input()->KeyIsPressed(KEY_S) && Input()->KeyIsPressed(KEY_P);
			if(Chord || g_Config.m_BcProfiler)
				return false;
		}
		// bestclient
		auto ActiveBind = std::find_if(m_vActiveBinds.begin(), m_vActiveBinds.end(), [&](const CBindSlot &Bind) {
			return Event.m_Key == Bind.m_Key;
		});
		if(ActiveBind == m_vActiveBinds.end())
		{
			m_HandlingNewBind = true;
			const auto &&OnKeyPress = [&](int Mask) {
				Console()->ExecuteLineStroked(1, m_aapKeyBindings[Mask][Event.m_Key], IConsole::CLIENT_ID_UNSPECIFIED);
				m_vActiveBinds.emplace_back(Event.m_Key, Mask);
			};

			if(m_aapKeyBindings[ModifierMask][Event.m_Key])
			{
				OnKeyPress(ModifierMask);
				Handled = true;
			}
			else if(m_aapKeyBindings[KeyModifier::NONE][Event.m_Key] &&
				ModifierMask != ((1 << KeyModifier::CTRL) | (1 << KeyModifier::SHIFT)) &&
				ModifierMask != ((1 << KeyModifier::GUI) | (1 << KeyModifier::SHIFT)))
			{
				OnKeyPress(KeyModifier::NONE);
				Handled = true;
			}
			m_HandlingNewBind = false;
		}
		else
		{
			// Repeat active bind while key is held down
			// Have to check for nullptr again because the previous execute can unbind itself
			if(m_aapKeyBindings[ActiveBind->m_ModifierMask][ActiveBind->m_Key])
			{
				Console()->ExecuteLineStroked(1, m_aapKeyBindings[ActiveBind->m_ModifierMask][ActiveBind->m_Key], IConsole::CLIENT_ID_UNSPECIFIED);
			}
			Handled = true;
		}
	}

	if(Event.m_Flags & IInput::FLAG_RELEASE)
	{
		const auto &&OnKeyRelease = [&](const CBindSlot &Bind) {
			// Prevent binds from being deactivated while chat, console and menus are open, as these components will
			// still allow key release events to be forwarded to this component, so the active binds can be cleared.
			if(GameClient()->m_Chat.IsActive() ||
				GameClient()->m_GameConsole.IsActive() ||
				GameClient()->m_Menus.IsActive())
			{
				return;
			}
			// Have to check for nullptr again because the previous execute can unbind itself
			if(!m_aapKeyBindings[Bind.m_ModifierMask][Bind.m_Key])
			{
				return;
			}
			Console()->ExecuteLineStroked(0, m_aapKeyBindings[Bind.m_ModifierMask][Bind.m_Key], IConsole::CLIENT_ID_UNSPECIFIED);
		};

		// Release active bind that uses this primary key
		auto ActiveBind = std::find_if(m_vActiveBinds.begin(), m_vActiveBinds.end(), [&](const CBindSlot &Bind) {
			return Event.m_Key == Bind.m_Key;
		});
		if(ActiveBind != m_vActiveBinds.end())
		{
			OnKeyRelease(*ActiveBind);
			m_vActiveBinds.erase(ActiveBind);
			Handled = true;
		}

		// Release all active binds that use this modifier key
		if(KeyModifierMask != KeyModifier::NONE)
		{
			while(true)
			{
				auto ActiveModifierBind = std::find_if(m_vActiveBinds.begin(), m_vActiveBinds.end(), [&](const CBindSlot &Bind) {
					return (Bind.m_ModifierMask & KeyModifierMask) != 0;
				});
				if(ActiveModifierBind == m_vActiveBinds.end())
					break;
				OnKeyRelease(*ActiveModifierBind);
				m_vActiveBinds.erase(ActiveModifierBind);
				Handled = true;
			}
		}
	}

	return Handled;
}

void CBinds::UnbindAll()
{
	for(auto &apKeyBinding : m_aapKeyBindings)
	{
		for(auto &pKeyBinding : apKeyBinding)
		{
			free(pKeyBinding);
			pKeyBinding = nullptr;
		}
	}
}

const char *CBinds::Get(int KeyId, int ModifierCombination) const
{
	dbg_assert(KeyId >= KEY_FIRST && KeyId < KEY_LAST, "KeyId invalid");
	dbg_assert(ModifierCombination >= KeyModifier::NONE && ModifierCombination < KeyModifier::COMBINATION_COUNT, "ModifierCombination invalid");
	return m_aapKeyBindings[ModifierCombination][KeyId] ? m_aapKeyBindings[ModifierCombination][KeyId] : "";
}

const char *CBinds::Get(const CBindSlot &BindSlot) const
{
	return Get(BindSlot.m_Key, BindSlot.m_ModifierMask);
}

void CBinds::GetKey(const char *pBindStr, char *pBuf, size_t BufSize) const
{
	pBuf[0] = '\0';
	for(int Modifier = KeyModifier::NONE; Modifier < KeyModifier::COMBINATION_COUNT; Modifier++)
	{
		for(int KeyId = KEY_FIRST; KeyId < KEY_LAST; KeyId++)
		{
			const char *pBind = Get(KeyId, Modifier);
			if(!pBind[0])
				continue;

			if(str_comp(pBind, pBindStr) == 0)
			{
				GetKeyBindName(KeyId, Modifier, pBuf, BufSize);
				return;
			}
		}
	}
}

void CBinds::SetDefaults()
{
	UnbindAll();

	Bind(KEY_F1, "toggle_local_console");
	Bind(KEY_F2, "toggle_remote_console");
	Bind(KEY_TAB, "+scoreboard");
	Bind(KEY_EQUALS, "+statboard");
	Bind(KEY_F10, "screenshot");

	Bind(KEY_A, "+left");
	Bind(KEY_D, "+right");

	Bind(KEY_SPACE, "+jump");
	Bind(KEY_MOUSE_1, "+fire");
	Bind(KEY_MOUSE_2, "+hook");
	Bind(KEY_LSHIFT, "+emote");
	Bind(KEY_Q, "+bindwheel");
	Bind(KEY_RETURN, "+show_chat; chat all");
	Bind(KEY_RIGHT, "spectate_next");
	Bind(KEY_LEFT, "spectate_previous");
	Bind(KEY_RSHIFT, "+spectate");

	Bind(KEY_1, "+weapon1");
	Bind(KEY_2, "+weapon2");
	Bind(KEY_3, "+weapon3");
	Bind(KEY_4, "+weapon4");
	Bind(KEY_5, "+weapon5");

	Bind(KEY_MOUSE_WHEEL_UP, "+prevweapon");
	Bind(KEY_MOUSE_WHEEL_DOWN, "+nextweapon");

	Bind(KEY_T, "+show_chat; chat all");
	Bind(KEY_Y, "+show_chat; chat team");
	Bind(KEY_U, "+show_chat");
	Bind(KEY_I, "+show_chat; chat all /c ");

	Bind(KEY_F3, "vote yes");
	Bind(KEY_F4, "vote no");

	Bind(KEY_K, "kill");
	Bind(KEY_Q, "say /spec");
	Bind(KEY_P, "say /pause");

	g_Config.m_ClDDRaceBindsSet = 0;
	SetDDRaceBinds(false);
}

void CBinds::OnConsoleInit()
{
	ConfigManager()->RegisterCallback(ConfigSaveCallback, this);

	Console()->Register("bind", "s[key] ?r[command]", CFGFLAG_CLIENT, ConBind, this, "Bind key to execute a command or view keybindings");
	Console()->Register("binds", "?s[key]", CFGFLAG_CLIENT, ConBinds, this, "Print command executed by this keybinding or all binds");
	Console()->Register("unbind", "s[key]", CFGFLAG_CLIENT, ConUnbind, this, "Unbind key");
	Console()->Register("unbindall", "", CFGFLAG_CLIENT, ConUnbindAll, this, "Unbind all keys");

	SetDefaults();
}

void CBinds::ConBind(IConsole::IResult *pResult, void *pUserData)
{
	CBinds *pBinds = (CBinds *)pUserData;
	const char *pBindStr = pResult->GetString(0);
	const CBindSlot BindSlot = pBinds->GetBindSlot(pBindStr);

	if(!BindSlot.m_Key)
	{
		log_info_color(BIND_PRINT_COLOR, "binds", "key %s not found", pBindStr);
		return;
	}

	if(pResult->NumArguments() == 1)
	{
		ConBinds(pResult, pUserData);
		return;
	}

	pBinds->Bind(BindSlot.m_Key, pResult->GetString(1), false, BindSlot.m_ModifierMask);
}

void CBinds::ConBinds(IConsole::IResult *pResult, void *pUserData)
{
	CBinds *pBinds = (CBinds *)pUserData;
	if(pResult->NumArguments() == 1)
	{
		const char *pKeyName = pResult->GetString(0);
		const CBindSlot BindSlot = pBinds->GetBindSlot(pKeyName);
		if(!BindSlot.m_Key)
		{
			log_info_color(BIND_PRINT_COLOR, "binds", "key '%s' not found", pKeyName);
		}
		else
		{
			if(!pBinds->m_aapKeyBindings[BindSlot.m_ModifierMask][BindSlot.m_Key])
			{
				log_info_color(BIND_PRINT_COLOR, "binds", "%s is not bound", pKeyName);
			}
			else
			{
				char *pBuf = pBinds->GetKeyBindCommand(BindSlot.m_ModifierMask, BindSlot.m_Key);
				log_info_color(BIND_PRINT_COLOR, "binds", "%s", pBuf);
				free(pBuf);
			}
		}
	}
	else
	{
		for(int Modifier = KeyModifier::NONE; Modifier < KeyModifier::COMBINATION_COUNT; Modifier++)
		{
			for(int Key = KEY_FIRST; Key < KEY_LAST; Key++)
			{
				if(!pBinds->m_aapKeyBindings[Modifier][Key])
					continue;
				char *pBuf = pBinds->GetKeyBindCommand(Modifier, Key);
				log_info_color(BIND_PRINT_COLOR, "binds", "%s", pBuf);
				free(pBuf);
			}
		}
	}
}

void CBinds::ConUnbind(IConsole::IResult *pResult, void *pUserData)
{
	CBinds *pBinds = (CBinds *)pUserData;
	const char *pKeyName = pResult->GetString(0);
	const CBindSlot BindSlot = pBinds->GetBindSlot(pKeyName);

	if(!BindSlot.m_Key)
	{
		log_info_color(BIND_PRINT_COLOR, "binds", "key %s not found", pKeyName);
		return;
	}

	pBinds->Bind(BindSlot.m_Key, "", false, BindSlot.m_ModifierMask);
}

void CBinds::ConUnbindAll(IConsole::IResult *pResult, void *pUserData)
{
	CBinds *pBinds = (CBinds *)pUserData;
	pBinds->UnbindAll();
}

CBindSlot CBinds::GetBindSlot(const char *pBindString) const
{
	int ModifierMask = KeyModifier::NONE;
	char aMod[32];
	aMod[0] = '\0';
	const char *pKey = str_next_token(pBindString, "+", aMod, sizeof(aMod));
	while(aMod[0] && *(pKey))
	{
		if(!str_comp_nocase(aMod, "shift"))
			ModifierMask |= (1 << KeyModifier::SHIFT);
		else if(!str_comp_nocase(aMod, "ctrl"))
			ModifierMask |= (1 << KeyModifier::CTRL);
		else if(!str_comp_nocase(aMod, "alt"))
			ModifierMask |= (1 << KeyModifier::ALT);
		else if(!str_comp_nocase(aMod, "gui"))
			ModifierMask |= (1 << KeyModifier::GUI);
		else
			return EMPTY_BIND_SLOT;

		if(str_find(pKey + 1, "+"))
		{
			pKey = str_next_token(pKey + 1, "+", aMod, sizeof(aMod));
			if(pKey == nullptr)
				return EMPTY_BIND_SLOT;
		}
		else
			break;
	}
	int Key = Input()->FindKeyByName(ModifierMask == KeyModifier::NONE ? aMod : pKey + 1);
	if(Key == KEY_ESCAPE)
	{
		// Binding to Escape key is not supported
		Key = KEY_UNKNOWN;
	}
	return {Key, ModifierMask};
}

const char *CBinds::GetModifierName(int Modifier)
{
	switch(Modifier)
	{
	case KeyModifier::SHIFT:
		return "shift";
	case KeyModifier::CTRL:
		return "ctrl";
	case KeyModifier::ALT:
		return "alt";
	case KeyModifier::GUI:
		return "gui";
	default:
		dbg_assert_failed("Modifier invalid: %d", Modifier);
	}
}

void CBinds::GetKeyBindName(int Key, int ModifierMask, char *pBuf, size_t BufSize) const
{
	pBuf[0] = '\0';
	for(int Modifier = KeyModifier::CTRL; Modifier < KeyModifier::COUNT; Modifier++)
	{
		if(ModifierMask & (1 << Modifier))
		{
			str_append(pBuf, GetModifierName(Modifier), BufSize);
			str_append(pBuf, "+", BufSize);
		}
	}
	str_append(pBuf, KeyName(Key), BufSize);
}

char *CBinds::GetKeyBindCommand(int ModifierCombination, int Key) const
{
	char aBindName[128];
	GetKeyBindName(Key, ModifierCombination, aBindName, sizeof(aBindName));
	// worst case the str_escape can double the string length
	int Size = str_length(m_aapKeyBindings[ModifierCombination][Key]) * 2 + str_length(aBindName) + 16;
	auto *pBuf = static_cast<char *>(malloc(Size));
	str_format(pBuf, Size, "bind %s \"", aBindName);
	char *pDst = pBuf + str_length(pBuf);
	// process the string. we need to escape some characters
	str_escape(&pDst, m_aapKeyBindings[ModifierCombination][Key], pBuf + Size);
	str_append(pBuf, "\"", Size);
	return pBuf;
}

void CBinds::ConfigSaveCallback(IConfigManager *pConfigManager, void *pUserData)
{
	CBinds *pSelf = (CBinds *)pUserData;

	pConfigManager->WriteLine("unbindall");
	for(int Modifier = KeyModifier::NONE; Modifier < KeyModifier::COMBINATION_COUNT; Modifier++)
	{
		for(int Key = KEY_FIRST; Key < KEY_LAST; Key++)
		{
			if(!pSelf->m_aapKeyBindings[Modifier][Key])
				continue;
			char *pBuf = pSelf->GetKeyBindCommand(Modifier, Key);
			pConfigManager->WriteLine(pBuf);
			free(pBuf);
		}
	}
}

// DDRace

// Read the config writer's quoted fields as data, never as console input.
static bool ReadControlToken(const char *&p, std::string &Out)
{
	p = str_skip_whitespaces_const(p);
	Out.clear();
	if(!*p)
		return false;
	if(*p != '"')
	{
		while(*p && *p != ' ' && *p != '\t')
			Out += *p++;
		return true;
	}
	++p;
	while(*p && *p != '"')
	{
		if(*p == '\\' && (p[1] == '\\' || p[1] == '"'))
			++p;
		Out += *p++;
	}
	if(!*p)
		return false;
	++p;
	return true;
}

static bool ParseControlNumber(const std::string &Text, int &Value)
{
	const char *pEnd = Text.data() + Text.size();
	const auto Result = std::from_chars(Text.data(), pEnd, Value);
	return Result.ec == std::errc() && Result.ptr == pEnd;
}

template<typename F>
static void SyncDemoControls(CGameClient *pGame, F ApplyBind)
{
	char aDir[IO_MAX_PATH_LENGTH];
	if(fs_storage_path("DDNet", aDir, sizeof(aDir)))
		return;
	struct CControl
	{
		const char *m_pName;
		int *m_pValue;
		int m_Min, m_Max;
	};
	const CControl aControls[] = {
		{"cl_demo_keyboard_shortcuts", &g_Config.m_ClDemoKeyboardShortcuts, 0, 1},
		{"cl_spectator_mouseclicks", &g_Config.m_ClSpectatorMouseclicks, 0, 1},
		{"cl_spec_cursor", &g_Config.m_ClSpecCursor, 0, 1},
		{"cl_spec_auto_sync", &g_Config.m_ClSpecAutoSync, 0, 1},
		{"cl_mouse_deadzone", &g_Config.m_ClMouseDeadzone, 0, 3000},
		{"cl_mouse_followfactor", &g_Config.m_ClMouseFollowfactor, 0, 200},
		{"cl_mouse_max_distance", &g_Config.m_ClMouseMaxDistance, 0, 5000},
		{"cl_mouse_min_distance", &g_Config.m_ClMouseMinDistance, 0, 5000},
		{"cl_smooth_spectating_time", &g_Config.m_ClSmoothSpectatingTime, 0, 5000},
		// Zoom and easing belong to the local demo editor. Keep importing the input bindings.
		{"cl_limit_max_zoom_level", &g_Config.m_ClLimitMaxZoomLevel, 0, 1},
		{"inp_mousesens", &g_Config.m_InpMousesens, 1, 100000},
		{"ui_mousesens", &g_Config.m_UiMousesens, 1, 100000},
		{"inp_translated_keys", &g_Config.m_InpTranslatedKeys, 0, 1},
		{"inp_ignored_modifiers", &g_Config.m_InpIgnoredModifiers, 0, 65536},
		{"inp_controller_enable", &g_Config.m_InpControllerEnable, 0, 1},
		{"inp_controller_sens", &g_Config.m_InpControllerSens, 1, 100000},
		{"inp_controller_x", &g_Config.m_InpControllerX, 0, 12},
		{"inp_controller_y", &g_Config.m_InpControllerY, 0, 12},
		{"inp_controller_absolute", &g_Config.m_InpControllerAbsolute, 0, 1},
		{"inp_controller_tolerance", &g_Config.m_InpControllerTolerance, 0, 50},
		{"ui_controller_sens", &g_Config.m_UiControllerSens, 1, 100000},
		{"bc_freeview_numpad", &g_Config.m_BcFreeviewNumpad, 0, 1},
		{"bc_freeview_speed", &g_Config.m_BcFreeviewSpeed, 1, 1000},
		{"bc_freeview_smoothness", &g_Config.m_BcFreeviewSmoothness, 1, 100},
		{"bc_cinematic_camera", &g_Config.m_BcCinematicCamera, 0, 1},
		{"bc_cinematic_camera_strength", &g_Config.m_BcCinematicCameraStrength, 0, 100},
		{"bc_camera_drift_amount", &g_Config.m_BcCameraDriftAmount, 1, 200},
		{"bc_camera_drift_reverse", &g_Config.m_BcCameraDriftReverse, 0, 1},
		{"bc_dynamic_camera_strength", &g_Config.m_BcDynamicCameraStrength, 1, 30},
		{"bc_dynamic_camera_speed", &g_Config.m_BcDynamicCameraSpeed, 1, 10},
		{"tc_cursor_in_spec_alpha", &g_Config.m_TcRenderCursorSpecAlpha, 0, 100},
		{"tc_cursor_scale", &g_Config.m_TcCursorScale, 0, 500},
	};
	bool Wheel = false;
	bool Actions = false;
	for(const char *pFile : {"settings_ddnet.cfg", "settings_tclient.cfg", "settings_BestClient.cfg"})
	{
		char aPath[IO_MAX_PATH_LENGTH];
		str_format(aPath, sizeof(aPath), "%s/%s", aDir, pFile);
		CLineReader Reader;
		if(!Reader.OpenFile(io_open(aPath, IOFLAG_READ)))
			continue;
		if(str_comp(pFile, "settings_ddnet.cfg") == 0)
			g_Config.m_ClDemoKeyboardShortcuts = 1; // Default values are omitted by the writer.
		int Binds = 0, Controls = 0;
		std::string Key, Arg, Value;
		while(const char *p = Reader.Get())
		{
			if(!ReadControlToken(p, Key))
				continue;
			if(Key == "unbindall" && !*str_skip_whitespaces_const(p))
			{
				pGame->m_Binds.UnbindAll();
				continue;
			}
			if(!ReadControlToken(p, Arg))
				continue;
			if(Key == "bind" || Key == "unbind")
			{
				Value.clear();
				if(Key == "bind" && !ReadControlToken(p, Value))
					continue;
				if(!*str_skip_whitespaces_const(p) && ApplyBind(Arg.c_str(), Value.c_str()))
					++Binds;
			}
			else if(Key == "add_bindwheel" || Key == "bindwheel" || Key == "fa" || Key == "add_fa")
			{
				const bool IsWheel = Key == "add_bindwheel" || Key == "bindwheel";
				const bool Indexed = Key == "fa" || Key == "bindwheel";
				int Index = -1;
				if(Indexed && (!ParseControlNumber(Arg, Index) || Index < 0 ||
					Index >= (IsWheel ? (int)BINDWHEEL_MAX_BINDS : (int)FAST_ACTIONS_FIXED_SLOTS) || !ReadControlToken(p, Arg)))
					continue;
				if(!ReadControlToken(p, Value) || *str_skip_whitespaces_const(p))
					continue;
				auto Store = [&](auto &Component, bool &Started) {
					if(!Started)
						Component.RemoveAllBinds();
					Started = true;
					if(!Indexed)
						Component.AddBind(Arg.c_str(), Value.c_str());
					else
					{
						auto &v = Component.m_vBinds;
						if(v.size() <= (size_t)Index)
							v.resize(Index + 1);
						str_copy(v[Index].m_aName, Arg.c_str());
						str_copy(v[Index].m_aCommand, Value.c_str());
					}
				};
				if(IsWheel)
					Store(pGame->m_BindWheel, Wheel);
				else
					Store(pGame->m_FastActions, Actions);
				++Controls;
			}
			else
			{
				int Number;
				if(*str_skip_whitespaces_const(p) || !ParseControlNumber(Arg, Number))
					continue;
				for(const auto &Entry : aControls)
					if(Key == Entry.m_pName && Number >= Entry.m_Min && Number <= Entry.m_Max)
					{
						*Entry.m_pValue = Number;
						++Controls;
						break;
					}
			}
		}
		log_info("ddrender", "%s: synchronized %d control settings and %d binds", pFile, Controls, Binds);
	}
}


void CBinds::SetDDRaceBinds(bool FreeOnly)
{
	if(g_Config.m_ClDDRaceBindsSet < 1)
	{
		Bind(KEY_KP_PLUS, "zoom+", FreeOnly);
		Bind(KEY_KP_MINUS, "zoom-", FreeOnly);
		Bind(KEY_KP_MULTIPLY, "zoom", FreeOnly);
		Bind(KEY_PAUSE, "say /pause", FreeOnly);
		Bind(KEY_UP, "+jump", FreeOnly);
		Bind(KEY_LEFT, "+left", FreeOnly);
		Bind(KEY_RIGHT, "+right", FreeOnly);
		Bind(KEY_LEFTBRACKET, "+prevweapon", FreeOnly);
		Bind(KEY_RIGHTBRACKET, "+nextweapon", FreeOnly);
		Bind(KEY_C, "say /rank", FreeOnly);
		Bind(KEY_V, "say /info", FreeOnly);
		Bind(KEY_B, "say /top5", FreeOnly);
		Bind(KEY_S, "+showhookcoll", FreeOnly);
		Bind(KEY_X, "toggle cl_dummy 0 1", FreeOnly);
		Bind(KEY_H, "toggle cl_dummy_hammer 0 1", FreeOnly);
		Bind(KEY_SLASH, "+show_chat; chat all /", FreeOnly);
		Bind(KEY_KP_0, "say /emote normal 999999", FreeOnly);
		Bind(KEY_KP_1, "say /emote happy 999999", FreeOnly);
		Bind(KEY_KP_2, "say /emote angry 999999", FreeOnly);
		Bind(KEY_KP_3, "say /emote pain 999999", FreeOnly);
		Bind(KEY_KP_4, "say /emote surprise 999999", FreeOnly);
		Bind(KEY_KP_5, "say /emote blink 999999", FreeOnly);
		Bind(KEY_MINUS, "spectate_previous", FreeOnly);
		Bind(KEY_EQUALS, "spectate_next", FreeOnly);
	}

	if(g_Config.m_ClDDRaceBindsSet < 2)
	{
		const bool DontModifySpectate = FreeOnly && str_comp(Get(KEY_MOUSE_3, KeyModifier::NONE), "+spectate") != 0;
		Bind(KEY_MOUSE_3, "toggle_scoreboard_cursor; +spectate", DontModifySpectate);
		Bind(KEY_LALT, "toggle_scoreboard_cursor", FreeOnly);
	}

	if(g_Config.m_ClDDRaceBindsSet < 3)
	{
		Bind(KEY_W, "+jump", FreeOnly);
	}

	g_Config.m_ClDDRaceBindsSet = 3;
	// Only the startup pass follows local config loading. Do not override a manual reset.
	if(FreeOnly)
		SyncDemoControls(GameClient(), [this](const char *pKey, const char *pAction) {
			const auto Slot = GetBindSlot(pKey);
			if(!Slot.m_Key)
				return false;
			Bind(Slot.m_Key, pAction, false, Slot.m_ModifierMask);
			return true;
		});
}
