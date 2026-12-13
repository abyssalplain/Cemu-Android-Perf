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

	static struct
	{
		bool loaded = false;
		bool available = false;
		PFN_getManager getManager = nullptr;
		PFN_createSession createSession = nullptr;
		PFN_updateTarget updateTarget = nullptr;
		PFN_reportActual reportActual = nullptr;
		PFN_closeSession closeSession = nullptr;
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
			cemuLog_log(LogType::Force, "Performance hints: not supported on this Android version (needs Android 13+)");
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

	void OnFrameEnd()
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
		s_api.reportActual(s_session, frameNs);
	}

	void Shutdown()
	{
		if (s_api.available)
			CloseSession();
		s_gpuThreadId = 0;
		s_lastFrameEnd = {};
		s_framesUntilThreadCheck = 0;
	}
}

#else

namespace LattePerfHint
{
	void RegisterGpuThread() {}
	void OnFrameEnd() {}
	void Shutdown() {}
}

#endif
