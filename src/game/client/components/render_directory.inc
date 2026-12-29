#include <engine/shared/config.h>
#include <engine/storage.h>
#include <base/str.h>
#include <base/windows.h>
static void GetRenderDirectory(IStorage *pStorage, char (&aDirectory)[IO_MAX_PATH_LENGTH])
{
	if(g_Config.m_ClVideoDirectory[0])
		str_copy(aDirectory, g_Config.m_ClVideoDirectory);
	else
		pStorage->GetCompletePath(IStorage::TYPE_SAVE, "videos", aDirectory, sizeof(aDirectory));
}

static void PickRenderDirectory(const char *pCurrent)
{
#if defined(CONF_FAMILY_WINDOWS)
	windows_pick_directory(pCurrent, g_Config.m_ClVideoDirectory, sizeof(g_Config.m_ClVideoDirectory));
#endif
}
