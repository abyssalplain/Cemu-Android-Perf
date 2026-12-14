#pragma once

#define PERFORMANCE_MONITOR_TRACK_CYCLES	(5) // one cycle lasts one second

// todo - replace PPCTimer with HighResolutionTimer.h
uint64 PPCTimer_getRawTsc();
uint64 PPCTimer_tscToMicroseconds(uint64 us);

class LattePerfStatTimer
{
public:
	void beginMeasuring()
	{
		timerStart = PPCTimer_getRawTsc();
	}

	void endMeasuring()
	{
		uint64 dif = PPCTimer_getRawTsc() - timerStart;
		currentSum += dif;
	}

	void frameFinished()
	{
		previousFrame = currentSum;
		currentSum = 0;
	}

	uint64 getPreviousFrameValue()
	{
		return previousFrame;
	}

private:
	uint64 currentSum{};
	uint64 previousFrame{};
	uint64 timerStart{};
};

// time and count of one kind of wait, per frame. Written by the waiting thread, read and reset by the render thread at
// frame end; a sample that straddles the reset may land in either frame
class LattePerfWaitStat
{
public:
	void begin() { m_start = PPCTimer_getRawTsc(); }
	void end()
	{
		m_sum.fetch_add(PPCTimer_getRawTsc() - m_start, std::memory_order_relaxed);
		m_count.fetch_add(1, std::memory_order_relaxed);
	}
	void frameFinished()
	{
		m_sumPrevious = m_sum.exchange(0, std::memory_order_relaxed);
		m_countPrevious = m_count.exchange(0, std::memory_order_relaxed);
	}
	uint64 getPreviousFrameTime() const { return m_sumPrevious; }
	uint32 getPreviousFrameCount() const { return m_countPrevious; }

private:
	std::atomic<uint64> m_sum{};
	std::atomic<uint32> m_count{};
	uint64 m_sumPrevious{};
	uint32 m_countPrevious{};
	uint64 m_start{};
};

class LattePerfStatCounter
{
public:
	void increment()
	{
		m_value++;
	}

	void increment(uint32 count)
	{
		m_value += count;
	}

	void decrement()
	{
		cemu_assert_debug(m_value > 0);
		m_value--;
	}

	void decrement(uint32 count)
	{
		cemu_assert_debug(count <= m_value);
		m_value -= count;
	}

	uint32 get()
	{
		return m_value;
	}

	void reset()
	{
		m_value = 0;
	}

private:
	std::atomic_uint32_t m_value{};
};

typedef struct
{
	struct
	{
		// CPU
		uint64 lastCycleCount;
		uint64 skippedCycles;
		uint32 recompilerLeaveCount; // increased everytime the recompiler switches back to interpreter
		uint32 threadLeaveCount; // increased everytime a thread gives up it's timeslice
		// GPU
		uint32 lastUpdate;
		uint32 frameCounter;
		uint32 drawCallCounter;
		uint32 fastDrawCallCounter;
		uint32 shaderBindCount;
		uint64 vertexDataUploaded; // amount of vertex data uploaded to GPU (bytes)
		uint64 vertexDataCached; // amount of vertex data reused from GPU cache (bytes)
		uint64 uniformBankUploadedData; // amount of uniform buffer data (excluding remapped uniforms) uploaded to GPU
		uint64 uniformBankUploadedCount; // number of separate uploads for uniformBankDataUploaded
		uint64 indexDataUploaded;
		uint64 indexDataCached;
	}cycle[PERFORMANCE_MONITOR_TRACK_CYCLES];
	sint32 cycleIndex;
	// new stats
	LattePerfStatTimer gpuTime_frameTime;
	LattePerfStatTimer gpuTime_shaderCreate;
	LattePerfStatTimer gpuTime_idleTime; // time spent waiting for new commands from CPU
	LattePerfStatTimer gpuTime_fenceTime; // time spent waiting for fence condition

	LattePerfStatTimer gpuTime_dcStageTextures; // drawcall texture/mrt setup
	LattePerfStatTimer gpuTime_dcStageVertexMgr; // drawcall vertex setup and upload
	LattePerfStatTimer gpuTime_dcStageShaderAndUniformMgr; // drawcall shader setup and uniform management/upload
	LattePerfStatTimer gpuTime_dcStageIndexMgr; // drawcall index data setup and upload
	LattePerfStatTimer gpuTime_dcStageMRT; // drawcall render target API

	LattePerfStatTimer gpuTime_dcStageDrawcallAPI; // drawcall api call
	LattePerfStatTimer gpuTime_waitForAsync; // waiting for operations to complete (e.g. GX2DrawDone or force texture readback) Also includes texture readback and occlusion query polling logic

	// generic
	uint32 numCompiledVS; // number of compiled vertex shader programs
	uint32 numCompiledGS; // number of compiled geometry shader programs
	uint32 numCompiledPS; // number of compiled pixel shader programs

	// Vulkan
	struct  
	{
		LattePerfStatCounter numDescriptorSets;
		LattePerfStatCounter numDescriptorDynUniformBuffers;
		LattePerfStatCounter numDescriptorStorageBuffers;
		LattePerfStatCounter numDescriptorSamplerTextures;
		LattePerfStatCounter numGraphicPipelines;
		LattePerfStatCounter numImages;
		LattePerfStatCounter numImageViews;
		LattePerfStatCounter numSamplers;
		LattePerfStatCounter numRenderPass;
		LattePerfStatCounter numFramebuffer;

		// per frame
		LattePerfStatCounter numDrawBarriersPerFrame;
		// draws that read the image being drawn into (feedback loop). With VK_EXT_attachment_feedback_loop(_dynamic_state)
		// the barrier stays inside the render pass, or is skipped when the game did not ask to see its own writes.
		// Without the extensions the render pass is split instead, which stores and reloads all tiles on Adreno
		LattePerfStatCounter numFeedbackBarriersInPassPerFrame;
		LattePerfStatCounter numFeedbackBarriersSkippedPerFrame;
		LattePerfStatCounter numSelfDependencyPassSplitsPerFrame;
		LattePerfStatCounter numBeginRenderpassPerFrame;
		LattePerfStatCounter numSkippedDrawsPerFrame; // pipeline not ready, drawcall skipped (async compile)
		// texture readbacks at GX2DrawDone, per frame: copies only started there (the game asked shortly before), readbacks
		// the GPU had not finished yet (waited for, or left in flight with vk_drawdone_skip_readback_sync), readbacks already
		// done. For the waited ones: command buffers the GPU still had to finish first, and draws not yet submitted at all
		// image clears per frame: folded into the next render pass (load op CLEAR) or done as a separate operation
		// render passes per frame: why they ended (VulkanRenderer::PassEnd order), size, attachment load/store traffic
		LattePerfStatCounter passEndReasons[13];
		LattePerfStatCounter passesResumedSameTargets;
		LattePerfStatCounter copyDrawPasses;
		LattePerfStatCounter bufferUploadBytes;
		LattePerfStatCounter passesEmpty;
		LattePerfStatCounter passesSmall;
		LattePerfStatCounter passDraws;
		LattePerfStatCounter passAttachments;
		LattePerfStatCounter passAttachmentKPixels;
		LattePerfStatCounter passClearedAttachments;
		LattePerfStatCounter clearsFolded;
		LattePerfStatCounter clearsSeparate;
		LattePerfStatCounter readbackStartedAtDrawDone;
		LattePerfStatCounter readbackWaited;
		LattePerfStatCounter readbackLeftInFlight;
		LattePerfStatCounter readbackReady;
		LattePerfStatCounter readbackBuffersAhead;
		LattePerfStatCounter readbackUnsubmittedDraws;
		LattePerfStatCounter numLinkedPipelineDrawsPerFrame; // drawn with a fast-linked pipeline while the optimized one compiles
		LattePerfStatCounter numSyncPipelineCompilesPerFrame; // render thread had to wait for a pipeline compile
		LattePerfStatTimer gpuTime_syncPipelineCompile; // time the render thread spent on those
		LattePerfStatTimer gpuTime_swapTotal; // whole SwapBuffers call (not part of gpuTime_frameTime)
		// color textures created since boot, and how many of them were later viewed in a different Vulkan format.
		// Every color texture is created with VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT so such views are possible, which costs
		// framebuffer compression on Adreno. These counts show how often the flag is actually needed
		uint32 numColorTexturesCreated;
		uint32 numColorTexturesReinterpreted;
		uint32 numCompressionFallbacks; // views of compressible (non-mutable) textures that had to use the texture's own format
		std::atomic<sint32> gameThreadCpu{ -1 }; // host core the thread calling GX2DrawDone last ran on
		std::atomic<uint64> gameThreadAllowedCores{ 0 }; // and the cores it was allowed to run on (bit n = core n)
		// emulated CPU (all three Wii U cores): Wii U instructions executed per frame, and how many of them ran in the
		// interpreter instead of translated ARM code. OS calls count as 500 instructions, like they do for time slices
		std::atomic<uint64> ppcInstructions{ 0 };
		std::atomic<uint64> ppcInterpreted{ 0 };
		uint64 ppcInstructionsPrevious = 0;
		uint64 ppcInterpretedPrevious = 0;
		// functions the translator finished, and functions it gave up on (they run in the interpreter every time)
		std::atomic<uint32> ppcFunctionsTranslated{ 0 };
		std::atomic<uint32> ppcFunctionsFailed{ 0 };
		// direct jumps between translated functions (totals since boot)
		std::atomic<uint32> ppcDirectJumpsLinked{ 0 };
		std::atomic<uint32> ppcDirectJumpsUnlinked{ 0 };
		std::atomic<uint32> ppcDirectJumpsOutOfRange{ 0 };
		std::atomic<uint32> ppcDirectJumpsFailed{ 0 };
		std::atomic<uint32> ppcCodeRegionUsedKB{ 0 }; // shared code region (direct jumps on)
		std::atomic<uint32> ppcCodeOutsideRegion{ 0 }; // functions that did not fit
		// translator thread: longest wait of new code in the queue before translation started, and time spent translating.
		// Collected over one second for the overlay
		std::atomic<uint32> ppcQueueWaitMaxUs{ 0 };
		std::atomic<uint32> ppcTranslateBusyUs{ 0 };
		uint32 ppcQueueWaitMaxUsShown = 0;
		uint32 ppcTranslateBusyUsShown = 0;
		uint64 ppcTranslatorStatsResetTick = 0;
		// where the game's main thread waits for the emulated GPU (the render thread and, through it, the real GPU)
		LattePerfWaitStat gameWait_drawDone; // GX2DrawDone: until the render thread reached that point (and finished the sync below)
		LattePerfWaitStat gameWait_flip; // GX2WaitForFlip / swap throttle: until a requested frame was shown
		LattePerfWaitStat gameWait_ringFull; // command ring buffer full: until the render thread consumed enough of it
		LattePerfWaitStat gameWait_vsync; // GX2WaitForVsync
		// what the render thread does for each GX2DrawDone sync (IT_HLE_SYNC_ASYNC_OPERATIONS)
		LattePerfWaitStat syncReadbacks; // wait until every started texture readback has reached the CPU
		LattePerfWaitStat syncQueries; // wait until every occlusion query has a result

		// extra measurements, only taken while the debug overlay is shown
		bool profileStages; // performanceMonitor is zero-initialized (no default here, the struct is a C-style typedef)
		LattePerfStatTimer gpuTime_gpuWait; // render thread blocked until the GPU finished a command buffer (free command buffer, readbacks, queries)
		uint32 drawsPrevious; // draws in the previous frame
		uint32 drawCounterAtFrameStart;
		// GPU busy time from timestamps written at the start and end of every command buffer
		// (measured while the overlay is shown, or when Android's performance hints take the GPU's time)
		uint64 gpuBusyNsCurrent;
		uint64 gpuBusyNsPrevious;
		uint32 gpuBusyCmdBuffersCurrent;
		uint32 gpuBusyCmdBuffersPrevious;
		uint64 gpuNoWorkNsCurrent;
		uint64 gpuNoWorkNsPrevious;
		uint64 gpuUnexplainedNsCurrent;
		uint64 gpuUnexplainedNsPrevious;
	}vk;

	// calculated stats (per frame)
	struct
	{
		uint32 indexDataUploadPerFrame;
	}stats;
}performanceMonitor_t;

extern performanceMonitor_t performanceMonitor;

// measures a timer only while the debug overlay is on
class LatteStageTimer
{
public:
	explicit LatteStageTimer(LattePerfStatTimer& timer) : m_timer(performanceMonitor.vk.profileStages ? &timer : nullptr)
	{
		if (m_timer)
			m_timer->beginMeasuring();
	}
	~LatteStageTimer() { stop(); }
	void stop()
	{
		if (m_timer)
			m_timer->endMeasuring();
		m_timer = nullptr;
	}
	LatteStageTimer(const LatteStageTimer&) = delete;
	LatteStageTimer& operator=(const LatteStageTimer&) = delete;
private:
	LattePerfStatTimer* m_timer;
};

void LattePerformanceMonitor_frameEnd();
void LattePerformanceMonitor_frameBegin();

#define beginPerfMonProfiling(__obj) if( THasProfiling ) __obj.beginMeasuring()
#define endPerfMonProfiling(__obj) if( THasProfiling ) __obj.endMeasuring()