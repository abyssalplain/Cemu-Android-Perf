#include "Cafe/HW/Latte/Core/LattePerfHint.h"
#include "Cafe/HW/Latte/Core/Latte.h"

#if BOOST_PLAT_ANDROID
#include <dlfcn.h>
#include <unistd.h>
#include <sys/types.h>

namespace coreinit
{
	std::vector<pid_t> OSGetSchedulerThreadIdsCopy();
}

namespace LattePerfHint
{
	// the functions are looked up at runtime because Cemu still supports Android versions that don't have them (minSdk 30)
	struct APerformanceHintManager;
	struct APerformanceHintSession;
	using PFN_getManager = APerformanceHintManager* (*)();
	using PFN_createSession = APerformanceHintSession* (*)(APerformanceHintManager*, const int32_t*, size_t, int64_t);
	using PFN_updateTarget = int (*)(APerformanceHintSession*, int64_t);
	using PFN_reportActual = int (*)(APerformanceHintSession*, int64_t);
	using PFN_closeSession = void (*)(APerformanceHintSession*);
	// Android 15 (API 35): a frame's duration with its parts, including the GPU's. Lets Android raise the GPU clock when the
	// GPU's share of the frame is what makes it late, instead of only the CPU clocks
	struct AWorkDuration;
	using PFN_workDurationCreate = AWorkDuration* (*)();
	using PFN_workDurationRelease = void (*)(AWorkDuration*);
	using PFN_workDurationSetNs = void (*)(AWorkDuration*, int64_t);
	using PFN_reportActual2 = int (*)(APerformanceHintSession*, AWorkDuration*);

	static struct
	{
		bool loaded = false;
		bool available = false;
		PFN_getManager getManager = nullptr;
		PFN_createSession createSession = nullptr;
		PFN_updateTarget updateTarget = nullptr;
		PFN_reportActual reportActual = nullptr;
		PFN_closeSession closeSession = nullptr;
		bool gpuDurations = false;
		PFN_workDurationCreate workDurationCreate = nullptr;
		PFN_workDurationRelease workDurationRelease = nullptr;
		PFN_workDurationSetNs setStart = nullptr;
		PFN_workDurationSetNs setTotal = nullptr;
		PFN_workDurationSetNs setCpu = nullptr;
		PFN_workDurationSetNs setGpu = nullptr;
		PFN_reportActual2 reportActual2 = nullptr;
	}s_api;

	// everything below is only touched by the GPU thread, except the atomics read by the overlay
	static pid_t s_gpuThreadId = 0;
	static APerformanceHintSession* s_session = nullptr;
	static std::vector<int32_t> s_sessionThreadIds;
	static int64_t s_targetNs = 0;
	static std::chrono::steady_clock::time_point s_lastFrameEnd{};
	static uint32 s_framesUntilThreadCheck = 0;
	static uint32 s_failedAttempts = 0;
	static std::atomic_bool s_isActive = false;
	static AWorkDuration* s_workDuration = nullptr; // reused every frame
	static bool s_loggedGpuReporting = false;

	static constexpr int64_t kNsPerVsync = 16'683'333; // 59.94Hz
	static constexpr uint32 kMaxFailedAttempts = 5;

	static void LoadApi()
	{
		if (s_api.loaded)
			return;
		s_api.loaded = true;
		void* lib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
		if (!lib)
			return;
		s_api.getManager = (PFN_getManager)dlsym(lib, "APerformanceHint_getManager");
		s_api.createSession = (PFN_createSession)dlsym(lib, "APerformanceHint_createSession");
		s_api.updateTarget = (PFN_updateTarget)dlsym(lib, "APerformanceHint_updateTargetWorkDuration");
		s_api.reportActual = (PFN_reportActual)dlsym(lib, "APerformanceHint_reportActualWorkDuration");
		s_api.closeSession = (PFN_closeSession)dlsym(lib, "APerformanceHint_closeSession");
		s_api.available = s_api.getManager && s_api.createSession && s_api.updateTarget && s_api.reportActual && s_api.closeSession;
		if (!s_api.available)
		{
			cemuLog_log(LogType::Force, "Performance hints: not supported on this Android version (needs Android 13+)");
			return;
		}
		s_api.workDurationCreate = (PFN_workDurationCreate)dlsym(lib, "AWorkDuration_create");
		s_api.workDurationRelease = (PFN_workDurationRelease)dlsym(lib, "AWorkDuration_release");
		s_api.setStart = (PFN_workDurationSetNs)dlsym(lib, "AWorkDuration_setWorkPeriodStartTimestampNanos");
		s_api.setTotal = (PFN_workDurationSetNs)dlsym(lib, "AWorkDuration_setActualTotalDurationNanos");
		s_api.setCpu = (PFN_workDurationSetNs)dlsym(lib, "AWorkDuration_setActualCpuDurationNanos");
		s_api.setGpu = (PFN_workDurationSetNs)dlsym(lib, "AWorkDuration_setActualGpuDurationNanos");
		s_api.reportActual2 = (PFN_reportActual2)dlsym(lib, "APerformanceHint_reportActualWorkDuration2");
		s_api.gpuDurations = s_api.workDurationCreate && s_api.workDurationRelease && s_api.setStart && s_api.setTotal && s_api.setCpu && s_api.setGpu && s_api.reportActual2;
		cemuLog_log(LogType::Force, "Performance hints: GPU time reporting {}", s_api.gpuDurations ? "available (Android 15+)" : "not available (needs Android 15+), CPU only");
	}

	static int64_t GetTargetNs()
	{
		// the game picks its frame rate with GX2SetSwapInterval: 1 = 60 FPS, 2 = 30 FPS
		uint32 swapInterval = 1;
		if (LatteGPUState.sharedArea)
			swapInterval = LatteGPUState.sharedArea->swapInterval;
		swapInterval = std::clamp<uint32>(swapInterval, 1, 4);
		return kNsPerVsync * swapInterval;
	}

	static std::vector<int32_t> CollectThreadIds()
	{
		std::vector<int32_t> tids;
		if (s_gpuThreadId != 0)
			tids.emplace_back((int32_t)s_gpuThreadId);
		for (pid_t tid : coreinit::OSGetSchedulerThreadIdsCopy())
			tids.emplace_back((int32_t)tid);
		std::sort(tids.begin(), tids.end());
		return tids;
	}

	static void CloseSession()
	{
		if (s_session)
			s_api.closeSession(s_session);
		s_session = nullptr;
		s_sessionThreadIds.clear();
		s_isActive = false;
	}

	static void CreateSession(const std::vector<int32_t>& tids)
	{
		CloseSession();
		APerformanceHintManager* manager = s_api.getManager();
		if (!manager)
		{
			s_failedAttempts = kMaxFailedAttempts;
			cemuLog_log(LogType::Force, "Performance hints: not available on this device");
			return;
		}
		s_targetNs = GetTargetNs();
		s_session = s_api.createSession(manager, tids.data(), tids.size(), s_targetNs);
		if (!s_session)
		{
			s_failedAttempts++;
			cemuLog_log(LogType::Force, "Performance hints: failed to create session for {} threads", tids.size());
			return;
		}
		s_failedAttempts = 0;
		s_sessionThreadIds = tids;
		s_isActive = true;
		cemuLog_log(LogType::Force, "Performance hints: active for {} threads, target frame time {:.1f}ms", tids.size(), (double)s_targetNs / 1'000'000.0);
	}

	void RegisterGpuThread()
	{
		s_gpuThreadId = gettid();
	}

	bool WantsGpuTime()
	{
		return s_session && s_api.gpuDurations;
	}

	// reports the frame with the GPU's share. Returns false if it could not, then the caller reports the plain duration
	static bool ReportWithGpuTime(int64_t frameNs, uint64 gpuNs)
	{
		if (!s_api.gpuDurations || gpuNs == 0)
			return false;
		if (!s_workDuration)
			s_workDuration = s_api.workDurationCreate();
		if (!s_workDuration)
			return false;
		const int64_t nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		s_api.setStart(s_workDuration, std::max<int64_t>(nowNs - frameNs, 1));
		s_api.setTotal(s_workDuration, frameNs);
		// the frame-critical threads keep the CPU side busy for the whole frame (one of them is always working or handing off)
		s_api.setCpu(s_workDuration, frameNs);
		s_api.setGpu(s_workDuration, (int64_t)gpuNs);
		if (s_api.reportActual2(s_session, s_workDuration) != 0)
			return false;
		if (!s_loggedGpuReporting)
		{
			s_loggedGpuReporting = true;
			cemuLog_log(LogType::Force, "Performance hints: reporting GPU time per frame");
		}
		return true;
	}

	void OnFrameEnd(uint64 gpuNs)
	{
		LoadApi();
		if (!s_api.available || s_failedAttempts >= kMaxFailedAttempts)
			return;

		auto now = std::chrono::steady_clock::now();
		int64_t frameNs = std::chrono::duration_cast<std::chrono::nanoseconds>(now - s_lastFrameEnd).count();
		bool hasPreviousFrame = s_lastFrameEnd.time_since_epoch().count() != 0;
		s_lastFrameEnd = now;

		// emulated CPU threads can start after the first frames and are recreated when a title restarts, so check the thread list now and then
		if (s_framesUntilThreadCheck == 0)
		{
			s_framesUntilThreadCheck = 120;
			std::vector<int32_t> tids = CollectThreadIds();
			if (tids.size() >= 2 && tids != s_sessionThreadIds)
				CreateSession(tids);
		}
		else
			s_framesUntilThreadCheck--;

		if (!s_session || !hasPreviousFrame)
			return;

		int64_t targetNs = GetTargetNs();
		if (targetNs != s_targetNs)
		{
			s_targetNs = targetNs;
			s_api.updateTarget(s_session, s_targetNs);
		}

		// skip long gaps (loading screens, pause, app in background). Reporting them would keep clocks boosted for no benefit
		if (frameNs <= 0 || frameNs > 250'000'000)
			return;
		if (!ReportWithGpuTime(frameNs, gpuNs))
			s_api.reportActual(s_session, frameNs);
	}

	void Shutdown()
	{
		if (s_api.available)
			CloseSession();
		if (s_workDuration)
			s_api.workDurationRelease(s_workDuration);
		s_workDuration = nullptr;
		s_gpuThreadId = 0;
		s_lastFrameEnd = {};
		s_framesUntilThreadCheck = 0;
	}
}

#else

namespace LattePerfHint
{
	void RegisterGpuThread() {}
	void OnFrameEnd(uint64) {}
	void Shutdown() {}
	bool WantsGpuTime() { return false; }
}

#endif
