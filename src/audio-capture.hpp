// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
// WASAPI process-loopback audio capture (Windows 10 2004+) for the WebView2 browser process.
//
// A dedicated MTA thread activates VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK for the browser
// process tree, receives 48 kHz / stereo / 16-bit PCM (driver-converted), and hands float
// planar stereo chunks to the callback with a monotonic timestamp. The callback runs on the
// capture thread and must not block; the owner stops (and joins) capture before it dies.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>

namespace mutead {

class AudioCapture {
public:
	using Callback = std::function<void(const float *left, const float *right, uint32_t frames,
					    uint64_t timestamp_ns)>;

	static constexpr uint32_t kSampleRate = 48000;
	static constexpr uint32_t kChannels = 2;

	AudioCapture();
	~AudioCapture();
	AudioCapture(const AudioCapture &) = delete;
	AudioCapture &operator=(const AudioCapture &) = delete;

	// Starts capturing the given process tree. Returns false when WASAPI activation or
	// initialization fails (for example when no audio endpoint is available).
	bool Start(uint32_t process_id, Callback callback);
	// Signals the thread to stop and joins it. Idempotent and safe from any thread.
	void Stop();
	bool IsRunning() const;

private:
	struct Impl;
	std::shared_ptr<Impl> impl_;
};

} // namespace mutead
