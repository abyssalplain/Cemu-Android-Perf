#pragma once

// Android Dynamic Performance Framework (ADPF) performance hints
// Tells Android which threads are frame-critical (GPU thread and emulated CPU core threads) and how long a frame should take.
// Android then raises CPU clocks and prefers fast cores for exactly those threads when frames run late, instead of
// having to guess from CPU load. Needs Android 13 (API 33) or newer, does nothing on older versions and other platforms.
// On Android 15 (API 35) and newer the GPU's time per frame is reported too, so Android can raise the GPU clock as well
namespace LattePerfHint
{
	// call once on the GPU thread when it starts
	void RegisterGpuThread();
	// call on the GPU thread once per presented frame, with the time the GPU spent on the last frame's work (0 if unknown)
	void OnFrameEnd(uint64 gpuNs);
	// true while the hint session can use the GPU's time, so the renderer should measure it
	bool WantsGpuTime();
	// closes the session. Called when the GPU thread shuts down
	void Shutdown();
}
