#pragma once

// Android Dynamic Performance Framework (ADPF) performance hints
// Tells Android which threads are frame-critical (GPU thread and emulated CPU core threads) and how long a frame should take.
// Android then raises CPU clocks and prefers fast cores for exactly those threads when frames run late, instead of
// having to guess from CPU load. Needs Android 13 (API 33) or newer, does nothing on older versions and other platforms
namespace LattePerfHint
{
	// call once on the GPU thread when it starts
	void RegisterGpuThread();
	// call on the GPU thread once per presented frame
	void OnFrameEnd();
	// closes the session. Called when the GPU thread shuts down
	void Shutdown();
}
