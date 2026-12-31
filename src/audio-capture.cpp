// SPDX-License-Identifier: BlueOak-1.0.0

#include "audio-capture.hpp"

#include "util.hpp"

#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <util/platform.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace mutead {
namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
using Microsoft::WRL::ClassicCom;

constexpr wchar_t kAudioThreadName[] = L"MuteAdAudio";

// Completion handler for ActivateAudioInterfaceAsync. The capture thread waits on `completed`
// and reads the result only after the event is set, so no lock is needed for the handoff.
class ActivationHandler
	: public RuntimeClass<RuntimeClassFlags<ClassicCom>, IActivateAudioInterfaceCompletionHandler> {
public:
	ActivationHandler() : completed_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
	~ActivationHandler() override
	{
		if (completed_)
			CloseHandle(completed_);
	}

	HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation *operation) override
	{
		HRESULT activate_result = E_FAIL;
		ComPtr<IUnknown> unknown;
		HRESULT hr = operation ? operation->GetActivateResult(&activate_result, &unknown) : E_POINTER;
		if (SUCCEEDED(hr))
			hr = activate_result;
		if (SUCCEEDED(hr) && unknown)
			hr = unknown.As(&client_);
		result_ = hr;
		done_.store(true, std::memory_order_release);
		if (completed_)
			SetEvent(completed_);
		return S_OK;
	}

	HANDLE Event() const { return completed_; }
	bool Done() const { return done_.load(std::memory_order_acquire); }
	HRESULT Result() const { return result_; }
	ComPtr<IAudioClient> Client() const { return client_; }

private:
	HANDLE completed_ = nullptr;
	std::atomic<bool> done_{false};
	HRESULT result_ = E_FAIL;
	ComPtr<IAudioClient> client_;
};

} // namespace

struct AudioCapture::Impl {
	std::mutex lifecycle_mutex;
	std::thread thread;
	HANDLE stop_event = nullptr;
	std::atomic<bool> running{false};
	std::atomic<bool> stop_requested{false};
	std::atomic<bool> finished{true};
	Callback callback;

	Impl() { stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr); }
	~Impl()
	{
		if (stop_event) {
			CloseHandle(stop_event);
			stop_event = nullptr;
		}
	}

	void ThreadMain(uint32_t process_id, Callback cb);
};

void AudioCapture::Impl::ThreadMain(uint32_t process_id, Callback cb)
{
	const bool com_ok = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));

	ComPtr<IAudioClient> client;
	ComPtr<IAudioCaptureClient> capture;
	HANDLE audio_event = nullptr;
	bool started = false;

	auto cleanup = [&]() {
		if (client && started) {
			client->Stop();
			started = false;
		}
		if (client)
			client->SetEventHandle(nullptr);
		capture.Reset();
		client.Reset();
		if (audio_event) {
			CloseHandle(audio_event);
			audio_event = nullptr;
		}
		if (com_ok)
			CoUninitialize();
		running.store(false, std::memory_order_release);
		finished.store(true, std::memory_order_release);
	};

	if (!stop_event || !cb) {
		cleanup();
		return;
	}

	// 1) Activate the process-loopback audio interface asynchronously.
	AUDIOCLIENT_ACTIVATION_PARAMS activation{};
	activation.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
	activation.ProcessLoopbackParams.TargetProcessId = process_id;
	activation.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;

	PROPVARIANT activate_params{};
	activate_params.vt = VT_BLOB;
	activate_params.blob.cbSize = sizeof(activation);
	activate_params.blob.pBlobData = reinterpret_cast<BYTE *>(&activation);

	ComPtr<ActivationHandler> handler = Make<ActivationHandler>();
	if (!handler) {
		Log(LOG_WARNING, "MuteAd 오디오: 활성화 핸들러 할당 실패");
		cleanup();
		return;
	}
	ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
	HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient),
						 &activate_params, handler.Get(), &operation);
	if (FAILED(hr)) {
		Log(LOG_WARNING, "MuteAd 오디오: 프로세스 루프백 활성화 실패 (%s)", HrString(hr).c_str());
		cleanup();
		return;
	}

	// Wait for the activation result while staying responsive to Stop().
	const HANDLE wait_handles[2] = {handler->Event(), stop_event};
	while (!handler->Done() && !stop_requested.load(std::memory_order_acquire)) {
		const DWORD wait = WaitForMultipleObjects(2, wait_handles, FALSE, 100);
		if (wait == WAIT_OBJECT_0 + 1)
			break;
	}
	if (stop_requested.load(std::memory_order_acquire) || !handler->Done()) {
		cleanup();
		return;
	}
	hr = handler->Result();
	client = handler->Client();
	handler.Reset();
	if (FAILED(hr) || !client) {
		Log(LOG_WARNING, "MuteAd 오디오: 프로세스 루프백 활성화 결과 오류 (%s)", HrString(hr).c_str());
		cleanup();
		return;
	}

	// 2) Initialize shared-mode loopback capture at a fixed 48 kHz stereo 16-bit PCM format.
	WAVEFORMATEX format{};
	format.wFormatTag = WAVE_FORMAT_PCM;
	format.nChannels = static_cast<WORD>(kChannels);
	format.nSamplesPerSec = kSampleRate;
	format.wBitsPerSample = 16;
	format.nBlockAlign = static_cast<WORD>(format.nChannels * format.wBitsPerSample / 8);
	format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
	format.cbSize = 0;

	hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
				AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
					AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
				0, 0, &format, nullptr);
	if (FAILED(hr)) {
		Log(LOG_WARNING, "MuteAd 오디오: 루프백 초기화 실패 (%s)", HrString(hr).c_str());
		cleanup();
		return;
	}
	hr = client->GetService(IID_PPV_ARGS(capture.GetAddressOf()));
	if (FAILED(hr) || !capture) {
		Log(LOG_WARNING, "MuteAd 오디오: IAudioCaptureClient 획득 실패 (%s)", HrString(hr).c_str());
		cleanup();
		return;
	}
	audio_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (!audio_event) {
		Log(LOG_WARNING, "MuteAd 오디오: 오디오 이벤트 생성 실패");
		cleanup();
		return;
	}
	hr = client->SetEventHandle(audio_event);
	if (FAILED(hr)) {
		Log(LOG_WARNING, "MuteAd 오디오: 오디오 이벤트 등록 실패 (%s)", HrString(hr).c_str());
		cleanup();
		return;
	}
	hr = client->Start();
	if (FAILED(hr)) {
		Log(LOG_WARNING, "MuteAd 오디오: 루프백 시작 실패 (%s)", HrString(hr).c_str());
		cleanup();
		return;
	}
	started = true;
	running.store(true, std::memory_order_release);

	// 3) Pump packets until Stop().
	std::vector<float> left;
	std::vector<float> right;
	uint64_t next_timestamp = 0;
	const HANDLE loops[2] = {audio_event, stop_event};
	while (!stop_requested.load(std::memory_order_acquire)) {
		const DWORD wait = WaitForMultipleObjects(2, loops, FALSE, 100);
		if (wait == WAIT_OBJECT_0 + 1)
			break;
		if (wait != WAIT_OBJECT_0)
			continue;

		for (;;) {
			UINT32 packet_frames = 0;
			if (FAILED(capture->GetNextPacketSize(&packet_frames)) || packet_frames == 0)
				break;
			BYTE *data = nullptr;
			UINT32 frames = 0;
			DWORD flags = 0;
			if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr)))
				break;
			if (frames > 0) {
				const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data;
				if (left.size() < frames) {
					left.resize(frames);
					right.resize(frames);
				}
				if (silent) {
					std::fill_n(left.begin(), static_cast<size_t>(frames), 0.0f);
					std::fill_n(right.begin(), static_cast<size_t>(frames), 0.0f);
				} else {
					const int16_t *pcm = reinterpret_cast<const int16_t *>(data);
					for (UINT32 i = 0; i < frames; ++i) {
						left[i] = static_cast<float>(pcm[i * 2]) / 32768.0f;
						right[i] = static_cast<float>(pcm[i * 2 + 1]) / 32768.0f;
					}
				}
				// Keep the OBS timestamp anchored to the real clock. Accumulating
				// `+= duration` alone drifts permanently after pauses/underruns, so every
				// packet is compared with `now - duration` and resynced when more than
				// 100 ms off.
				const uint64_t now = os_gettime_ns();
				const uint64_t duration = static_cast<uint64_t>(frames) * 1000000000ull / kSampleRate;
				const uint64_t expected = now > duration ? now - duration : 0;
				if (next_timestamp == 0) {
					next_timestamp = expected;
				} else {
					const uint64_t diff = next_timestamp > expected ? next_timestamp - expected
										       : expected - next_timestamp;
					if (diff > 100000000ull)
						next_timestamp = expected;
				}
				cb(left.data(), right.data(), frames, next_timestamp);
				next_timestamp += duration;
			}
			capture->ReleaseBuffer(frames);
		}
	}

	cleanup();
}

AudioCapture::AudioCapture() : impl_(std::make_shared<Impl>()) {}

AudioCapture::~AudioCapture()
{
	Stop();
}

bool AudioCapture::Start(uint32_t process_id, Callback callback)
{
	if (!impl_ || process_id == 0 || !callback)
		return false;
	std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex);
	if (impl_->thread.joinable()) {
		// A previous attempt may have finished (for example after an activation error).
		if (!impl_->finished.load(std::memory_order_acquire))
			return impl_->running.load(std::memory_order_acquire);
		impl_->thread.join();
	}
	if (!impl_->stop_event)
		return false;
	ResetEvent(impl_->stop_event);
	impl_->stop_requested.store(false, std::memory_order_release);
	impl_->running.store(false, std::memory_order_release);
	impl_->finished.store(false, std::memory_order_release);
	impl_->callback = std::move(callback);
	Callback cb = impl_->callback;
	impl_->thread = std::thread([core = impl_, process_id, cb]() mutable { core->ThreadMain(process_id, std::move(cb)); });
	return true;
}

void AudioCapture::Stop()
{
	if (!impl_)
		return;
	std::thread to_join;
	{
		std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex);
		impl_->stop_requested.store(true, std::memory_order_release);
		if (impl_->stop_event)
			SetEvent(impl_->stop_event);
		if (impl_->thread.joinable())
			to_join = std::move(impl_->thread);
	}
	if (to_join.joinable())
		to_join.join();
	impl_->running.store(false, std::memory_order_release);
	impl_->finished.store(true, std::memory_order_release);
	std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex);
	impl_->callback = nullptr;
}

bool AudioCapture::IsRunning() const
{
	return impl_ && impl_->running.load(std::memory_order_acquire);
}

} // namespace mutead
