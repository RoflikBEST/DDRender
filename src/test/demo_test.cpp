#include "test.h"

#include <base/bytes.h>

#include <engine/shared/demo.h>
#include <engine/storage.h>

#include <generated/protocol.h>
#include <generated/protocol7.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>

namespace
{
class CDemoTest : public testing::Test, public CDemoPlayer::IListener
{
protected:
	CTestInfo m_TestInfo;
	std::unique_ptr<IStorage> m_pStorage;
	CSnapshotDelta m_Delta;
	CSnapshotDelta m_DeltaSixup;
	CDemoPlayer m_Player{&m_Delta, &m_DeltaSixup, false};
	std::vector<int> m_vFlagPositions;
	bool m_CheckFlagPositions = false;
	int m_NumSnapshots = 0;

	void SetUp() override
	{
		m_TestInfo.m_DeleteTestStorageFilesOnSuccess = true;
		m_pStorage = m_TestInfo.CreateTestStorage();
		ASSERT_NE(m_pStorage, nullptr);

		CNetObjHandler Handler;
		for(int Type = 0; Type < NUM_NETOBJTYPES; ++Type)
			m_Delta.SetStaticsize(Type, Handler.GetObjSize(Type));
		protocol7::CNetObjHandler HandlerSixup;
		// Only the original 0.7 types have fixed sizes in recorded deltas.
		constexpr int NumFixedSizeTypesSixup = 23;
		for(int Type = 0; Type < NumFixedSizeTypesSixup; ++Type)
			m_DeltaSixup.SetStaticsize(Type, HandlerSixup.GetObjSize(Type));
		m_Player.SetListener(this);
	}

	void TearDown() override
	{
		m_Player.Stop();
	}

	void OnDemoPlayerSnapshot(void *pData, int Size) override
	{
		++m_NumSnapshots;
		if(!m_CheckFlagPositions)
			return;
		const auto *pSnapshot = static_cast<const CSnapshot *>(pData);
		ASSERT_TRUE(pSnapshot->IsValid(Size));
		ASSERT_EQ(pSnapshot->NumItems(), 1);
		ASSERT_EQ(pSnapshot->GetItemSize(0), sizeof(CNetObj_Flag));
		const auto *pFlag = static_cast<const CNetObj_Flag *>(pSnapshot->FindItem(NETOBJTYPE_FLAG, 0));
		ASSERT_NE(pFlag, nullptr);
		m_vFlagPositions.push_back(pFlag->m_X);
	}

	void OnDemoPlayerMessage(void *pData, int Size) override {}
};
}

TEST_F(CDemoTest, RecordReadSeekAndSlice)
{
	m_CheckFlagPositions = true;
	constexpr int FirstTick = 200;
	constexpr int LastTick = 510;
	constexpr int CutStart = 460;
	constexpr int CutEnd = 490;
	constexpr int MapCrc = 1234;
	unsigned char aMapData[] = {1, 2, 3, 4};
	const SHA256_DIGEST MapSha256 = sha256(aMapData, sizeof(aMapData));

	CDemoRecorder Recorder(&m_Delta);
	ASSERT_EQ(Recorder.Start(m_pStorage.get(), "original.demo", "0.6 test", "testmap", MapSha256, MapCrc, "server", sizeof(aMapData), aMapData, nullptr, nullptr, nullptr), 0);
	for(int Tick = FirstTick; Tick <= LastTick; ++Tick)
	{
		CSnapshotBuilder Builder;
		Builder.Init();
		const CNetObj_Flag Flag = {Tick, 0, 0};
		ASSERT_TRUE(Builder.NewItem(NETOBJTYPE_FLAG, 0, &Flag, sizeof(Flag)));
		CSnapshotBuffer Snapshot;
		const int Size = Builder.Finish(&Snapshot);
		Recorder.RecordSnapshot(Tick, Snapshot.AsSnapshot(), Size);
	}
	Recorder.AddDemoMarker(CutStart + 1);
	ASSERT_EQ(Recorder.Stop(IDemoRecorder::EStopMode::KEEP_FILE), 0);

	CDemoHeader Header;
	CTimelineMarkers Markers;
	CMapInfo MapInfo;
	ASSERT_TRUE(m_Player.GetDemoInfo(m_pStorage.get(), "original.demo", IStorage::TYPE_SAVE, &Header, &Markers, &MapInfo));
	EXPECT_STREQ(Header.m_aType, "server");
	EXPECT_STREQ(MapInfo.m_aName, "testmap");
	EXPECT_EQ(MapInfo.m_Crc, MapCrc);
	EXPECT_EQ(MapInfo.m_Size, sizeof(aMapData));
	EXPECT_EQ(MapInfo.m_Sha256, MapSha256);
	EXPECT_EQ(bytes_be_to_uint(Markers.m_aNumTimelineMarkers), 1u);

	ASSERT_EQ(m_Player.Load(m_pStorage.get(), "original.demo", IStorage::TYPE_SAVE), 0) << m_Player.ErrorMessage();
	EXPECT_EQ(m_Player.BaseInfo()->m_FirstTick, FirstTick);
	EXPECT_EQ(m_Player.BaseInfo()->m_LastTick, LastTick);
	m_Player.Play();
	ASSERT_TRUE(m_Player.SetPos(CutEnd + 1)) << m_Player.ErrorMessage();
	ASSERT_FALSE(m_vFlagPositions.empty());
	EXPECT_EQ(m_vFlagPositions.back(), CutEnd);
	ASSERT_TRUE(m_Player.SetPos(FirstTick + 10));
	EXPECT_EQ(m_vFlagPositions.back(), FirstTick + 9);
	m_Player.Stop();

	CDemoEditor Editor;
	Editor.Init(&m_Delta, &m_DeltaSixup, m_pStorage.get());
	ASSERT_TRUE(Editor.Slice("original.demo", "cut.demo", CutStart, CutEnd, nullptr, nullptr));
	ASSERT_EQ(m_Player.Load(m_pStorage.get(), "cut.demo", IStorage::TYPE_SAVE), 0) << m_Player.ErrorMessage();
	EXPECT_EQ(m_Player.BaseInfo()->m_FirstTick, CutStart);
	EXPECT_EQ(m_Player.BaseInfo()->m_LastTick, CutEnd);
	ASSERT_EQ(m_Player.BaseInfo()->m_NumTimelineMarkers, 1);
	EXPECT_EQ(m_Player.BaseInfo()->m_aTimelineMarkers[0], CutStart + 1);
	EXPECT_EQ(m_Player.GetMapInfo()->m_Sha256, MapSha256);
	EXPECT_EQ(m_Player.GetMapInfo()->m_Size, sizeof(aMapData));
	m_Player.Play();
	ASSERT_TRUE(m_Player.SetPos(CutEnd)) << m_Player.ErrorMessage();
	EXPECT_EQ(m_vFlagPositions.back(), CutEnd - 1);
}

TEST_F(CDemoTest, SixupRecordingAndSlice)
{
	unsigned char aMapData[] = {1, 2, 3, 4};
	const SHA256_DIGEST MapSha256 = sha256(aMapData, sizeof(aMapData));
	CDemoRecorder Recorder(&m_DeltaSixup);
	ASSERT_EQ(Recorder.Start(m_pStorage.get(), "sixup.demo", "0.7 test", "testmap", MapSha256, 1234, "client", sizeof(aMapData), aMapData, nullptr, nullptr, nullptr), 0);
	for(int Tick = 200; Tick <= 300; ++Tick)
	{
		CSnapshotBuilder Builder;
		Builder.Init();
		const protocol7::CNetObj_Flag Flag = {Tick, 0, 0};
		ASSERT_TRUE(Builder.NewItem(protocol7::NETOBJTYPE_FLAG, 0, &Flag, sizeof(Flag)));
		CSnapshotBuffer Snapshot;
		const int Size = Builder.Finish(&Snapshot);
		Recorder.RecordSnapshot(Tick, Snapshot.AsSnapshot(), Size);
	}
	ASSERT_EQ(Recorder.Stop(IDemoRecorder::EStopMode::KEEP_FILE), 0);

	CDemoEditor Editor;
	Editor.Init(&m_Delta, &m_DeltaSixup, m_pStorage.get());
	ASSERT_TRUE(Editor.Slice("sixup.demo", "sixup-cut.demo", 210, 240, nullptr, nullptr));
	ASSERT_EQ(m_Player.Load(m_pStorage.get(), "sixup-cut.demo", IStorage::TYPE_SAVE), 0) << m_Player.ErrorMessage();
	EXPECT_TRUE(m_Player.IsSixup());
	EXPECT_EQ(m_Player.BaseInfo()->m_FirstTick, 210);
	EXPECT_EQ(m_Player.BaseInfo()->m_LastTick, 240);
	m_Player.Play();
	ASSERT_TRUE(m_Player.SetPos(230));
	EXPECT_GT(m_NumSnapshots, 0);
}

TEST_F(CDemoTest, ReadAndSliceExternalDemo)
{
	const char *pDemoPath = std::getenv("DDRENDER_TEST_DEMO");
	if(!pDemoPath || !pDemoPath[0])
		GTEST_SKIP() << "Set DDRENDER_TEST_DEMO to an absolute path to a demo with an embedded map.";

	ASSERT_EQ(m_Player.Load(m_pStorage.get(), pDemoPath, IStorage::TYPE_ABSOLUTE), 0) << m_Player.ErrorMessage();
	ASSERT_GT(m_Player.GetMapInfo()->m_Size, 0u);
	const int FirstTick = m_Player.BaseInfo()->m_FirstTick;
	const int LastTick = m_Player.BaseInfo()->m_LastTick;
	ASSERT_GE(LastTick - FirstTick, 10);
	const int CutStart = FirstTick + 5;
	const int CutEnd = std::min(CutStart + SERVER_TICK_SPEED, LastTick - 1);
	m_Player.Play();
	ASSERT_TRUE(m_Player.SetPos(CutEnd)) << m_Player.ErrorMessage();
	EXPECT_GT(m_NumSnapshots, 0);
	m_Player.Stop();

	CDemoEditor Editor;
	Editor.Init(&m_Delta, &m_DeltaSixup, m_pStorage.get());
	ASSERT_TRUE(Editor.Slice(pDemoPath, "external-cut.demo", CutStart, CutEnd, nullptr, nullptr));
	ASSERT_EQ(m_Player.Load(m_pStorage.get(), "external-cut.demo", IStorage::TYPE_SAVE), 0) << m_Player.ErrorMessage();
	EXPECT_GE(m_Player.BaseInfo()->m_FirstTick, CutStart);
	EXPECT_LE(m_Player.BaseInfo()->m_LastTick, CutEnd);
	const int NumSnapshotsBeforeCut = m_NumSnapshots;
	m_Player.Play();
	EXPECT_GT(m_NumSnapshots, NumSnapshotsBeforeCut);
}
