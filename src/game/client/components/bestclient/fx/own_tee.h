/* Copyright © 2026 BestProject Team */
#ifndef GAME_CLIENT_COMPONENTS_BESTCLIENT_FX_OWN_TEE_H
#define GAME_CLIENT_COMPONENTS_BESTCLIENT_FX_OWN_TEE_H

#include <engine/shared/config.h>

#include <game/client/gameclient.h>

#include <algorithm>

// Server demos have no local player. Follow the selected tee and keep
// free view independent of the last spectated player.
inline int BcDemoTee(const CGameClient *pGameClient)
{
	const auto &Spec = pGameClient->ViewSpecInfo();
	return Spec.m_Active ? Spec.m_SpectatorId : pGameClient->m_Snap.m_LocalClientId;
}

inline bool BcIsOwnTee(const CGameClient *pGameClient, int ClientId)
{
	if(pGameClient == nullptr || ClientId < 0)
		return false;
	if(pGameClient->Client()->State() == IClient::STATE_DEMOPLAYBACK)
		return ClientId == BcDemoTee(pGameClient);
	if(ClientId == pGameClient->m_Snap.m_LocalClientId)
		return true;
	return std::ranges::any_of(pGameClient->m_aLocalIds, [ClientId](int LocalId) {
		return ClientId == LocalId;
	});
}

inline bool BcFxSuppressed(const CGameClient *pGameClient)
{
	return pGameClient != nullptr && pGameClient->OptimizerDisableParticles();
}

#endif
