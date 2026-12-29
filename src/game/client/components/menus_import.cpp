#include "menus.h"

#include <base/fs.h>
#include <base/io.h>
#include <base/log.h>

#include <engine/config.h>
#include <engine/shared/linereader.h>

#include <game/client/gameclient.h>
#include <game/localization.h>

#include <algorithm>
#include <charconv>

namespace
{
constexpr int ALL_SOURCES = -1;
constexpr int NO_SOURCE = -2;
constexpr const char *s_apClients[] = {"DDNet", "TClient", "BestClient"};
constexpr const char *s_apFiles[] = {"settings_ddnet.cfg", "settings_tclient.cfg", "settings_BestClient.cfg"};

bool IsSharedInputOrScale(const std::string &Key)
{
	return Key == "ui_mousesens" || Key == "inp_mousesens" || Key == "cl_dyncam_mousesens" ||
		Key == "ui_controller_sens" || Key == "inp_controller_sens" || str_startswith(Key.c_str(), "cl_mouse_") ||
		Key == "ui_scale" || Key == "bc_scoreboard_scale" || Key == "bc_wheel_scale";
}
} // namespace

void CMenus::ShowSettingsImport(bool Automatic)
{
	static_assert(std::size(s_apFiles) == std::size(s_apClients));
	static_assert(std::size(s_apFiles) == std::tuple_size_v<decltype(m_aImportPaths)>);
	m_aImportPaths.fill({});
	char aDir[IO_MAX_PATH_LENGTH];
	bool Found = false;
	if(!fs_storage_path("DDNet", aDir, sizeof(aDir)))
	{
		for(size_t i = 0; i < m_aImportPaths.size(); ++i)
		{
			const std::string Path = std::string(aDir) + "/" + s_apFiles[i];
			if(fs_is_file(Path.c_str()))
			{
				m_aImportPaths[i] = Path;
				Found = true;
			}
		}
	}
	if(Found)
		m_Popup = POPUP_IMPORT_SETTINGS;
	else if(!Automatic)
		PopupMessage(Localize("Import settings"), Localize("No compatible settings found in the DDNet folder."), Localize("Ok"));
}

int CMenus::ImportSettings(int Source)
{
	struct CField
	{
		const char *m_pName;
		int *m_pInt;
		unsigned *m_pColor;
		long long m_Min, m_Max;
	};
	static const CField s_aFields[] = {
#define SET_CONFIG_DOMAIN(Domain)
#define MACRO_CONFIG_INT(Name, Script, Def, Min, Max, Flags, Desc) {#Script, &g_Config.m_##Name, nullptr, Min, Max},
#define MACRO_CONFIG_COL(Name, Script, Def, Flags, Desc) {#Script, nullptr, &g_Config.m_##Name, 0, 0xffffffffLL},
#define MACRO_CONFIG_STR(Name, Script, Len, Def, Flags, Desc)
#include <engine/shared/config_includes.h>
#undef MACRO_CONFIG_INT
#undef MACRO_CONFIG_COL
#undef MACRO_CONFIG_STR
#undef SET_CONFIG_DOMAIN
	};
	int Imported = 0;
	// These assets were already loaded before the user made a selection.
	const std::string OldGame = g_Config.m_ClAssetGame;
	const std::string OldEmoticons = g_Config.m_ClAssetEmoticons;
	const std::string OldParticles = g_Config.m_ClAssetParticles;
	const std::string OldHud = g_Config.m_ClAssetHud;
	const std::string OldExtras = g_Config.m_ClAssetExtras;
	const std::string OldEntities = g_Config.m_ClAssetsEntities;
	const std::string OldCursor = g_Config.m_ClAssetCursor;
	const std::string OldArrow = g_Config.m_ClAssetArrow;
	const std::string OldSound = g_Config.m_SndPack;

	for(int i = 0; i < (int)m_aImportPaths.size(); ++i)
	{
		// Both forks store common input and size preferences in settings_ddnet.cfg.
		const bool SharedOnly = Source != ALL_SOURCES && Source != i;
		if(m_aImportPaths[i].empty() || (SharedOnly && i != 0))
			continue;
		CLineReader Reader;
		if(!Reader.OpenFile(io_open(m_aImportPaths[i].c_str(), IOFLAG_READ)))
			continue;
		while(const char *pLine = Reader.Get())
		{
			const char *pSpace = str_find(pLine, " ");
			if(!pSpace)
				continue;
			const std::string Key(pLine, pSpace);
			const bool Shared = IsSharedInputOrScale(Key);
			if(SharedOnly && !Shared)
				continue;
			const char *pValue = str_skip_whitespaces_const(pSpace);
			const char *pEnd = pValue + str_length(pValue);
			if(pEnd - pValue >= 2 && *pValue == '"' && pEnd[-1] == '"')
			{
				const std::string Value(pValue + 1, pEnd - 1);
				if(Value.find_first_of("/\\\":;") != std::string::npos || Value == "." || Value == "..")
					continue;
				auto Copy = [&](const char *pKey, auto &Dest) {
					if(Key == pKey && Value.size() < sizeof(Dest))
					{
						str_copy(Dest, Value.c_str());
						++Imported;
					}
				};
				Copy("cl_asset_game", g_Config.m_ClAssetGame);
				Copy("cl_asset_emoticons", g_Config.m_ClAssetEmoticons);
				Copy("cl_asset_particles", g_Config.m_ClAssetParticles);
				Copy("cl_asset_hud", g_Config.m_ClAssetHud);
				Copy("cl_asset_extras", g_Config.m_ClAssetExtras);
				Copy("cl_assets_entities", g_Config.m_ClAssetsEntities);
				Copy("cl_asset_cursor", g_Config.m_ClAssetCursor);
				Copy("cl_asset_arrow", g_Config.m_ClAssetArrow);
				Copy("snd_pack", g_Config.m_SndPack);
				Copy("player_skin", g_Config.m_ClPlayerSkin);
				Copy("bc_frozen_skin", g_Config.m_BcFrozenSkin);
				continue;
			}
			bool Visual = Shared;
			for(const char *pPrefix : {"bc_menu_ui_", "cl_nameplates", "cl_show", "cl_chat", "cl_message", "cl_laser", "cl_hook", "cl_text_entities", "cl_background", "cl_overlay", "cl_dyncam", "cl_smooth", "cl_default_zoom", "cl_freeze", "cl_fat_skins", "cl_airjump", "cl_direction", "cl_spec", "tc_tee", "tc_rainbow", "tc_color", "tc_frozen", "tc_render", "bc_jelly", "bc_fgf", "bc_enchant", "bc_weather", "bc_glow", "bc_motion_blur", "bc_gradient", "bc_chat_bubble", "bc_cursor_trail", "bc_3d", "bc_lightning", "bc_animated_skin", "bc_nameplate", "bc_laser", "bc_rocket", "bc_frozen", "bc_hook", "bc_tee", "bc_weapon", "bc_trail", "bc_particle", "bc_camera", "snd_game", "snd_volume", "snd_map_volume", "ui_color", "player_color", "player_use_custom_color"})
				if(str_startswith(Key.c_str(), pPrefix))
					Visual = true;
			if(!Visual || Key == "cl_smooth_zoom_time")
				continue;
			long long Value;
			const auto Parsed = std::from_chars(pValue, pEnd, Value);
			if(Parsed.ec != std::errc() || Parsed.ptr != pEnd)
				continue;
			for(const auto &Field : s_aFields)
			{
				if(Key != Field.m_pName || Value < Field.m_Min || Value > Field.m_Max)
					continue;
				if(Field.m_pInt)
					*Field.m_pInt = (int)Value;
				else
					*Field.m_pColor = (unsigned)Value;
				++Imported;
				break;
			}
		}
	}
	if(OldGame != g_Config.m_ClAssetGame)
		GameClient()->LoadGameSkin(g_Config.m_ClAssetGame);
	if(OldEmoticons != g_Config.m_ClAssetEmoticons)
		GameClient()->LoadEmoticonsSkin(g_Config.m_ClAssetEmoticons);
	if(OldParticles != g_Config.m_ClAssetParticles)
		GameClient()->LoadParticlesSkin(g_Config.m_ClAssetParticles);
	if(OldHud != g_Config.m_ClAssetHud)
		GameClient()->LoadHudSkin(g_Config.m_ClAssetHud);
	if(OldExtras != g_Config.m_ClAssetExtras)
		GameClient()->LoadExtrasSkin(g_Config.m_ClAssetExtras);
	if(OldEntities != g_Config.m_ClAssetsEntities)
		GameClient()->m_MapImages.ChangeEntitiesPath(g_Config.m_ClAssetsEntities);
	if(OldCursor != g_Config.m_ClAssetCursor)
		GameClient()->LoadCursorAsset(g_Config.m_ClAssetCursor);
	if(OldArrow != g_Config.m_ClAssetArrow)
		GameClient()->LoadArrowAsset(g_Config.m_ClAssetArrow);
	if(OldSound != g_Config.m_SndPack)
		GameClient()->m_Sounds.Clear();

	log_info("ddrender", "Imported %d compatible settings", Imported);
	return Imported;
}

void CMenus::RenderSettingsImport(CUIRect Screen)
{
	const int Count = (int)std::count_if(m_aImportPaths.begin(), m_aImportPaths.end(), [](const auto &Path) { return !Path.empty(); });
	const bool Multiple = Count > 1;
	CUIRect Box, Row;
	Screen.VMargin(std::max(0.0f, (Screen.w - 540.0f) * 0.5f), &Box);
	Box.HMargin((Box.h - (Multiple ? 226.0f : 204.0f)) * 0.5f, &Box);
	Box.Draw(ColorRGBA(0.02f, 0.04f, 0.06f, 0.88f), IGraphics::CORNER_ALL, 14.0f);
	Box.Margin(22.0f, &Box);

	auto Label = [&](const char *pText, float Height, float Size) {
		Box.HSplitTop(Height, &Row, &Box);
		Ui()->DoLabel(&Row, pText, std::min(Size, Size * Row.w / std::max(1.0f, TextRender()->TextWidth(Size, pText))), TEXTALIGN_MC);
	};
	Label(Localize("Import settings"), 28.0f, 23.0f);
	Box.HSplitTop(6.0f, nullptr, &Box);
	Label(Localize("Choose a client to import appearance, sound and sensitivity."), 20.0f, 14.0f);
	Label(Localize("Your original settings will stay unchanged."), 20.0f, 13.0f);
	Box.HSplitTop(12.0f, nullptr, &Box);
	Box.HSplitTop(28.0f, &Row, &Box);

	int Source = NO_SOURCE;
	static CButtonContainer s_aClients[std::size(s_apClients)];
	const float Width = (Row.w - 10.0f * (Count - 1)) / Count;
	for(int i = 0; i < (int)m_aImportPaths.size(); ++i)
	{
		if(m_aImportPaths[i].empty())
			continue;
		CUIRect Button;
		Row.VSplitLeft(Width, &Button, &Row);
		if(DoButton_Menu(&s_aClients[i], s_apClients[i], 0, &Button))
			Source = i;
		Row.VSplitLeft(10.0f, nullptr, &Row);
	}

	CUIRect Skip, All;
	Box.HSplitBottom(27.0f, &Box, &Skip);
	if(Multiple)
	{
		Skip.VSplitMid(&Skip, &All, 10.0f);
		static CButtonContainer s_All;
		if(DoButton_Menu(&s_All, Localize("Import all"), 0, &All, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.18f, 0.58f, 0.91f, 0.75f)))
			Source = ALL_SOURCES;
		Label(Localize("For shared settings, BestClient takes priority, then TClient."), Box.h, 12.0f);
	}
	static CButtonContainer s_Skip;
	const bool SkipImport = DoButton_Menu(&s_Skip, Localize("Skip"), 0, &Skip) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE);
	if(!SkipImport && Source == NO_SOURCE)
		return;

	m_Popup = POPUP_NONE;
	Ui()->SetActiveItem(nullptr);
	if(!SkipImport && !ImportSettings(Source))
	{
		PopupMessage(Localize("Import settings"), Localize("No compatible settings found in the DDNet folder."), Localize("Ok"));
		return;
	}
	if(!ConfigManager()->Save())
		PopupMessage(Localize("Error"), Localize("Could not save DDRender settings."), Localize("Ok"));
}
