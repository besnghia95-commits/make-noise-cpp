// WasapiBackend.cpp — successor vòng F (Make Noise C++).
// Nền: ci-vong-e-wasapi/WasapiBackend.cpp 08c680b8
// (1653 dòng / 78031 byte, successor vòng E).
// Hợp đồng: Backends.h 08626520 vòng E (makeWasapiBackend(bool),
// status/latency/xrun/deviceLost chỉ thiết bị hiện tại),
// AudioTypes.h 51096f83 vòng E (IAudioBackend open/openMulti/start/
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
// Sửa vòng E (status/latency/xrun/deviceLost/openMulti/identity):
//  - validateConfig đủ hợp đồng AudioTypes mới: kind thu/phát phải
//    đúng kind() (Unknown/backend khác không map), rate chỉ
//    44,1/48/96 kHz, kênh yêu cầu <= kênh thật đã khai (mono không
//    mở stereo giả), phát phải stereo, id thu/phát khác nhau và
//    samePhysicalDevice; openMulti ghi đè không còn bypass validate.
//  - In1 trên endpoint stereo mở format stereo rồi chỉ lấy kênh 1
//    theo stride thật, không mở format mono (shared engine có thể
//    downmix L+R thành In1 giả). Mix capture >2 kênh bị chặn rõ
//    (stereo conversion có thể trộn In3-In8 vào In1/In2, cần ASIO);
//    listDevices không hứa rate cho endpoint đó. Rate list chỉ
//    44,1/48/96 và probe đúng format sẽ mở.
//  - Identity chuẩn hóa chữ thường; tên fallback "WASAPI" được gắn
//    đuôi endpoint id để hai endpoint không tên không ghép cặp nhầm.
//    open đối chiếu identity/tên/mix thật của endpoint với cfg và
//    identity thu/phát thật với nhau, lệch thì chặn trước Initialize.
//  - markLost ghi lý do + HRESULT (notification removed/state,
//    endpoint inactive, COM, capture/render lỗi); status hiện lý
//    do, identity đã xác lập hay chưa, capture stall >1 s. Sau
//    close, xruns/deviceLost/counter của thiết bị cũ được xóa
//    (chỉ còn "lỗi gần nhất" trong status), latency=0.
//  - Counter xrun reset TRƯỚC client Start (notification/xrun đúng
//    lúc khởi động không bị xóa), stop xóa queue/primed nên
//    latency/status không giữ frame cũ, latency kẹp int.
//  - Mẫu vào sanitize NaN/inf, mẫu ra limit +/-0.99 trước queue;
//    data/dst null và capture stall đều đếm xrun+gap, không im lặng.
//
// Sửa vòng F (float32 exact/int conversion/GetStreamLatency):
//  - Không còn chỉ float32 exact: thử exact (IsFormatSupported trả
//    đúng S_OK, không nhận closest/S_FALSE) theo thứ tự float32,
//    int32, int24-trong-32 (valid 24, căn trái), int24 đóng gói
//    3 byte, int16 — dạng WAVE_FORMAT_EXTENSIBLE trước, PCM/IEEE
//    thường sau cho driver exclusive không nhận extensible.
//    Conversion decode/encode nằm trong backend, làm tròn tới mẫu
//    nguyên gần nhất, không dither (dither đổi sàn nhiễu đo).
//    Không dùng AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM: engine tự đổi
//    rate/kênh có thể trộn kênh, phá In1 tuyệt đối/Ref thật; format
//    không exact thì báo lỗi rõ thay vì mở gần đúng. listDevices
//    probe cùng danh sách candidate nên rate đã hứa mở được bằng
//    một format exact thật. Status hiện format thu/phát đã mở.
//  - GetStreamLatency sau Initialize cho cả capture/render, đổi
//    REFERENCE_TIME (100 ns) sang frame theo sampleRate, kiểm miền
//    (<=0 hoặc >10 s coi chưa xác lập, không làm open fail vì một
//    số driver không báo). latencyFrames() mỗi phía lấy
//    max(buffer thật, stream latency) rồi cộng queue: stream
//    latency thường đã nằm trong buffer engine cấp nên cộng thẳng
//    cả hai là đếm trùng; phía driver báo latency lớn hơn buffer
//    thì số lớn hơn thắng. Vẫn là ước tính, không phải round-trip
//    phần cứng đo được.
//
// CHƯA biên dịch trên Windows, CHƯA test soundcard/loa thật. Chỉ dùng
// API WASAPI/COM chuẩn: IMMNotificationClient,
// PKEY_Device_ContainerId, IMMDevice::GetState, StringFromGUID2,
// IAudioClient::Reset (flush buffer + reset vị trí stream, chỉ gọi
// khi stream đã Stop theo tài liệu Microsoft).
#include "Backends.h"
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX // chan macro min/max cua windows.h pha std::max
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>
#ifndef WAVE_FORMAT_PCM
#define WAVE_FORMAT_PCM 1
#endif
#ifndef WAVE_FORMAT_IEEE_FLOAT
#define WAVE_FORMAT_IEEE_FLOAT 3
#endif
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
            identity = ("wasapi:" + juce::String(buf)).toLowerCase();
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
    // Lý do mất thiết bị gần nhất cho status(): mã LostReason ở dưới
    // + HRESULT đi kèm (0 nếu không có). Giữ qua close để status
    // hiện "lỗi gần nhất" trong khi deviceLost()/xruns() của thiết
    // bị đã đóng trả false/0 đúng hợp đồng Backends vòng E.
    std::atomic<int> lastLostReason{0};
    std::atomic<int> lastLostHr{0};
    std::atomic<bool> captureStalled{false};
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
enum LostReason {
    LostNone = 0, LostDeviceRemoved, LostDeviceState, LostInactive,
    LostCom, LostCapture, LostRender, LostReset, LostThread
};

void markLostLocked(const std::shared_ptr<WasapiShared>& shared,
                    bool countXrun, int reason = LostInactive,
                    HRESULT hr = S_OK) {
    bool wasLost = shared->lost.exchange(true);
    if (!wasLost) {
        shared->lastLostReason.store(reason);
        shared->lastLostHr.store((int)hr);
    }
    if (countXrun && !wasLost) shared->xruns.fetch_add(1);
    shared->gapPending.store(true);
    shared->running.store(false);
    shared->wakeBoth();
}

void markLost(const std::shared_ptr<WasapiShared>& shared,
              bool countXrun, int reason = LostInactive,
              HRESULT hr = S_OK) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    markLostLocked(shared, countXrun, reason, hr);
}

juce::String lostReasonText(int reason) {
    switch (reason) {
        case LostDeviceRemoved: return U("endpoint bị gỡ");
        case LostDeviceState: return U("endpoint đổi trạng thái khác ACTIVE");
        case LostInactive: return U("endpoint không còn ACTIVE");
        case LostCom: return U("không khởi tạo được COM trên thread audio");
        case LostCapture: return U("lỗi capture stream");
        case LostRender: return U("lỗi render stream");
        case LostReset: return U("Reset buffer trước Start lỗi");
        case LostThread: return U("không tạo được thread audio");
        default: return U("lỗi stream");
    }
}

// W2: chỉ markLost khi generation của notification client vẫn là
// generation hiện hành. Kiểm tra + markLost nằm trong cùng một lần
// giữ stateMutex với bumpGeneration nên không có cửa sổ race.
bool markLostIfGeneration(const std::shared_ptr<WasapiShared>& shared,
                          uint64_t expectedGeneration,
                          bool countXrun, int reason = LostInactive) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    if (shared->generation != expectedGeneration) return false;
    markLostLocked(shared, countXrun, reason);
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
            markLostIfGeneration(shared, generation, true, LostDeviceState);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(
            LPCWSTR pwstrDeviceId) override {
        if (matches(pwstrDeviceId))
            markLostIfGeneration(shared, generation, true,
                                 LostDeviceRemoved);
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
                    ((uint64_t)captureFrames + (uint64_t)renderFrames) * 2);
    uint32_t cap = 16384;
    while (cap < want && cap < 131072) cap <<= 1;
    return cap;
}

// [sample-format-begin]
// Format mẫu exact backend tự conversion. containerBits là bề rộng
// chứa trong buffer WASAPI, validBits là độ phân giải thật: int24
// trong container 32 căn trái (bit hợp lệ ở phía MSB, 8 bit thấp
// bằng 0 theo WAVE_FORMAT_EXTENSIBLE), int24 đóng gói là 3 byte
// little-endian. Chỉ format IsFormatSupported trả đúng S_OK mới
// được mở; closest/S_FALSE là engine sẽ conversion rate/kênh và bị
// từ chối để không trộn In1/In2 hay đổi rate im lặng.
enum class WasapiSampleFormat {
    Unknown = 0, Float32, Int32, Int24In32, Int24Packed, Int16
};
struct SampleFormatSpec {
    WasapiSampleFormat format;
    int containerBits;
    int validBits;
    bool extensible;
};
constexpr SampleFormatSpec kSampleFormatCandidates[] = {
    {WasapiSampleFormat::Float32,     32, 32, true},
    {WasapiSampleFormat::Int32,       32, 32, true},
    {WasapiSampleFormat::Int24In32,   32, 24, true},
    {WasapiSampleFormat::Int24Packed, 24, 24, true},
    {WasapiSampleFormat::Int16,       16, 16, true},
    {WasapiSampleFormat::Int32,       32, 32, false},
    {WasapiSampleFormat::Int24Packed, 24, 24, false},
    {WasapiSampleFormat::Int16,       16, 16, false},
};
int sampleBytes(const SampleFormatSpec& spec) {
    return spec.containerBits / 8;
}
const char* sampleFormatName(WasapiSampleFormat format) {
    switch (format) {
        case WasapiSampleFormat::Float32: return "float32";
        case WasapiSampleFormat::Int32: return "int32";
        case WasapiSampleFormat::Int24In32: return "int24-trong-32";
        case WasapiSampleFormat::Int24Packed: return "int24-dong-goi";
        case WasapiSampleFormat::Int16: return "int16";
        default: return "chưa xác lập";
    }
}
WAVEFORMATEXTENSIBLE makeWaveFormat(const SampleFormatSpec& spec,
                                    int channels, int sampleRate) {
    WAVEFORMATEXTENSIBLE f{};
    const bool isFloat = spec.format == WasapiSampleFormat::Float32;
    f.Format.wFormatTag = spec.extensible
        ? (WORD)WAVE_FORMAT_EXTENSIBLE
        : (WORD)(isFloat ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM);
    f.Format.nChannels = (WORD)channels;
    f.Format.nSamplesPerSec = (DWORD)sampleRate;
    f.Format.wBitsPerSample = (WORD)spec.containerBits;
    f.Format.nBlockAlign = (WORD)(channels * sampleBytes(spec));
    f.Format.nAvgBytesPerSec =
        f.Format.nSamplesPerSec * f.Format.nBlockAlign;
    f.Format.cbSize = spec.extensible ? 22 : 0;
    f.Samples.wValidBitsPerSample = (WORD)spec.validBits;
    f.dwChannelMask = channels == 1
        ? SPEAKER_FRONT_CENTER
        : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    f.SubFormat = isFloat ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT
                          : KSDATAFORMAT_SUBTYPE_PCM;
    return f;
}
// Decode một mẫu little-endian (WASAPI trên Windows x64) sang float
// chuẩn hóa [-1, 1). Đọc từng byte/memcpy, không cast con trỏ chưa
// căn chỉnh (int24 đóng gói lệch 3 byte). Mẫu float NaN/inf giữ
// nguyên ở đây, caller sanitize như trước.
float decodeSample(const BYTE* src, const SampleFormatSpec& spec) {
    switch (spec.format) {
        case WasapiSampleFormat::Float32: {
            float v = 0.0f;
            std::memcpy(&v, src, sizeof(v));
            return v;
        }
        case WasapiSampleFormat::Int32: {
            int32_t v = 0;
            std::memcpy(&v, src, sizeof(v));
            return (float)((double)v / 2147483648.0);
        }
        case WasapiSampleFormat::Int24In32: {
            int32_t raw = 0;
            std::memcpy(&raw, src, sizeof(raw));
            return (float)((double)(raw >> 8) / 8388608.0);
        }
        case WasapiSampleFormat::Int24Packed: {
            int32_t v = (int32_t)src[0] | ((int32_t)src[1] << 8)
                      | ((int32_t)src[2] << 16);
            if (v & 0x800000) v -= 0x1000000;
            return (float)((double)v / 8388608.0);
        }
        case WasapiSampleFormat::Int16: {
            int16_t v = 0;
            std::memcpy(&v, src, sizeof(v));
            return (float)((double)v / 32768.0);
        }
        default:
            return 0.0f;
    }
}
int64_t quantizeSample(float value, double scale,
                       int64_t lo, int64_t hi) {
    if (!std::isfinite(value)) return 0;
    double clamped = (std::max)(-1.0, (std::min)(1.0, (double)value));
    double q = std::llround(clamped * scale);
    if (q < (double)lo) return lo;
    if (q > (double)hi) return hi;
    return (int64_t)q;
}
// Encode một mẫu float (caller đã limit +/-0.99, ở đây vẫn kẹp
// miền nguyên) sang format đích, làm tròn gần nhất, không dither.
void encodeSample(BYTE* dst, float value,
                  const SampleFormatSpec& spec) {
    switch (spec.format) {
        case WasapiSampleFormat::Float32: {
            float v = std::isfinite(value) ? value : 0.0f;
            std::memcpy(dst, &v, sizeof(v));
            break;
        }
        case WasapiSampleFormat::Int32: {
            int32_t v = (int32_t)quantizeSample(
                value, 2147483648.0, -2147483648ll, 2147483647ll);
            std::memcpy(dst, &v, sizeof(v));
            break;
        }
        case WasapiSampleFormat::Int24In32: {
            int32_t v = (int32_t)(quantizeSample(
                value, 8388608.0, -8388608ll, 8388607ll) << 8);
            std::memcpy(dst, &v, sizeof(v));
            break;
        }
        case WasapiSampleFormat::Int24Packed: {
            uint32_t u = (uint32_t)quantizeSample(
                value, 8388608.0, -8388608ll, 8388607ll) & 0xffffffu;
            dst[0] = (BYTE)(u & 0xffu);
            dst[1] = (BYTE)((u >> 8) & 0xffu);
            dst[2] = (BYTE)((u >> 16) & 0xffu);
            break;
        }
        case WasapiSampleFormat::Int16: {
            int16_t v = (int16_t)quantizeSample(
                value, 32768.0, -32768ll, 32767ll);
            std::memcpy(dst, &v, sizeof(v));
            break;
        }
        default:
            std::memset(dst, 0, (size_t)sampleBytes(spec));
            break;
    }
}
// REFERENCE_TIME (đơn vị 100 ns) -> frame. Trả -1 khi chưa xác lập:
// giá trị <=0, sampleRate sai, hoặc >10 giây (driver báo vô lý,
// không đưa vào latency ước tính).
int64_t streamLatencyToFrames(REFERENCE_TIME latency, int sampleRate) {
    if (latency <= 0 || sampleRate <= 0) return -1;
    if (latency > 100000000ll) return -1; // >10 s
    return (int64_t)std::llround(
        (double)latency * (double)sampleRate / 10000000.0);
}
// Latency hiệu dụng một phía: stream latency thường đã nằm trong
// buffer engine cấp, cộng cả hai là đếm trùng; lấy số lớn hơn.
uint64_t effectiveSideLatency(uint32_t bufferFrames,
                              int64_t streamLatencyFrames) {
    uint64_t stream = streamLatencyFrames > 0
        ? (uint64_t)streamLatencyFrames : 0;
    return std::max<uint64_t>((uint64_t)bufferFrames, stream);
}
// [sample-format-end]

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
                    juce::String endpointId(rawId);
                    CoTaskMemFree(rawId);
                    readDeviceProps(dev.p, d.name, d.identity);
                    if (d.name == "WASAPI") {
                        // Không đọc được friendly name: gắn đuôi
                        // endpoint id để hai endpoint cùng fallback
                        // không bị sameDeviceName ghép thành một
                        // soundcard/clock giả.
                        d.name += " [" + endpointId.getLastCharacters(12)
                                + "]";
                    }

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
                    // Capture mix >2: WASAPI không mở được kênh
                    // tuyệt đối (xem note/open), không khai 2 kênh
                    // để cặp mặc định tự chọn endpoint không mở được.
                    if (flow == eCapture && mixChannels > 2)
                        declared = 0;
                    if (flow == eCapture) d.inputChannels = declared;
                    else d.outputChannels = declared;

                    // Probe rate exact đúng format sẽ mở (float32/int32/
                    // int24/int16, backend tự conversion):
                    // capture khai 2 kênh luôn mở format stereo kể
                    // cả khi chỉ yêu cầu In1 (lấy kênh 1 theo
                    // stride, không downmix mono), capture khai 1
                    // kênh mở mono, render mở stereo. Chỉ probe
                    // rate sản phẩm 44,1/48/96 kHz theo AudioTypes
                    // (không hứa 88,2/176,4/192 rồi validate chặn).
                    // Mix capture >2 kênh: không hứa rate, open bị
                    // chặn vì stereo conversion có thể trộn
                    // In3-In8 vào In1/In2 (cần ASIO).
                    d.sampleRates.clear();
                    if (declared > 0
                        && (flow == eRender
                                ? declared >= 2
                                : mixChannels <= 2)) {
                        ComPtr<IAudioClient> ac;
                        if (SUCCEEDED(dev->Activate(
                                __uuidof(IAudioClient), CLSCTX_ALL,
                                nullptr, (void**)ac.put()))) {
                            auto probeRates =
                                [&](int probeChannels) {
                                std::vector<int> rates;
                                for (int sr : {44100, 48000, 96000}) {
                                    // Rate chỉ được hứa khi có ít
                                    // nhất một format exact S_OK
                                    // đúng kênh sẽ mở; closest/
                                    // S_FALSE không tính (engine
                                    // conversion có thể trộn kênh).
                                    for (const auto& spec :
                                             kSampleFormatCandidates) {
                                        auto f = makeWaveFormat(
                                            spec, probeChannels, sr);
                                        WAVEFORMATEX* closest = nullptr;
                                        HRESULT hr =
                                            ac->IsFormatSupported(
                                                exclusive
                                                    ? AUDCLNT_SHAREMODE_EXCLUSIVE
                                                    : AUDCLNT_SHAREMODE_SHARED,
                                                &f.Format,
                                                exclusive ? nullptr
                                                          : &closest);
                                        if (closest)
                                            CoTaskMemFree(closest);
                                        if (hr == S_OK) {
                                            rates.push_back(sr);
                                            break;
                                        }
                                    }
                                }
                                return rates;
                            };
                            d.sampleRates = probeRates(declared);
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
                    if (flow == eCapture && mixChannels > 2)
                        note += U("; WASAPI không mở capture này: "
                                  "format stereo có thể trộn In3-In8 "
                                  "vào In1/In2, cần ASIO cho kênh "
                                  "tuyệt đối");
                    if (flow == eCapture && declared >= 2)
                        note += U("; chỉ yêu cầu In1 vẫn mở format "
                                  "stereo và lấy kênh 1, không downmix");
                    if (flow == eRender && declared == 1)
                        note += U("; phát mono bị chặn, đường phát "
                                  "là stereo Out1/Out2");
                    if (mixChannels <= 0)
                        note += U("; không đọc được số kênh thật");
                    if (d.identity.isEmpty())
                        note += U("; không đọc được ContainerId, ghép "
                                  "cặp dựa tên");
                    note += U("; chỉ mở format exact float32/int32/"
                              "int24/int16, conversion trong backend, "
                              "không engine tự đổi rate/kênh");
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
            markLost(shared, true, LostInactive);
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
                markLost(shared, true, LostReset, resetHr);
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
        shared->captureStalled.store(false);
        primed.store(false);
        // Reset counter TRƯỚC client Start: notification/xrun đúng
        // lúc khởi động phải được đếm, không bị xóa sau Start.
        shared->xruns.store(0);
        droppedFrames.store(0);
        underrunFrames.store(0);
        underrunEstimatedFrames.store(0);

        // Prefill silence vào render buffer trước Start để không
        // underrun ngay đầu. Chỉ silence, backend không sinh mẫu.
        needsReset = true; // prefill dở dang cũng phải Reset lượt sau
        auto prefill = prefillSilenceLocked();
        if (prefill.failed()) return prefill;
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
            markLost(shared, true, LostThread);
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
        if (shared->lost.load()) {
            text += U(" mất thiết bị/lỗi stream (")
                  + lostReasonText(shared->lastLostReason.load());
            int hr = shared->lastLostHr.load();
            if (hr != 0)
                text += ", HRESULT " + juce::String::toHexString(hr);
            text += U("), đóng rồi mở lại");
        } else if (!opened.load()) {
            text += U(" chưa mở");
            int reason = shared->lastLostReason.load();
            if (reason != LostNone) {
                text += U(" | lỗi gần nhất: ")
                      + lostReasonText(reason);
                int hr = shared->lastLostHr.load();
                if (hr != 0)
                    text += ", HRESULT "
                          + juce::String::toHexString(hr);
            }
        } else if (shared->running.load())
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
                  + U(" frame (max(buffer,stream latency) mỗi "
                      "phía + queue ")
                  + juce::String((int)queue.occupancy()) + ")";
            text += U(" | format thu ")
                  + U(sampleFormatName((WasapiSampleFormat)
                        captureFormatAtomic.load()))
                  + U(", phát ")
                  + U(sampleFormatName((WasapiSampleFormat)
                        renderFormatAtomic.load()))
                  + U(" | stream latency thu ")
                  + (captureStreamLatencyKnown.load()
                         ? juce::String((int64_t)
                               captureStreamLatencyFrames.load())
                               + U(" frame")
                         : U("chưa xác lập"))
                  + U(", phát ")
                  + (renderStreamLatencyKnown.load()
                         ? juce::String((int64_t)
                               renderStreamLatencyFrames.load())
                               + U(" frame")
                         : U("chưa xác lập"));
            text += U(" | identity thu ")
                  + U(captureIdentityKnown.load()
                          ? "đã xác lập (ContainerId)"
                          : "chưa xác lập, ghép cặp dựa tên")
                  + U(", phát ")
                  + U(renderIdentityKnown.load()
                          ? "đã xác lập (ContainerId)"
                          : "chưa xác lập, ghép cặp dựa tên");
            if (shared->captureStalled.load())
                text += U(" | capture không có packet >1 s (stall), "
                          "đã đếm xrun+gap");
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

    // Ước tính frame: mỗi phía max(buffer thật, GetStreamLatency)
    // + frame đang chờ trong queue ra. Stream latency thường đã
    // nằm trong buffer engine cấp nên không cộng cả hai (đếm
    // trùng); driver báo lớn hơn buffer thì số lớn hơn thắng.
    // Không phải đo round-trip phần cứng.
    int latencyFrames() const override {
        if (!opened.load()) return 0;
        uint64_t total = effectiveSideLatency(
                             captureFramesAtomic.load(),
                             captureStreamLatencyKnown.load()
                                 ? captureStreamLatencyFrames.load()
                                 : -1)
                       + effectiveSideLatency(
                             renderFramesAtomic.load(),
                             renderStreamLatencyKnown.load()
                                 ? renderStreamLatencyFrames.load()
                                 : -1)
                       + (uint64_t)queue.occupancy();
        return total > 2147483647ull ? 2147483647 : (int)total;
    }
    uint64_t xruns() const override { return shared->xruns.load(); }
    bool deviceLost() const override { return shared->lost.load(); }

private:
    juce::String validateConfig(const StreamConfig& cfg) const {
        // Đủ hợp đồng AudioTypes 51096f83 ngay tại backend: openMulti
        // ghi đè không được bypass validate của đường mặc định.
        if (!isKnownBackend(cfg.input.backend)
            || !isKnownBackend(cfg.output.backend)
            || cfg.input.backend != kind()
            || cfg.output.backend != kind())
            return U("WASAPI backend thu/phát chưa chọn hoặc không khớp ")
                 + backendName(kind())
                 + U(" (thu=") + backendName(cfg.input.backend)
                 + U(", phát=") + backendName(cfg.output.backend)
                 + U(") — chọn lại I-O, không mở thay backend khác");
        if (cfg.inputChannelCount > 2)
            return U("WASAPI chưa chứng minh ánh xạ In3-In8, cần ASIO"
                     " (yêu cầu In1..In")
                 + juce::String(cfg.inputChannelCount) + ")";
        if (cfg.inputChannelCount < 1)
            return U("WASAPI số kênh vào không hợp lệ: ")
                 + juce::String(cfg.inputChannelCount);
        if (cfg.pairStart != 0)
            return U("WASAPI chỉ mở In1/In2, pairStart phải bằng 0");
        if (cfg.input.inputChannels == 0)
            return U("WASAPI chưa xác lập số kênh vào thật của thiết bị thu: ")
                 + cfg.input.name;
        if (cfg.input.inputChannels < 0 || cfg.input.inputChannels > 64)
            return U("WASAPI số kênh vào khai không hợp lệ: ")
                 + cfg.input.name;
        if (cfg.inputChannelCount > cfg.input.inputChannels)
            return U("WASAPI yêu cầu In1..In")
                 + juce::String(cfg.inputChannelCount)
                 + U(" nhưng thiết bị thu chỉ có ")
                 + juce::String(cfg.input.inputChannels)
                 + U(" kênh vào thật: ") + cfg.input.name
                 + U(" — không nhân đôi mono thành Ref giả");
        if (cfg.output.outputChannels == 0)
            return U("WASAPI chưa xác lập số kênh ra thật của thiết bị phát: ")
                 + cfg.output.name;
        if (cfg.output.outputChannels < 2
            || cfg.output.outputChannels > 64)
            return U("WASAPI thiết bị phát phải có stereo Out1/Out2 thật: ")
                 + cfg.output.name;
        if (cfg.bufferFrames < 64 || cfg.bufferFrames > 8192
            || (cfg.bufferFrames & (cfg.bufferFrames - 1)) != 0)
            return U("WASAPI bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
                 + juce::String(cfg.bufferFrames);
        if (cfg.sampleRate != 44100 && cfg.sampleRate != 48000
            && cfg.sampleRate != 96000)
            return U("WASAPI tốc độ lấy mẫu không hỗ trợ (chỉ 44100/48000/96000): ")
                 + juce::String(cfg.sampleRate);
        if (cfg.input.id == cfg.output.id)
            return U("WASAPI thu/phát cùng một endpoint, không phải cặp vào/ra");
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
        if (!samePhysicalDevice(cfg.input, cfg.output))
            return U("WASAPI thu/phát khác thiết bị, khác clock "
                     "(loopback yêu cầu cùng soundcard): ")
                 + cfg.input.name + " / " + cfg.output.name;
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
        shared->lastLostReason.store(LostNone);
        shared->lastLostHr.store(0);
        shared->captureStalled.store(false);
        captureIdentityKnown.store(false);
        renderIdentityKnown.store(false);
        captureFormatAtomic.store((int)WasapiSampleFormat::Unknown);
        renderFormatAtomic.store((int)WasapiSampleFormat::Unknown);
        captureStreamLatencyKnown.store(false);
        renderStreamLatencyKnown.store(false);
        captureStreamLatencyFrames.store(-1);
        renderStreamLatencyFrames.store(-1);
        captureSampleFormat = {};
        renderSampleFormat = {};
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
        renderScratch.assign(
            (size_t)renderFramesAtomic.load() * 2, 0.0f);

        // Identity thật hai phía cùng xác lập mà khác nhau là khác
        // soundcard/clock dù cfg khai tên giống nhau: chặn trước mở.
        if (actualCaptureIdentity.isNotEmpty()
            && actualRenderIdentity.isNotEmpty()
            && actualCaptureIdentity != actualRenderIdentity) {
            closeLocked();
            return juce::Result::fail(
                U("WASAPI identity thu/phát thật khác nhau (khác "
                  "soundcard/clock), chọn đúng một soundcard"));
        }
        result = registerNotificationLocked();
        if (result.failed()) { closeLocked(); return result; }
        if (!endpointActive(captureDevice.p)
            || !endpointActive(renderDevice.p)) {
            markLost(shared, true, LostInactive);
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
        // Đối chiếu endpoint thật với cfg: identity/tên lệch là cfg
        // cũ/thiết bị đã đổi, chặn trước Initialize thay vì mở nhầm.
        {
            juce::String actualName, actualIdentity;
            readDeviceProps(device.p, actualName, actualIdentity);
            if (actualName == "WASAPI")
                actualName += " [" + id.getLastCharacters(12) + "]";
            const DeviceInfo& want = capture ? config.input
                                             : config.output;
            if (want.identity.isNotEmpty()
                && actualIdentity != want.identity.toLowerCase())
                return juce::Result::fail(
                    U("WASAPI identity endpoint thật không khớp cấu hình ")
                    + U(capture ? "(thu): " : "(phát): ") + want.name
                    + U(" — Làm mới rồi chọn lại I-O"));
            if (want.name.isNotEmpty() && actualName != want.name)
                return juce::Result::fail(
                    U("WASAPI tên endpoint thật không khớp cấu hình ")
                    + U(capture ? "(thu): " : "(phát): ") + want.name
                    + U(" / ") + actualName
                    + U(" — Làm mới rồi chọn lại I-O"));
            (capture ? actualCaptureIdentity : actualRenderIdentity)
                = actualIdentity;
            (capture ? captureIdentityKnown : renderIdentityKnown)
                .store(actualIdentity.isNotEmpty());
        }
        auto& client = capture ? captureClient : renderClient;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL,
                                    nullptr, (void**)client.put())))
            return juce::Result::fail(
                U("Không kích hoạt được WASAPI client"));

        // Format capture theo kênh endpoint đã khai (1 hoặc 2), không
        // theo số kênh yêu cầu: yêu cầu In1 trên endpoint stereo vẫn
        // mở stereo và lấy kênh 1 theo stride, tránh downmix mono.
        int channels = capture
            ? juce::jmin(2, config.input.inputChannels) : 2;
        if (capture) captureFormatChannels = channels;
        // Mix thật: capture mix >2 kênh thì format stereo có thể bị
        // shared engine trộn In3-In8 vào In1/In2; mix ít hơn format
        // thì kênh khai là giả. Cả hai đều chặn rõ, cần ASIO/chọn lại.
        {
            WAVEFORMATEX* mix = nullptr;
            if (FAILED(client->GetMixFormat(&mix)) || mix == nullptr)
                return juce::Result::fail(
                    U("WASAPI không đọc được mix format ")
                    + U(capture ? "(thu)" : "(phát)"));
            int mixChannels = (int)mix->nChannels;
            CoTaskMemFree(mix);
            if (capture && mixChannels > 2)
                return juce::Result::fail(
                    U("WASAPI mix capture báo ")
                    + juce::String(mixChannels)
                    + U(" kênh: format stereo có thể trộn In3-In8 "
                        "vào In1/In2, cần ASIO cho kênh tuyệt đối"));
            if (mixChannels < channels)
                return juce::Result::fail(
                    U("WASAPI mix thật chỉ có ")
                    + juce::String(mixChannels)
                    + U(" kênh, ít hơn format sẽ mở ")
                    + juce::String(channels) + U(" kênh ")
                    + U(capture ? "(thu)" : "(phát)"));
        }
        // Chọn format exact đầu tiên driver/engine xác nhận S_OK:
        // float32 ưu tiên (không quantization), rồi int32/int24/
        // int16 conversion trong backend. Closest/S_FALSE bị bỏ
        // qua: mở format đó là engine tự đổi rate/kênh, có thể
        // trộn In1/In2. Không candidate nào exact thì lỗi rõ.
        WAVEFORMATEXTENSIBLE fmt{};
        SampleFormatSpec chosen{};
        bool formatFound = false;
        for (const auto& spec : kSampleFormatCandidates) {
            auto candidate = makeWaveFormat(spec, channels,
                                            config.sampleRate);
            WAVEFORMATEX* closest = nullptr;
            HRESULT probeHr = client->IsFormatSupported(
                exclusive ? AUDCLNT_SHAREMODE_EXCLUSIVE
                          : AUDCLNT_SHAREMODE_SHARED,
                &candidate.Format, exclusive ? nullptr : &closest);
            if (closest) CoTaskMemFree(closest);
            if (probeHr == S_OK) {
                fmt = candidate;
                chosen = spec;
                formatFound = true;
                break;
            }
        }
        if (!formatFound)
            return juce::Result::fail(
                U("WASAPI không hỗ trợ format exact "
                  "float32/int32/int24/int16 ")
                + juce::String(channels) + U(" kênh ")
                + juce::String(config.sampleRate)
                + U(" Hz ở chế độ ")
                + U(exclusive ? "Exclusive" : "Shared")
                + U(capture ? " (thu)" : " (phát)")
                + U(" — không mở gần đúng để engine tự đổi "
                    "rate/kênh"));
        (capture ? captureSampleFormat : renderSampleFormat) = chosen;
        (capture ? captureFormatAtomic : renderFormatAtomic)
            .store((int)chosen.format);
        HRESULT hr = S_OK;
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
        if (FAILED(client->GetBufferSize(&frames)) || frames == 0
            || frames > 1048576)
            return juce::Result::fail(
                U("WASAPI GetBufferSize lỗi hoặc buffer vô lý: ")
                + juce::String((int64_t)frames) + U(" frame"));
        (capture ? captureFramesAtomic : renderFramesAtomic)
            .store(frames);
        // Stream latency driver/engine báo sau Initialize. Không
        // đọc được/giá trị vô lý thì ghi chưa xác lập, không làm
        // open fail: latencyFrames() khi đó dùng buffer thật.
        {
            REFERENCE_TIME streamLatency = 0;
            HRESULT latencyHr =
                client->GetStreamLatency(&streamLatency);
            int64_t latencyFrames = SUCCEEDED(latencyHr)
                ? streamLatencyToFrames(streamLatency,
                                        config.sampleRate)
                : -1;
            (capture ? captureStreamLatencyFrames
                     : renderStreamLatencyFrames)
                .store(latencyFrames);
            (capture ? captureStreamLatencyKnown
                     : renderStreamLatencyKnown)
                .store(latencyFrames >= 0);
        }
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
        if (SUCCEEDED(hr) && dst == nullptr) hr = E_POINTER;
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
        // Frame cũ trong queue không thuộc lượt chạy sau: xóa để
        // latency/status sau stop không báo queue stale.
        queue.reset();
        primed.store(false);
        shared->captureStalled.store(false);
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
        // Hợp đồng Backends vòng E: xruns/deviceLost chỉ thiết bị
        // hiện tại. Sau close không còn thiết bị hiện tại nên xóa
        // lost/counter cũ; lý do lỗi gần nhất giữ trong status.
        shared->lost.store(false);
        shared->xruns.store(0);
        droppedFrames.store(0);
        underrunFrames.store(0);
        underrunEstimatedFrames.store(0);
        shared->gapPending.store(false);
        shared->captureStalled.store(false);
        captureIdentityKnown.store(false);
        renderIdentityKnown.store(false);
        captureFormatAtomic.store((int)WasapiSampleFormat::Unknown);
        renderFormatAtomic.store((int)WasapiSampleFormat::Unknown);
        captureStreamLatencyKnown.store(false);
        renderStreamLatencyKnown.store(false);
        captureStreamLatencyFrames.store(-1);
        renderStreamLatencyFrames.store(-1);
        captureSampleFormat = {};
        renderSampleFormat = {};
        renderScratch.clear();
        actualCaptureIdentity = {};
        actualRenderIdentity = {};
        captureFramesAtomic.store(0);
        renderFramesAtomic.store(0);
        queue.reset();
        // Event không đóng ở đây: shared state giữ tới khi backend và
        // mọi callback notification đến muộn cùng thả shared_ptr.
    }

    void captureLoop() {
        ComInit com;
        if (!com.usable()) {
            markLost(shared, true, LostCom, com.hr);
            return;
        }
        DWORD taskIndex = 0;
        HANDLE task =
            AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        std::vector<float> outL(8192), outR(8192), zeroR(8192, 0.0f);
        std::vector<float> insBuf[2];
        for (auto& b : insBuf) b.assign(8192, 0.0f);
        const int nCh = config.inputChannelCount; // 1..2, đã chặn ở open
        const int stride = captureFormatChannels; // format thật 1..2
        const SampleFormatSpec sampleSpec = captureSampleFormat;
        const int bytes = sampleBytes(sampleSpec);
        auto lastPacket = std::chrono::steady_clock::now();
        bool stallEpisode = false;

        while (shared->running.load() && !shared->lost.load()) {
            bool didWork = false;
            while (shared->running.load() && !shared->lost.load()) {
                UINT32 packet = 0;
                HRESULT hr = captureService->GetNextPacketSize(&packet);
                if (FAILED(hr)) {
                    markLost(shared, true, LostCapture, hr);
                    break;
                }
                if (packet == 0) break;
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                UINT64 pos = 0;
                hr = captureService->GetBuffer(&data, &frames, &flags,
                                               &pos, nullptr);
                if (FAILED(hr)) {
                    markLost(shared, true, LostCapture, hr);
                    break;
                }
                didWork = true;
                if (frames > 0) {
                    lastPacket = std::chrono::steady_clock::now();
                    stallEpisode = false;
                    shared->captureStalled.store(false);
                }
                bool silent =
                    (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                bool discontinuity =
                    (flags & (AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY
                              | AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR))
                    != 0;
                const BYTE* src = data;
                // Packet lớn chia chunk <=8192, không bỏ cả packet.
                for (UINT32 offset = 0;
                     offset < frames && shared->running.load();
                     offset += 8192) {
                    UINT32 chunk =
                        std::min<UINT32>(8192, frames - offset);
                    for (int c = 0; c < nCh; ++c)
                        std::fill(insBuf[c].begin(),
                                  insBuf[c].begin() + chunk, 0.0f);
                    std::fill(outL.begin(), outL.begin() + chunk, 0.0f);
                    std::fill(outR.begin(), outR.begin() + chunk, 0.0f);
                    if (!silent && src != nullptr) {
                        // Decode theo format exact đã mở, stride
                        // kênh thật: In1 chỉ lấy kênh 1, không
                        // downmix, int24 đóng gói lệch 3 byte.
                        for (UINT32 i = 0; i < chunk; ++i)
                            for (int c = 0; c < nCh; ++c)
                                insBuf[c][i] = sanitizeSample(
                                    decodeSample(
                                        src + ((size_t)(offset + i)
                                                   * (size_t)stride
                                               + (size_t)c)
                                                  * (size_t)bytes,
                                        sampleSpec));
                    } else if (!silent && src == nullptr
                               && chunk > 0) {
                        // Packet có frame mà không có data và không
                        // cờ SILENT: mất mẫu thật, đếm xrun+gap.
                        discontinuity = true;
                        shared->xruns.fetch_add(1);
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
                    for (UINT32 i = 0; i < chunk; ++i) {
                        outL[i] = limitSample(outL[i]);
                        outR[i] = limitSample(outR[i]);
                    }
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
            if (!didWork && shared->running.load()) {
                // Stall: đã primed mà >1 s không packet là mất mẫu
                // thật dù endpoint chưa báo removed. Đếm xrun+gap
                // một lần mỗi đợt, status hiện stall; packet trở
                // lại thì xóa cờ. Không markLost vì có thể hồi.
                if (primed.load() && !stallEpisode
                    && std::chrono::steady_clock::now() - lastPacket
                           > std::chrono::seconds(1)) {
                    stallEpisode = true;
                    shared->captureStalled.store(true);
                    shared->xruns.fetch_add(1);
                    shared->gapPending.store(true);
                }
                if (shared->captureEvent)
                    WaitForSingleObject(shared->captureEvent, 100);
            }
        }
        if (task) AvRevertMmThreadCharacteristics(task);
    }

    // Ghi một block render từ queue; phần thiếu đệm silence và đếm
    // underrun/gap nếu stream đã primed (silence khởi động không đếm).
    bool writeRenderBlock(uint32_t want, uint32_t& copiedOut) {
        BYTE* dstBytes = nullptr;
        HRESULT hr = renderService->GetBuffer(want, &dstBytes);
        if (SUCCEEDED(hr) && dstBytes == nullptr) hr = E_POINTER;
        if (FAILED(hr)) {
            markLost(shared, true, LostRender, hr);
            return false;
        }
        // Encode float queue sang format exact đã mở qua scratch
        // (chỉ render thread chạm; cấp sẵn ở open, chỉ lớn thêm
        // nếu driver cấp block lớn hơn buffer đã báo).
        if (renderScratch.size() < (size_t)want * 2)
            renderScratch.assign((size_t)want * 2, 0.0f);
        uint32_t copied =
            queue.popInterleaved(renderScratch.data(), want);
        const SampleFormatSpec sampleSpec = renderSampleFormat;
        const int bytes = sampleBytes(sampleSpec);
        for (uint32_t i = 0; i < copied; ++i)
            for (int c = 0; c < 2; ++c)
                encodeSample(
                    dstBytes + ((size_t)i * 2 + (size_t)c)
                                   * (size_t)bytes,
                    renderScratch[(size_t)i * 2 + (size_t)c],
                    sampleSpec);
        if (copied < want) {
            std::memset(dstBytes + (size_t)copied * 2 * (size_t)bytes,
                        0,
                        (size_t)(want - copied) * 2 * (size_t)bytes);
            if (primed.load()) {
                underrunFrames.fetch_add(want - copied);
                shared->xruns.fetch_add(1);
                shared->gapPending.store(true);
            }
        }
        hr = renderService->ReleaseBuffer(
            want, copied == 0 ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
        if (FAILED(hr)) {
            markLost(shared, true, LostRender, hr);
            return false;
        }
        copiedOut = copied;
        return true;
    }

    void renderLoop() {
        ComInit com;
        if (!com.usable()) {
            markLost(shared, true, LostCom, com.hr);
            return;
        }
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
                if (FAILED(hr)) {
                    markLost(shared, true, LostRender, hr);
                    break;
                }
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
            if (FAILED(hr)) {
                markLost(shared, true, LostRender, hr);
                break;
            }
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
                std::min<uint32_t>(available, queued);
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
    std::atomic<bool> captureIdentityKnown{false};
    std::atomic<bool> renderIdentityKnown{false};
    int captureFormatChannels = 2; // chỉ lifecycle/capture thread đọc
    // Format exact đã mở: lifecycle ghi ở open trước khi thread
    // chạy, capture/render thread đọc bản sao cục bộ; atomic enum
    // cho status() đọc từ thread bất kỳ.
    SampleFormatSpec captureSampleFormat{};
    SampleFormatSpec renderSampleFormat{};
    std::atomic<int> captureFormatAtomic{
        (int)WasapiSampleFormat::Unknown};
    std::atomic<int> renderFormatAtomic{
        (int)WasapiSampleFormat::Unknown};
    std::atomic<int64_t> captureStreamLatencyFrames{-1};
    std::atomic<int64_t> renderStreamLatencyFrames{-1};
    std::atomic<bool> captureStreamLatencyKnown{false};
    std::atomic<bool> renderStreamLatencyKnown{false};
    std::vector<float> renderScratch; // chỉ render thread chạm
    juce::String actualCaptureIdentity, actualRenderIdentity;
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
