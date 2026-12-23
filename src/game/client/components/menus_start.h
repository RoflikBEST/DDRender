/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#ifndef GAME_CLIENT_COMPONENTS_MENUS_START_H
#define GAME_CLIENT_COMPONENTS_MENUS_START_H

#include <engine/graphics.h>

#include <game/client/component.h>
#include <game/client/ui_rect.h>

class CButtonContainer;

class CMenusStart : public CComponentInterfaces
{
	struct CButtonImage
	{
		IGraphics::CTextureHandle m_Color;
		IGraphics::CTextureHandle m_Gray;
	};

	CButtonImage m_DemoImage;
	CButtonImage m_SettingsImage;
	void LoadButtonImage(const char *pPath, CButtonImage &Image);
	bool DoButton(CButtonContainer &Button, const char *pLabel, const CUIRect &Rect, const CButtonImage *pImage = nullptr);

public:
	void LoadButtonImages();
	void RenderStartMenu(CUIRect MainView);
};

#endif
