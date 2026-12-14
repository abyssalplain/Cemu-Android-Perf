#include "config/CemuConfig.h"
#include "Cafe/HW/Latte/Core/LattePerformanceMonitor.h"
#include "util/highresolutiontimer/HighResolutionTimer.h"
#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteOverlay.h"
#include "WindowSystem.h"

performanceMonitor_t performanceMonitor{};

void LattePerformanceMonitor_frameEnd()
{
	// per-frame stats
	performanceMonitor.gpuTime_shaderCreate.frameFinished();
	performanceMonitor.gpuTime_frameTime.frameFinished();
	performanceMonitor.gpuTime_idleTime.frameFinished();
	performanceMonitor.gpuTime_fenceTime.frameFinished();

	performanceMonitor.gpuTime_dcStageTextures.frameFinished();
	performanceMonitor.gpuTime_dcStageVertexMgr.frameFinished();
	performanceMonitor.gpuTime_dcStageShaderAndUniformMgr.frameFinished();
	performanceMonitor.gpuTime_dcStageIndexMgr.frameFinished();
	performanceMonitor.gpuTime_dcStageMRT.frameFinished();
	performanceMonitor.gpuTime_dcStageDrawcallAPI.frameFinished();
	performanceMonitor.gpuTime_waitForAsync.frameFinished();
	performanceMonitor.vk.gpuTime_syncPipelineCompile.frameFinished();
	performanceMonitor.vk.gpuTime_swapTotal.frameFinished();
	performanceMonitor.vk.gpuTime_gpuWait.frameFinished();
	performanceMonitor.vk.gameWait_drawDone.frameFinished();
	performanceMonitor.vk.gameWait_flip.frameFinished();
	performanceMonitor.vk.gameWait_ringFull.frameFinished();
	performanceMonitor.vk.gameWait_vsync.frameFinished();
	performanceMonitor.vk.ppcInstructionsPrevious = performanceMonitor.vk.ppcInstructions.exchange(0, std::memory_order_relaxed);
	performanceMonitor.vk.ppcInterpretedPrevious = performanceMonitor.vk.ppcInterpreted.exchange(0, std::memory_order_relaxed);
	{
		// translator queue wait and busy time are shown per second: new code arrives in bursts, a single frame says little
		uint64 nowTick = HighResolutionTimer::now().getTick();
		uint64 freq = HighResolutionTimer::getFrequency();
		if (nowTick - performanceMonitor.vk.ppcTranslatorStatsResetTick >= freq)
		{
			performanceMonitor.vk.ppcTranslatorStatsResetTick = nowTick;
			performanceMonitor.vk.ppcQueueWaitMaxUsShown = performanceMonitor.vk.ppcQueueWaitMaxUs.exchange(0, std::memory_order_relaxed);
			performanceMonitor.vk.ppcTranslateBusyUsShown = performanceMonitor.vk.ppcTranslateBusyUs.exchange(0, std::memory_order_relaxed);
		}
	}
	performanceMonitor.vk.syncReadbacks.frameFinished();
	performanceMonitor.vk.syncQueries.frameFinished();
	performanceMonitor.vk.drawsPrevious = LatteGPUState.drawCallCounter - performanceMonitor.vk.drawCounterAtFrameStart;
	performanceMonitor.vk.drawCounterAtFrameStart = LatteGPUState.drawCallCounter;
	performanceMonitor.vk.gpuBusyNsPrevious = performanceMonitor.vk.gpuBusyNsCurrent;
	performanceMonitor.vk.gpuBusyNsCurrent = 0;
	performanceMonitor.vk.gpuBusyCmdBuffersPrevious = performanceMonitor.vk.gpuBusyCmdBuffersCurrent;
	performanceMonitor.vk.gpuBusyCmdBuffersCurrent = 0;
	performanceMonitor.vk.gpuNoWorkNsPrevious = performanceMonitor.vk.gpuNoWorkNsCurrent;
	performanceMonitor.vk.gpuNoWorkNsCurrent = 0;
	performanceMonitor.vk.gpuUnexplainedNsPrevious = performanceMonitor.vk.gpuUnexplainedNsCurrent;
	performanceMonitor.vk.gpuUnexplainedNsCurrent = 0;
	performanceMonitor.vk.profileStages = GetConfig().overlay.debug;

	uint32 elapsedTime = GetTickCount() - performanceMonitor.cycle[performanceMonitor.cycleIndex].lastUpdate;
	if (elapsedTime >= 1000)
	{
		bool isFirstUpdate = performanceMonitor.cycle[performanceMonitor.cycleIndex].lastUpdate == 0;
		// sum up raw stats
		uint32 totalElapsedTime = GetTickCount() - performanceMonitor.cycle[(performanceMonitor.cycleIndex + 1) % PERFORMANCE_MONITOR_TRACK_CYCLES].lastUpdate;
		uint32 totalElapsedTimeFPS = GetTickCount() - performanceMonitor.cycle[(performanceMonitor.cycleIndex + PERFORMANCE_MONITOR_TRACK_CYCLES - 1) % PERFORMANCE_MONITOR_TRACK_CYCLES].lastUpdate;
		uint32 elapsedFrames = 0;
		uint32 elapsedFrames2S = 0; // elapsed frames for last two entries (seconds)
		uint64 skippedCycles = 0;
		uint64 vertexDataUploaded = 0;
		uint64 vertexDataCached = 0;
		uint64 uniformBankUploadedData = 0;
		uint64 uniformBankUploadedCount = 0;
		uint64 indexDataUploaded = 0;
		uint64 indexDataCached = 0;
		uint32 frameCounter = 0;
		uint32 drawCallCounter = 0;
		uint32 fastDrawCallCounter = 0;
		uint32 shaderBindCounter = 0;
		uint32 recompilerLeaveCount = 0;
		uint32 threadLeaveCount = 0;
		for (sint32 i = 0; i < PERFORMANCE_MONITOR_TRACK_CYCLES; i++)
		{
			elapsedFrames += performanceMonitor.cycle[i].frameCounter;
			skippedCycles += performanceMonitor.cycle[i].skippedCycles;
			vertexDataUploaded += performanceMonitor.cycle[i].vertexDataUploaded;
			vertexDataCached += performanceMonitor.cycle[i].vertexDataCached;
			uniformBankUploadedData += performanceMonitor.cycle[i].uniformBankUploadedData;
			uniformBankUploadedCount += performanceMonitor.cycle[i].uniformBankUploadedCount;
			indexDataUploaded += performanceMonitor.cycle[i].indexDataUploaded;
			indexDataCached += performanceMonitor.cycle[i].indexDataCached;
			frameCounter += performanceMonitor.cycle[i].frameCounter;
			drawCallCounter += performanceMonitor.cycle[i].drawCallCounter;
			fastDrawCallCounter += performanceMonitor.cycle[i].fastDrawCallCounter;
			shaderBindCounter += performanceMonitor.cycle[i].shaderBindCount;
			recompilerLeaveCount += performanceMonitor.cycle[i].recompilerLeaveCount;
			threadLeaveCount += performanceMonitor.cycle[i].threadLeaveCount;
		}
		elapsedFrames = std::max<uint32>(elapsedFrames, 1);
		elapsedFrames2S = performanceMonitor.cycle[(performanceMonitor.cycleIndex + PERFORMANCE_MONITOR_TRACK_CYCLES - 0) % PERFORMANCE_MONITOR_TRACK_CYCLES].frameCounter;
		elapsedFrames2S += performanceMonitor.cycle[(performanceMonitor.cycleIndex + PERFORMANCE_MONITOR_TRACK_CYCLES - 1) % PERFORMANCE_MONITOR_TRACK_CYCLES].frameCounter;
		elapsedFrames2S = std::max<uint32>(elapsedFrames2S, 1);
		// calculate stats
		uint64 passedCycles = PPCInterpreter_getMainCoreCycleCounter() - performanceMonitor.cycle[(performanceMonitor.cycleIndex + 1) % PERFORMANCE_MONITOR_TRACK_CYCLES].lastCycleCount;
		passedCycles -= skippedCycles;
		uint64 vertexDataUploadPerFrame = (vertexDataUploaded / (uint64)elapsedFrames);
		vertexDataUploadPerFrame /= 1024ULL;
		uint64 vertexDataCachedPerFrame = (vertexDataCached / (uint64)elapsedFrames);
		vertexDataCachedPerFrame /= 1024ULL;
		uint64 uniformBankDataUploadedPerFrame = (uniformBankUploadedData / (uint64)elapsedFrames);
		uniformBankDataUploadedPerFrame /= 1024ULL;
		uint32 uniformBankCountUploadedPerFrame = (uint32)(uniformBankUploadedCount / (uint64)elapsedFrames);
		uint64 indexDataUploadPerFrame = (indexDataUploaded / (uint64)elapsedFrames);

		double fps = (double)elapsedFrames2S * 1000.0 / (double)totalElapsedTimeFPS;
		uint32 shaderBindsPerFrame = shaderBindCounter / elapsedFrames;
		passedCycles = passedCycles * 1000ULL / totalElapsedTime;
		uint32 rlps = (uint32)((uint64)recompilerLeaveCount * 1000ULL / (uint64)totalElapsedTime);
		uint32 tlps = (uint32)((uint64)threadLeaveCount * 1000ULL / (uint64)totalElapsedTime);
		// set stats
		performanceMonitor.stats.indexDataUploadPerFrame = indexDataUploadPerFrame;
		// next counter cycle
		sint32 nextCycleIndex = (performanceMonitor.cycleIndex + 1) % PERFORMANCE_MONITOR_TRACK_CYCLES;
		performanceMonitor.cycle[nextCycleIndex].drawCallCounter = 0;
		performanceMonitor.cycle[nextCycleIndex].fastDrawCallCounter = 0;
		performanceMonitor.cycle[nextCycleIndex].frameCounter = 0;
		performanceMonitor.cycle[nextCycleIndex].shaderBindCount = 0;
		performanceMonitor.cycle[nextCycleIndex].lastCycleCount = PPCInterpreter_getMainCoreCycleCounter();
		performanceMonitor.cycle[nextCycleIndex].skippedCycles = 0;
		performanceMonitor.cycle[nextCycleIndex].vertexDataUploaded = 0;
		performanceMonitor.cycle[nextCycleIndex].vertexDataCached = 0;
		performanceMonitor.cycle[nextCycleIndex].uniformBankUploadedData = 0;
		performanceMonitor.cycle[nextCycleIndex].uniformBankUploadedCount = 0;
		performanceMonitor.cycle[nextCycleIndex].indexDataUploaded = 0;
		performanceMonitor.cycle[nextCycleIndex].indexDataCached = 0;
		performanceMonitor.cycle[nextCycleIndex].recompilerLeaveCount = 0;
		performanceMonitor.cycle[nextCycleIndex].threadLeaveCount = 0;
		performanceMonitor.cycleIndex = nextCycleIndex;

		// next update in 1 second
		performanceMonitor.cycle[performanceMonitor.cycleIndex].lastUpdate = GetTickCount();

		if (isFirstUpdate)
		{
			LatteOverlay_updateStats(0.0, 0, 0);
			WindowSystem::UpdateWindowTitles(false, false, 0.0);
		}
		else
		{
			LatteOverlay_updateStats(fps, drawCallCounter / elapsedFrames, fastDrawCallCounter / elapsedFrames);
			WindowSystem::UpdateWindowTitles(false, false, fps);
		}
	}
}

void LattePerformanceMonitor_frameBegin()
{
	performanceMonitor.vk.numDrawBarriersPerFrame.reset();
	performanceMonitor.vk.numFeedbackBarriersInPassPerFrame.reset();
	performanceMonitor.vk.numFeedbackBarriersSkippedPerFrame.reset();
	performanceMonitor.vk.numSelfDependencyPassSplitsPerFrame.reset();
	performanceMonitor.vk.numBeginRenderpassPerFrame.reset();
	performanceMonitor.vk.numSkippedDrawsPerFrame.reset();
	performanceMonitor.vk.readbackStartedAtDrawDone.reset();
	performanceMonitor.vk.clearsFolded.reset();
	performanceMonitor.vk.clearsSeparate.reset();
	for (auto& c : performanceMonitor.vk.passEndReasons)
		c.reset();
	performanceMonitor.vk.passesEmpty.reset();
	performanceMonitor.vk.passesResumedSameTargets.reset();
	performanceMonitor.vk.copyDrawPasses.reset();
	performanceMonitor.vk.bufferUploadBytes.reset();
	performanceMonitor.vk.passesSmall.reset();
	performanceMonitor.vk.passDraws.reset();
	performanceMonitor.vk.passAttachments.reset();
	performanceMonitor.vk.passAttachmentKPixels.reset();
	performanceMonitor.vk.passClearedAttachments.reset();
	performanceMonitor.vk.readbackWaited.reset();
	performanceMonitor.vk.readbackLeftInFlight.reset();
	performanceMonitor.vk.readbackReady.reset();
	performanceMonitor.vk.readbackBuffersAhead.reset();
	performanceMonitor.vk.readbackUnsubmittedDraws.reset();
	performanceMonitor.vk.numLinkedPipelineDrawsPerFrame.reset();
	performanceMonitor.vk.numSyncPipelineCompilesPerFrame.reset();
}
