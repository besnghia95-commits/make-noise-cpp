// WasapiBackend.cpp — successor vòng C sửa W1-W5 (Make Noise C++).
// Nền: ci-vong-c-backends/WasapiBackend.cpp 31b8b8db (1166 dòng /
// 51673 byte), verdict Noise KHÔNG ĐẠT W1-W5 trong
// RA-MAIN-STAGE6-WASAPI-WINMM.md 2cbba6d5.
// Hợp đồng: Backends.h 58319ded (makeWasapiBackend(bool)),
// AudioTypes.h f95d0669 vòng B (IAudioBackend open/openMulti/start/
// stop/close/status/latencyFrames/xruns/deviceLost, identity mạnh
// "wasapi:" + GUID khác 0, bufferFrames 64..8192 lũy thừa 2,
// inputChannelCount 1..8, callback outL/outR stereo, discontinuity).
//
// Sửa các lỗi audit WASAPI v0652:
//  - Hai thread capture/render riêng. Render chờ renderEvent, prefill
//    silence trước Start, không bị packet capture dắt. Mẫu ra do
//    callback sinh ở capture thread đi qua hàng đợi vòng SPSC stereo;
//    queue đầy (overflow) / render đói (underrun) đều đếm xruns +
//    dropped/underrun frames + đặt gap cho block callback kế tiếp,
//    không bỏ mẫu im lặng. Packet capture lớn chia chunk <=8192.
//  - bufferFrames thật: REFERENCE_TIME tính từ cfg.bufferFrames,
//    exclusive giữ aligned-retry, shared periodicity 0. Lưu
//    captureFrames/renderFrames thật từ GetBufferSize, override
//    latencyFrames()/xruns()/deviceLost(), status hiện số thật.
//    latencyFrames() = captureFrames + renderFrames + số frame đang
//    chờ trong queue ra tại thời điểm hỏi (ước tính, không phải đo
//    round-trip phần cứng).
//  - Identity: PKEY_Device_ContainerId (VT_CLSID, GUID 0 bị loại),
//    identity = "wasapi:{guid}". deviceName kiểm vt == VT_LPWSTR.
//  - COM RAII cân bằng: chỉ CoUninitialize khi CoInitializeEx trả
//    S_OK/S_FALSE; RPC_E_CHANGED_MODE không uninit, ghi trạng thái.
//  - IMMNotificationClient thật: endpoint thu/phát bị gỡ/đổi trạng
//    thái khác ACTIVE -> deviceLost=true, hai thread dừng an toàn,
//    unregister khi close. Refcount COM đúng, trạng thái dùng chung
//    qua shared_ptr để callback đến muộn không chạm object đã hủy.
//  - In3-In8: chặn rõ ở open/openMulti (chưa chứng minh ánh xạ kênh
//    vật lý qua WASAPI, cần ASIO); listDevices chỉ khai tối đa
//    In1-In2 / Out1-Out2, ghi giới hạn trong note, không khai kênh giả.
//  - stop/close join hai thread + wake event, không callback sau khi
//    stop() trả về; start() hai lần trả lỗi, không phá trạng thái.
//  - Backend không tự sinh mẫu ngoài silence prefill: Generator chỉ
//    phát khi callback của engine tự điền outL/outR.
//
// Sửa W1-W5 (Noise KHÔNG ĐẠT 31b8b8db):
//  W1 IAudioClient::Reset capture+render sau Stop và trước mỗi
//     restart, kiểm HRESULT; padding còn >0 sau Reset thì từ chối
//     start thay vì phát dữ liệu cũ.
//  W2 generation mỗi open/close, notification callback cũ không
//     markLost lên stream mới (kiểm generation dưới cùng khóa với
//     bump, không còn cửa sổ race giữa matches và markLost).
//  W3 capacity/mask của queue là atomic, allocate công bố capacity
//     cuối cùng bằng release; status()/latencyFrames() đọc occupancy
//     an toàn từ thread bất kỳ kể cả lúc open lại allocate queue.
//  W4 shared underrun cộng frame silence ƯỚC TÍNH theo thời gian
//     đói (steady_clock x sampleRate) vào bộ đếm riêng có nhãn ước
//     tính trong status; exclusive vẫn đếm đúng frame đã chèn.
//  W5 probe capture cả 1 và 2 kênh; sampleRates khai là giao của
//     hai tập rate (DeviceInfo chỉ có một danh sách) nên rate đã
//     hứa mở được cả mono In1 lẫn stereo In1-In2.
//
// CHƯA biên dịch trên Windows, CHƯA test soundcard/loa thật. Chỉ dùng
// API WASAPI/COM chuẩn: IMMNotificationClient,
// PKEY_Device_ContainerId, IMMDevice::GetState, StringFromGUID2,
// IAudioClient::Reset (flush buffer + reset vị trí stream, chỉ gọi
// khi stream đã Stop theo tài liệu Microsoft).
#include "Backends.h"
#if JUCE_WINDOWS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"avrt.lib")
namespace mn {
namespace {

juce::String U(const char* text) { return juce::String::fromUTF8(text); }

template<class T> struct ComPtr {
    T* p = nullptr;
    ComPtr() = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ~ComPtr() { reset(); }
    void reset() { if (p) { p->Release(); p = nullptr; } }
    T** put() { reset(); return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// COM RAII cân bằng cho một thread. Chỉ CoUninitialize khi chính lần
// CoInitializeEx này thành công (S_OK hoặc S_FALSE đều phải cân bằng
// bằng một CoUninitialize). RPC_E_CHANGED_MODE nghĩa là thread đã ở
// apartment khác: COM vẫn dùng được qua apartment đó nhưng tuyệt đối
// không được CoUninitialize phần không phải của mình.
struct ComInit {
    HRESULT hr;
    bool owns;
    ComInit()
        : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)),
          owns(hr == S_OK || hr == S_FALSE) {}
    ComInit(const ComInit&) = delete;
    ComInit& operator=(const ComInit&) = delete;
    ~ComInit() { if (owns) CoUninitialize(); }
    bool usable() const { return owns || hr == RPC_E_CHANGED_MODE; }
    bool changedMode() const { return hr == RPC_E_CHANGED_MODE; }
};

bool isZeroGuid(const GUID& g) {
    return g.Data1 == 0 && g.Data2 == 0 && g.Data3 == 0
        && g.Data4[0] == 0 && g.Data4[1] == 0 && g.Data4[2] == 0
        && g.Data4[3] == 0 && g.Data4[4] == 0 && g.Data4[5] == 0
        && g.Data4[6] == 0 && g.Data4[7] == 0;
}

// Đọc friendly name + ContainerId từ cùng một property store.
// Name chỉ nhận khi vt == VT_LPWSTR và pwszVal khác null.
// Identity chỉ nhận khi vt == VT_CLSID, puuid khác null và GUID khác 0;
// không đọc được thì identity để rỗng (ghép cặp dựa tên, mơ hồ bị chặn
// ở tầng trên), không bịa GUID.
void readDeviceProps(IMMDevice* dev, juce::String& name,
                     juce::String& identity) {
    name = "WASAPI";
    identity = {};
    ComPtr<IPropertyStore> store;
    if (FAILED(dev->OpenPropertyStore(STGM_READ, store.put()))) return;
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &v))
        && v.vt == VT_LPWSTR && v.pwszVal != nullptr
        && v.pwszVal[0] != L'\0')
        name = juce::String(v.pwszVal);
    PropVariantClear(&v);
    PropVariantInit(&v);
    if (SUCCEEDED(store->GetValue(PKEY_Device_ContainerId, &v))
        && v.vt == VT_CLSID && v.puuid != nullptr
        && !isZeroGuid(*v.puuid)) {
        wchar_t buf[64] = {};
        if (StringFromGUID2(*v.puuid, buf, 64) > 0)
            identity = "wasapi:" + juce::String(buf);
    }
    PropVariantClear(&v);
}

// [queue-begin]
// Hàng đợi vòng SPSC mẫu ra stereo: producer duy nhất là capture
// thread (đẩy outL/outR callback đã sinh), consumer duy nhất là
// render thread. Chỉ số head/tail tăng đơn điệu, capacity lũy thừa 2.
// push trả số frame bị bỏ vì queue đầy (caller đếm xrun/gap, không bỏ
// im lặng); popInterleaved trả số frame thật đã chép.
//
// W3 hợp đồng thread: capacity/mask/head/tail đều atomic.
// occupancy() an toàn từ thread bất kỳ, kể cả khi open lại đang
// allocate queue (nó không chạm data). allocate()/reset() chỉ gọi
// khi producer+consumer đã dừng; allocate hạ capacity về 0 trước,
// dựng data/mask/head/tail, rồi mới công bố capacity bằng release
// nên occupancy() đồng thời chỉ thấy 0 hoặc capacity hoàn chỉnh,
// không thấy trạng thái nửa vời và không data race.
struct StereoSpscQueue {
    std::vector<float> data;
    std::atomic<uint32_t> capacity{0};
    std::atomic<uint32_t> mask{0};
    std::atomic<uint64_t> head{0};
    std::atomic<uint64_t> tail{0};

    void allocate(uint32_t capacityPow2) {
        capacity.store(0, std::memory_order_release);
        data.assign((size_t)capacityPow2 * 2, 0.0f);
        mask.store(capacityPow2 - 1, std::memory_order_relaxed);
        head.store(0, std::memory_order_relaxed);
        tail.store(0, std::memory_order_relaxed);
        capacity.store(capacityPow2, std::memory_order_release);
    }
    // Chỉ gọi khi cả hai thread đã dừng (open/start trước khi chạy).
    void reset() {
        head.store(0, std::memory_order_relaxed);
        tail.store(0, std::memory_order_relaxed);
    }
    uint32_t occupancy() const {
        uint32_t cap = capacity.load(std::memory_order_acquire);
        if (cap == 0) return 0;
        uint64_t used = tail.load(std::memory_order_acquire)
                      - head.load(std::memory_order_acquire);
        return used > cap ? cap : (uint32_t)used;
    }
    // Producer (capture thread) duy nhất.
    uint32_t push(const float* left, const float* right,
                  uint32_t frames) {
        uint32_t cap = capacity.load(std::memory_order_acquire);
        if (cap == 0) return frames;
        uint32_t m = mask.load(std::memory_order_relaxed);
        uint64_t t = tail.load(std::memory_order_relaxed);
        uint64_t h = head.load(std::memory_order_acquire);
        uint64_t used = t - h;
        uint32_t space = used >= cap ? 0 : cap - (uint32_t)used;
        uint32_t n = frames < space ? frames : space;
        for (uint32_t i = 0; i < n; ++i) {
            size_t idx = (size_t)((t + i) & m) * 2;
            data[idx] = left[i];
            data[idx + 1] = right[i];
        }
        tail.store(t + n, std::memory_order_release);
        return frames - n;
    }
    // Consumer (render thread) duy nhất.
    uint32_t popInterleaved(float* dst, uint32_t frames) {
        uint32_t cap = capacity.load(std::memory_order_acquire);
        if (cap == 0 || frames == 0) return 0;
        uint32_t m = mask.load(std::memory_order_relaxed);
        uint64_t h = head.load(std::memory_order_relaxed);
        uint64_t t = tail.load(std::memory_order_acquire);
        uint64_t avail = t - h;
        uint32_t n = avail < frames ? (uint32_t)avail : frames;
        if (n == 0) return 0;
        uint32_t first = cap - (uint32_t)(h & m);
        if (first > n) first = n;
        std::memcpy(dst, &data[(size_t)(h & m) * 2],
                    (size_t)first * 2 * sizeof(float));
        if (n > first)
            std::memcpy(dst + (size_t)first * 2, &data[0],
                        (size_t)(n - first) * 2 * sizeof(float));
        head.store(h + n, std::memory_order_release);
        return n;
    }
};
// [queue-end]

// Trạng thái dùng chung giữa backend, hai thread audio và callback
// notification của Windows. shared_ptr giữ event handle + atomic sống
// tới khi callback notification đến muộn (nếu có) kết thúc, kể cả khi
// backend đã close/hủy. Event tạo một lần, dùng lại qua các lần
// open/close, chỉ đóng khi shared state bị hủy hẳn.
struct WasapiShared {
    std::atomic<bool> running{false};
    std::atomic<bool> lost{false};
    std::atomic<bool> gapPending{false};
    std::atomic<uint64_t> xruns{0};
    // W2: generation tăng mỗi lần close (open lại dùng generation
    // mới). stateMutex serialize bump generation với kiểm tra
    // generation của notification callback trong markLostIfGeneration
    // nên callback cũ đã qua matches() vẫn không markLost được lên
    // stream mới. Khóa chỉ giữ trong thao tác ngắn trên atomic/event.
    std::mutex stateMutex;
    uint64_t generation = 0;
    HANDLE captureEvent = nullptr;
    HANDLE renderEvent = nullptr;
    ~WasapiShared() {
        if (captureEvent) CloseHandle(captureEvent);
        if (renderEvent) CloseHandle(renderEvent);
    }
    void wakeBoth() {
        if (captureEvent) SetEvent(captureEvent);
        if (renderEvent) SetEvent(renderEvent);
    }
};

// Đánh dấu mất thiết bị/lỗi stream: dừng hai thread an toàn bằng cờ +
// wake event. Không join, không gọi Stop từ đây (notification thread
// của Windows và thread audio đều không được làm việc đó); owner gọi
// stop()/close() từ thread UI để join và Stop client.
void markLostLocked(const std::shared_ptr<WasapiShared>& shared,
                    bool countXrun) {
    bool wasLost = shared->lost.exchange(true);
    if (countXrun && !wasLost) shared->xruns.fetch_add(1);
    shared->gapPending.store(true);
    shared->running.store(false);
    shared->wakeBoth();
}

void markLost(const std::shared_ptr<WasapiShared>& shared,
              bool countXrun) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    markLostLocked(shared, countXrun);
}

// W2: chỉ markLost khi generation của notification client vẫn là
// generation hiện hành. Kiểm tra + markLost nằm trong cùng một lần
// giữ stateMutex với bumpGeneration nên không có cửa sổ race.
bool markLostIfGeneration(const std::shared_ptr<WasapiShared>& shared,
                          uint64_t expectedGeneration,
                          bool countXrun) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    if (shared->generation != expectedGeneration) return false;
    markLostLocked(shared, countXrun);
    return true;
}

uint64_t currentGeneration(const std::shared_ptr<WasapiShared>& shared) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    return shared->generation;
}

void bumpGeneration(const std::shared_ptr<WasapiShared>& shared) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    ++shared->generation;
}

// IMMNotificationClient thật. Refcount COM chuẩn: tạo với ref=1 thuộc
// backend, enumerator AddRef khi Register, backend deactivate +
// Unregister + Release khi close. Callback chỉ chạm atomic/event của
// shared state và id bất biến đặt trước khi Register, không chạm
// backend, nên callback đến muộn sau close vẫn an toàn.
class DeviceNotificationClient final : public IMMNotificationClient {
public:
    DeviceNotificationClient(std::shared_ptr<WasapiShared> sharedState,
                             juce::String captureEndpointId,
                             juce::String renderEndpointId,
                             uint64_t streamGeneration)
        : shared(std::move(sharedState)),
          captureId(std::move(captureEndpointId)),
          renderId(std::move(renderEndpointId)),
          generation(streamGeneration) {}

    void deactivate() { active.store(false); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                             void** ppv) override {
        if (ppv == nullptr) return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown))
            || IsEqualIID(riid, __uuidof(IMMNotificationClient))) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return refCount.fetch_add(1) + 1;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG left = refCount.fetch_sub(1) - 1;
        if (left == 0) delete this;
        return left;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(
            LPCWSTR pwstrDeviceId, DWORD dwNewState) override {
        if (matches(pwstrDeviceId) && dwNewState != DEVICE_STATE_ACTIVE)
            markLostIfGeneration(shared, generation, true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(
            LPCWSTR pwstrDeviceId) override {
        if (matches(pwstrDeviceId))
            markLostIfGeneration(shared, generation, true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(
            EDataFlow, ERole, LPCWSTR) override {
        return S_OK; // đổi thiết bị mặc định không làm mất endpoint đã mở
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(
            LPCWSTR, const PROPERTYKEY) override {
        return S_OK;
    }

private:
    bool matches(LPCWSTR pwstrDeviceId) const {
        if (!active.load() || pwstrDeviceId == nullptr) return false;
        juce::String id(pwstrDeviceId);
        return id == captureId || id == renderId;
    }
    std::atomic<ULONG> refCount{1};
    std::atomic<bool> active{true};
    std::shared_ptr<WasapiShared> shared;
    juce::String captureId, renderId;
    uint64_t generation; // W2: bất biến, đặt trước khi Register
};

uint32_t queueCapacityFor(int bufferFrames, uint32_t captureFrames,
                          uint32_t renderFrames) {
    uint64_t want = 16384;
    want = (std::max)(want, (uint64_t)bufferFrames * 4);
    want = (std::max)(want,
                    (uint64_t)(captureFrames + renderFrames) * 2);
    uint32_t cap = 16384;
    while (cap < want && cap < 131072) cap <<= 1;
    return cap;
}

} // namespace

class WasapiBackend final : public IAudioBackend {
public:
    explicit WasapiBackend(bool ex)
        : exclusive(ex), shared(std::make_shared<WasapiShared>()) {}
    ~WasapiBackend() override { close(); }

    BackendKind kind() const override {
        return exclusive ? BackendKind::WasapiExclusive
                         : BackendKind::WasapiShared;
    }

    std::vector<DeviceInfo> listDevices() override {
        std::vector<DeviceInfo> out;
        ComInit com;
        if (!com.usable()) return out;
        {
            ComPtr<IMMDeviceEnumerator> en;
            if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),
                                        nullptr, CLSCTX_ALL,
                                        IID_PPV_ARGS(en.put()))))
                return out;
            for (auto flow : {eCapture, eRender}) {
                ComPtr<IMMDeviceCollection> col;
                if (FAILED(en->EnumAudioEndpoints(
                        flow, DEVICE_STATE_ACTIVE, col.put())))
                    continue;
                UINT count = 0;
                if (FAILED(col->GetCount(&count))) continue;
                for (UINT i = 0; i < count; ++i) {
                    ComPtr<IMMDevice> dev;
                    if (FAILED(col->Item(i, dev.put()))) continue;
                    LPWSTR rawId = nullptr;
                    if (FAILED(dev->GetId(&rawId)) || rawId == nullptr
                        || rawId[0] == L'\0') {
                        if (rawId) CoTaskMemFree(rawId);
                        continue; // không bịa id rỗng
                    }
                    DeviceInfo d;
                    d.backend = kind();
                    d.id = (flow == eCapture ? "wasapi-in:"
                                             : "wasapi-out:")
                         + juce::String(rawId);
                    CoTaskMemFree(rawId);
                    readDeviceProps(dev.p, d.name, d.identity);

                    // Số kênh mix thật, nhưng chỉ khai phần WASAPI
                    // chứng minh được: thu In1-In2, phát Out1-Out2.
                    // Mix báo nhiều kênh hơn không thành kênh khai giả.
                    int mixChannels = 0;
                    {
                        ComPtr<IAudioClient> ac;
                        if (SUCCEEDED(dev->Activate(
                                __uuidof(IAudioClient), CLSCTX_ALL,
                                nullptr, (void**)ac.put()))) {
                            WAVEFORMATEX* mix = nullptr;
                            if (SUCCEEDED(ac->GetMixFormat(&mix)) && mix) {
                                mixChannels = (int)mix->nChannels;
                                CoTaskMemFree(mix);
                            }
                        }
                    }
                    int declared = mixChannels > 0
                                       ? juce::jmin(2, mixChannels) : 0;
                    if (flow == eCapture) d.inputChannels = declared;
                    else d.outputChannels = declared;

                    // W5 probe rate exact float32 đúng mọi số kênh
                    // sẽ mở: capture khai 2 kênh thì probe cả mono
                    // In1 (1 kênh) lẫn stereo In1-In2 (2 kênh) vì
                    // open mono theo config vẫn xảy ra trên thiết bị
                    // stereo; capture khai 1 kênh probe mono; render
                    // luôn mở stereo nên probe 2 kênh. Không probe
                    // In3-In8. DeviceInfo chỉ có một danh sách
                    // sampleRates nên khai giao của các tập đã probe:
                    // rate đã hứa mở được ở mọi số kênh đã khai,
                    // không hứa rate chỉ mở được một phía kênh.
                    d.sampleRates.clear();
                    if (declared > 0
                        && (flow == eCapture || declared >= 2)) {
                        ComPtr<IAudioClient> ac;
                        if (SUCCEEDED(dev->Activate(
                                __uuidof(IAudioClient), CLSCTX_ALL,
                                nullptr, (void**)ac.put()))) {
                            auto probeRates =
                                [&](int probeChannels) {
                                std::vector<int> rates;
                                for (int sr : {44100, 48000, 88200,
                                               96000, 176400,
                                               192000}) {
                                    WAVEFORMATEXTENSIBLE f{};
                                    f.Format.wFormatTag =
                                        WAVE_FORMAT_EXTENSIBLE;
                                    f.Format.nChannels =
                                        (WORD)probeChannels;
                                    f.Format.nSamplesPerSec =
                                        (DWORD)sr;
                                    f.Format.wBitsPerSample = 32;
                                    f.Format.nBlockAlign =
                                        (WORD)(probeChannels * 4);
                                    f.Format.nAvgBytesPerSec =
                                        (DWORD)sr
                                        * f.Format.nBlockAlign;
                                    f.Format.cbSize = 22;
                                    f.Samples.wValidBitsPerSample =
                                        32;
                                    f.dwChannelMask =
                                        probeChannels == 1
                                            ? SPEAKER_FRONT_CENTER
                                            : (SPEAKER_FRONT_LEFT
                                               | SPEAKER_FRONT_RIGHT);
                                    f.SubFormat =
                                        KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
                                    WAVEFORMATEX* closest = nullptr;
                                    HRESULT hr = ac->IsFormatSupported(
                                        exclusive
                                            ? AUDCLNT_SHAREMODE_EXCLUSIVE
                                            : AUDCLNT_SHAREMODE_SHARED,
                                        &f.Format,
                                        exclusive ? nullptr
                                                  : &closest);
                                    if (closest)
                                        CoTaskMemFree(closest);
                                    if (hr == S_OK)
                                        rates.push_back(sr);
                                }
                                return rates;
                            };
                            if (flow == eCapture && declared >= 2) {
                                auto monoRates = probeRates(1);
                                auto stereoRates = probeRates(2);
                                for (int sr : stereoRates)
                                    if (std::find(monoRates.begin(),
                                                  monoRates.end(),
                                                  sr)
                                        != monoRates.end())
                                        d.sampleRates.push_back(sr);
                            } else if (flow == eCapture) {
                                d.sampleRates = probeRates(1);
                            } else {
                                d.sampleRates = probeRates(2);
                            }
                        }
                    }

                    juce::String note =
                        U(exclusive ? "WASAPI Exclusive tự viết"
                                    : "WASAPI Shared tự viết")
                        + U(", chỉ khai In1–In2/Out1–Out2: WASAPI chưa "
                            "chứng minh ánh xạ In3–In8, cần ASIO");
                    if (mixChannels > 2)
                        note += U("; mix báo ")
                              + juce::String(mixChannels)
                              + U(" kênh, không khai phần chưa chứng minh");
                    if (flow == eCapture && declared >= 2)
                        note += U("; sample rate đã probe cả mono "
                                  "In1 và stereo In1-In2, chỉ khai "
                                  "rate mở được cả hai");
                    if (declared <= 0)
                        note += U("; không đọc được số kênh thật");
                    if (d.identity.isEmpty())
                        note += U("; không đọc được ContainerId, ghép "
                                  "cặp dựa tên");
                    d.note = note;
                    out.push_back(d);
                }
            }
        } // mọi ComPtr thả trước khi ComInit cân bằng CoUninitialize
        return out;
    }

    juce::Result open(const StreamConfig& cfg,
                      AudioCallback cb) override {
        if (!cb) return juce::Result::fail(U("WASAPI open: chưa có callback"));
        auto bad = validateConfig(cfg);
        if (bad.isNotEmpty()) return juce::Result::fail(bad);
        std::lock_guard<std::mutex> lock(lifecycle);
        return openLocked(cfg, std::move(cb), nullptr);
    }

    juce::Result openMulti(const StreamConfig& cfg,
                           AudioCallbackMulti cb) override {
        if (!cb)
            return juce::Result::fail(
                U("WASAPI openMulti: chưa có callback đa kênh"));
        auto bad = validateConfig(cfg);
        if (bad.isNotEmpty()) return juce::Result::fail(bad);
        std::lock_guard<std::mutex> lock(lifecycle);
        return openLocked(cfg, nullptr, std::move(cb));
    }

    juce::Result start() override {
        std::lock_guard<std::mutex> lock(lifecycle);
        // Start hai lần: trả lỗi ngay, không chạm trạng thái đang chạy.
        if (shared->running.load())
            return juce::Result::fail(U("WASAPI đang chạy"));
        if (!opened.load() || !captureClient || !renderClient
            || !captureService || !renderService)
            return juce::Result::fail(U("WASAPI chưa mở"));
        if (shared->lost.load())
            return juce::Result::fail(
                U("WASAPI đã mất thiết bị/lỗi stream, đóng rồi mở lại"));
        ComInit com;
        if (!com.usable())
            return juce::Result::fail(
                U("WASAPI start: không khởi tạo được COM, HRESULT ")
                + juce::String::toHexString((int)com.hr));
        comChangedMode.store(com.changedMode());
        joinThreadsLocked();
        if (captureThread.joinable() || renderThread.joinable())
            return juce::Result::fail(
                U("WASAPI thread audio cũ chưa dừng, gọi stop từ "
                  "thread ngoài callback rồi thử lại"));
        if (!endpointActive(captureDevice.p)
            || !endpointActive(renderDevice.p)) {
            markLost(shared, true);
            return juce::Result::fail(
                U("WASAPI endpoint không còn ACTIVE, đóng rồi mở lại"));
        }
        // W1: flush dữ liệu cũ của cả hai stream trước restart.
        // Reset chỉ hợp lệ khi stream đã Stop (stopLocked đã Stop,
        // streamStarted=false ở đây); lỗi Reset thì không start để
        // đuôi mẫu cũ không phát trước mẫu mới, buộc đóng/mở lại.
        // Chỉ Reset khi stream từng chạy/prefill (needsReset): lần
        // start đầu sau Initialize buffer vốn trống, không gọi
        // Reset lên client chưa từng Start.
        if (needsReset) {
            HRESULT resetHr = resetClientsLocked();
            if (FAILED(resetHr)) {
                markLost(shared, true);
                return juce::Result::fail(
                    U("WASAPI Reset trước Start lỗi HRESULT ")
                    + juce::String::toHexString((int)resetHr)
                    + U(", đóng rồi mở lại để buffer sạch"));
            }
            needsReset = false;
        }
        queue.reset();
        processedFrames = 0;
        shared->gapPending.store(false);
        primed.store(false);

        // Prefill silence vào render buffer trước Start để không
        // underrun ngay đầu. Chỉ silence, backend không sinh mẫu.
        auto prefill = prefillSilenceLocked();
        if (prefill.failed()) return prefill;
        needsReset = true; // buffer đã có silence, lượt sau phải Reset
        if (shared->captureEvent) ResetEvent(shared->captureEvent);
        if (shared->renderEvent) ResetEvent(shared->renderEvent);

        HRESULT hr = captureClient->Start();
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI capture Start lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        hr = renderClient->Start();
        if (FAILED(hr)) {
            captureClient->Stop();
            return juce::Result::fail(
                U("WASAPI render Start lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        }
        streamStarted.store(true);
        shared->xruns.store(0);
        droppedFrames.store(0);
        underrunFrames.store(0);
        underrunEstimatedFrames.store(0);
        shared->running.store(true);
        try {
            captureThread = std::thread([this] { captureLoop(); });
            renderThread = std::thread([this] { renderLoop(); });
        } catch (const std::exception&) {
            shared->running.store(false);
            shared->wakeBoth();
            joinThreadsLocked();
            captureClient->Stop();
            renderClient->Stop();
            streamStarted.store(false);
            return juce::Result::fail(U("WASAPI không tạo được thread audio"));
        }
        if (shared->lost.load()) {
            // Rút thiết bị đúng lúc khởi động: dọn sạch, báo lỗi thật.
            stopLocked();
            return juce::Result::fail(
                U("WASAPI mất thiết bị khi khởi động, đóng rồi mở lại"));
        }
        return juce::Result::ok();
    }

    void stop() override {
        std::lock_guard<std::mutex> lock(lifecycle);
        ComInit com; // client Stop cần COM trên thread gọi
        stopLocked();
    }

    void close() override {
        std::lock_guard<std::mutex> lock(lifecycle);
        ComInit com; // unregister + Release cần COM trên thread gọi
        closeLocked();
    }

    juce::String status() const override {
        juce::String text = backendName(kind());
        if (shared->lost.load())
            text += U(" mất thiết bị/lỗi stream, đóng rồi mở lại");
        else if (!opened.load())
            text += U(" chưa mở");
        else if (shared->running.load())
            text += U(" đang chạy");
        else
            text += U(" đã mở, chưa chạy");
        if (opened.load()) {
            text += " | " + juce::String(sampleRateAtomic.load())
                  + U(" Hz | buffer yêu cầu ")
                  + juce::String(requestedBuffer.load())
                  + U(" frame, capture thật ")
                  + juce::String((int)captureFramesAtomic.load())
                  + U(", render thật ")
                  + juce::String((int)renderFramesAtomic.load())
                  + U(", latency ước tính ")
                  + juce::String(latencyFrames())
                  + U(" frame (capture+render+queue ")
                  + juce::String((int)queue.occupancy()) + ")";
        }
        uint64_t x = shared->xruns.load();
        if (x > 0)
            text += " | xrun " + juce::String((int64_t)x);
        uint64_t dropped = droppedFrames.load();
        if (dropped > 0)
            text += U(" | bỏ mẫu ra do queue đầy ")
                  + juce::String((int64_t)dropped) + " frame";
        uint64_t under = underrunFrames.load();
        if (under > 0)
            text += U(" | chèn silence do render đói ")
                  + juce::String((int64_t)under) + " frame";
        uint64_t underEst = underrunEstimatedFrames.load();
        if (underEst > 0)
            text += U(" | silence ước tính do render đói shared ~")
                  + juce::String((int64_t)underEst)
                  + U(" frame (ước tính theo thời gian đói)");
        if (comChangedMode.load())
            text += U(" | COM thread ở apartment khác "
                      "(RPC_E_CHANGED_MODE), không CoUninitialize");
        return text;
    }

    // Ước tính frame: buffer capture thật + buffer render thật + frame
    // đang chờ trong queue ra. Không phải đo round-trip phần cứng.
    int latencyFrames() const override {
        if (!opened.load()) return 0;
        return (int)captureFramesAtomic.load()
             + (int)renderFramesAtomic.load()
             + (int)queue.occupancy();
    }
    uint64_t xruns() const override { return shared->xruns.load(); }
    bool deviceLost() const override { return shared->lost.load(); }

private:
    juce::String validateConfig(const StreamConfig& cfg) const {
        if (cfg.inputChannelCount > 2)
            return U("WASAPI chưa chứng minh ánh xạ In3-In8, cần ASIO"
                     " (yêu cầu In1..In")
                 + juce::String(cfg.inputChannelCount) + ")";
        if (cfg.inputChannelCount < 1)
            return U("WASAPI số kênh vào không hợp lệ: ")
                 + juce::String(cfg.inputChannelCount);
        if (cfg.pairStart != 0)
            return U("WASAPI chỉ mở In1/In2, pairStart phải bằng 0");
        if (cfg.bufferFrames < 64 || cfg.bufferFrames > 8192
            || (cfg.bufferFrames & (cfg.bufferFrames - 1)) != 0)
            return U("WASAPI bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
                 + juce::String(cfg.bufferFrames);
        if (cfg.sampleRate <= 0)
            return U("WASAPI tốc độ lấy mẫu không hợp lệ: ")
                 + juce::String(cfg.sampleRate);
        if (!cfg.input.id.startsWith("wasapi-in:")
            || cfg.input.id.fromFirstOccurrenceOf(":", false, false)
                   .isEmpty())
            return U("WASAPI id thiết bị thu không hợp lệ: ")
                 + cfg.input.id;
        if (!cfg.output.id.startsWith("wasapi-out:")
            || cfg.output.id.fromFirstOccurrenceOf(":", false, false)
                   .isEmpty())
            return U("WASAPI id thiết bị phát không hợp lệ: ")
                 + cfg.output.id;
        return {};
    }

    static bool endpointActive(IMMDevice* dev) {
        if (dev == nullptr) return false;
        DWORD state = 0;
        return SUCCEEDED(dev->GetState(&state))
            && state == DEVICE_STATE_ACTIVE;
    }

    juce::Result openLocked(const StreamConfig& cfg, AudioCallback cb,
                            AudioCallbackMulti cbMulti) {
        ComInit com;
        if (!com.usable())
            return juce::Result::fail(
                U("WASAPI open: không khởi tạo được COM, HRESULT ")
                + juce::String::toHexString((int)com.hr));
        comChangedMode.store(com.changedMode());
        closeLocked();
        config = cfg;
        callback = std::move(cb);
        callbackMulti = std::move(cbMulti);
        requestedBuffer.store(cfg.bufferFrames);
        sampleRateAtomic.store(cfg.sampleRate);
        shared->lost.store(false);
        shared->xruns.store(0);
        droppedFrames.store(0);
        underrunFrames.store(0);
        underrunEstimatedFrames.store(0);
        shared->gapPending.store(false);
        primed.store(false);
        needsReset = false;

        if (!ensureEvents()) {
            closeLocked();
            return juce::Result::fail(U("WASAPI không tạo được event"));
        }
        auto result = initEndpointLocked(cfg.input.id, true);
        if (result.failed()) { closeLocked(); return result; }
        result = initEndpointLocked(cfg.output.id, false);
        if (result.failed()) { closeLocked(); return result; }

        queue.allocate(queueCapacityFor(
            cfg.bufferFrames, captureFramesAtomic.load(),
            renderFramesAtomic.load()));

        result = registerNotificationLocked();
        if (result.failed()) { closeLocked(); return result; }
        if (!endpointActive(captureDevice.p)
            || !endpointActive(renderDevice.p)) {
            markLost(shared, true);
            closeLocked();
            return juce::Result::fail(
                U("WASAPI endpoint không còn ACTIVE khi mở"));
        }
        opened.store(true);
        return juce::Result::ok();
    }

    bool ensureEvents() {
        if (!shared->captureEvent)
            shared->captureEvent =
                CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!shared->renderEvent)
            shared->renderEvent =
                CreateEventW(nullptr, FALSE, FALSE, nullptr);
        return shared->captureEvent != nullptr
            && shared->renderEvent != nullptr;
    }

    juce::Result initEndpointLocked(const juce::String& fullId,
                                    bool capture) {
        // COM do openLocked giữ (ComInit), không init lại ở đây.
        juce::String id =
            fullId.fromFirstOccurrenceOf(":", false, false);
        ComPtr<IMMDeviceEnumerator> en;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),
                                    nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(en.put()))))
            return juce::Result::fail(
                U("Không tạo được WASAPI enumerator"));
        auto& device = capture ? captureDevice : renderDevice;
        if (FAILED(en->GetDevice(id.toWideCharPointer(), device.put())))
            return juce::Result::fail(
                U("Không thấy endpoint WASAPI (đã rút?): ") + id);
        (capture ? captureEndpointId : renderEndpointId) = id;
        auto& client = capture ? captureClient : renderClient;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL,
                                    nullptr, (void**)client.put())))
            return juce::Result::fail(
                U("Không kích hoạt được WASAPI client"));

        int channels = capture ? config.inputChannelCount : 2;
        WAVEFORMATEXTENSIBLE fmt{};
        fmt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        fmt.Format.nChannels = (WORD)channels;
        fmt.Format.nSamplesPerSec = (DWORD)config.sampleRate;
        fmt.Format.wBitsPerSample = 32;
        fmt.Format.nBlockAlign = (WORD)(channels * 4);
        fmt.Format.nAvgBytesPerSec =
            fmt.Format.nSamplesPerSec * fmt.Format.nBlockAlign;
        fmt.Format.cbSize = 22;
        fmt.Samples.wValidBitsPerSample = 32;
        fmt.dwChannelMask = channels == 1
                                ? SPEAKER_FRONT_CENTER
                                : (SPEAKER_FRONT_LEFT
                                   | SPEAKER_FRONT_RIGHT);
        fmt.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;

        WAVEFORMATEX* closest = nullptr;
        HRESULT hr = client->IsFormatSupported(
            exclusive ? AUDCLNT_SHAREMODE_EXCLUSIVE
                      : AUDCLNT_SHAREMODE_SHARED,
            &fmt.Format, exclusive ? nullptr : &closest);
        if (closest) CoTaskMemFree(closest);
        if (hr != S_OK)
            return juce::Result::fail(
                U("WASAPI không hỗ trợ float32 ")
                + juce::String(channels) + U(" kênh ")
                + juce::String(config.sampleRate)
                + U(" Hz ở chế độ ")
                + U(exclusive ? "Exclusive" : "Shared"));

        // bufferFrames thật -> REFERENCE_TIME (đơn vị 100 ns).
        // Shared: periodicity 0, engine có thể cấp buffer lớn hơn,
        // số thật đọc lại bằng GetBufferSize và báo ở status.
        // Exclusive: duration = periodicity, giữ aligned-retry.
        REFERENCE_TIME duration = (REFERENCE_TIME)std::llround(
            10000000.0 * (double)config.bufferFrames
            / (double)config.sampleRate);
        hr = client->Initialize(
            exclusive ? AUDCLNT_SHAREMODE_EXCLUSIVE
                      : AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration,
            exclusive ? duration : 0, &fmt.Format, nullptr);
        if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED && exclusive) {
            UINT32 aligned = 0;
            if (SUCCEEDED(client->GetBufferSize(&aligned))
                && aligned > 0) {
                duration = (REFERENCE_TIME)std::llround(
                    10000000.0 * (double)aligned
                    / (double)config.sampleRate);
                client.reset();
                if (FAILED(device->Activate(
                        __uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                        (void**)client.put())))
                    return juce::Result::fail(
                        U("WASAPI kích hoạt lại sau aligned lỗi"));
                hr = client->Initialize(
                    AUDCLNT_SHAREMODE_EXCLUSIVE,
                    AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration,
                    duration, &fmt.Format, nullptr);
            }
        }
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI Initialize lỗi HRESULT ")
                + juce::String::toHexString((int)hr)
                + U(", buffer yêu cầu ")
                + juce::String(config.bufferFrames) + U(" frame ")
                + U(capture ? "(thu)" : "(phát)"));

        HANDLE event = capture ? shared->captureEvent
                               : shared->renderEvent;
        if (FAILED(client->SetEventHandle(event)))
            return juce::Result::fail(U("WASAPI SetEventHandle lỗi"));
        UINT32 frames = 0;
        if (FAILED(client->GetBufferSize(&frames)) || frames == 0)
            return juce::Result::fail(U("WASAPI GetBufferSize lỗi"));
        (capture ? captureFramesAtomic : renderFramesAtomic)
            .store(frames);
        if (capture) {
            if (FAILED(client->GetService(
                    IID_PPV_ARGS(captureService.put()))))
                return juce::Result::fail(
                    U("WASAPI capture service lỗi"));
        } else {
            if (FAILED(client->GetService(
                    IID_PPV_ARGS(renderService.put()))))
                return juce::Result::fail(
                    U("WASAPI render service lỗi"));
        }
        return juce::Result::ok();
    }

    juce::Result registerNotificationLocked() {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),
                                    nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(notifyEnumerator.put()))))
            return juce::Result::fail(
                U("WASAPI không tạo được enumerator cho notification"));
        auto* client = new DeviceNotificationClient(
            shared, captureEndpointId, renderEndpointId,
            currentGeneration(shared));
        HRESULT hr = notifyEnumerator->RegisterEndpointNotificationCallback(
            client);
        if (FAILED(hr)) {
            client->Release();
            notifyEnumerator.reset();
            return juce::Result::fail(
                U("WASAPI đăng ký IMMNotificationClient lỗi HRESULT ")
                + juce::String::toHexString((int)hr)
                + U(", không mở khi chưa theo dõi được rút thiết bị"));
        }
        notifyClient = client; // giữ ref tạo ban đầu tới close
        return juce::Result::ok();
    }

    void unregisterNotificationLocked() {
        if (notifyClient != nullptr) {
            notifyClient->deactivate();
            if (notifyEnumerator)
                notifyEnumerator
                    ->UnregisterEndpointNotificationCallback(notifyClient);
            notifyClient->Release();
            notifyClient = nullptr;
        }
        notifyEnumerator.reset();
    }

    // W1: IAudioClient::Reset flush toàn bộ dữ liệu đang chờ trong
    // buffer và reset vị trí stream; tài liệu Microsoft yêu cầu
    // stream đã Stop trước khi Reset. Gọi cả capture lẫn render kể
    // cả khi một phía lỗi, trả HRESULT lỗi đầu tiên gặp.
    HRESULT resetClientsLocked() {
        HRESULT firstFailure = S_OK;
        if (captureClient) {
            HRESULT hr = captureClient->Reset();
            if (FAILED(hr) && SUCCEEDED(firstFailure))
                firstFailure = hr;
        }
        if (renderClient) {
            HRESULT hr = renderClient->Reset();
            if (FAILED(hr) && SUCCEEDED(firstFailure))
                firstFailure = hr;
        }
        return firstFailure;
    }

    juce::Result prefillSilenceLocked() {
        UINT32 renderFrames = renderFramesAtomic.load();
        UINT32 padding = 0;
        HRESULT hr = renderClient->GetCurrentPadding(&padding);
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI GetCurrentPadding trước Start lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        // W1: start() đã Reset trước prefill nên padding phải bằng
        // 0. Còn padding nghĩa là buffer vẫn giữ dữ liệu không rõ
        // nguồn (mẫu cũ/silence cũ) — từ chối start thay vì để dữ
        // liệu đó phát trước mẫu mới, cả shared lẫn exclusive.
        if (padding > 0)
            return juce::Result::fail(
                U("WASAPI render buffer còn ")
                + juce::String((int)padding)
                + U(" frame sau Reset, đóng rồi mở lại để buffer sạch"));
        UINT32 available = renderFrames;
        BYTE* dst = nullptr;
        hr = renderService->GetBuffer(available, &dst);
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI prefill GetBuffer lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        hr = renderService->ReleaseBuffer(
            available, AUDCLNT_BUFFERFLAGS_SILENT);
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI prefill ReleaseBuffer lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        return juce::Result::ok();
    }

    void joinThreadsLocked() {
        // Không join chính thread đang gọi (stop/close không được gọi
        // từ callback; guard này chỉ tránh deadlock tự join).
        auto self = std::this_thread::get_id();
        if (captureThread.joinable()
            && captureThread.get_id() != self)
            captureThread.join();
        if (renderThread.joinable()
            && renderThread.get_id() != self)
            renderThread.join();
    }

    void stopLocked() {
        shared->running.store(false);
        shared->wakeBoth();
        joinThreadsLocked();
        if (streamStarted.load()) {
            if (captureClient) captureClient->Stop();
            if (renderClient) renderClient->Stop();
            streamStarted.store(false);
            // W1: flush buffer ngay sau Stop. stop() không trả lỗi
            // được nên nếu Reset ở đây lỗi thì giữ needsReset để
            // start() Reset lại và kiểm HRESULT thật trước khi
            // phát mẫu mới.
            needsReset = FAILED(resetClientsLocked());
        }
        if (shared->captureEvent) ResetEvent(shared->captureEvent);
        if (shared->renderEvent) ResetEvent(shared->renderEvent);
    }

    void closeLocked() {
        stopLocked();
        // W2: bump trước unregister/deactivate. Callback cũ đến sau
        // điểm này (kể cả sau khi open lại cùng endpoint) mang
        // generation cũ và bị markLostIfGeneration từ chối.
        bumpGeneration(shared);
        unregisterNotificationLocked();
        captureService.reset();
        renderService.reset();
        captureClient.reset();
        renderClient.reset();
        captureDevice.reset();
        renderDevice.reset();
        captureEndpointId = {};
        renderEndpointId = {};
        callback = nullptr;
        callbackMulti = nullptr;
        opened.store(false);
        captureFramesAtomic.store(0);
        renderFramesAtomic.store(0);
        queue.reset();
        // Event không đóng ở đây: shared state giữ tới khi backend và
        // mọi callback notification đến muộn cùng thả shared_ptr.
    }

    void captureLoop() {
        ComInit com;
        if (!com.usable()) { markLost(shared, true); return; }
        DWORD taskIndex = 0;
        HANDLE task =
            AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        std::vector<float> outL(8192), outR(8192), zeroR(8192, 0.0f);
        std::vector<float> insBuf[2];
        for (auto& b : insBuf) b.assign(8192, 0.0f);
        const int nCh = config.inputChannelCount; // 1..2, đã chặn ở open

        while (shared->running.load() && !shared->lost.load()) {
            bool didWork = false;
            while (shared->running.load() && !shared->lost.load()) {
                UINT32 packet = 0;
                HRESULT hr = captureService->GetNextPacketSize(&packet);
                if (FAILED(hr)) { markLost(shared, true); break; }
                if (packet == 0) break;
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                UINT64 pos = 0;
                hr = captureService->GetBuffer(&data, &frames, &flags,
                                               &pos, nullptr);
                if (FAILED(hr)) { markLost(shared, true); break; }
                didWork = true;
                bool silent =
                    (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                bool discontinuity =
                    (flags & (AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY
                              | AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR))
                    != 0;
                const float* src = (const float*)data;
                // Packet lớn chia chunk <=8192, không bỏ cả packet.
                for (UINT32 offset = 0;
                     offset < frames && shared->running.load();
                     offset += 8192) {
                    UINT32 chunk =
                        (std::min)<UINT32>(8192, frames - offset);
                    for (int c = 0; c < nCh; ++c)
                        std::fill(insBuf[c].begin(),
                                  insBuf[c].begin() + chunk, 0.0f);
                    std::fill(outL.begin(), outL.begin() + chunk, 0.0f);
                    std::fill(outR.begin(), outR.begin() + chunk, 0.0f);
                    if (!silent && src != nullptr) {
                        for (UINT32 i = 0; i < chunk; ++i)
                            for (int c = 0; c < nCh; ++c)
                                insBuf[c][i] =
                                    src[(offset + i) * (UINT32)nCh
                                        + (UINT32)c];
                    }
                    bool gap = discontinuity
                        || shared->gapPending.exchange(false);
                    discontinuity = false; // chỉ chunk đầu của packet
                    double ts = config.sampleRate > 0
                        ? (double)processedFrames
                              / (double)config.sampleRate
                        : 0.0;
                    if (callbackMulti) {
                        const float* ptrs[2] = {insBuf[0].data(),
                                                insBuf[1].data()};
                        callbackMulti(ptrs, nCh, outL.data(),
                                      outR.data(), (int)chunk, ts, gap);
                    } else if (callback) {
                        callback(insBuf[0].data(),
                                 nCh > 1 ? insBuf[1].data()
                                         : zeroR.data(),
                                 outL.data(), outR.data(), (int)chunk,
                                 ts, nCh, gap);
                    }
                    processedFrames += chunk;
                    uint32_t dropped =
                        queue.push(outL.data(), outR.data(), chunk);
                    primed.store(true);
                    if (dropped > 0) {
                        // Queue đầy: phần đuôi block bị bỏ nhưng đếm
                        // rõ + gap cho block kế, không im lặng.
                        droppedFrames.fetch_add(dropped);
                        shared->xruns.fetch_add(1);
                        shared->gapPending.store(true);
                    }
                }
                hr = captureService->ReleaseBuffer(frames);
                if (FAILED(hr)) {
                    shared->xruns.fetch_add(1);
                    shared->gapPending.store(true);
                }
            }
            if (!didWork && shared->running.load()
                && shared->captureEvent)
                WaitForSingleObject(shared->captureEvent, 100);
        }
        if (task) AvRevertMmThreadCharacteristics(task);
    }

    // Ghi một block render từ queue; phần thiếu đệm silence và đếm
    // underrun/gap nếu stream đã primed (silence khởi động không đếm).
    bool writeRenderBlock(uint32_t want, uint32_t& copiedOut) {
        BYTE* dstBytes = nullptr;
        HRESULT hr = renderService->GetBuffer(want, &dstBytes);
        if (FAILED(hr)) { markLost(shared, true); return false; }
        auto* dst = (float*)dstBytes;
        uint32_t copied = queue.popInterleaved(dst, want);
        if (copied < want) {
            std::fill(dst + (size_t)copied * 2,
                      dst + (size_t)want * 2, 0.0f);
            if (primed.load()) {
                underrunFrames.fetch_add(want - copied);
                shared->xruns.fetch_add(1);
                shared->gapPending.store(true);
            }
        }
        hr = renderService->ReleaseBuffer(
            want, copied == 0 ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
        if (FAILED(hr)) { markLost(shared, true); return false; }
        copiedOut = copied;
        return true;
    }

    void renderLoop() {
        ComInit com;
        if (!com.usable()) { markLost(shared, true); return; }
        DWORD taskIndex = 0;
        HANDLE task =
            AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        const UINT32 renderFrames = renderFramesAtomic.load();
        bool underrunEpisode = false;
        // W4: mốc bắt đầu đợt đói shared để ước tính frame silence
        // engine tự đệm (thời gian đói x sampleRate). Chỉ render
        // thread chạm hai biến này.
        std::chrono::steady_clock::time_point underrunStart{};
        auto finishUnderrunEpisode = [&] {
            if (!underrunEpisode) return;
            underrunEpisode = false;
            if (config.sampleRate <= 0) return;
            double seconds =
                std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - underrunStart)
                    .count();
            if (seconds <= 0.0) return;
            uint64_t estimated = (uint64_t)std::llround(
                seconds * (double)config.sampleRate);
            if (estimated > 0)
                underrunEstimatedFrames.fetch_add(estimated);
        };

        while (shared->running.load() && !shared->lost.load()) {
            if (exclusive) {
                // Exclusive event-driven: chờ renderEvent báo buffer
                // sẵn sàng, rồi ghi trọn buffer. Queue rỗng vẫn phải
                // ghi (silence có đếm underrun nếu đã primed), nếu
                // không stream exclusive sẽ không báo event tiếp.
                DWORD wait =
                    WaitForSingleObject(shared->renderEvent, 100);
                if (!shared->running.load() || shared->lost.load())
                    break;
                if (wait != WAIT_OBJECT_0) continue;
                UINT32 padding = 0;
                HRESULT hr =
                    renderClient->GetCurrentPadding(&padding);
                if (FAILED(hr)) { markLost(shared, true); break; }
                if (padding > 0) continue; // event sớm, chờ buffer trống
                for (int i = 0; i < 3 && shared->running.load()
                                && queue.occupancy() < renderFrames;
                     ++i)
                    Sleep(1); // chờ ngắn capture bồi đủ trọn buffer
                uint32_t copied = 0;
                if (!writeRenderBlock(renderFrames, copied)) break;
                continue;
            }

            // Shared: ghi phần trống hiện có, chờ renderEvent khi
            // buffer đầy hoặc queue trống, không phụ thuộc packet
            // capture.
            UINT32 padding = 0;
            HRESULT hr = renderClient->GetCurrentPadding(&padding);
            if (FAILED(hr)) { markLost(shared, true); break; }
            UINT32 available =
                padding < renderFrames ? renderFrames - padding : 0;
            if (available == 0) {
                WaitForSingleObject(shared->renderEvent, 100);
                continue;
            }
            uint32_t queued = queue.occupancy();
            if (queued == 0) {
                if (primed.load() && padding == 0
                    && !underrunEpisode) {
                    // Buffer phát đã cạn mà queue trống: underrun
                    // thật, đếm xrun + gap và ghi mốc bắt đầu đói.
                    // Không tự chèn silence vào dòng mẫu ở shared
                    // (engine tự đệm khi cạn); frame silence ước
                    // tính cộng khi đợt đói kết thúc (W4).
                    shared->xruns.fetch_add(1);
                    shared->gapPending.store(true);
                    underrunEpisode = true;
                    underrunStart =
                        std::chrono::steady_clock::now();
                }
                WaitForSingleObject(shared->renderEvent, 2);
                continue;
            }
            // Queue có mẫu trở lại: đợt đói kết thúc tại đây, cộng
            // frame silence ước tính trước khi ghi block mới.
            finishUnderrunEpisode();
            uint32_t want =
                (std::min)<uint32_t>(available, queued);
            uint32_t copied = 0;
            if (!writeRenderBlock(want, copied)) break;
        }
        // Stop/lost giữa đợt đói: vẫn cộng phần ước tính đã trôi qua
        // để status sau stop không báo 0 frame cho đợt đói dài.
        finishUnderrunEpisode();
        if (task) AvRevertMmThreadCharacteristics(task);
    }

    bool exclusive;
    std::shared_ptr<WasapiShared> shared;
    std::mutex lifecycle;
    StreamConfig config;
    AudioCallback callback;
    AudioCallbackMulti callbackMulti;
    std::thread captureThread, renderThread;
    StereoSpscQueue queue;
    std::atomic<bool> opened{false};
    std::atomic<bool> streamStarted{false};
    std::atomic<bool> primed{false};
    std::atomic<bool> comChangedMode{false};
    std::atomic<uint32_t> captureFramesAtomic{0};
    std::atomic<uint32_t> renderFramesAtomic{0};
    std::atomic<int> requestedBuffer{0};
    std::atomic<int> sampleRateAtomic{0};
    std::atomic<uint64_t> droppedFrames{0};
    std::atomic<uint64_t> underrunFrames{0}; // exclusive: frame đã chèn
    // W4 shared: frame silence engine tự đệm, ước tính theo thời
    // gian đói x sampleRate, tách riêng khỏi số đếm đúng ở trên.
    std::atomic<uint64_t> underrunEstimatedFrames{0};
    uint64_t processedFrames = 0; // chỉ capture thread ghi, reset ở start
    bool needsReset = false; // W1: chỉ lifecycle thread chạm
    juce::String captureEndpointId, renderEndpointId;
    ComPtr<IMMDevice> captureDevice, renderDevice;
    ComPtr<IAudioClient> captureClient, renderClient;
    ComPtr<IAudioCaptureClient> captureService;
    ComPtr<IAudioRenderClient> renderService;
    ComPtr<IMMDeviceEnumerator> notifyEnumerator;
    DeviceNotificationClient* notifyClient = nullptr;
};

std::unique_ptr<IAudioBackend> makeWasapiBackend(bool ex) {
    return std::make_unique<WasapiBackend>(ex);
}
} // namespace mn
#else
namespace mn {
std::unique_ptr<IAudioBackend> makeWasapiBackend(bool) {
    return nullptr;
}
} // namespace mn
#endif
