#include "Cafe/HW/Espresso/Const.h"
#include "config/ActiveSettings.h"
#include "util/helpers/fspinlock.h"
#include "util/highresolutiontimer/HighResolutionTimer.h"
#include "Common/cpu_features.h"

#if defined(ARCH_X86_64)
#include <immintrin.h>
#pragma intrinsic(__rdtsc)
#endif

#if defined(__aarch64__) && defined(__SIZEOF_INT128__)
#define PPCTIMER_LOCKFREE 1
#endif

uint64 _rdtscLastMeasure = 0;
#if PPCTIMER_LOCKFREE
static uint64 s_lockFreeStartCounter = 0; // counter value when the emulated clock started (PPCTimer_init, PPCTimer_start)
#endif
uint64 _rdtscFrequency = 0;

struct uint128_t
{
	uint64 low;
	uint64 high;
};

static_assert(sizeof(uint128_t) == 16);

uint128_t _rdtscAcc{};

uint64 muldiv64(uint64 a, uint64 b, uint64 d)
{
	uint64 diva = a / d;
	uint64 moda = a % d;
	uint64 divb = b / d;
	uint64 modb = b % d;
	return diva * b + moda * divb + moda * modb / d;
}

uint64 PPCTimer_estimateRDTSCFrequency()
{
    #if defined(ARCH_X86_64)
	if (!g_CPUFeatures.x86.invariant_tsc)
		cemuLog_log(LogType::Force, "Invariant TSC not supported");
    #endif

	_mm_mfence();
	uint64 tscStart = __rdtsc();
	unsigned int startTime = GetTickCount();
	HRTick startTick = HighResolutionTimer::now().getTick();
	// wait roughly 3 seconds
	while (true)
	{
		if ((GetTickCount() - startTime) >= 3000)
			break;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	_mm_mfence();
	HRTick stopTick = HighResolutionTimer::now().getTick();
	uint64 tscEnd = __rdtsc();
	// derive frequency approximation from measured time difference
	uint64 tsc_diff = tscEnd - tscStart;
	uint64 hrtFreq = 0;
	uint64 hrtDiff = HighResolutionTimer::getTimeDiffEx(startTick, stopTick, hrtFreq);
	uint64 tsc_freq = muldiv64(tsc_diff, hrtFreq, hrtDiff);

	// uint64 freqMultiplier = tsc_freq / hrtFreq;
	//cemuLog_log(LogType::Force, "RDTSC measurement test:");
	//cemuLog_log(LogType::Force, "TSC-diff:   0x{:016x}", tsc_diff);
	//cemuLog_log(LogType::Force, "TSC-freq:   0x{:016x}", tsc_freq);
	//cemuLog_log(LogType::Force, "HPC-diff:   0x{:016x}", qpc_diff);
	//cemuLog_log(LogType::Force, "HPC-freq:   0x{:016x}", (uint64)qpc_freq.QuadPart);
	//cemuLog_log(LogType::Force, "Multiplier: 0x{:016x}", freqMultiplier);

	return tsc_freq;
}

int PPCTimer_initThread()
{
	_rdtscFrequency = PPCTimer_estimateRDTSCFrequency();
	return 0;
}

void PPCTimer_init()
{
	std::thread t(PPCTimer_initThread);
	t.detach();
	_rdtscLastMeasure = __rdtsc();
#if PPCTIMER_LOCKFREE
	s_lockFreeStartCounter = _rdtscLastMeasure;
#endif
}

uint64 _tickSummary = 0;
FSpinlock sTimerSpinlock;

#if PPCTIMER_LOCKFREE
// Lock-free emulated clock for ARM64. The generic counter (cntvct_el0) is the same on every core and never goes backwards,
// so the emulated time is a pure function of it: ticks = base + (counter - start) * CORE_CLOCK / frequency. The division
// is replaced by a fixed-point multiply prepared once, which is exact to well under one tick over days of play.
// The previous version took a global spinlock, a full memory fence and a 128-bit division on every read, and all three
// emulated cores read the clock often. The state below only changes when the clock starts, when the counter frequency
// becomes known, and when the timer speed setting (timer shift) changes; readers then see a new, never modified object
struct PPCTimerLockFreeState
{
	uint64 startCounter; // counter value at which baseTicks was the emulated time
	uint64 baseTicks;
	uint64 multiplier; // CORE_CLOCK / frequency in fixed point, multiplierShift fractional bits
	uint32 multiplierShift;
	uint8 timerShift; // ActiveSettings::GetTimerShiftFactor() this state was made for (3 = normal speed)
};
static std::atomic<PPCTimerLockFreeState*> s_lockFreeTimerState{ nullptr };

static inline uint64 PPCTimer_readCounterOrdered()
{
	uint64 t;
	asm volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(t) :: "memory"); // isb: don't read the counter before earlier instructions
	return t;
}

static inline uint64 PPCTimer_lockFreeTicksAt(const PPCTimerLockFreeState* s, uint64 counter)
{
	uint64 delta = counter > s->startCounter ? counter - s->startCounter : 0;
	uint64 ticks = (uint64)(((unsigned __int128)delta * s->multiplier) >> s->multiplierShift);
	// timer scaling, as in the previous version: *8, then shift by the timer speed setting
	return s->baseTicks + ((ticks << 3ull) >> s->timerShift);
}

static PPCTimerLockFreeState* PPCTimer_makeLockFreeState(uint64 startCounter, uint64 baseTicks, uint8 timerShift)
{
	auto* s = new PPCTimerLockFreeState();
	s->startCounter = startCounter;
	s->baseTicks = baseTicks;
	s->timerShift = timerShift;
	// most fractional bits for which the multiplier still fits in 63 bits
	uint32 shift = 0;
	while (shift < 100 && ((((unsigned __int128)Espresso::CORE_CLOCK << (shift + 1)) / _rdtscFrequency) >> 63) == 0)
		shift++;
	s->multiplierShift = shift;
	s->multiplier = (uint64)(((unsigned __int128)Espresso::CORE_CLOCK << shift) / _rdtscFrequency);
	return s;
}
#endif

void PPCTimer_start()
{
	_rdtscLastMeasure = __rdtsc();
	_tickSummary = 0;
#if PPCTIMER_LOCKFREE
	sTimerSpinlock.lock();
	s_lockFreeStartCounter = _rdtscLastMeasure;
	s_lockFreeTimerState.store(nullptr, std::memory_order_release); // made again on the next read (old states are kept: readers may still use them)
	sTimerSpinlock.unlock();
#endif
}

uint64 PPCTimer_getRawTsc()
{
	return __rdtsc();
}

uint64 PPCTimer_microsecondsToTsc(uint64 us)
{
	return (us * _rdtscFrequency) / 1000000ULL;
}

uint64 PPCTimer_tscToMicroseconds(uint64 us)
{
	uint128_t r{};
	r.low = _umul128(us, 1000000ULL, &r.high);

	uint64 remainder;
	const uint64 microseconds = _udiv128(r.high, r.low, _rdtscFrequency, &remainder);

	return microseconds;
}

bool PPCTimer_isReady()
{
	return _rdtscFrequency != 0;
}

void PPCTimer_waitForInit()
{
	while (!PPCTimer_isReady()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

// thread safe
uint64 PPCTimer_getFromRDTSC()
{
#if PPCTIMER_LOCKFREE
	const uint8 timerShift = ActiveSettings::GetTimerShiftFactor();
	PPCTimerLockFreeState* state = s_lockFreeTimerState.load(std::memory_order_acquire);
	if (state && state->timerShift == timerShift) [[likely]]
		return PPCTimer_lockFreeTicksAt(state, PPCTimer_readCounterOrdered());
	// first read since the clock started, or the timer speed setting changed: make a new state under the lock.
	// Until the counter frequency is measured, use the previous code below
	if (_rdtscFrequency != 0)
	{
	sTimerSpinlock.lock();
	state = s_lockFreeTimerState.load(std::memory_order_acquire);
	uint64 now = PPCTimer_readCounterOrdered();
	if (!state)
		state = PPCTimer_makeLockFreeState(s_lockFreeStartCounter, 0, timerShift);
	else if (state->timerShift != timerShift)
		state = PPCTimer_makeLockFreeState(now, PPCTimer_lockFreeTicksAt(state, now), timerShift); // continue from the current time at the new speed
	s_lockFreeTimerState.store(state, std::memory_order_release);
	sTimerSpinlock.unlock();
	return PPCTimer_lockFreeTicksAt(state, now);
	}
#endif
	sTimerSpinlock.lock();
	_mm_mfence();
	uint64 rdtscCurrentMeasure = __rdtsc();
	uint64 rdtscDif = rdtscCurrentMeasure - _rdtscLastMeasure;
	// optimized max(rdtscDif, 0) without conditionals
	rdtscDif = rdtscDif & ~(uint64)((sint64)rdtscDif >> 63);

	uint128_t diff{};
	diff.low = _umul128(rdtscDif, Espresso::CORE_CLOCK, &diff.high);

	if(rdtscCurrentMeasure > _rdtscLastMeasure)
		_rdtscLastMeasure = rdtscCurrentMeasure; // only travel forward in time

	uint8 c = 0;
	#if BOOST_OS_WINDOWS
	c = _addcarry_u64(c, _rdtscAcc.low, diff.low, &_rdtscAcc.low);
	_addcarry_u64(c, _rdtscAcc.high, diff.high, &_rdtscAcc.high);
	#else
	// requires casting because of long / long long nonesense
	c = _addcarry_u64(c, _rdtscAcc.low, diff.low, (unsigned long long*)&_rdtscAcc.low);
	_addcarry_u64(c, _rdtscAcc.high, diff.high, (unsigned long long*)&_rdtscAcc.high);
	#endif

	uint64 remainder;
	uint64 elapsedTick = _udiv128(_rdtscAcc.high, _rdtscAcc.low, _rdtscFrequency, &remainder);

	_rdtscAcc.low = remainder;
	_rdtscAcc.high = 0;

	// timer scaling
	elapsedTick <<= 3ull; // *8
	uint8 timerShiftFactor = ActiveSettings::GetTimerShiftFactor();
	elapsedTick >>= timerShiftFactor;

	_tickSummary += elapsedTick;

	sTimerSpinlock.unlock();
	return _tickSummary;
}
