// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// Windows.Graphics.Capture (WGC) window capture -> shared D3D11 textures (3-slot ring).
//
// The producer (WGC FrameArrived worker thread) copies each new frame into a shared
// B8G8R8A8 texture. The consumer (OBS graphics thread) opens that shared handle with
// gs_texture_open_shared() and draws it. When no new frame arrives nothing is copied and
// nothing is redrawn (dirty-frame optimisation). FPS limiting throttles the copy, not the
// draw: OBS always draws the newest published texture.

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <windows.h>

namespace mutead {

class WgcCapture {
public:
	static constexpr uint32_t kSlotCount = 3;

	explicit WgcCapture(uint32_t fps_limit);
	~WgcCapture();
	WgcCapture(const WgcCapture &) = delete;
	WgcCapture &operator=(const WgcCapture &) = delete;

	// Starts capture of `hwnd` at `width` x `height` (client-independent window pixels).
	bool Start(HWND hwnd, uint32_t width, uint32_t height);
	// Preferred capture path: captures a Windows.UI.Composition visual directly via
	// GraphicsCaptureItem::CreateFromVisual (independent of window z-order/occlusion).
	// `visual_abi` is the ABI pointer of a Windows::UI::Composition::Visual.
	bool StartFromVisual(void *visual_abi, uint32_t width, uint32_t height);
	// True when the active capture item was created from a composition visual.
	bool IsVisualMode() const;
	// Pipeline diagnostics for logs (lock-free, safe from any thread).
	struct Diagnostics {
		bool valid = false;
		bool running = false;
		bool visual_mode = false;
		uint64_t sequence = 0;
		uint64_t observed_sequence = 0;
		uint64_t published = 0;
		uint64_t generation = 0;
	};
	Diagnostics DebugState() const;
	// Logs a one-time warning when all frames received in the first 3 seconds are still
	// fully transparent (A=0). Call periodically on the consumer thread.
	void CheckTransparencyWarning();
	// Teardown phase 1: stops frame delivery and releases the D3D11 device/context/slot
	// references owned by this object. The WGC session/frame pool stay open (they pin their
	// own device reference) until Stop().
	void DetachAndReleaseDevice();
	// Teardown phase 2: closes the WGC session and releases the frame pool and WinRT objects.
	void Stop();
	// Convenience: DetachAndReleaseDevice() followed by Stop().
	void Shutdown();
	// Recreates the frame pool/slots for a new size. Must be called on the WebView2 UI thread.
	void Resize(uint32_t width, uint32_t height);
	// Pause/resume frame copying (capture session IsEnabled). Safe from any thread.
	void SetEnabled(bool enabled);
	void SetFpsLimit(uint32_t fps_limit);
	bool IsRunning() const;
	bool IsEnabled() const;

	// Consumer side (OBS graphics thread only).
	enum class AcquireResult {
		NoChange, // same sequence as last call: keep drawing the cached texture
		NewFrame, // a new frame is published in `slot` (generation identifies the slot set)
		Reset,    // publication was invalidated (resize / stop / start): drop cached textures
	};
	// Reads the latest publication. `generation` is the slot-set generation that owns the
	// returned handle; on Reset it is the current (invalidated) generation.
	AcquireResult AcquireLatest(uint32_t &slot, uint64_t &sequence, uint64_t &generation);
	// Called by the consumer after it has destroyed its OBS textures for all older
	// generations and switched to `generation`. Lets the producer release retired slot
	// textures that could otherwise race with the OBS graphics thread during Resize().
	void AcknowledgeGeneration(uint64_t generation);
	HANDLE SlotSharedHandle(uint32_t slot) const;
	void CommitDrawing(uint32_t slot);
	void ReleaseDrawing(uint32_t slot);
	// CPU readback fallback used only when the legacy shared HANDLE cannot be opened by
	// OBS (or exceeds 32 bits). The producer then stages frames to system memory.
	void EnableCpuFallback();
	void DisableCpuFallback();
	bool AcquireLatestCpuFrame(std::vector<uint8_t> &out, uint32_t &width, uint32_t &height, uint64_t &sequence);

	uint32_t Width() const;
	uint32_t Height() const;

private:
	struct Core;
	std::shared_ptr<Core> core_;
};

} // namespace mutead
