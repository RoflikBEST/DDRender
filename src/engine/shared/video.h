#ifndef ENGINE_SHARED_VIDEO_H
#define ENGINE_SHARED_VIDEO_H

#include <cstdint>
#include <functional>
#include <vector>

inline void VideoDimensions(int Preset, int &Width, int &Height)
{
	static constexpr int s_aWidths[] = {0, 1920, 2560, 3840};
	if(Preset >= 1 && Preset <= 3)
	{
		Width = s_aWidths[Preset];
		Height = Width * 9 / 16;
	}
	Width &= ~1;
	Height &= ~1;
}

// A main output (scene, background, map or tee) plus optional tee and map files.
struct CVideoLayers
{
	int m_Mode = 0;
	bool Background() const { return m_Mode == 2 || m_Mode == 3 || m_Mode == 4 || m_Mode == 7 || m_Mode == 8 || m_Mode == 9; }
	bool Map() const { return m_Mode == 5 || m_Mode == 6 || Triple(); }
	bool Tee() const { return m_Mode == 1 || Pair(); }
	bool Pair() const { return m_Mode == 2 || m_Mode == 3 || m_Mode == 6 || Triple(); }
	bool Triple() const { return m_Mode == 7 || m_Mode == 9; }
	bool Mp4() const { return m_Mode == 0 || m_Mode == 3 || m_Mode == 8 || m_Mode == 9; }
	int Count() const { return Triple() ? 3 : Pair() ? 2 : 1; }
	const char *Suffix(int Index) const
	{
		if(Index == 1 || m_Mode == 1)
			return "_tee.mov";
		if(Index == 2 || (Map() && !Background()))
			return "_map.mov";
		if(Background())
			return Mp4() ? "_background.mp4" : "_background.mov";
		return ".mp4";
	}
};

// Owned by the recorder. Only the graphics thread touches the pixel data.
struct CLayerFrame
{
	std::vector<uint8_t> m_vTee;
	std::vector<uint8_t> m_vBackground;
	int m_Width = 0;
	int m_Height = 0;
	int m_Magnification = 1;
	bool m_Composite = false;
	CVideoLayers m_Output;
	std::vector<uint8_t> m_vMap;
	std::vector<uint8_t> m_vFront;
	bool m_Green = false;
	bool m_Ready = false;
	bool m_Failed = false;
};

typedef std::function<void(short *pFinalOut, unsigned Frames)> ISoundMixFunc;

class IVideo
{
public:
	virtual ~IVideo() = default;

	virtual bool Start() = 0;
	virtual bool Stop() = 0;
	virtual void Pause(bool Pause) = 0;
	virtual bool IsRecording() const = 0;

	virtual CLayerFrame *LayerFrame() { return nullptr; }
	virtual bool Failed() const { return false; }
	virtual void NextVideoFrame() = 0;
	virtual void NextVideoFrameThread() = 0;

	virtual void NextAudioFrame(ISoundMixFunc Mix) = 0;
	virtual void NextAudioFrameTimeline(ISoundMixFunc Mix) = 0;

	virtual int64_t Time() const = 0;
	virtual float LocalTime() const = 0;
	virtual void SetLocalStartTime(int64_t LocalStartTime) = 0;

	static IVideo *Current() { return ms_pCurrentVideo; }

protected:
	static IVideo *ms_pCurrentVideo;
};

#endif
