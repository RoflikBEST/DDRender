#ifndef GAME_CLIENT_COMPONENTS_MO_TRACK_H
#define GAME_CLIENT_COMPONENTS_MO_TRACK_H
#include <base/io.h>
#include <base/log.h>
#include <base/str.h>
#include <base/vmath.h>
#include <engine/demo.h>
#include <engine/storage.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <vector>

// The editor and renderer share one demo-time track. The ordinary camera
// keeps tracking its subject underneath, even for absolute map shots.
struct CDemoCameraTrack
{
	struct CKey
	{
		int m_Tick = 0;
		vec2 m_Pos = vec2(0, 0);
		float m_Scale = 10.f;
		bool m_Ease = true;
	};
	std::vector<CKey> m_vKeys;
	char m_aPath[128] = {};
	bool m_Dragging = false;
	bool m_Enabled = true, m_Map = false, m_Dirty = false, m_Open = false, m_Error = false;
	CKey m_Edit;
	vec2 m_Base = vec2(0, 0);
	float m_Time = 0.f;

	static CDemoCameraTrack &Get()
	{
		static CDemoCameraTrack Track;
		return Track;
	}

	void Load(IStorage *pStorage, IDemoPlayer *pDemo)
	{
		char aName[IO_MAX_PATH_LENGTH], aPath[128];
		pDemo->GetDemoName(aName, sizeof(aName));
		const auto *pInfo = pDemo->BaseInfo();
		str_format(aPath, sizeof(aPath), "cameras/%08x-%d-%d.cam", str_quickhash(aName), pInfo->m_FirstTick, pInfo->m_LastTick);
		if(!str_comp(aPath, m_aPath))
			return;
		*this = CDemoCameraTrack();
		str_copy(m_aPath, aPath);
		log_info("camera", "Demo track: %s", aPath);
		char *pData = pStorage->ReadFileStr(aPath, IStorage::TYPE_SAVE);
		if(!pData)
			return;
		std::istringstream In(pData);
		free(pData);
		int Version;
		if(!(In >> Version >> m_Enabled >> m_Map) || Version != 1)
			return;
		CKey K;
		while(In >> K.m_Tick >> K.m_Pos.x >> K.m_Pos.y >> K.m_Scale >> K.m_Ease)
		{
			if(K.m_Tick >= 0 && K.m_Tick <= pInfo->m_LastTick - pInfo->m_FirstTick &&
				(m_vKeys.empty() || K.m_Tick > m_vKeys.back().m_Tick) &&
				std::abs(K.m_Pos.x) <= 1000000 && std::abs(K.m_Pos.y) <= 1000000 &&
				K.m_Scale >= -13 && K.m_Scale <= 34)
				m_vKeys.push_back(K);
		}
	}

	void Save(IStorage *pStorage)
	{
		std::ostringstream Out;
		Out.precision(9);
		Out << 1 << ' ' << m_Enabled << ' ' << m_Map << '\n';
		for(const auto &K : m_vKeys)
			Out << K.m_Tick << ' ' << K.m_Pos.x << ' ' << K.m_Pos.y << ' ' << K.m_Scale << ' ' << K.m_Ease << '\n';
		const auto Data = Out.str();
		pStorage->CreateFolder("cameras", IStorage::TYPE_SAVE);
		char aTemp[140];
		str_format(aTemp, sizeof(aTemp), "%s.tmp", m_aPath);
		m_Error = true;
		if(IOHANDLE File = pStorage->OpenFile(aTemp, IOFLAG_WRITE, IStorage::TYPE_SAVE))
		{
			const bool Written = io_write(File, Data.data(), (unsigned)Data.size()) == Data.size();
			if(io_close(File) == 0 && Written)
				m_Error = !pStorage->RenameFile(aTemp, m_aPath, IStorage::TYPE_SAVE);
		}
	}

	auto Lower(float Time)
	{
		return std::lower_bound(m_vKeys.begin(), m_vKeys.end(), Time, [](const CKey &K, float T) { return K.m_Tick < T; });
	}

	CKey Sample(float Time)
	{
		auto B = Lower(Time);
		if(B == m_vKeys.end())
			return m_vKeys.back();
		if(B == m_vKeys.begin() || B->m_Tick == Time)
			return *B;
		const auto &A = *(B - 1);
		float T = (Time - A.m_Tick) / (B->m_Tick - A.m_Tick);
		if(A.m_Ease)
			T = T * T * (3.f - 2.f * T);
		CKey K = A;
		K.m_Pos += (B->m_Pos - A.m_Pos) * T;
		K.m_Scale += (B->m_Scale - A.m_Scale) * T;
		return K;
	}
};
#endif
