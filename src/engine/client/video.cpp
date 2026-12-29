#if defined(CONF_VIDEORECORDER)

#include "video.h"

#include <base/dbg.h>
#include <base/io.h>
#include <base/fs.h>
#include <base/log.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/sound.h>
#include <engine/storage.h>

extern "C" {
#include <libavutil/avutil.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
};

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>

using namespace std::chrono_literals;

// This code is mostly stolen from https://github.com/FFmpeg/FFmpeg/blob/master/doc/examples/muxing.c

static const enum AVColorSpace COLOR_SPACE = AVCOL_SPC_BT709;
// AVCodecContext->colorspace is an enum AVColorSpace but sws_getCoefficients
// wants an SWS_CS_* macro. Both sets of constants follow H.273 numbering
// and hence agree, but we assert that they're equal here to be sure.
static_assert(COLOR_SPACE == SWS_CS_ITU709);

static LEVEL AvLevelToLogLevel(int Level)
{
	switch(Level)
	{
	case AV_LOG_PANIC:
	case AV_LOG_FATAL:
	case AV_LOG_ERROR:
		return LEVEL_ERROR;
	case AV_LOG_WARNING:
		return LEVEL_WARN;
	case AV_LOG_INFO:
		return LEVEL_INFO;
	case AV_LOG_VERBOSE:
	case AV_LOG_DEBUG:
		return LEVEL_DEBUG;
	case AV_LOG_TRACE:
		return LEVEL_TRACE;
	default:
		dbg_assert_failed("invalid log level: %d", Level);
	}
}

[[gnu::format(printf, 3, 0)]] static void AvLogCallback(void *pUser, int Level, const char *pFormat, va_list VarArgs)
{
	const LEVEL LogLevel = AvLevelToLogLevel(Level);
	if(LogLevel <= LEVEL_INFO)
	{
		char aLog[4096]; // Longest log line length
		int Length = str_format_v(aLog, sizeof(aLog), pFormat, VarArgs);
		if(Length > 0)
		{
			if(aLog[Length - 1] == '\n')
			{
				aLog[Length - 1] = '\0';
			}
			log_log(LogLevel, "videorecorder/libav", "%s", aLog);
		}
	}
}

void CVideo::Init()
{
	av_log_set_callback(AvLogCallback);
}

CVideo::CVideo(IGraphics *pGraphics, ISound *pSound, IStorage *pStorage, int Width, int Height, int64_t LocalStartTime, const char *pName) :
	m_pGraphics(pGraphics),
	m_pStorage(pStorage),
	m_pSound(pSound)
{
	m_pFormatContext = nullptr;
	m_pFormat = nullptr;
	m_pOptDict = nullptr;

	m_pVideoCodec = nullptr;
	m_pAudioCodec = nullptr;

	m_Width = Width;
	m_Height = Height;
	m_LayerFrame.m_Width = Width;
	m_LayerFrame.m_Height = Height;
	m_LayerFrame.m_Magnification = g_Config.m_ClVideoMagnification;
	m_Layers = g_Config.m_ClVideoTeeLayer != 0;
	m_LayerFrame.m_Composite = !m_Layers && str_comp_nocase(g_Config.m_GfxBackend, "OpenGL") == 0;
	// Vulkan reads the swapchain at its native size. The OpenGL export
	// framebuffer already has the requested output dimensions.
	m_SourceWidth = LayerFrame() ? Width : pGraphics->ScreenWidth();
	m_SourceHeight = LayerFrame() ? Height : pGraphics->ScreenHeight();
	auto &Output = m_LayerFrame.m_Output;
	Output.m_Mode = g_Config.m_ClVideoTeeLayer;
	m_Hevc = Output.Mp4() && g_Config.m_ClVideoHevc;
	m_LayerFrame.m_Green = Output.Tee() && g_Config.m_ClVideoTeeGreen != 0;
	str_format(m_aName, sizeof(m_aName), "%s%s", pName, Output.Suffix(0));
	if(Output.Pair())
		str_format(m_aTeeName, sizeof(m_aTeeName), "%s%s", pName, Output.Suffix(1));
	if(Output.Triple())
		str_format(m_aMapName, sizeof(m_aMapName), "%s%s", pName, Output.Suffix(2));

	m_FPS = g_Config.m_ClVideoRecorderFPS;
	m_TickTime = time_freq() / m_FPS;
	m_LocalStartTime = LocalStartTime;

	m_Recording = false;
	m_Started = false;
	m_Stopped = false;
	m_ProcessingVideoFrame = 0;
	m_ProcessingAudioFrame = 0;

	m_HasAudio = m_pSound->IsSoundEnabled() && g_Config.m_ClVideoSndEnable;

	dbg_assert(ms_pCurrentVideo == nullptr, "ms_pCurrentVideo is NOT set to nullptr while creating a new Video.");
	ms_pCurrentVideo = this;
}

CVideo::~CVideo()
{
	ms_pCurrentVideo = nullptr;
}

bool CVideo::Start()
{
	dbg_assert(!m_Started, "Already started");

	// wait for the graphic thread to idle
	m_pGraphics->WaitForIdle();

	m_AudioStream = {};
	m_VideoStream = {};

	if(m_Layers && (!m_LayerFrame.m_Output.Mp4() || m_LayerFrame.m_Output.Pair()) && !avcodec_find_encoder_by_name("prores_ks"))
	{
		log_error("videorecorder", "ProRes is unavailable. Install the full FFmpeg runtime.");
		return false;
	}
	if(m_Hevc && !avcodec_find_encoder_by_name("libx265"))
	{
		log_error("videorecorder", "HEVC is unavailable. Install the full FFmpeg runtime.");
		return false;
	}

	// Stage both files until the encoders and muxers finish. In particular,
	// an unavailable encoder must not truncate an existing video.
	const auto Job = (long long)time_get();
	str_format(m_aTemporary, sizeof(m_aTemporary), "%s.%lld.partial", m_aName, Job);
	if(m_LayerFrame.m_Output.Triple())
		str_format(m_aMapTemporary, sizeof(m_aMapTemporary), "%s.%lld.partial", m_aMapName, Job);
	if(m_LayerFrame.m_Output.Pair())
		str_format(m_aTeeTemporary, sizeof(m_aTeeTemporary), "%s.%lld.partial", m_aTeeName, Job);
	char aWholePath[IO_MAX_PATH_LENGTH];
	str_copy(aWholePath, m_aTemporary);
	const bool ProRes = str_endswith(m_aName, ".mov") != nullptr;
	const int FormatAllocResult = avformat_alloc_output_context2(&m_pFormatContext, nullptr, ProRes ? "mov" : "mp4", aWholePath);
	if(FormatAllocResult < 0 || !m_pFormatContext)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(FormatAllocResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not create format context: %s", aError);
		return false;
	}

	m_pFormat = m_pFormatContext->oformat;

#if defined(CONF_ARCH_IA32) || defined(CONF_ARCH_ARM) || defined(CONF_ARCH_WASM)
	// use only the minimum of 2 threads on 32-bit to save memory
	m_VideoThreads = 2;
	m_AudioThreads = 2;
#else
	m_VideoThreads = std::thread::hardware_concurrency() + 2;
	// audio gets a bit less
	m_AudioThreads = (std::thread::hardware_concurrency() / 2) + 2;
#endif

	// Bound raw and converted frames in flight, especially for two 4K plates.
	m_VideoThreads = std::min<size_t>(m_VideoThreads, m_Width >= 2560 ? 2 : m_Layers ? 3 : 6);
	m_AudioThreads = std::min<size_t>(m_AudioThreads, 4);
	m_CurVideoThreadIndex = 0;
	m_CurAudioThreadIndex = 0;

	const size_t VideoBufferSize = (size_t)(LayerFrame() ? 8 : 4) * m_SourceWidth * m_SourceHeight;
	m_vVideoBuffers.resize(m_VideoThreads);
	for(size_t i = 0; i < m_VideoThreads; ++i)
	{
		m_vVideoBuffers[i].m_vBuffer.resize(VideoBufferSize);
	}

	m_vAudioBuffers.resize(m_AudioThreads);

	/* Add the audio and video streams using the default format codecs
	 * and initialize the codecs. */
	char aWholeTeePath[IO_MAX_PATH_LENGTH] = {};
	if(m_LayerFrame.m_Output.Triple())
	{
		if(avformat_alloc_output_context2(&m_pMapFormat, nullptr, "mov", m_aMapTemporary) < 0 ||
			!m_pMapFormat || !AddStream(&m_MapStream, m_pMapFormat, &m_pVideoCodec, AV_CODEC_ID_PRORES))
			return false;
	}
	if(m_LayerFrame.m_Output.Pair())
	{
		str_copy(aWholeTeePath, m_aTeeTemporary);
		if(avformat_alloc_output_context2(&m_pTeeFormat, nullptr, "mov", aWholeTeePath) < 0 ||
			!m_pTeeFormat || !AddStream(&m_TeeStream, m_pTeeFormat, &m_pVideoCodec, AV_CODEC_ID_PRORES))
			return false;
	}
	if(m_pFormat->video_codec != AV_CODEC_ID_NONE)
	{
		if(!AddStream(&m_VideoStream, m_pFormatContext, &m_pVideoCodec, ProRes ? AV_CODEC_ID_PRORES : m_Hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264))
			return false;
	}
	else
	{
		log_error("videorecorder", "Could not determine default video stream codec");
		return false;
	}

	if(m_HasAudio)
	{
		if(m_pFormat->audio_codec != AV_CODEC_ID_NONE)
		{
			if(!AddStream(&m_AudioStream, m_pFormatContext, &m_pAudioCodec, AV_CODEC_ID_AAC))
				return false;
		}
		else
		{
			log_error("videorecorder", "Could not determine default audio stream codec");
			return false;
		}
	}

	m_vpVideoThreads.resize(m_VideoThreads);
	for(size_t i = 0; i < m_VideoThreads; ++i)
	{
		m_vpVideoThreads[i] = std::make_unique<CVideoRecorderThread>();
	}
	for(size_t i = 0; i < m_VideoThreads; ++i)
	{
		std::unique_lock<std::mutex> Lock(m_vpVideoThreads[i]->m_Mutex);
		m_vpVideoThreads[i]->m_Thread = std::thread([this, i]() REQUIRES(!m_WriteLock) { RunVideoThread(i == 0 ? (m_VideoThreads - 1) : (i - 1), i); });
		m_vpVideoThreads[i]->m_Cond.wait(Lock, [this, i]() -> bool { return m_vpVideoThreads[i]->m_Started; });
	}

	m_vpAudioThreads.resize(m_AudioThreads);
	for(size_t i = 0; i < m_AudioThreads; ++i)
	{
		m_vpAudioThreads[i] = std::make_unique<CAudioRecorderThread>();
	}
	for(size_t i = 0; i < m_AudioThreads; ++i)
	{
		std::unique_lock<std::mutex> Lock(m_vpAudioThreads[i]->m_Mutex);
		m_vpAudioThreads[i]->m_Thread = std::thread([this, i]() REQUIRES(!m_WriteLock) { RunAudioThread(i == 0 ? (m_AudioThreads - 1) : (i - 1), i); });
		m_vpAudioThreads[i]->m_Cond.wait(Lock, [this, i]() -> bool { return m_vpAudioThreads[i]->m_Started; });
	}

	/* Now that all the parameters are set, we can open the audio and
	 * video codecs and allocate the necessary encode buffers. */
	if(!OpenVideo(m_VideoStream) || (m_pTeeFormat && !OpenVideo(m_TeeStream)) || (m_pMapFormat && !OpenVideo(m_MapStream)))
		return false;

	if(m_HasAudio && !OpenAudio())
		return false;

	/* open the output file, if needed */
	if(!(m_pFormat->flags & AVFMT_NOFILE))
	{
		const int OpenResult = avio_open(&m_pFormatContext->pb, aWholePath, AVIO_FLAG_WRITE);
		if(OpenResult < 0)
		{
			char aError[AV_ERROR_MAX_STRING_SIZE];
			av_strerror(OpenResult, aError, sizeof(aError));
			log_error("videorecorder", "Could not open file '%s': %s", aWholePath, aError);
			return false;
		}
	}

	if(m_pTeeFormat && (avio_open(&m_pTeeFormat->pb, aWholeTeePath, AVIO_FLAG_WRITE) < 0 ||
		avformat_write_header(m_pTeeFormat, nullptr) < 0))
	{
		log_error("videorecorder", "Could not open Tee output '%s'", aWholeTeePath);
		return false;
	}

	if(m_pMapFormat && (avio_open(&m_pMapFormat->pb, m_aMapTemporary, AVIO_FLAG_WRITE) < 0 ||
		avformat_write_header(m_pMapFormat, nullptr) < 0))
	{
		log_error("videorecorder", "Could not open map output '%s'", m_aMapTemporary);
		return false;
	}

	/* Write the stream header, if any. */
	const int WriteHeaderResult = avformat_write_header(m_pFormatContext, &m_pOptDict);
	if(WriteHeaderResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(WriteHeaderResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not write header: %s", aError);
		return false;
	}

	m_Recording = true;
	m_Started = true;
	m_Stopped = false;
	m_Time = time_get();
	m_LocalTime = (m_Time - m_LocalStartTime) / (float)time_freq();
	return true;
}

void CVideo::Pause(bool Pause)
{
	if(ms_pCurrentVideo)
		m_Recording = !Pause;
}

bool CVideo::Stop()
{
	dbg_assert(!m_Stopped, "Already stopped");
	m_Stopped = true;

	m_pGraphics->WaitForIdle();

	for(auto &pVideoThread : m_vpVideoThreads)
	{
		{
			std::unique_lock<std::mutex> Lock(pVideoThread->m_Mutex);
			pVideoThread->m_Finished = true;
			pVideoThread->m_Cond.notify_all();
		}

		pVideoThread->m_Thread.join();
	}
	m_vpVideoThreads.clear();

	for(auto &pAudioThread : m_vpAudioThreads)
	{
		{
			std::unique_lock<std::mutex> Lock(pAudioThread->m_Mutex);
			pAudioThread->m_Finished = true;
			pAudioThread->m_Cond.notify_all();
		}

		pAudioThread->m_Thread.join();
	}
	m_vpAudioThreads.clear();

	while(m_ProcessingVideoFrame > 0 || m_ProcessingAudioFrame > 0)
		std::this_thread::sleep_for(10us);

	m_Recording = false;

	auto FinishLayer = [&](AVFormatContext *pFormat, COutputStream &Stream) {
		if(!pFormat)
			return;
		if(m_Started)
		{
			FinishFrames(&Stream);
			if(av_write_trailer(pFormat) < 0)
				m_Failed = true;
		}
		CloseStream(&Stream);
		if(avio_closep(&pFormat->pb) < 0)
			m_Failed = true;
		avformat_free_context(pFormat);
	};
	FinishLayer(m_pTeeFormat, m_TeeStream);
	FinishLayer(m_pMapFormat, m_MapStream);
	if(m_Started)
		FinishFrames(&m_VideoStream);

	if(m_HasAudio && m_Started)
		FinishFrames(&m_AudioStream);

	if(m_pFormatContext && m_Started && av_write_trailer(m_pFormatContext) < 0)
		m_Failed = true;

	CloseStream(&m_VideoStream);

	if(m_HasAudio)
		CloseStream(&m_AudioStream);

	if(m_pFormatContext)
	{
		if(!(m_pFormat->flags & AVFMT_NOFILE) && avio_closep(&m_pFormatContext->pb) < 0)
			m_Failed = true;

		avformat_free_context(m_pFormatContext);
	}

	bool Success = m_Started && !m_Failed && m_VideoFrameIndex > 0;
	if(Success)
	{
		Success = fs_rename(m_aTemporary, m_aName) == 0;
		if(Success && m_LayerFrame.m_Output.Triple())
			Success = fs_rename(m_aMapTemporary, m_aMapName) == 0;
		if(Success && m_LayerFrame.m_Output.Pair())
			Success = fs_rename(m_aTeeTemporary, m_aTeeName) == 0;
	}
	if(!Success)
	{
		log_error("videorecorder", "Incomplete export. Check disk space and output paths. Staging files: %s %s %s",
			m_aTemporary, m_aTeeTemporary, m_aMapTemporary);
	}
	ISound *volatile pSound = m_pSound;

	pSound->PauseAudioDevice();
	delete ms_pCurrentVideo;
	pSound->UnpauseAudioDevice();
	return Success;
}

void CVideo::NextVideoFrameThread()
{
	if(m_Recording)
	{
		if(LayerFrame())
		{
			if(m_LayerFrame.m_Failed)
				m_Failed = true;
			// A command buffer may flush multiple times during one frame.
			if(!m_LayerFrame.m_Ready || m_Failed)
				return;
			m_LayerFrame.m_Ready = false;
			const size_t Bytes = (size_t)m_Width * m_Height * 8;
			const auto &Output = m_LayerFrame.m_Output;
			if((Output.Tee() && m_LayerFrame.m_vTee.size() != Bytes) ||
				(Output.Map() && (m_LayerFrame.m_vMap.size() != Bytes || (Output.Tee() && m_LayerFrame.m_vFront.size() != Bytes))) ||
				((Output.Background() || m_LayerFrame.m_Composite) && m_LayerFrame.m_vBackground.size() != Bytes))
			{
				m_Failed = true;
				return;
			}
		}
		m_VideoFrameIndex += 1;
		{
			m_ProcessingVideoFrame.fetch_add(1);

			size_t NextVideoThreadIndex = m_CurVideoThreadIndex + 1;
			if(NextVideoThreadIndex == m_VideoThreads)
				NextVideoThreadIndex = 0;

			// always wait for the next video thread too, to prevent a dead lock
			{
				auto *pVideoThread = m_vpVideoThreads[NextVideoThreadIndex].get();
				std::unique_lock<std::mutex> Lock(pVideoThread->m_Mutex);

				if(pVideoThread->m_HasVideoFrame)
				{
					pVideoThread->m_Cond.wait(Lock, [&pVideoThread]() -> bool { return !pVideoThread->m_HasVideoFrame; });
				}
			}

			// after reading the graphic libraries' frame buffer, go threaded
			{
				auto *pVideoThread = m_vpVideoThreads[m_CurVideoThreadIndex].get();
				std::unique_lock<std::mutex> Lock(pVideoThread->m_Mutex);

				if(pVideoThread->m_HasVideoFrame)
				{
					pVideoThread->m_Cond.wait(Lock, [&pVideoThread]() -> bool { return !pVideoThread->m_HasVideoFrame; });
				}

				if(LayerFrame())
				{
					auto &Buffer = m_vVideoBuffers[m_CurVideoThreadIndex];
					const auto &Output = m_LayerFrame.m_Output;
					if(m_LayerFrame.m_Composite || Output.Background())
						Buffer.m_vBuffer.swap(m_LayerFrame.m_vBackground);
					if(Output.Tee())
						(Output.Pair() ? Buffer.m_vTee : Buffer.m_vBuffer).swap(m_LayerFrame.m_vTee);
					if(Output.Map())
					{
						(Output.Triple() ? Buffer.m_vMap : Buffer.m_vBuffer).swap(m_LayerFrame.m_vMap);
						Buffer.m_vFront.swap(m_LayerFrame.m_vFront);
					}
				}
				else
				{
					UpdateVideoBufferFromGraphics(m_CurVideoThreadIndex);
					if(m_Failed)
						return;
				}

				pVideoThread->m_HasVideoFrame = true;
				{
					std::unique_lock<std::mutex> LockParent(pVideoThread->m_VideoFillMutex);
					pVideoThread->m_VideoFrameToFill = m_VideoFrameIndex;
				}
				pVideoThread->m_Cond.notify_all();
			}

			++m_CurVideoThreadIndex;
			if(m_CurVideoThreadIndex == m_VideoThreads)
				m_CurVideoThreadIndex = 0;
		}
	}
}

void CVideo::NextVideoFrame()
{
	if(m_Recording)
	{
		m_TimeRemainder += time_freq() % m_FPS;
		m_Time += m_TickTime + m_TimeRemainder / m_FPS;
		m_TimeRemainder %= m_FPS;
		m_LocalTime = (m_Time - m_LocalStartTime) / (float)time_freq();
	}
}

void CVideo::NextAudioFrameTimeline(ISoundMixFunc Mix)
{
	if(m_Recording && m_HasAudio)
	{
		double SamplesPerFrame = (double)m_AudioStream.m_pCodecContext->sample_rate / m_FPS;
		while(m_AudioStream.m_SamplesFrameCount >= m_AudioStream.m_SamplesCount)
		{
			NextAudioFrame(Mix);
		}
		m_AudioStream.m_SamplesFrameCount += SamplesPerFrame;
	}
}

void CVideo::NextAudioFrame(ISoundMixFunc Mix)
{
	if(m_Recording && m_HasAudio)
	{
		m_AudioFrameIndex += 1;

		m_ProcessingAudioFrame.fetch_add(1);

		size_t NextAudioThreadIndex = m_CurAudioThreadIndex + 1;
		if(NextAudioThreadIndex == m_AudioThreads)
			NextAudioThreadIndex = 0;

		// always wait for the next Audio thread too, to prevent a dead lock

		{
			auto *pAudioThread = m_vpAudioThreads[NextAudioThreadIndex].get();
			std::unique_lock<std::mutex> Lock(pAudioThread->m_Mutex);

			if(pAudioThread->m_HasAudioFrame)
			{
				pAudioThread->m_Cond.wait(Lock, [&pAudioThread]() -> bool { return !pAudioThread->m_HasAudioFrame; });
			}
		}

		// after reading the graphic libraries' frame buffer, go threaded
		{
			auto *pAudioThread = m_vpAudioThreads[m_CurAudioThreadIndex].get();

			std::unique_lock<std::mutex> Lock(pAudioThread->m_Mutex);

			if(pAudioThread->m_HasAudioFrame)
			{
				pAudioThread->m_Cond.wait(Lock, [&pAudioThread]() -> bool { return !pAudioThread->m_HasAudioFrame; });
			}

			Mix(m_vAudioBuffers[m_CurAudioThreadIndex].m_aBuffer, std::size(m_vAudioBuffers[m_CurAudioThreadIndex].m_aBuffer) / 2 / 2); // two channels

			int64_t DstNbSamples = av_rescale_rnd(
				swr_get_delay(m_AudioStream.m_vpSwrContexts[m_CurAudioThreadIndex], m_AudioStream.m_pCodecContext->sample_rate) +
					m_AudioStream.m_vpFrames[m_CurAudioThreadIndex]->nb_samples,
				m_AudioStream.m_pCodecContext->sample_rate,
				m_AudioStream.m_pCodecContext->sample_rate, AV_ROUND_UP);

			pAudioThread->m_SampleCountStart = m_AudioStream.m_SamplesCount;
			m_AudioStream.m_SamplesCount += DstNbSamples;

			pAudioThread->m_HasAudioFrame = true;
			{
				std::unique_lock<std::mutex> LockParent(pAudioThread->m_AudioFillMutex);
				pAudioThread->m_AudioFrameToFill = m_AudioFrameIndex;
			}
			pAudioThread->m_Cond.notify_all();
		}

		++m_CurAudioThreadIndex;
		if(m_CurAudioThreadIndex == m_AudioThreads)
			m_CurAudioThreadIndex = 0;
	}
}

void CVideo::RunAudioThread(size_t ParentThreadIndex, size_t ThreadIndex)
{
	auto *pThreadData = m_vpAudioThreads[ThreadIndex].get();
	auto *pParentThreadData = m_vpAudioThreads[ParentThreadIndex].get();
	std::unique_lock<std::mutex> Lock(pThreadData->m_Mutex);
	pThreadData->m_Started = true;
	pThreadData->m_Cond.notify_all();

	while(!pThreadData->m_Finished)
	{
		pThreadData->m_Cond.wait(Lock, [&pThreadData]() -> bool { return pThreadData->m_HasAudioFrame || pThreadData->m_Finished; });
		pThreadData->m_Cond.notify_all();

		if(pThreadData->m_HasAudioFrame)
		{
			FillAudioFrame(ThreadIndex);
			// check if we need to wait for the parent to finish
			{
				std::unique_lock<std::mutex> LockParent(pParentThreadData->m_AudioFillMutex);
				if(pParentThreadData->m_AudioFrameToFill != 0 && pThreadData->m_AudioFrameToFill >= pParentThreadData->m_AudioFrameToFill)
				{
					// wait for the parent to finish its frame
					pParentThreadData->m_AudioFillCond.wait(LockParent, [&pParentThreadData]() -> bool { return pParentThreadData->m_AudioFrameToFill == 0; });
				}
			}
			{
				std::unique_lock<std::mutex> LockAudio(pThreadData->m_AudioFillMutex);

				{
					const CLockScope LockScope(m_WriteLock);
					m_AudioStream.m_vpFrames[ThreadIndex]->pts = av_rescale_q(pThreadData->m_SampleCountStart, AVRational{1, m_AudioStream.m_pCodecContext->sample_rate}, m_AudioStream.m_pCodecContext->time_base);
					WriteFrame(&m_AudioStream, ThreadIndex);
				}

				pThreadData->m_AudioFrameToFill = 0;
				pThreadData->m_AudioFillCond.notify_all();
				pThreadData->m_Cond.notify_all();
			}
			m_ProcessingAudioFrame.fetch_sub(1);

			pThreadData->m_HasAudioFrame = false;
		}
	}
}

void CVideo::FillAudioFrame(size_t ThreadIndex)
{
	const int FillArrayResult = av_samples_fill_arrays(
		(uint8_t **)m_AudioStream.m_vpTmpFrames[ThreadIndex]->data,
		nullptr, // pointer to linesize (int*)
		(const uint8_t *)m_vAudioBuffers[ThreadIndex].m_aBuffer,
		2, // channels
		m_AudioStream.m_vpTmpFrames[ThreadIndex]->nb_samples,
		AV_SAMPLE_FMT_S16,
		0 // align
	);
	if(FillArrayResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(FillArrayResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not fill audio frame: %s", aError);
		return;
	}

	const int MakeWritableResult = av_frame_make_writable(m_AudioStream.m_vpFrames[ThreadIndex]);
	if(MakeWritableResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(MakeWritableResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not make audio frame writable: %s", aError);
		return;
	}

	/* convert to destination format */
	const int ConvertResult = swr_convert(
		m_AudioStream.m_vpSwrContexts[ThreadIndex],
		m_AudioStream.m_vpFrames[ThreadIndex]->data,
		m_AudioStream.m_vpFrames[ThreadIndex]->nb_samples,
		(const uint8_t **)m_AudioStream.m_vpTmpFrames[ThreadIndex]->data,
		m_AudioStream.m_vpTmpFrames[ThreadIndex]->nb_samples);
	if(ConvertResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(ConvertResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not convert audio frame: %s", aError);
		return;
	}
}

void CVideo::RunVideoThread(size_t ParentThreadIndex, size_t ThreadIndex)
{
	auto *pThreadData = m_vpVideoThreads[ThreadIndex].get();
	auto *pParentThreadData = m_vpVideoThreads[ParentThreadIndex].get();
	std::unique_lock<std::mutex> Lock(pThreadData->m_Mutex);
	pThreadData->m_Started = true;
	pThreadData->m_Cond.notify_all();

	while(!pThreadData->m_Finished)
	{
		pThreadData->m_Cond.wait(Lock, [&pThreadData]() -> bool { return pThreadData->m_HasVideoFrame || pThreadData->m_Finished; });
		pThreadData->m_Cond.notify_all();

		if(pThreadData->m_HasVideoFrame)
		{
			FillVideoFrame(ThreadIndex);
			// check if we need to wait for the parent to finish
			{
				std::unique_lock<std::mutex> LockParent(pParentThreadData->m_VideoFillMutex);
				if(pParentThreadData->m_VideoFrameToFill != 0 && pThreadData->m_VideoFrameToFill >= pParentThreadData->m_VideoFrameToFill)
				{
					// wait for the parent to finish its frame
					pParentThreadData->m_VideoFillCond.wait(LockParent, [&pParentThreadData]() -> bool { return pParentThreadData->m_VideoFrameToFill == 0; });
				}
			}
			{
				std::unique_lock<std::mutex> LockVideo(pThreadData->m_VideoFillMutex);
				{
					const CLockScope LockScope(m_WriteLock);
#if LIBAVCODEC_VERSION_MAJOR >= 60
					m_VideoStream.m_vpFrames[ThreadIndex]->pts = m_VideoStream.m_pCodecContext->frame_num;
#else
					m_VideoStream.m_vpFrames[ThreadIndex]->pts = m_VideoStream.m_pCodecContext->frame_number;
#endif
					if(LayerFrame())
						m_VideoStream.m_vpFrames[ThreadIndex]->pts = pThreadData->m_VideoFrameToFill - 1;
					if(m_pTeeFormat)
					{
						m_TeeStream.m_vpFrames[ThreadIndex]->pts = m_VideoStream.m_vpFrames[ThreadIndex]->pts;
						WriteFrame(&m_TeeStream, ThreadIndex);
					}
					if(m_pMapFormat)
					{
						m_MapStream.m_vpFrames[ThreadIndex]->pts = m_VideoStream.m_vpFrames[ThreadIndex]->pts;
						WriteFrame(&m_MapStream, ThreadIndex);
					}
					WriteFrame(&m_VideoStream, ThreadIndex);
				}

				pThreadData->m_VideoFrameToFill = 0;
				pThreadData->m_VideoFillCond.notify_all();
				pThreadData->m_Cond.notify_all();
			}
			m_ProcessingVideoFrame.fetch_sub(1);

			pThreadData->m_HasVideoFrame = false;
		}
	}
}

void CVideo::FillVideoFrame(size_t ThreadIndex)
{
	auto Convert = [&](COutputStream &Stream, std::vector<uint8_t> &vPixels, bool StraightAlpha) {
		const int Height = Stream.m_pCodecContext->height;
		const int Stride = (LayerFrame() ? 8 : 4) * m_SourceWidth;
		if(StraightAlpha)
		{
			// Preserve the low-opacity edge samples when converting to straight alpha.
			auto *pRgba = reinterpret_cast<uint16_t *>(vPixels.data());
			for(size_t i = 0; i < vPixels.size() / sizeof(uint16_t); i += 4)
			{
				const unsigned Alpha = pRgba[i + 3];
				if(Alpha > 0 && Alpha < 65535)
					for(int c = 0; c < 3; ++c)
						pRgba[i + c] = (uint16_t)std::min(65535u, (pRgba[i + c] * 65535u + Alpha / 2) / Alpha);
			}
		}
		const uint8_t *pData = vPixels.data() + (LayerFrame() ? (size_t)(m_Height - 1) * Stride : 0);
		const int Pitch = LayerFrame() ? -Stride : Stride;
		AVFrame *pFrame = Stream.m_vpFrames[ThreadIndex];
		if(av_frame_make_writable(pFrame) < 0 ||
			sws_scale(Stream.m_vpSwsContexts[ThreadIndex], &pData, &Pitch, 0, m_SourceHeight, pFrame->data, pFrame->linesize) != Height)
			m_Failed = true;
	};
	auto &Buffer = m_vVideoBuffers[ThreadIndex];
	const auto &Output = m_LayerFrame.m_Output;
	auto &vTee = Output.Pair() ? Buffer.m_vTee : Buffer.m_vBuffer;
	auto &vMap = Output.Triple() ? Buffer.m_vMap : Buffer.m_vBuffer;
	if(Output.Map() && Output.Tee())
	{
		// Front over (tee over map) must equal corrected tee over (front over map).
		// In premultiplied RGBA: T' = T * (1 - Fa) + F * Ta, with alpha Ta.
		// Fully hidden pixels can be removed entirely. This preserves semi-
		// transparent freeze without baking any scenery into the map.
		const auto *pFront = reinterpret_cast<const uint16_t *>(Buffer.m_vFront.data());
		auto *pMap = reinterpret_cast<uint16_t *>(vMap.data());
		auto *pTee = Output.Tee() ? reinterpret_cast<uint16_t *>(vTee.data()) : nullptr;
		for(size_t i = 0; i < vMap.size() / sizeof(uint16_t); i += 4)
		{
			if(!pFront[i + 3])
				continue;
			const unsigned Keep = 65535u - pFront[i + 3];
			for(int c = 0; c < 4; ++c)
				pMap[i + c] = (uint16_t)std::min(65535u, pFront[i + c] + (pMap[i + c] * Keep + 32767u) / 65535u);
			if(pTee && pTee[i + 3])
			{
				if(Keep == 0)
					std::fill_n(pTee + i, 4, 0);
				else
					for(int c = 0; c < 3; ++c)
						pTee[i + c] = (uint16_t)std::min<uint64_t>(65535, ((uint64_t)pTee[i + c] * Keep + (uint64_t)pFront[i + c] * pTee[i + 3] + 32767) / 65535);
			}
		}
	}
	if(m_LayerFrame.m_Green)
	{
		auto *pTee = reinterpret_cast<uint16_t *>(vTee.data());
		for(size_t i = 0; i < vTee.size() / sizeof(uint16_t); i += 4)
		{
			pTee[i + 1] = (uint16_t)std::min(65535u, pTee[i + 1] + 65535u - pTee[i + 3]);
			pTee[i + 3] = 65535;
		}
	}
	Convert(m_VideoStream, Buffer.m_vBuffer, m_Layers && !Output.Background() && (Output.Map() || !m_LayerFrame.m_Green));
	if(m_pTeeFormat)
		Convert(m_TeeStream, Buffer.m_vTee, !m_LayerFrame.m_Green);
	if(m_pMapFormat)
		Convert(m_MapStream, Buffer.m_vMap, true);
}

void CVideo::UpdateVideoBufferFromGraphics(size_t ThreadIndex)
{
	uint32_t Width;
	uint32_t Height;
	CImageInfo::EImageFormat Format;
	auto &vPixels = m_vVideoBuffers[ThreadIndex].m_vBuffer;
	if(!m_pGraphics->GetReadPresentedImageDataFuncUnsafe()(Width, Height, Format, vPixels) ||
		(int)Width != m_SourceWidth || (int)Height != m_SourceHeight || Format != CImageInfo::FORMAT_RGBA ||
		vPixels.size() < (size_t)m_SourceWidth * m_SourceHeight * 4)
	{
		log_error("videorecorder", "Cannot read the video frame or the window size changed during recording");
		m_Failed = true;
	}
}

AVFrame *CVideo::AllocPicture(enum AVPixelFormat PixFmt, int Width, int Height)
{
	AVFrame *pPicture = av_frame_alloc();
	if(!pPicture)
	{
		log_error("videorecorder", "Could not allocate video frame");
		return nullptr;
	}

	pPicture->format = PixFmt;
	pPicture->width = Width;
	pPicture->height = Height;

	/* allocate the buffers for the frame data */
	const int FrameBufferAllocResult = av_frame_get_buffer(pPicture, 32);
	if(FrameBufferAllocResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(FrameBufferAllocResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not allocate video frame buffer: %s", aError);
		return nullptr;
	}

	return pPicture;
}

AVFrame *CVideo::AllocAudioFrame(enum AVSampleFormat SampleFmt, uint64_t ChannelLayout, int SampleRate, int NbSamples)
{
	AVFrame *pFrame = av_frame_alloc();
	if(!pFrame)
	{
		log_error("videorecorder", "Could not allocate audio frame");
		return nullptr;
	}

	pFrame->format = SampleFmt;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 24, 100)
	dbg_assert(av_channel_layout_from_mask(&pFrame->ch_layout, ChannelLayout) == 0, "Failed to set channel layout");
#else
	pFrame->channel_layout = ChannelLayout;
#endif
	pFrame->sample_rate = SampleRate;
	pFrame->nb_samples = NbSamples;

	if(NbSamples)
	{
		const int FrameBufferAllocResult = av_frame_get_buffer(pFrame, 0);
		if(FrameBufferAllocResult < 0)
		{
			char aError[AV_ERROR_MAX_STRING_SIZE];
			av_strerror(FrameBufferAllocResult, aError, sizeof(aError));
			log_error("videorecorder", "Could not allocate audio frame buffer: %s", aError);
			return nullptr;
		}
	}

	return pFrame;
}

bool CVideo::OpenVideo(COutputStream &Stream)
{
	AVCodecContext *pContext = Stream.m_pCodecContext;
	AVDictionary *pOptions = nullptr;
	av_dict_copy(&pOptions, m_pOptDict, 0);

	/* open the codec */
	const int VideoOpenResult = avcodec_open2(pContext, pContext->codec, &pOptions);
	av_dict_free(&pOptions);
	if(VideoOpenResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(VideoOpenResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not open video codec: %s", aError);
		return false;
	}

	Stream.m_vpFrames.clear();
	Stream.m_vpFrames.reserve(m_VideoThreads);

	/* allocate and init a re-usable frame */
	for(size_t i = 0; i < m_VideoThreads; ++i)
	{
		Stream.m_vpFrames.emplace_back(nullptr);
		Stream.m_vpFrames[i] = AllocPicture(pContext->pix_fmt, pContext->width, pContext->height);
		if(!Stream.m_vpFrames[i])
		{
			return false;
		}
	}

	for(size_t i = 0; i < m_VideoThreads; ++i)
	{
		auto *pSws = sws_getContext(m_SourceWidth, m_SourceHeight, LayerFrame() ? AV_PIX_FMT_RGBA64 : AV_PIX_FMT_RGBA,
			pContext->width, pContext->height, pContext->pix_fmt,
			SWS_FULL_CHR_H_INT | SWS_FULL_CHR_H_INP | SWS_ACCURATE_RND | SWS_BITEXACT, nullptr, nullptr, nullptr);
		if(!pSws)
			return false;
		Stream.m_vpSwsContexts.push_back(pSws);
		const int *pMatrix = sws_getCoefficients(COLOR_SPACE);
		if(sws_setColorspaceDetails(pSws, pMatrix, 1, pMatrix, 0, 0, 1 << 16, 1 << 16) < 0)
			return false;
	}

	/* copy the stream parameters to the muxer */
	const int AudioStreamCopyResult = avcodec_parameters_from_context(Stream.m_pStream->codecpar, pContext);
	if(AudioStreamCopyResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(AudioStreamCopyResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not copy video stream parameters: %s", aError);
		return false;
	}
	m_VideoFrameIndex = 0;
	return true;
}

bool CVideo::OpenAudio()
{
	AVCodecContext *pContext = m_AudioStream.m_pCodecContext;
	AVDictionary *pOptions = nullptr;
	av_dict_copy(&pOptions, m_pOptDict, 0);

	/* open it */
	const int AudioOpenResult = avcodec_open2(pContext, m_pAudioCodec, &pOptions);
	av_dict_free(&pOptions);
	if(AudioOpenResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(AudioOpenResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not open audio codec: %s", aError);
		return false;
	}

	int NbSamples;
	if(pContext->codec->capabilities & AV_CODEC_CAP_VARIABLE_FRAME_SIZE)
		NbSamples = 10000;
	else
		NbSamples = pContext->frame_size;

	m_AudioStream.m_vpFrames.clear();
	m_AudioStream.m_vpFrames.reserve(m_AudioThreads);

	m_AudioStream.m_vpTmpFrames.clear();
	m_AudioStream.m_vpTmpFrames.reserve(m_AudioThreads);

	/* allocate and init a re-usable frame */
	for(size_t i = 0; i < m_AudioThreads; ++i)
	{
		m_AudioStream.m_vpFrames.emplace_back(nullptr);
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 24, 100)
		m_AudioStream.m_vpFrames[i] = AllocAudioFrame(pContext->sample_fmt, pContext->ch_layout.u.mask, pContext->sample_rate, NbSamples);
#else
		m_AudioStream.m_vpFrames[i] = AllocAudioFrame(pContext->sample_fmt, pContext->channel_layout, pContext->sample_rate, NbSamples);
#endif
		if(!m_AudioStream.m_vpFrames[i])
		{
			return false;
		}

		m_AudioStream.m_vpTmpFrames.emplace_back(nullptr);
		m_AudioStream.m_vpTmpFrames[i] = AllocAudioFrame(AV_SAMPLE_FMT_S16, AV_CH_LAYOUT_STEREO, m_pSound->MixingRate(), NbSamples);
		if(!m_AudioStream.m_vpTmpFrames[i])
		{
			return false;
		}
	}

	/* copy the stream parameters to the muxer */
	const int AudioStreamCopyResult = avcodec_parameters_from_context(m_AudioStream.m_pStream->codecpar, pContext);
	if(AudioStreamCopyResult < 0)
	{
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(AudioStreamCopyResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not copy audio stream parameters: %s", aError);
		return false;
	}

	/* create resampling context */
	m_AudioStream.m_vpSwrContexts.clear();
	m_AudioStream.m_vpSwrContexts.resize(m_AudioThreads);
	for(size_t i = 0; i < m_AudioThreads; ++i)
	{
		m_AudioStream.m_vpSwrContexts[i] = swr_alloc();
		if(!m_AudioStream.m_vpSwrContexts[i])
		{
			log_error("videorecorder", "Could not allocate resampling context");
			return false;
		}

		/* set options */
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 24, 100)
		dbg_assert(av_opt_set_chlayout(m_AudioStream.m_vpSwrContexts[i], "in_chlayout", &pContext->ch_layout, 0) == 0, "invalid option");
#else
		dbg_assert(av_opt_set_int(m_AudioStream.m_vpSwrContexts[i], "in_channel_count", pContext->channels, 0) == 0, "invalid option");
#endif
		if(av_opt_set_int(m_AudioStream.m_vpSwrContexts[i], "in_sample_rate", m_pSound->MixingRate(), 0) != 0)
		{
			log_error("videorecorder", "Could not set audio sample rate to %d", m_pSound->MixingRate());
			return false;
		}
		dbg_assert(av_opt_set_sample_fmt(m_AudioStream.m_vpSwrContexts[i], "in_sample_fmt", AV_SAMPLE_FMT_S16, 0) == 0, "invalid option");
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 24, 100)
		dbg_assert(av_opt_set_chlayout(m_AudioStream.m_vpSwrContexts[i], "out_chlayout", &pContext->ch_layout, 0) == 0, "invalid option");
#else
		dbg_assert(av_opt_set_int(m_AudioStream.m_vpSwrContexts[i], "out_channel_count", pContext->channels, 0) == 0, "invalid option");
#endif
		dbg_assert(av_opt_set_int(m_AudioStream.m_vpSwrContexts[i], "out_sample_rate", pContext->sample_rate, 0) == 0, "invalid option");
		dbg_assert(av_opt_set_sample_fmt(m_AudioStream.m_vpSwrContexts[i], "out_sample_fmt", pContext->sample_fmt, 0) == 0, "invalid option");

		/* initialize the resampling context */
		const int ResamplingContextInitResult = swr_init(m_AudioStream.m_vpSwrContexts[i]);
		if(ResamplingContextInitResult < 0)
		{
			char aError[AV_ERROR_MAX_STRING_SIZE];
			av_strerror(ResamplingContextInitResult, aError, sizeof(aError));
			log_error("videorecorder", "Could not initialize resampling context: %s", aError);
			return false;
		}
	}

	m_AudioFrameIndex = 0;
	return true;
}

/* Add an output stream. */
bool CVideo::AddStream(COutputStream *pStream, AVFormatContext *pFormatContext, const AVCodec **ppCodec, enum AVCodecID CodecId) const
{
	/* find the encoder */
	pStream->m_pMuxer = pFormatContext;
	*ppCodec = CodecId == AV_CODEC_ID_PRORES ? avcodec_find_encoder_by_name("prores_ks") :
		CodecId == AV_CODEC_ID_HEVC ? avcodec_find_encoder_by_name("libx265") :
		CodecId == AV_CODEC_ID_H264 ? avcodec_find_encoder_by_name("libx264") : avcodec_find_encoder(CodecId);
	if(!(*ppCodec))
	{
		log_error("videorecorder", "Could not find encoder for codec '%s'", avcodec_get_name(CodecId));
		return false;
	}

	pStream->m_pStream = avformat_new_stream(pFormatContext, nullptr);
	if(!pStream->m_pStream)
	{
		log_error("videorecorder", "Could not allocate stream");
		return false;
	}
	pStream->m_pStream->id = pFormatContext->nb_streams - 1;
	AVCodecContext *pContext = avcodec_alloc_context3(*ppCodec);
	if(!pContext)
	{
		log_error("videorecorder", "Could not allocate encoding context");
		return false;
	}
	pStream->m_pCodecContext = pContext;

#if defined(CONF_ARCH_IA32) || defined(CONF_ARCH_ARM) || defined(CONF_ARCH_WASM)
	// use only 1 ffmpeg thread on 32-bit to save memory
	pContext->thread_count = 1;
#endif

	switch((*ppCodec)->type)
	{
	case AVMEDIA_TYPE_AUDIO:
	{
		const AVSampleFormat *pSampleFormats = nullptr;
		const int *pSampleRates = nullptr;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
		avcodec_get_supported_config(pContext, *ppCodec, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, (const void **)&pSampleFormats, nullptr);
		avcodec_get_supported_config(pContext, *ppCodec, AV_CODEC_CONFIG_SAMPLE_RATE, 0, (const void **)&pSampleRates, nullptr);
#else
		pSampleFormats = (*ppCodec)->sample_fmts;
		pSampleRates = (*ppCodec)->supported_samplerates;
#endif
		pContext->sample_fmt = pSampleFormats ? pSampleFormats[0] : AV_SAMPLE_FMT_FLTP;
		if(pSampleRates)
		{
			pContext->sample_rate = pSampleRates[0];
			for(int i = 0; pSampleRates[i]; i++)
			{
				if(pSampleRates[i] == m_pSound->MixingRate())
				{
					pContext->sample_rate = m_pSound->MixingRate();
					break;
				}
			}
		}
		else
		{
			pContext->sample_rate = m_pSound->MixingRate();
		}
		pContext->bit_rate = 256000;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 24, 100)
		dbg_assert(av_channel_layout_from_mask(&pContext->ch_layout, AV_CH_LAYOUT_STEREO) == 0, "Failed to set channel layout");
#else
		pContext->channels = 2;
		pContext->channel_layout = AV_CH_LAYOUT_STEREO;
#endif

		pStream->m_pStream->time_base.num = 1;
		pStream->m_pStream->time_base.den = pContext->sample_rate;
		break;
	}

	case AVMEDIA_TYPE_VIDEO:
		pContext->codec_id = CodecId;

		pContext->bit_rate = 400000;
		/* Resolution must be a multiple of two. */
		pContext->width = m_Width & ~1;
		pContext->height = m_Height & ~1;
		/* timebase: This is the fundamental unit of time (in seconds) in terms
		 * of which frame timestamps are represented. For fixed-fps content,
		 * timebase should be 1/framerate and timestamp increments should be
		 * identical to 1. */
		pStream->m_pStream->time_base.num = 1;
		pStream->m_pStream->time_base.den = m_FPS;
		pContext->time_base = pStream->m_pStream->time_base;

		pContext->gop_size = m_FPS; // Limit the distance between keyframes to one second.
		pContext->pix_fmt = AV_PIX_FMT_YUV420P;
		pContext->colorspace = COLOR_SPACE;
		pContext->color_primaries = AVCOL_PRI_BT709;
		pContext->color_trc = AVCOL_TRC_BT709;
		pContext->color_range = AVCOL_RANGE_MPEG;
		pContext->framerate = {m_FPS, 1};
		if(CodecId == AV_CODEC_ID_PRORES)
		{
			const auto &Output = m_LayerFrame.m_Output;
			const bool Alpha = pStream == &m_MapStream || (pStream == &m_TeeStream ? !m_LayerFrame.m_Green :
				!Output.Background() && (Output.Map() || !m_LayerFrame.m_Green));
			pContext->pix_fmt = Alpha ? AV_PIX_FMT_YUVA444P10LE : AV_PIX_FMT_YUV444P10LE;
			pContext->thread_count = 4;
			pContext->bit_rate = 0;
			if(g_Config.m_ClVideoMaxQuality)
			{
				pContext->flags |= AV_CODEC_FLAG_QSCALE;
				pContext->global_quality = FF_QP2LAMBDA;
				if(av_opt_set(pContext->priv_data, "quant_mat", "default", 0) < 0)
					return false;
			}
			if(av_opt_set(pContext->priv_data, "profile", "4444", 0) < 0 ||
				av_opt_set_int(pContext->priv_data, "alpha_bits", Alpha ? 16 : 0, 0) < 0)
				return false;
		}
		if(CodecId == AV_CODEC_ID_HEVC)
		{
			pContext->pix_fmt = AV_PIX_FMT_YUV420P10LE;
			pContext->codec_tag = MKTAG('h', 'v', 'c', '1');
			pContext->bit_rate = 0;
			if(av_opt_set(pContext->priv_data, "preset", "medium", 0) < 0 ||
				av_opt_set_int(pContext->priv_data, "crf", g_Config.m_ClVideoX264Crf, 0) < 0)
				return false;
		}
		if(pContext->codec_id == AV_CODEC_ID_MPEG2VIDEO)
		{
			/* just for testing, we also add B-frames */
			pContext->max_b_frames = 2;
		}
		if(pContext->codec_id == AV_CODEC_ID_MPEG1VIDEO)
		{
			/* Needed to avoid using macroblocks in which some coeffs overflow.
			 * This does not happen with normal video, it just happens here as
			 * the motion of the chroma plane does not match the luma plane. */
			pContext->mb_decision = 2;
		}
		if(CodecId == AV_CODEC_ID_H264)
		{
			static const char *s_apPresets[10] = {"ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow", "placebo"};
			dbg_assert(g_Config.m_ClVideoX264Preset < (int)std::size(s_apPresets), "preset index invalid: %d", g_Config.m_ClVideoX264Preset);
			dbg_assert(av_opt_set(pContext->priv_data, "preset", s_apPresets[g_Config.m_ClVideoX264Preset], 0) == 0, "invalid option");
			dbg_assert(av_opt_set_int(pContext->priv_data, "crf", g_Config.m_ClVideoX264Crf, 0) == 0, "invalid option");
		}
		break;

	default:
		break;
	}

	/* Some formats want stream headers to be separate. */
	if(pFormatContext->oformat->flags & AVFMT_GLOBALHEADER)
		pContext->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

	return true;
}

void CVideo::WriteFrame(COutputStream *pStream, size_t ThreadIndex)
{
	AVPacket *pPacket = av_packet_alloc();
	if(pPacket == nullptr)
	{
		m_Failed = true;
		log_error("videorecorder", "Could not allocate packet");
		return;
	}

	pPacket->data = nullptr;
	pPacket->size = 0;

	if(avcodec_send_frame(pStream->m_pCodecContext, pStream->m_vpFrames[ThreadIndex]) < 0)
	{
		m_Failed = true;
		av_packet_free(&pPacket);
		return;
	}
	int RecvResult = 0;
	do
	{
		RecvResult = avcodec_receive_packet(pStream->m_pCodecContext, pPacket);
		if(!RecvResult)
		{
			if(pStream->m_pCodecContext->codec_type == AVMEDIA_TYPE_VIDEO)
				pPacket->duration = 1;
			/* rescale output packet timestamp values from codec to stream timebase */
			av_packet_rescale_ts(pPacket, pStream->m_pCodecContext->time_base, pStream->m_pStream->time_base);
			pPacket->stream_index = pStream->m_pStream->index;

			const int WriteFrameResult = av_interleaved_write_frame(pStream->m_pMuxer, pPacket);
			if(WriteFrameResult < 0)
			{
				m_Failed = true;
				char aError[AV_ERROR_MAX_STRING_SIZE];
				av_strerror(WriteFrameResult, aError, sizeof(aError));
				log_error("videorecorder", "Could not write video frame: %s", aError);
			}
		}
		else
		{
			break;
		}
	} while(true);

	if(RecvResult && RecvResult != AVERROR(EAGAIN))
	{
		m_Failed = true;
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(RecvResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not encode video frame: %s", aError);
	}

	av_packet_free(&pPacket);
}

void CVideo::FinishFrames(COutputStream *pStream)
{
	if(!pStream->m_pCodecContext || !avcodec_is_open(pStream->m_pCodecContext))
		return;

	AVPacket *pPacket = av_packet_alloc();
	if(pPacket == nullptr)
	{
		m_Failed = true;
		log_error("videorecorder", "Could not allocate packet");
		return;
	}

	pPacket->data = nullptr;
	pPacket->size = 0;

	avcodec_send_frame(pStream->m_pCodecContext, nullptr);
	int RecvResult = 0;
	do
	{
		RecvResult = avcodec_receive_packet(pStream->m_pCodecContext, pPacket);
		if(!RecvResult)
		{
			if(pStream->m_pCodecContext->codec_type == AVMEDIA_TYPE_VIDEO)
				pPacket->duration = 1;
			/* rescale output packet timestamp values from codec to stream timebase */
			av_packet_rescale_ts(pPacket, pStream->m_pCodecContext->time_base, pStream->m_pStream->time_base);
			pPacket->stream_index = pStream->m_pStream->index;

			const int WriteFrameResult = av_interleaved_write_frame(pStream->m_pMuxer, pPacket);
			if(WriteFrameResult < 0)
			{
				m_Failed = true;
				char aError[AV_ERROR_MAX_STRING_SIZE];
				av_strerror(WriteFrameResult, aError, sizeof(aError));
				log_error("videorecorder", "Could not write video frame: %s", aError);
			}
		}
		else
		{
			break;
		}
	} while(true);

	if(RecvResult && RecvResult != AVERROR_EOF)
	{
		m_Failed = true;
		char aError[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(RecvResult, aError, sizeof(aError));
		log_error("videorecorder", "Could not finish recording: %s", aError);
	}

	av_packet_free(&pPacket);
}

void CVideo::CloseStream(COutputStream *pStream)
{
	avcodec_free_context(&pStream->m_pCodecContext);

	for(auto *pFrame : pStream->m_vpFrames)
		av_frame_free(&pFrame);
	pStream->m_vpFrames.clear();

	for(auto *pFrame : pStream->m_vpTmpFrames)
		av_frame_free(&pFrame);
	pStream->m_vpTmpFrames.clear();

	for(auto *pSwsContext : pStream->m_vpSwsContexts)
		sws_freeContext(pSwsContext);
	pStream->m_vpSwsContexts.clear();

	for(auto *pSwrContext : pStream->m_vpSwrContexts)
		swr_free(&pSwrContext);
	pStream->m_vpSwrContexts.clear();
}

#endif
