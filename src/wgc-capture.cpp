// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later

#include "wgc-capture.hpp"

#include "util.hpp"

#include <d3d11_1.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <inspectable.h>
#include <wrl/client.h>

// Windows SDK C++/WinRT interop headers (same ones used by OBS Studio's libobs-winrt).
#include <Windows.Graphics.Capture.Interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.UI.Composition.h>

#include <array>
#include <atomic>
#include <cstring>
#include <deque>
#include <mutex>

namespace mutead {
namespace {

namespace wgc = winrt::Windows::Graphics::Capture;
namespace wdx = winrt::Windows::Graphics::DirectX;
namespace wd3d = winrt::Windows::Graphics::DirectX::Direct3D11;

constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_B8G8R8A8_UNORM;

winrt::com_ptr<ID3D11Texture2D> TextureFromSurface(const wd3d::IDirect3DSurface &surface)
{
	winrt::com_ptr<ID3D11Texture2D> texture;
	if (!surface)
		return texture;
	try {
		auto access = surface.as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
		if (!access)
			return texture;
		winrt::check_hresult(access->GetInterface(winrt::guid_of<ID3D11Texture2D>(), texture.put_void()));
	} catch (...) {
		texture = nullptr;
	}
	return texture;
}

wd3d::IDirect3DDevice CreateWinRtDevice(ID3D11Device *device)
{
	winrt::com_ptr<IDXGIDevice> dxgi;
	winrt::check_hresult(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
	winrt::com_ptr<IInspectable> inspectable;
	winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
	return inspectable.as<wd3d::IDirect3DDevice>();
}

wgc::GraphicsCaptureItem CreateItemForWindow(HWND hwnd)
{
	auto activation_factory = winrt::get_activation_factory<wgc::GraphicsCaptureItem>();
	auto interop = activation_factory.as<IGraphicsCaptureItemInterop>();
	wgc::GraphicsCaptureItem item{nullptr};
	winrt::check_hresult(interop->CreateForWindow(
		hwnd, winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>(),
		reinterpret_cast<void **>(winrt::put_abi(item))));
	return item;
}

struct CropOrigin {
	int x = 0;
	int y = 0;
};

// WGC window capture returns the visible window bounds (DWM extended frame bounds),
// including any title bar/non-client frame. When the requested output size is the client
// area (for example the resizable Track B popup window), copy only the client sub-rectangle
// so the shared texture keeps the exact size OBS expects.
CropOrigin ComputeCropOrigin(HWND hwnd)
{
	CropOrigin crop;
	POINT client_origin{0, 0};
	if (!hwnd || !ClientToScreen(hwnd, &client_origin))
		return crop;
	RECT bounds{};
	if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))))
		GetWindowRect(hwnd, &bounds);
	crop.x = std::max<int>(0, client_origin.x - bounds.left);
	crop.y = std::max<int>(0, client_origin.y - bounds.top);
	return crop;
}

} // namespace

struct WgcCapture::Core {
	std::mutex mutex;

	std::atomic<bool> enabled{true};
	std::atomic<bool> running{false};
	std::atomic<bool> visual_mode{false};
	std::atomic<uint32_t> fps_limit{30};
	std::atomic<uint32_t> width{0};
	std::atomic<uint32_t> height{0};

	// Lock-free hand-off between the WGC worker and the OBS graphics thread.
	std::atomic<int> latest_slot{-1};
	std::atomic<int> drawing_slot{-1};
	std::atomic<uint64_t> sequence{0};
	std::atomic<uint64_t> observed_sequence{0};
	std::atomic<HANDLE> shared_handles[kSlotCount]{};
	// (generation << 4) | (slot + 1); 0 means no valid published frame.
	std::atomic<uint64_t> published{0};
	std::atomic<uint64_t> generation{1};
	std::atomic<uint64_t> consumer_acked_generation{0};

	// Retired slot sets kept alive until the OBS consumer acknowledges the switch.
	struct RetiredSlots {
		uint64_t generation = 0;
		std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, kSlotCount> slots;
		std::array<HANDLE, kSlotCount> handles{};
	};
	std::mutex retired_mutex;
	std::deque<RetiredSlots> retired;

	// Guarded by `mutex`.
	bool stopped = true;
	int last_written = -1;
	uint64_t last_copy_tick = 0;
	HWND target_hwnd = nullptr;
	int crop_x = 0;
	int crop_y = 0;
	Microsoft::WRL::ComPtr<ID3D11Device> device;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
	Microsoft::WRL::ComPtr<ID3D10Multithread> multithread;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> slots[kSlotCount];
	wd3d::IDirect3DDevice winrt_device{nullptr};
	wgc::GraphicsCaptureItem item{nullptr};
	wgc::Direct3D11CaptureFramePool pool{nullptr};
	wgc::GraphicsCaptureSession session{nullptr};
	winrt::event_token frame_token{};
	bool frame_handler_attached = false;
	bool first_frame_logged = false;
	bool first_publish_logged = false;
	bool frame_size_warned = false;
	bool pixel_probe_done = false;
	uint64_t frames_received = 0;
	std::atomic<bool> found_nontransparent{false};
	std::atomic<bool> transparent_warned{false};
	std::atomic<uint64_t> first_frame_tick{0};
	Microsoft::WRL::ComPtr<ID3D11Texture2D> diag_staging;
	uint32_t diag_staging_w = 0;
	uint32_t diag_staging_h = 0;

	// Optional CPU fallback (enabled only if OBS cannot open the shared handle).
	std::atomic<bool> cpu_fallback_enabled{false};
	std::mutex cpu_mutex;
	std::vector<uint8_t> cpu_frame;
	uint32_t cpu_width = 0;
	uint32_t cpu_height = 0;
	uint64_t cpu_sequence = 0;
	uint64_t cpu_observed_sequence = 0;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> cpu_staging;
	uint32_t cpu_staging_width = 0;
	uint32_t cpu_staging_height = 0;

	void ConfigureSession(const wgc::GraphicsCaptureSession &target);
	void ReleaseLocked();
	void DetachDeviceLocked(bool clear_retired);
	void DetachAndReleaseDevice();
	void InvalidatePublishedLocked();
	void ArchiveActiveSlotsLocked();
	void OnFrameArrived(const wgc::Direct3D11CaptureFramePool &sender);
	bool Start(const std::shared_ptr<Core> &self, HWND hwnd, uint32_t w, uint32_t h);
	bool StartFromVisual(const std::shared_ptr<Core> &self, void *visual_abi, uint32_t w, uint32_t h);
	bool StartWithItem(const std::shared_ptr<Core> &self, const wgc::GraphicsCaptureItem &capture_item, HWND hwnd,
			   uint32_t w, uint32_t h, bool from_visual);
	bool Resize(const std::shared_ptr<Core> &self, uint32_t w, uint32_t h);
	void Stop();
	void SetEnabled(bool enable);
};

void WgcCapture::Core::ConfigureSession(const wgc::GraphicsCaptureSession &target)
{
	// No cursor, no yellow border (border API requires Windows 11 21H2+).
	try {
		target.IsCursorCaptureEnabled(false);
	} catch (...) {
	}
	try {
		target.IsBorderRequired(false);
	} catch (...) {
	}
}

void WgcCapture::Core::InvalidatePublishedLocked()
{
	// Invalidate any currently published frame and wake the consumer with a new sequence
	// number so it receives AcquireResult::Reset and drops its cached OBS textures.
	published.store(0, std::memory_order_release);
	latest_slot.store(-1, std::memory_order_release);
	drawing_slot.store(-1, std::memory_order_release);
	generation.fetch_add(1, std::memory_order_acq_rel);
	sequence.fetch_add(1, std::memory_order_release);
}

void WgcCapture::Core::ArchiveActiveSlotsLocked()
{
	bool any = false;
	for (const auto &slot : slots) {
		if (slot) {
			any = true;
			break;
		}
	}
	if (!any)
		return;
	RetiredSlots old;
	old.generation = generation.load(std::memory_order_relaxed);
	for (uint32_t i = 0; i < kSlotCount; ++i) {
		old.slots[i] = slots[i];
		old.handles[i] = shared_handles[i].load(std::memory_order_relaxed);
	}
	std::lock_guard<std::mutex> lock(retired_mutex);
	retired.push_back(std::move(old));
}

void WgcCapture::Core::ReleaseLocked()
{
	// Full teardown (idempotent): keep the old slot generation alive until the consumer
	// acknowledges the reset, then release the D3D11 device and close the WGC session/pool.
	ArchiveActiveSlotsLocked();
	if (!stopped || frame_handler_attached || session || pool || context || device)
		DetachDeviceLocked(false);
	if (session) {
		try {
			session.Close();
		} catch (...) {
		}
	}
	session = nullptr;
	pool = nullptr;
	item = nullptr;
	winrt_device = nullptr;
	width.store(0, std::memory_order_release);
	height.store(0, std::memory_order_release);
	target_hwnd = nullptr;
	crop_x = 0;
	crop_y = 0;
	last_written = -1;
	last_copy_tick = 0;
	InvalidatePublishedLocked();
}

void WgcCapture::Core::DetachDeviceLocked(bool clear_retired)
{
	// Phase 1 (COM / D3D11 device): stop event delivery so no worker can touch the D3D11
	// context any more, pause the WGC session, then release our D3D11 references. The frame
	// pool keeps its own reference to the device until the session is closed in Stop().
	stopped = true;
	running.store(false, std::memory_order_release);
	visual_mode.store(false, std::memory_order_release);
	published.store(0, std::memory_order_release);
	if (frame_handler_attached) {
		try {
			pool.FrameArrived(frame_token);
		} catch (...) {
		}
		frame_handler_attached = false;
	}
	for (auto &slot : slots)
		slot.Reset();
	for (auto &handle : shared_handles)
		handle.store(nullptr, std::memory_order_release);
	cpu_staging.Reset();
	cpu_staging_width = 0;
	cpu_staging_height = 0;
	diag_staging.Reset();
	diag_staging_w = 0;
	diag_staging_h = 0;
	found_nontransparent.store(false, std::memory_order_release);
	transparent_warned.store(false, std::memory_order_release);
	first_frame_tick.store(0, std::memory_order_release);
	{
		std::lock_guard<std::mutex> clock(cpu_mutex);
		cpu_frame.clear();
		cpu_width = 0;
		cpu_height = 0;
		++cpu_sequence;
	}
	if (clear_retired) {
		std::deque<RetiredSlots> to_release;
		{
			std::lock_guard<std::mutex> lock(retired_mutex);
			to_release.swap(retired);
		}
	}
	context.Reset();
	multithread.Reset();
	device.Reset();
	latest_slot.store(-1, std::memory_order_release);
	drawing_slot.store(-1, std::memory_order_release);
	last_written = -1;
	last_copy_tick = 0;
}

void WgcCapture::Core::DetachAndReleaseDevice()
{
	// Public teardown path (guarded by `mutex`): the source/session is being destroyed, so
	// retired generations can be cleared together with the device.
	DetachDeviceLocked(true);
}

void WgcCapture::Core::OnFrameArrived(const wgc::Direct3D11CaptureFramePool &sender)
{
	// Executed on a WGC free-threaded worker thread. The delegate holds a shared_ptr to
	// this Core, so the state stays alive even if a stray invocation races with Stop().
	wgc::Direct3D11CaptureFrame frame{nullptr};
	wd3d::IDirect3DSurface surface{nullptr};
	uint32_t frame_w = 0;
	uint32_t frame_h = 0;
	try {
		frame = sender.TryGetNextFrame();
		if (!frame)
			return;
		const auto size = frame.ContentSize();
		if (size.Width <= 0 || size.Height <= 0)
			return;
		frame_w = static_cast<uint32_t>(size.Width);
		frame_h = static_cast<uint32_t>(size.Height);
		surface = frame.Surface();
	} catch (...) {
		return;
	}
	if (!surface)
		return;

	std::lock_guard<std::mutex> lock(mutex);
	if (stopped || !context || !enabled.load(std::memory_order_relaxed))
		return;
	if (!first_frame_logged) {
		first_frame_logged = true;
		Log(LOG_INFO, "WGC: 첫 프레임 수신 (%ux%u)", frame_w, frame_h);
	}
	const uint32_t target_w = width.load(std::memory_order_relaxed);
	const uint32_t target_h = height.load(std::memory_order_relaxed);
	if (target_w == 0 || target_h == 0)
		return;
	const uint32_t origin_x = static_cast<uint32_t>(std::max(0, crop_x));
	const uint32_t origin_y = static_cast<uint32_t>(std::max(0, crop_y));
	const uint32_t copy_w =
		frame_w > origin_x ? std::min(target_w, frame_w - origin_x) : 0;
	const uint32_t copy_h =
		frame_h > origin_y ? std::min(target_h, frame_h - origin_y) : 0;
	if (copy_w < target_w || copy_h < target_h) {
		if (!frame_size_warned) {
			frame_size_warned = true;
			Log(LOG_WARNING,
			    "MuteAd WGC: 프레임 크기가 대상보다 작습니다 (frame=%ux%u, crop=(%d,%d), target=%ux%u, copy=%ux%u) — 가능한 영역만 클램프하여 복사합니다",
			    frame_w, frame_h, crop_x, crop_y, target_w, target_h, copy_w, copy_h);
		}
		if (copy_w == 0 || copy_h == 0)
			return;
	}

	// FPS limit: skip the GPU copy entirely (dirty-frame friendly).
	const uint64_t now = GetTickCount64();
	const uint32_t fps = fps_limit.load(std::memory_order_relaxed);
	if (fps > 0 && last_copy_tick != 0) {
		const uint64_t min_interval = (1000u + fps - 1u) / fps;
		if (now - last_copy_tick < min_interval)
			return;
	}

	winrt::com_ptr<ID3D11Texture2D> source;
	try {
		source = TextureFromSurface(surface);
	} catch (...) {
		return;
	}
	if (!source)
		return;

	// Diagnostics: read a tiny 4x4 center block through a small staging texture. The first
	// frame sample is always logged; after that we keep probing until the first opaque
	// (A > 0) frame appears and log it once.
	++frames_received;
	if (frames_received == 1) {
		uint64_t expected_tick = 0;
		first_frame_tick.compare_exchange_strong(expected_tick, GetTickCount64(), std::memory_order_acq_rel);
	}
	const bool need_probe = !pixel_probe_done || !found_nontransparent.load(std::memory_order_acquire);
	if (need_probe) {
		D3D11_TEXTURE2D_DESC src_desc{};
		source->GetDesc(&src_desc);
		const uint32_t probe_w = std::min<uint32_t>(4, src_desc.Width);
		const uint32_t probe_h = std::min<uint32_t>(4, src_desc.Height);
		if (probe_w > 0 && probe_h > 0) {
			if (!diag_staging || diag_staging_w != probe_w || diag_staging_h != probe_h) {
				D3D11_TEXTURE2D_DESC diag_desc{};
				diag_desc.Width = probe_w;
				diag_desc.Height = probe_h;
				diag_desc.MipLevels = 1;
				diag_desc.ArraySize = 1;
				diag_desc.Format = kFormat;
				diag_desc.SampleDesc.Count = 1;
				diag_desc.Usage = D3D11_USAGE_STAGING;
				diag_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
				diag_staging.Reset();
				if (SUCCEEDED(device->CreateTexture2D(&diag_desc, nullptr, diag_staging.GetAddressOf()))) {
					diag_staging_w = probe_w;
					diag_staging_h = probe_h;
				}
			}
			if (diag_staging) {
				const UINT left = (src_desc.Width - probe_w) / 2;
				const UINT top = (src_desc.Height - probe_h) / 2;
				D3D11_BOX box{};
				box.left = left;
				box.top = top;
				box.front = 0;
				box.right = left + probe_w;
				box.bottom = top + probe_h;
				box.back = 1;
				context->CopySubresourceRegion(diag_staging.Get(), 0, 0, 0, 0, source.get(), 0, &box);
				D3D11_MAPPED_SUBRESOURCE mapped{};
				if (SUCCEEDED(context->Map(diag_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)) &&
				    mapped.pData) {
					const uint8_t *px = static_cast<const uint8_t *>(mapped.pData);
					const uint8_t b = px[0], g = px[1], r = px[2], a = px[3];
					context->Unmap(diag_staging.Get(), 0);
					if (!pixel_probe_done) {
						pixel_probe_done = true;
						Log(LOG_INFO,
						    "WGC: 첫 프레임 픽셀 샘플 (중앙 %ux%u) R=%u G=%u B=%u A=%u (frame=%ux%u)",
						    probe_w, probe_h, r, g, b, a, frame_w, frame_h);
					}
					if (a > 0 && !found_nontransparent.load(std::memory_order_acquire)) {
						found_nontransparent.store(true, std::memory_order_release);
						const uint64_t next_seq = sequence.load(std::memory_order_relaxed) + 1;
						Log(LOG_INFO,
						    "WGC: 첫 비투명 프레임 샘플 R=%u G=%u B=%u A=%u (frame=%ux%u, seq=%llu, mode=%s)",
						    r, g, b, a, frame_w, frame_h,
						    static_cast<unsigned long long>(next_seq),
						    visual_mode.load(std::memory_order_relaxed) ? "visual" : "window");
					}
				}
			}
		}
	}

	// Pick a slot that is neither the most recently published one nor the one OBS is drawing.
	const int latest = latest_slot.load(std::memory_order_acquire);
	const int drawing = drawing_slot.load(std::memory_order_acquire);
	int chosen = -1;
	for (uint32_t i = 1; i <= kSlotCount; ++i) {
		const int candidate =
			(last_written + static_cast<int>(i) + static_cast<int>(kSlotCount)) % static_cast<int>(kSlotCount);
		if (candidate != latest && candidate != drawing) {
			chosen = candidate;
			break;
		}
	}
	if (chosen < 0 || !slots[chosen])
		return;

	if (origin_x == 0 && origin_y == 0 && frame_w == target_w && frame_h == target_h) {
		context->CopyResource(slots[chosen].Get(), source.get());
	} else {
		D3D11_BOX box{};
		box.left = static_cast<UINT>(origin_x);
		box.top = static_cast<UINT>(origin_y);
		box.front = 0;
		box.right = static_cast<UINT>(origin_x) + copy_w;
		box.bottom = static_cast<UINT>(origin_y) + copy_h;
		box.back = 1;
		context->CopySubresourceRegion(slots[chosen].Get(), 0, 0, 0, 0, source.get(), 0, &box);
	}
	if (cpu_fallback_enabled.load(std::memory_order_acquire)) {
		if (!cpu_staging || cpu_staging_width != target_w || cpu_staging_height != target_h) {
			D3D11_TEXTURE2D_DESC staging_desc{};
			staging_desc.Width = target_w;
			staging_desc.Height = target_h;
			staging_desc.MipLevels = 1;
			staging_desc.ArraySize = 1;
			staging_desc.Format = kFormat;
			staging_desc.SampleDesc.Count = 1;
			staging_desc.Usage = D3D11_USAGE_STAGING;
			staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			cpu_staging.Reset();
			if (SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, cpu_staging.GetAddressOf()))) {
				cpu_staging_width = target_w;
				cpu_staging_height = target_h;
			}
		}
		if (cpu_staging) {
			context->CopyResource(cpu_staging.Get(), slots[chosen].Get());
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (SUCCEEDED(context->Map(cpu_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)) &&
			    mapped.pData) {
				std::vector<uint8_t> frame_bytes(static_cast<size_t>(target_w) * target_h * 4, 0);
				const size_t row_bytes = static_cast<size_t>(copy_w) * 4;
				for (uint32_t y = 0; y < copy_h; ++y) {
					memcpy(frame_bytes.data() + static_cast<size_t>(y) * target_w * 4,
					       static_cast<const uint8_t *>(mapped.pData) +
						       static_cast<size_t>(y) * mapped.RowPitch,
					       row_bytes);
				}
				context->Unmap(cpu_staging.Get(), 0);
				std::lock_guard<std::mutex> clock(cpu_mutex);
				cpu_frame.swap(frame_bytes);
				cpu_width = target_w;
				cpu_height = target_h;
				++cpu_sequence;
			}
		}
	}

	context->Flush();
	last_written = chosen;
	last_copy_tick = now;
	latest_slot.store(chosen, std::memory_order_release);
	const uint64_t gen = generation.load(std::memory_order_relaxed);
	published.store((gen << 4) | (static_cast<uint64_t>(chosen) + 1), std::memory_order_release);
	const uint64_t published_seq = sequence.fetch_add(1, std::memory_order_release) + 1;
	if (!first_publish_logged) {
		first_publish_logged = true;
		Log(LOG_INFO, "WGC: 첫 프레임 publish (slot=%d, gen=%llu, seq=%llu, %ux%u)", chosen,
		    static_cast<unsigned long long>(gen), static_cast<unsigned long long>(published_seq), target_w,
		    target_h);
	}
}

bool WgcCapture::Core::Start(const std::shared_ptr<Core> &self, HWND hwnd, uint32_t w, uint32_t h)
{
	if (!hwnd || w == 0 || h == 0)
		return false;
	try {
		wgc::GraphicsCaptureItem capture_item = CreateItemForWindow(hwnd);
		if (!capture_item)
			return false;
		return StartWithItem(self, capture_item, hwnd, w, h, false);
	} catch (const winrt::hresult_error &e) {
		Log(LOG_ERROR, "WGC window 캡처 아이템 생성 실패: hr=%s (%s)", HrString(e.code().value).c_str(),
		    WideToUtf8(e.message().c_str()).c_str());
	} catch (...) {
		Log(LOG_ERROR, "WGC window 캡처 아이템 생성 실패: 알 수 없는 예외");
	}
	return false;
}

bool WgcCapture::Core::StartFromVisual(const std::shared_ptr<Core> &self, void *visual_abi, uint32_t w, uint32_t h)
{
	if (!visual_abi || w == 0 || h == 0)
		return false;
	try {
		// AddRef the ABI visual pointer and adopt the reference in a C++/WinRT Visual.
		IUnknown *unknown = reinterpret_cast<IUnknown *>(visual_abi);
		unknown->AddRef();
		winrt::Windows::UI::Composition::Visual visual{unknown, winrt::take_ownership_from_abi};
		wgc::GraphicsCaptureItem capture_item = wgc::GraphicsCaptureItem::CreateFromVisual(visual);
		if (!capture_item)
			return false;
		return StartWithItem(self, capture_item, nullptr, w, h, true);
	} catch (const winrt::hresult_error &e) {
		Log(LOG_WARNING, "WGC visual 캡처 생성 실패(hr=%s): %s", HrString(e.code().value).c_str(),
		    WideToUtf8(e.message().c_str()).c_str());
	} catch (...) {
		Log(LOG_WARNING, "WGC visual 캡처 생성 실패: 알 수 없는 예외");
	}
	return false;
}

bool WgcCapture::Core::StartWithItem(const std::shared_ptr<Core> &self,
				     const wgc::GraphicsCaptureItem &capture_item, HWND hwnd, uint32_t w,
				     uint32_t h, bool from_visual)
{
	if (!capture_item || w == 0 || h == 0)
		return false;
	try {
		try {
			// No-op when the calling thread already initialized COM with another model.
			winrt::init_apartment(winrt::apartment_type::multi_threaded);
		} catch (...) {
		}

		std::lock_guard<std::mutex> lock(mutex);
		if (!stopped)
			return true;

		// Monotonic sequence + generation: the consumer sees a Reset on restart and the
		// first published frame of the new slot set carries the new generation.
		InvalidatePublishedLocked();
		last_written = -1;
		last_copy_tick = 0;
		first_frame_logged = false;
		first_publish_logged = false;
		frame_size_warned = false;
		pixel_probe_done = false;
		frames_received = 0;
		found_nontransparent.store(false, std::memory_order_release);
		transparent_warned.store(false, std::memory_order_release);
		first_frame_tick.store(0, std::memory_order_release);
		diag_staging.Reset();
		diag_staging_w = 0;
		diag_staging_h = 0;

		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
						    D3D_FEATURE_LEVEL_10_0};
		D3D_FEATURE_LEVEL obtained = D3D_FEATURE_LEVEL_11_0;
		const HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
						     levels, ARRAYSIZE(levels), D3D11_SDK_VERSION, device.GetAddressOf(),
						     &obtained, context.GetAddressOf());
		if (FAILED(hr) || !device || !context) {
			Log(LOG_ERROR, "WGC: D3D11 장치 생성 실패 (%s)", HrString(hr).c_str());
			return false;
		}
		if (FAILED(device.As(&multithread)) || FAILED(multithread->SetMultithreadProtected(TRUE)))
			return false;

		for (uint32_t i = 0; i < kSlotCount; ++i) {
			D3D11_TEXTURE2D_DESC desc{};
			desc.Width = w;
			desc.Height = h;
			desc.MipLevels = 1;
			desc.ArraySize = 1;
			desc.Format = kFormat;
			desc.SampleDesc.Count = 1;
			desc.Usage = D3D11_USAGE_DEFAULT;
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
			Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
			if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())))
				return false;
			Microsoft::WRL::ComPtr<IDXGIResource> resource;
			if (FAILED(texture.As(&resource)))
				return false;
			HANDLE shared = nullptr;
			if (FAILED(resource->GetSharedHandle(&shared)) || !shared)
				return false;
			slots[i] = texture;
			shared_handles[i].store(shared, std::memory_order_release);
		}

		winrt_device = CreateWinRtDevice(device.Get());
		item = capture_item;
		if (!item)
			return false;
		const CropOrigin crop = from_visual ? CropOrigin{} : ComputeCropOrigin(hwnd);
		target_hwnd = hwnd;
		crop_x = crop.x;
		crop_y = crop.y;
		visual_mode.store(from_visual, std::memory_order_release);
		width.store(w, std::memory_order_release);
		height.store(h, std::memory_order_release);

		pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
			winrt_device, wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2,
			winrt::Windows::Graphics::SizeInt32{static_cast<int32_t>(w), static_cast<int32_t>(h)});
		frame_token = pool.FrameArrived([self](const wgc::Direct3D11CaptureFramePool &sender,
						       const winrt::Windows::Foundation::IInspectable &) {
			if (self)
				self->OnFrameArrived(sender);
		});
		frame_handler_attached = true;
		session = pool.CreateCaptureSession(item);
		ConfigureSession(session);
		session.StartCapture();
		last_copy_tick = 0;
		stopped = false;
		running.store(true, std::memory_order_release);
		Log(LOG_INFO, "WGC: 캡처 시작 모드=%s (%ux%u)", from_visual ? "visual" : "window", w, h);
		return true;
	} catch (const winrt::hresult_error &e) {
		Log(LOG_ERROR, "WGC 시작 실패: hr=%s (%s)", HrString(e.code().value).c_str(),
		    WideToUtf8(e.message().c_str()).c_str());
	} catch (...) {
		Log(LOG_ERROR, "WGC 시작 실패: 알 수 없는 예외");
	}
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (stopped)
			ReleaseLocked();
	}
	return false;
}

bool WgcCapture::Core::Resize(const std::shared_ptr<Core> &self, uint32_t w, uint32_t h)
{
	if (w == 0 || h == 0)
		return false;
	try {
		std::lock_guard<std::mutex> lock(mutex);
		if (stopped || !pool || !device || !item)
			return false;
		if (w == width.load(std::memory_order_relaxed) && h == height.load(std::memory_order_relaxed))
			return true;

		// Build the replacement first so a failure keeps the previous capture alive.
		Microsoft::WRL::ComPtr<ID3D11Texture2D> new_slots[kSlotCount];
		HANDLE new_handles[kSlotCount] = {};
		for (uint32_t i = 0; i < kSlotCount; ++i) {
			D3D11_TEXTURE2D_DESC desc{};
			desc.Width = w;
			desc.Height = h;
			desc.MipLevels = 1;
			desc.ArraySize = 1;
			desc.Format = kFormat;
			desc.SampleDesc.Count = 1;
			desc.Usage = D3D11_USAGE_DEFAULT;
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
			if (FAILED(device->CreateTexture2D(&desc, nullptr, new_slots[i].GetAddressOf())))
				return false;
			Microsoft::WRL::ComPtr<IDXGIResource> resource;
			if (FAILED(new_slots[i].As(&resource)))
				return false;
			if (FAILED(resource->GetSharedHandle(&new_handles[i])) || !new_handles[i])
				return false;
		}

		auto new_pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
			winrt_device, wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2,
			winrt::Windows::Graphics::SizeInt32{static_cast<int32_t>(w), static_cast<int32_t>(h)});
		const winrt::event_token new_token = new_pool.FrameArrived(
			[self](const wgc::Direct3D11CaptureFramePool &sender,
			       const winrt::Windows::Foundation::IInspectable &) {
				if (self)
					self->OnFrameArrived(sender);
			});
		auto new_session = new_pool.CreateCaptureSession(item);
		ConfigureSession(new_session);
		new_session.StartCapture();

		if (frame_handler_attached) {
			try {
				pool.FrameArrived(frame_token);
			} catch (...) {
			}
		}
		if (session) {
			try {
				session.Close();
			} catch (...) {
			}
		}
		const CropOrigin crop = ComputeCropOrigin(target_hwnd);
		pool = new_pool;
		frame_token = new_token;
		frame_handler_attached = true;
		session = new_session;
		crop_x = crop.x;
		crop_y = crop.y;

		// Retire the previous slot set instead of releasing it immediately: the OBS graphics
		// thread may still be drawing a texture opened from the old shared handle without
		// taking `mutex`. Old generations are freed in AcknowledgeGeneration() once the
		// consumer has switched to the new generation (or in teardown).
		const uint64_t acked = consumer_acked_generation.load(std::memory_order_acquire);
		{
			std::lock_guard<std::mutex> rlock(retired_mutex);
			while (!retired.empty() && retired.front().generation <= acked)
				retired.pop_front();
		}
		ArchiveActiveSlotsLocked();
		for (uint32_t i = 0; i < kSlotCount; ++i) {
			slots[i] = new_slots[i];
			shared_handles[i].store(new_handles[i], std::memory_order_release);
		}
		width.store(w, std::memory_order_release);
		height.store(h, std::memory_order_release);
		last_written = -1;
		last_copy_tick = 0;
		first_frame_logged = false;
		first_publish_logged = false;
		frame_size_warned = false;
		pixel_probe_done = false;
		frames_received = 0;
		found_nontransparent.store(false, std::memory_order_release);
		transparent_warned.store(false, std::memory_order_release);
		first_frame_tick.store(0, std::memory_order_release);
		diag_staging.Reset();
		diag_staging_w = 0;
		diag_staging_h = 0;
		cpu_staging.Reset();
		cpu_staging_width = 0;
		cpu_staging_height = 0;
		// Invalidate the old publication, bump generation and wake the consumer so it drops
		// its old OBS textures before the first new-generation frame is published.
		InvalidatePublishedLocked();
		return true;
	} catch (...) {
		return false;
	}
}

void WgcCapture::Core::Stop()
{
	std::lock_guard<std::mutex> lock(mutex);
	ReleaseLocked();
}

void WgcCapture::Core::SetEnabled(bool enable)
{
	// WGC has no pause API: frames keep arriving, but while disabled OnFrameArrived drops
	// them without copying to the shared texture, so GPU work and published output stop.
	enabled.store(enable, std::memory_order_relaxed);
}

WgcCapture::WgcCapture(uint32_t fps_limit) : core_(std::make_shared<Core>())
{
	core_->fps_limit.store(fps_limit == 0 ? 60 : fps_limit, std::memory_order_relaxed);
}

WgcCapture::~WgcCapture()
{
	if (core_) {
		core_->Stop();
		core_.reset();
	}
}

bool WgcCapture::Start(HWND hwnd, uint32_t width, uint32_t height)
{
	return core_ && core_->Start(core_, hwnd, width, height);
}

bool WgcCapture::StartFromVisual(void *visual_abi, uint32_t width, uint32_t height)
{
	return core_ && core_->StartFromVisual(core_, visual_abi, width, height);
}

bool WgcCapture::IsVisualMode() const
{
	return core_ && core_->visual_mode.load(std::memory_order_acquire);
}

WgcCapture::Diagnostics WgcCapture::DebugState() const
{
	Diagnostics d;
	if (!core_)
		return d;
	d.valid = true;
	d.running = core_->running.load(std::memory_order_acquire);
	d.visual_mode = core_->visual_mode.load(std::memory_order_acquire);
	d.sequence = core_->sequence.load(std::memory_order_acquire);
	d.observed_sequence = core_->observed_sequence.load(std::memory_order_acquire);
	d.published = core_->published.load(std::memory_order_acquire);
	d.generation = core_->generation.load(std::memory_order_acquire);
	return d;
}

void WgcCapture::CheckTransparencyWarning()
{
	if (!core_)
		return;
	if (core_->transparent_warned.load(std::memory_order_acquire) ||
	    core_->found_nontransparent.load(std::memory_order_acquire))
		return;
	const uint64_t first_tick = core_->first_frame_tick.load(std::memory_order_acquire);
	if (first_tick == 0 || GetTickCount64() - first_tick < 3000)
		return;
	bool expected = false;
	if (!core_->transparent_warned.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
		return;
	Log(LOG_WARNING,
	    "WGC: 3초 경과 후에도 모든 프레임이 투명(A=0) — visual/window 캡처 상태 확인 필요 (mode=%s)",
	    core_->visual_mode.load(std::memory_order_acquire) ? "visual" : "window");
}

void WgcCapture::DetachAndReleaseDevice()
{
	if (!core_)
		return;
	std::lock_guard<std::mutex> lock(core_->mutex);
	core_->DetachAndReleaseDevice();
}

void WgcCapture::Stop()
{
	if (core_)
		core_->Stop();
}

void WgcCapture::Shutdown()
{
	DetachAndReleaseDevice();
	Stop();
}

void WgcCapture::Resize(uint32_t width, uint32_t height)
{
	if (core_)
		core_->Resize(core_, width, height);
}

void WgcCapture::SetEnabled(bool enabled)
{
	if (core_)
		core_->SetEnabled(enabled);
}

void WgcCapture::SetFpsLimit(uint32_t fps_limit)
{
	if (core_)
		core_->fps_limit.store(fps_limit == 0 ? 60 : fps_limit, std::memory_order_relaxed);
}

bool WgcCapture::IsRunning() const
{
	return core_ && core_->running.load(std::memory_order_acquire);
}

bool WgcCapture::IsEnabled() const
{
	return core_ && core_->enabled.load(std::memory_order_relaxed);
}

WgcCapture::AcquireResult WgcCapture::AcquireLatest(uint32_t &slot, uint64_t &sequence, uint64_t &generation)
{
	if (!core_)
		return AcquireResult::NoChange;
	const uint64_t seq = core_->sequence.load(std::memory_order_acquire);
	if (seq == core_->observed_sequence.load(std::memory_order_relaxed))
		return AcquireResult::NoChange;
	core_->observed_sequence.store(seq, std::memory_order_relaxed);
	const uint64_t pub = core_->published.load(std::memory_order_acquire);
	if (pub == 0) {
		generation = core_->generation.load(std::memory_order_acquire);
		return AcquireResult::Reset;
	}
	const uint64_t slot_bits = pub & 0xFull;
	const uint32_t published_slot = slot_bits == 0 ? kSlotCount : static_cast<uint32_t>(slot_bits - 1);
	if (published_slot >= kSlotCount) {
		generation = core_->generation.load(std::memory_order_acquire);
		return AcquireResult::Reset;
	}
	slot = published_slot;
	sequence = seq;
	generation = pub >> 4;
	return AcquireResult::NewFrame;
}

void WgcCapture::AcknowledgeGeneration(uint64_t generation)
{
	if (!core_)
		return;
	// C++20 std::atomic has no fetch_max on MSVC, so update the high-water mark with CAS.
	uint64_t previous = core_->consumer_acked_generation.load(std::memory_order_relaxed);
	while (previous < generation &&
	       !core_->consumer_acked_generation.compare_exchange_weak(previous, generation,
								      std::memory_order_acq_rel,
								      std::memory_order_relaxed)) {
	}
	std::deque<Core::RetiredSlots> expired;
	{
		std::lock_guard<std::mutex> lock(core_->retired_mutex);
		while (!core_->retired.empty() && core_->retired.front().generation <= generation) {
			expired.push_back(std::move(core_->retired.front()));
			core_->retired.pop_front();
		}
	}
	// `expired` is destroyed here, on the consumer thread, after it has already destroyed
	// its OBS textures for the old handles.
}

HANDLE WgcCapture::SlotSharedHandle(uint32_t slot) const
{
	if (!core_ || slot >= kSlotCount)
		return nullptr;
	return core_->shared_handles[slot].load(std::memory_order_acquire);
}

void WgcCapture::CommitDrawing(uint32_t slot)
{
	if (core_ && slot < kSlotCount)
		core_->drawing_slot.store(static_cast<int>(slot), std::memory_order_release);
}

void WgcCapture::ReleaseDrawing(uint32_t slot)
{
	if (!core_ || slot >= kSlotCount)
		return;
	int expected = static_cast<int>(slot);
	core_->drawing_slot.compare_exchange_strong(expected, -1, std::memory_order_release,
						    std::memory_order_relaxed);
}

void WgcCapture::EnableCpuFallback()
{
	if (core_)
		core_->cpu_fallback_enabled.store(true, std::memory_order_release);
}

void WgcCapture::DisableCpuFallback()
{
	if (core_)
		core_->cpu_fallback_enabled.store(false, std::memory_order_release);
}

bool WgcCapture::AcquireLatestCpuFrame(std::vector<uint8_t> &out, uint32_t &width, uint32_t &height,
				       uint64_t &sequence)
{
	if (!core_)
		return false;
	std::lock_guard<std::mutex> lock(core_->cpu_mutex);
	if (core_->cpu_sequence == core_->cpu_observed_sequence || core_->cpu_width == 0 ||
	    core_->cpu_height == 0 || core_->cpu_frame.empty())
		return false;
	core_->cpu_observed_sequence = core_->cpu_sequence;
	out = core_->cpu_frame;
	width = core_->cpu_width;
	height = core_->cpu_height;
	sequence = core_->cpu_sequence;
	return true;
}

uint32_t WgcCapture::Width() const
{
	return core_ ? core_->width.load(std::memory_order_acquire) : 0;
}

uint32_t WgcCapture::Height() const
{
	return core_ ? core_->height.load(std::memory_order_acquire) : 0;
}

} // namespace mutead
