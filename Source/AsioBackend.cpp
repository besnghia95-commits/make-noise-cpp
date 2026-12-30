#include "Backends.h"

#if JUCE_WINDOWS
#include <windows.h>
#include <objbase.h>
#endif

#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

// ASIO native port of PowerShell v0630 SzAsio behavior.
//
// Interface boundary (unchanged):
//   makeAsioBackend() -> IAudioBackend
//   listDevices(): registry names/CLSID only, never creates/probes a driver
//   open(): CoCreateInstance(CLSID) -> Init -> GetChannels ->
//           Get/SetSampleRate -> GetBufferSize -> GetChannelInfo ->
//           CreateBuffers; actual channels/rate/buffer are verified here
//   start(): driver Start, then wait for a real callback frame
//   stop()/close(): driver Stop -> DisposeBuffers -> Release
//
// DeviceInfo.id is "asio:{CLSID}". Legacy ids "asio:<driver name>" are
// still resolved through the registry description/subkey name at open().
// No Backends.h or CMake change is required for this file.

namespace mn {
namespace {

#if JUCE_WINDOWS

struct AsioChannelInfo {
    long channel = 0;
    long isInput = 0;
    long isActive = 0;
    long channelGroup = 0;
    long type = 0;
    char name[32] {};
};

struct AsioBufferInfo {
    long isInput = 0;
    long channelNum = 0;
    void* buffers[2] { nullptr, nullptr };
};

struct AsioCallbacks {
    void (*bufferSwitch)(long, long) = nullptr;
    void (*sampleRateDidChange)(double) = nullptr;
    long (*asioMessage)(long, long, void*, double*) = nullptr;
    void* (*bufferSwitchTimeInfo)(void*, long, long) = nullptr;
};

// IASIO vtable order used by PowerShell v0630 SzAsio. The driver object is
// created with IID == driver CLSID, exactly as in the PowerShell spec.
struct IASIO {
    virtual HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) = 0;
    virtual ULONG STDMETHODCALLTYPE AddRef() = 0;
    virtual ULONG STDMETHODCALLTYPE Release() = 0;
    virtual long Init(void* sysHandle) = 0;                 // 3
    virtual void GetDriverName(char* name) = 0;             // 4
    virtual long GetDriverVersion() = 0;                    // 5
    virtual void GetErrorMessage(char* message) = 0;        // 6
    virtual long Start() = 0;                               // 7
    virtual long Stop() = 0;                                // 8
    virtual long GetChannels(long* input, long* output) = 0; // 9
    virtual long GetLatencies(long* input, long* output) = 0; // 10
    virtual long GetBufferSize(long* minSize, long* maxSize,
                               long* preferredSize, long* granularity) = 0; // 11
    virtual long CanSampleRate(double rate) = 0;            // 12
    virtual long GetSampleRate(double* rate) = 0;           // 13
    virtual long SetSampleRate(double rate) = 0;            // 14
    virtual long GetClockSources(void* clocks, long* numSources) = 0; // 15
    virtual long SetClockSource(long reference) = 0;        // 16
    virtual long GetSamplePosition(void* pos, void* timeStamp) = 0; // 17
    virtual long GetChannelInfo(AsioChannelInfo* info) = 0; // 18
    virtual long CreateBuffers(AsioBufferInfo* infos, long numChannels,
                               long bufferSize, AsioCallbacks* callbacks) = 0; // 19
    virtual long DisposeBuffers() = 0;                      // 20
    virtual long ControlPanel() = 0;                        // 21
    virtual long Future(long selector, void* opt) = 0;      // 22
    virtual long OutputReady() = 0;                         // 23
};

struct RegistryDriver {
    juce::String name;
    juce::String clsid;
};

juce::String juceStringFromWide(const wchar_t* text) {
    if (text == nullptr)
        return {};
    std::string utf8;
    for (const wchar_t* p = text; *p != L'\0'; ++p) {
        uint32_t cp = static_cast<uint32_t>(*p);
        if (cp >= 0xD800 && cp <= 0xDBFF && p[1] >= 0xDC00 && p[1] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10)
               + (static_cast<uint32_t>(p[1]) - 0xDC00);
            ++p;
        }
        if (cp < 0x80) {
            utf8.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            utf8.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            utf8.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            utf8.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return juce::String::fromUTF8(utf8.data(), static_cast<int>(utf8.size()));
}

juce::String readRegistryStringValue(HKEY key, const wchar_t* valueName) {
    DWORD type = 0;
    DWORD bytes = 0;
    if (RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &bytes)
            != ERROR_SUCCESS
        || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t))
        return {};

    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    DWORD actualBytes = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
    if (RegQueryValueExW(key, valueName, nullptr, &type,
                         reinterpret_cast<LPBYTE>(buffer.data()), &actualBytes)
            != ERROR_SUCCESS)
        return {};
    buffer.back() = L'\0';
    return juceStringFromWide(buffer.data()).trim();
}

std::vector<RegistryDriver> listRegistryDrivers() {
    std::vector<RegistryDriver> drivers;
    HKEY asioKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0,
                      KEY_READ | KEY_WOW64_64KEY, &asioKey) != ERROR_SUCCESS)
        return drivers;

    for (DWORD index = 0;; ++index) {
        wchar_t subKeyName[256] {};
        DWORD subKeyChars = static_cast<DWORD>(std::size(subKeyName));
        const LONG rc = RegEnumKeyExW(asioKey, index, subKeyName, &subKeyChars,
                                      nullptr, nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            continue;

        HKEY driverKey = nullptr;
        if (RegOpenKeyExW(asioKey, subKeyName, 0,
                          KEY_READ | KEY_WOW64_64KEY, &driverKey) != ERROR_SUCCESS)
            continue;

        RegistryDriver driver;
        const wchar_t* clsidValueName = L"CLSID";
        driver.clsid = readRegistryStringValue(driverKey, clsidValueName);
        const wchar_t* descriptionValueName = L"Description";
        driver.name = readRegistryStringValue(driverKey, descriptionValueName);
        if (driver.name.isEmpty())
            driver.name = juceStringFromWide(subKeyName);
        RegCloseKey(driverKey);

        if (driver.clsid.isNotEmpty() && driver.name.isNotEmpty())
            drivers.push_back(std::move(driver));
    }

    RegCloseKey(asioKey);
    return drivers;
}

bool parseClsid(juce::String text, CLSID& clsid) {
    text = text.trim();
    if (text.isEmpty())
        return false;
    if (!text.startsWithChar('{'))
        text = "{" + text + "}";
    return SUCCEEDED(CLSIDFromString(
        reinterpret_cast<LPCOLESTR>(text.toWideCharPointer()), &clsid));
}

bool resolveDriver(const juce::String& id, RegistryDriver& driver) {
    const auto key = id.fromFirstOccurrenceOf(":", false, false).trim();
    for (const auto& candidate : listRegistryDrivers()) {
        if (candidate.clsid.equalsIgnoreCase(key)
            || candidate.name.equalsIgnoreCase(key)) {
            driver = candidate;
            return true;
        }
    }

    CLSID parsed {};
    if (parseClsid(key, parsed)) {
        driver.name = key;
        driver.clsid = key;
        return true;
    }
    return false;
}

bool supportedSampleType(long type) {
    // PowerShell v0630: Int16LSB=16, Int32LSB=18, Float32LSB=19.
    return type == 16 || type == 18 || type == 19;
}

float readSample(const void* buffer, long type, int index) {
    if (buffer == nullptr)
        return 0.0f;
    if (type == 19) {
        float value = 0.0f;
        std::memcpy(&value, static_cast<const char*>(buffer)
                                + static_cast<size_t>(index) * sizeof(float),
                    sizeof(value));
        return sanitizeSample(value);
    }
    if (type == 16) {
        int16_t value = 0;
        std::memcpy(&value, static_cast<const char*>(buffer)
                                + static_cast<size_t>(index) * sizeof(int16_t),
                    sizeof(value));
        return static_cast<float>(value) / 32768.0f;
    }
    int32_t value = 0;
    std::memcpy(&value, static_cast<const char*>(buffer)
                            + static_cast<size_t>(index) * sizeof(int32_t),
                sizeof(value));
    return static_cast<float>(static_cast<double>(value) / 2147483648.0);
}

void writeSample(void* buffer, long type, int index, float sample) {
    if (buffer == nullptr)
        return;
    const float limited = limitSample(sample);
    if (type == 19) {
        std::memcpy(static_cast<char*>(buffer)
                        + static_cast<size_t>(index) * sizeof(float),
                    &limited, sizeof(limited));
        return;
    }
    if (type == 16) {
        const auto value = static_cast<int16_t>(
            juce::jlimit(-32767.0f, 32767.0f, limited * 32767.0f));
        std::memcpy(static_cast<char*>(buffer)
                        + static_cast<size_t>(index) * sizeof(int16_t),
                    &value, sizeof(value));
        return;
    }
    const auto value = static_cast<int32_t>(juce::jlimit(
        -2147483647.0, 2147483647.0,
        static_cast<double>(limited) * 2147483647.0));
    std::memcpy(static_cast<char*>(buffer)
                    + static_cast<size_t>(index) * sizeof(int32_t),
                &value, sizeof(value));
}

bool validBufferSize(long size, long minSize, long maxSize, long granularity) {
    if (size <= 0)
        return false;
    if (minSize > 0 && size < minSize)
        return false;
    if (maxSize > 0 && size > maxSize)
        return false;
    if (granularity == -1)
        return (size & (size - 1)) == 0;
    if (granularity > 0 && minSize > 0)
        return (size - minSize) % granularity == 0;
    return true;
}

#endif // JUCE_WINDOWS

class AsioBackend final : public IAudioBackend {
public:
    ~AsioBackend() override { close(); }

    BackendKind kind() const override { return BackendKind::Asio; }

    std::vector<DeviceInfo> listDevices() override {
        std::vector<DeviceInfo> out;
#if JUCE_WINDOWS
        // Registry only. Creating/probing every ASIO driver here can disturb
        // a driver that is already open, which was the CI218 failure mode.
        for (const auto& driver : listRegistryDrivers()) {
            DeviceInfo device;
            device.backend = kind();
            device.id = "asio:" + driver.clsid;
            device.identity = device.id;
            device.name = driver.name;
            // The current C++ callback contract is stereo. open() verifies
            // the real driver channel count and opens up to 8 inputs.
            device.inputChannels = 2;
            device.outputChannels = 2;
            device.sampleRates = {};
            device.note = juce::String::fromUTF8(
                "ASIO native 64-bit; kênh/Hz thật xác nhận khi mở");
            out.push_back(std::move(device));
        }
#endif
        return out;
    }

    juce::Result openMulti(const StreamConfig& cfg, AudioCallbackMulti cb) override {
        callbackMulti = std::move(cb);
        return open(cfg, AudioCallback{});
    }
    juce::Result open(const StreamConfig& cfg, AudioCallback cb) override {
        close();
        config = cfg;
        callback = std::move(cb);
        lost.store(false);
        xruns_.store(0);
        framesDone.store(0);
        seenCallback.store(false);
        lastError.clear();
        driverErrorCode.store(0);
        driverErrorRate.store(0.0);

#if !JUCE_WINDOWS
        return juce::Result::fail(
            juce::String::fromUTF8("ASIO native chỉ hỗ trợ Windows"));
#else
        RegistryDriver registryDriver;
        if (!resolveDriver(cfg.input.id, registryDriver))
            return fail(juce::String::fromUTF8(
                            "Không tìm thấy ASIO driver trong registry: ")
                        + cfg.input.name);

        CLSID clsid {};
        if (!parseClsid(registryDriver.clsid, clsid))
            return fail(juce::String::fromUTF8("ASIO CLSID không hợp lệ: ")
                        + registryDriver.clsid);

        const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        comInitialised = SUCCEEDED(comHr);
        if (FAILED(comHr) && comHr != RPC_E_CHANGED_MODE)
            return fail("CoInitializeEx ASIO lỗi HRESULT "
                        + juce::String::toHexString(static_cast<int>(comHr)));

        void* object = nullptr;
        const HRESULT createHr = CoCreateInstance(
            clsid, nullptr, CLSCTX_INPROC_SERVER, clsid, &object);
        if (FAILED(createHr) || object == nullptr) {
            const auto message =
                juce::String::fromUTF8("Không mở được ASIO driver: ")
                + registryDriver.name
                + juce::String::fromUTF8(
                      " — kiểm tra USB, driver 64-bit của hãng, chương trình khác đang giữ")
                + " (HRESULT "
                + juce::String::toHexString(static_cast<int>(createHr)) + ")";
            releaseDriver();
            return fail(message);
        }
        driver = static_cast<IASIO*>(object);
        driverName = registryDriver.name;

        if (driver->Init(nullptr) == 0) {
            releaseDriver();
            return fail(juce::String::fromUTF8(
                            "ASIO khởi tạo thất bại — thiết bị có cắm không: ")
                        + driverName);
        }

        long nin = 0;
        long nout = 0;
        long rc = driver->GetChannels(&nin, &nout);
        if (rc != 0 || nin < 1 || nout < 1) {
            const auto message = juce::String::fromUTF8("ASIO ")
                + driverName + juce::String::fromUTF8(" chỉ có ")
                + juce::String(static_cast<int>(nin))
                + juce::String::fromUTF8(" vào/")
                + juce::String(static_cast<int>(nout))
                + juce::String::fromUTF8(
                      " ra, cần ít nhất 1 vào + 1 ra (GetChannels rc=")
                + juce::String(static_cast<int>(rc)) + ")";
            releaseDriver();
            return fail(message);
        }
        availIn = static_cast<int>(nin);
        availOut = static_cast<int>(nout);
        nInOpen = juce::jmin(8, availIn);
        nOutOpen = juce::jmin(2, juce::jmin(availOut, juce::jmax(1, cfg.output.outputChannels)));

        double rate = 0.0;
        rc = driver->GetSampleRate(&rate);
        if (rc != 0) {
            releaseDriver();
            return fail("ASIO GetSampleRate rc="
                        + juce::String(static_cast<int>(rc)));
        }
        if (std::abs(rate - static_cast<double>(cfg.sampleRate)) > 1.0) {
            rc = driver->SetSampleRate(static_cast<double>(cfg.sampleRate));
            if (rc != 0) {
                const auto message = juce::String::fromUTF8("ASIO ")
                    + driverName + juce::String::fromUTF8(" đang chạy ")
                    + juce::String(rate, 0)
                    + juce::String::fromUTF8(" Hz, không đổi được ")
                    + juce::String(cfg.sampleRate)
                    + juce::String::fromUTF8(
                          " Hz — đổi tốc độ trong bảng điều khiển ASIO của hãng rồi mở lại");
                releaseDriver();
                return fail(message);
            }
            rc = driver->GetSampleRate(&rate);
            if (rc != 0
                || std::abs(rate - static_cast<double>(cfg.sampleRate)) > 1.0) {
                const auto message = juce::String::fromUTF8("ASIO ")
                    + driverName + juce::String::fromUTF8(" đang chạy ")
                    + juce::String(rate, 0)
                    + juce::String::fromUTF8(" Hz, khác ")
                    + juce::String(cfg.sampleRate)
                    + juce::String::fromUTF8(" Hz đã chọn");
                releaseDriver();
                return fail(message);
            }
        }

        long minBuffer = 0;
        long maxBuffer = 0;
        long preferredBuffer = 0;
        long granularity = 0;
        rc = driver->GetBufferSize(&minBuffer, &maxBuffer,
                                   &preferredBuffer, &granularity);
        if (rc != 0) {
            releaseDriver();
            return fail("ASIO GetBufferSize rc="
                        + juce::String(static_cast<int>(rc)));
        }
        long chosenBuffer = cfg.bufferFrames;
        if (!validBufferSize(chosenBuffer, minBuffer, maxBuffer, granularity))
            chosenBuffer = preferredBuffer > 0 ? preferredBuffer : 512;
        if (minBuffer > 0 && chosenBuffer < minBuffer)
            chosenBuffer = minBuffer;
        if (maxBuffer > 0 && chosenBuffer > maxBuffer)
            chosenBuffer = maxBuffer;
        bufferSize = static_cast<int>(chosenBuffer);

        channelTypes.fill(0);
        channelOk.fill(false);
        const int totalChannels = nInOpen + nOutOpen;
        for (int i = 0; i < totalChannels; ++i) {
            AsioChannelInfo info;
            info.channel = i < nInOpen ? i : i - nInOpen;
            info.isInput = i < nInOpen ? 1 : 0;
            const long infoRc = driver->GetChannelInfo(&info);
            channelTypes[static_cast<size_t>(i)] = info.type;
            channelOk[static_cast<size_t>(i)] =
                infoRc == 0 && supportedSampleType(info.type);

            const bool required = i < juce::jmin(2, nInOpen) || i >= nInOpen;
            if (required && !channelOk[static_cast<size_t>(i)]) {
                const auto channelName = i < nInOpen
                    ? "In " + juce::String(i + 1)
                    : "Out " + juce::String(i - nInOpen + 1);
                const auto message = juce::String::fromUTF8("ASIO ")
                    + channelName
                    + juce::String::fromUTF8(" loại mẫu ")
                    + juce::String(static_cast<int>(info.type))
                    + juce::String::fromUTF8(
                          " chưa hỗ trợ (chỉ Int16/Int32/Float32 LSB)");
                releaseDriver();
                return fail(message);
            }
        }

        inL.assign(static_cast<size_t>(bufferSize), 0.0f);
        inR.assign(static_cast<size_t>(bufferSize), 0.0f);
        outL.assign(static_cast<size_t>(bufferSize), 0.0f);
        outR.assign(static_cast<size_t>(bufferSize), 0.0f);
        silence.assign(static_cast<size_t>(bufferSize), 0.0f);

        bufferInfos.assign(static_cast<size_t>(totalChannels), AsioBufferInfo {});
        for (int i = 0; i < totalChannels; ++i) {
            auto& info = bufferInfos[static_cast<size_t>(i)];
            info.isInput = i < nInOpen ? 1 : 0;
            info.channelNum = i < nInOpen ? i : i - nInOpen;
        }

        callbacks.bufferSwitch = &AsioBackend::bufferSwitchThunk;
        callbacks.sampleRateDidChange = &AsioBackend::sampleRateThunk;
        callbacks.asioMessage = &AsioBackend::asioMessageThunk;
        callbacks.bufferSwitchTimeInfo = &AsioBackend::bufferSwitchTimeInfoThunk;

        {
            std::lock_guard<std::mutex> lock(callbackRegistryMutex);
            activeInstance = this;
        }
        rc = driver->CreateBuffers(bufferInfos.data(), totalChannels,
                                   bufferSize, &callbacks);
        if (rc != 0) {
            const auto message = "ASIO CreateBuffers rc="
                + juce::String(static_cast<int>(rc)) + " bufSize="
                + juce::String(bufferSize);
            releaseDriver();
            return fail(message);
        }
        buffersCreated = true;

        for (int i = 0; i < totalChannels; ++i) {
            const auto& info = bufferInfos[static_cast<size_t>(i)];
            if (info.buffers[0] == nullptr || info.buffers[1] == nullptr) {
                const auto message = "ASIO CreateBuffers: buffer kênh "
                    + juce::String(i)
                    + juce::String::fromUTF8(" null");
                releaseDriver();
                return fail(message);
            }
        }

        long latencyIn = 0;
        long latencyOut = 0;
        if (driver->GetLatencies(&latencyIn, &latencyOut) == 0)
            latency = static_cast<int>(latencyIn + latencyOut);

        statusText = "ASIO native " + driverName
            + juce::String::fromUTF8(" vào=")
            + juce::String(juce::jmin(2, nInOpen)) + "/"
            + juce::String(availIn)
            + juce::String::fromUTF8(" ra=")
            + juce::String(nOutOpen) + "/" + juce::String(availOut) + " "
            + juce::String(cfg.sampleRate) + " Hz buffer "
            + juce::String(bufferSize);
        return juce::Result::ok();
#endif
    }

    juce::Result start() override {
#if !JUCE_WINDOWS
        return juce::Result::fail(
            juce::String::fromUTF8("ASIO native chỉ hỗ trợ Windows"));
#else
        if (driver == nullptr || !buffersCreated)
            return juce::Result::fail(
                juce::String::fromUTF8("ASIO chưa mở"));

        lost.store(false);
        lastError.clear();
        driverErrorCode.store(0);
        driverErrorRate.store(0.0);
        expectStop.store(false);
        prioritySet.store(false);
        lastCallbackMs = 0.0;
        framesDone.store(0);
        seenCallback.store(false);
        acceptingCallbacks.store(true);

        const long rc = driver->Start();
        if (rc != 0) {
            acceptingCallbacks.store(false);
            lost.store(true);
            return juce::Result::fail("ASIO Start rc="
                                      + juce::String(static_cast<int>(rc)));
        }
        running.store(true);

        // Start succeeding is not enough: require real callback frames.
        for (int i = 0; i < 120 && framesDone.load() == 0 && !lost.load(); ++i)
            juce::Thread::sleep(5);

        if (framesDone.load() == 0) {
            expectStop.store(true);
            acceptingCallbacks.store(false);
            driver->Stop();
            running.store(false);
            waitForCallbacks();
            lost.store(true);
            return juce::Result::fail(juce::String::fromUTF8(
                "ASIO mở được nhưng không có callback — kiểm tra driver, "
                "chương trình khác đang giữ ASIO, rồi Làm mới và Chạy lại"));
        }
        return juce::Result::ok();
#endif
    }

    void stop() override {
#if JUCE_WINDOWS
        expectStop.store(true);
        acceptingCallbacks.store(false);
        if (driver != nullptr && running.exchange(false))
            driver->Stop();
        waitForCallbacks();
#endif
    }

    void close() override {
#if JUCE_WINDOWS
        // Detach callbacks before stopping: a thunk that has not yet
        // registered itself in callbacksInFlight must see no instance,
        // while one already registered is waited for in stop().
        clearActiveInstance();
        stop();
        releaseDriver();
#endif
    }

    juce::String status() const override {
        juce::String error = lastError;
        const int code = driverErrorCode.load();
        if (code == 1)
            error = juce::String::fromUTF8(
                        "ASIO đổi sample rate ngoài ý muốn: ")
                + juce::String(driverErrorRate.load(), 0) + " Hz";
        else if (code == 2)
            error = juce::String::fromUTF8(
                "ASIO driver yêu cầu reset — dừng rồi mở lại thiết bị");
        else if (code == 3)
            error = juce::String::fromUTF8(
                "ASIO callback lỗi — đã dừng an toàn, đóng rồi mở lại thiết bị");
        return statusText + " frames="
            + juce::String(static_cast<juce::int64>(framesDone.load()))
            + (lost.load() && error.isNotEmpty() ? " loi:" + error : "")
            + " latency=" + juce::String(latencyFrames())
            + " xrun=" + juce::String(static_cast<juce::int64>(xruns_.load()));
    }

    int latencyFrames() const override { return latency; }
    uint64_t xruns() const override { return xruns_.load(); }
    bool deviceLost() const override { return lost.load(); }

private:
    juce::Result fail(const juce::String& message) {
        lastError = message;
        return juce::Result::fail(message);
    }

#if JUCE_WINDOWS
    void waitForCallbacks() {
        // Never dispose buffers or release the driver while a callback
        // that registered itself is still using them. The old 100 ms cap
        // could expire with a callback in flight.
        while (callbacksInFlight.load() > 0)
            juce::Thread::sleep(1);
    }

    void clearActiveInstance() {
        std::lock_guard<std::mutex> lock(callbackRegistryMutex);
        if (activeInstance == this)
            activeInstance = nullptr;
    }

    void releaseDriver() {
        clearActiveInstance();
        acceptingCallbacks.store(false);
        if (driver != nullptr) {
            if (running.exchange(false))
                driver->Stop();
            waitForCallbacks();
            if (buffersCreated)
                driver->DisposeBuffers();
            driver->Release();
            driver = nullptr;
        }
        buffersCreated = false;
        bufferInfos.clear();
        if (comInitialised) {
            CoUninitialize();
            comInitialised = false;
        }
    }

    // Register the callback in callbacksInFlight while holding the
    // registry mutex. clearActiveInstance() takes the same mutex, so a
    // callback either registers before detach (and stop()/close() waits
    // for it) or sees no instance afterwards. It can no longer slip
    // between the accepting check and the in-flight increment.
    static AsioBackend* registerCallback() {
        std::lock_guard<std::mutex> lock(callbackRegistryMutex);
        if (activeInstance != nullptr)
            activeInstance->callbacksInFlight.fetch_add(1);
        return activeInstance;
    }

    static void bufferSwitchThunk(long index, long) {
        if (auto* self = registerCallback())
            self->onBufferSwitch(index);
    }

    static void* bufferSwitchTimeInfoThunk(void* params, long index, long) {
        if (auto* self = registerCallback())
            self->onBufferSwitch(index);
        return params;
    }

    static void sampleRateThunk(double rate) {
        // Driver thread: atomics only, never write the JUCE String.
        std::lock_guard<std::mutex> lock(callbackRegistryMutex);
        if (activeInstance != nullptr
            && std::abs(rate - static_cast<double>(
                                   activeInstance->config.sampleRate)) > 1.0) {
            activeInstance->driverErrorRate.store(rate);
            activeInstance->driverErrorCode.store(1);
            activeInstance->lost.store(true);
        }
    }

    static long asioMessageThunk(long selector, long, void*, double*) {
        if (selector == 1) // kAsioSelectorSupported, as in PowerShell v0630
            return 1;
        if (selector == 3) { // kAsioResetRequest
            std::lock_guard<std::mutex> lock(callbackRegistryMutex);
            if (activeInstance != nullptr) {
                activeInstance->driverErrorCode.store(2);
                activeInstance->lost.store(true);
            }
            return 1;
        }
        return 0;
    }

    void onBufferSwitch(long index) {
        // Already counted by registerCallback(); always uncount, even
        // when stopping, so waitForCallbacks() can finish.
        struct CallbackGuard {
            std::atomic<int>& count;
            ~CallbackGuard() { count.fetch_sub(1); }
        } guard { callbacksInFlight };
        // CI277 ASIO callback loi: ngoai le trong callback (cap phat
        // inMulti, doc/ghi mau, callbackMulti) khong duoc thoat vao
        // thread driver. Dung an toan: ngung nhan callback, lost=true,
        // status bao ro (code 3), owner dong/mo lai tu thread ngoai.
        try {
            onBufferSwitchInner(index);
        } catch (...) {
            acceptingCallbacks.store(false);
            driverErrorCode.store(3);
            lost.store(true);
        }
    }

    void onBufferSwitchInner(long index) {

        if (!acceptingCallbacks.load() || driver == nullptr
            || bufferSize <= 0 || (index != 0 && index != 1))
            return;

        if (!prioritySet.exchange(true))
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

        const double now = juce::Time::getMillisecondCounterHiRes();
        const double expectedMs = config.sampleRate > 0
            ? 1000.0 * static_cast<double>(bufferSize)
                  / static_cast<double>(config.sampleRate)
            : 0.0;
        if (lastCallbackMs > 0.0 && expectedMs > 0.0
            && now - lastCallbackMs > expectedMs * 2.5 + 2.0)
            xruns_.fetch_add(1);
        lastCallbackMs = now;

        const int inputChannels = juce::jmin(2, nInOpen);
        for (int i = 0; i < bufferSize; ++i) {
            inL[static_cast<size_t>(i)] = inputChannels > 0
                ? readSample(bufferInfos[0].buffers[index],
                             channelTypes[0], i)
                : 0.0f;
            inR[static_cast<size_t>(i)] = inputChannels > 1
                ? readSample(bufferInfos[1].buffers[index],
                             channelTypes[1], i)
                : 0.0f;
            outL[static_cast<size_t>(i)] = 0.0f;
            outR[static_cast<size_t>(i)] = 0.0f;
        }

        const int multiCount=juce::jmin(8,nInOpen);
        for(int ch=0;ch<multiCount;++ch){
            if((int)inMulti[(size_t)ch].size()!=bufferSize)
                inMulti[(size_t)ch].assign((size_t)bufferSize,0.0f);
            for(int i=0;i<bufferSize;++i)
                inMulti[(size_t)ch][(size_t)i]=channelOk[(size_t)ch]
                    ?readSample(bufferInfos[(size_t)ch].buffers[index],
                                channelTypes[(size_t)ch],i):0.0f;
        }
        if (callbackMulti) {
            const float* ins[8]={};
            for(int ch=0;ch<multiCount;++ch) ins[ch]=inMulti[(size_t)ch].data();
            const double ts=config.sampleRate>0
                ?(double)framesDone.load()/(double)config.sampleRate:0.0;
            callbackMulti(ins,multiCount,outL.data(),outR.data(),
                          bufferSize,ts,false);
        } else if (callback) {
            const double timestamp = config.sampleRate > 0
                ? static_cast<double>(framesDone.load())
                      / static_cast<double>(config.sampleRate)
                : 0.0;
            callback(inL.data(),
                     inputChannels > 1 ? inR.data() : silence.data(),
                     outL.data(), outR.data(), bufferSize, timestamp,
                     inputChannels, false);
        }

        const int outputCap = juce::jlimit(0, 2, config.output.outputChannels);
        for (int channel = 0; channel < nOutOpen; ++channel) {
            const int infoIndex = nInOpen + channel;
            void* buffer = bufferInfos[static_cast<size_t>(infoIndex)]
                               .buffers[index];
            const long type = channelTypes[static_cast<size_t>(infoIndex)];
            for (int i = 0; i < bufferSize; ++i) {
                const float sample = channel < outputCap
                    ? (channel == 0 ? outL[static_cast<size_t>(i)]
                                    : outR[static_cast<size_t>(i)])
                    : 0.0f;
                writeSample(buffer, type, i, sample);
            }
        }

        driver->OutputReady();
        seenCallback.store(true);
        framesDone.fetch_add(static_cast<uint64_t>(bufferSize));
    }

    static inline AsioBackend* activeInstance = nullptr;
    static inline std::mutex callbackRegistryMutex;

    IASIO* driver = nullptr;
    bool comInitialised = false;
    bool buffersCreated = false;
    AsioCallbacks callbacks;
    std::vector<AsioBufferInfo> bufferInfos;
    std::array<long, 10> channelTypes {};
    std::array<bool, 10> channelOk {};
    std::vector<float> inL, inR, outL, outR, silence;
    std::array<std::vector<float>,8> inMulti; // In1..In8 that
    juce::String driverName;
    int availIn = 0;
    int availOut = 0;
    int nInOpen = 0;
    int nOutOpen = 0;
    int bufferSize = 0;
#endif

    StreamConfig config;
    AudioCallback callback;
    AudioCallbackMulti callbackMulti; // Make noi AudioEngine vao day
    std::atomic<uint64_t> xruns_ { 0 };
    std::atomic<uint64_t> framesDone { 0 };
    std::atomic<bool> lost { false };
    std::atomic<bool> expectStop { true };
    std::atomic<bool> running { false };
    std::atomic<bool> acceptingCallbacks { false };
    std::atomic<bool> prioritySet { false };
    std::atomic<bool> seenCallback { false };
    std::atomic<int> callbacksInFlight { 0 };
    double lastCallbackMs = 0.0;
    int latency = 0;
    // lastError is written/read on the UI thread only. Driver-thread
    // errors go through these atomics and are formatted in status().
    juce::String lastError;
    std::atomic<int> driverErrorCode { 0 }; // 1=rate, 2=reset, 3=callback loi
    std::atomic<double> driverErrorRate { 0.0 };
    juce::String statusText {
        juce::String::fromUTF8("ASIO native chưa mở") };
};

} // namespace

std::unique_ptr<IAudioBackend> makeAsioBackend() {
    return std::make_unique<AsioBackend>();
}

} // namespace mn
