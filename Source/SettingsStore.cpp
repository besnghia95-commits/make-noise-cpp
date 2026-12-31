#include <map>
#include "SettingsStore.h"
#include "CaptureStore.h"
#include "SpectrumEngine.h"
#include "TFEngine.h"
#include "GraphPaint.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <mutex>
#include <functional>
#include <vector>
#if JUCE_WINDOWS
 #include <windows.h>
 #include <winioctl.h>
 #include <psapi.h>
#else
 #include <sys/stat.h>
#endif
namespace {
// CPU/RAM tien trinh selftest (run98): Windows GetProcessTimes +
// GetProcessMemoryInfo; nen khac tra -1 va log ghi ro khong do duoc.
double processCpuSeconds() {
#if JUCE_WINDOWS
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return -1.0;
    auto toSec = [](const FILETIME& f) {
        ULARGE_INTEGER v; v.LowPart = f.dwLowDateTime; v.HighPart = f.dwHighDateTime;
        return (double)v.QuadPart / 10000000.0; // 100ns -> s
    };
    return toSec(k) + toSec(u);
#else
    return -1.0;
#endif
}
double processRamMb() {
#if JUCE_WINDOWS
    PROCESS_MEMORY_COUNTERS pmc{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return -1.0;
    return (double)pmc.WorkingSetSize / (1024.0 * 1024.0);
#else
    return -1.0;
#endif
}
} // namespace

namespace mn {

SettingsStore::SettingsStore(juce::File file) : file_(std::move(file)) {}

juce::File SettingsStore::defaultFile() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("MakeNoise");
    dir.createDirectory();
    return dir.getChildFile("settings.json");
}

static bool intIn(const juce::var& root, const juce::String& key, int lo, int hi,
                  juce::String* error) {
    auto p = root.getProperty(key, juce::var());
    if (!p.isInt() || (int)p < lo || (int)p > hi) {
        if (error) *error = juce::String::fromUTF8("Trường ") + key + juce::String::fromUTF8(" phải là số nguyên ") + juce::String(lo)
                          + ".." + juce::String(hi);
        return false;
    }
    return true;
}

static bool intOneOf(const juce::var& root, const juce::String& key,
                     std::initializer_list<int> allowed, juce::String* error) {
    auto p = root.getProperty(key, juce::var());
    if (p.isInt()) for (int a : allowed) if ((int)p == a) return true;
    if (error) *error = juce::String::fromUTF8("Trường ") + key + juce::String::fromUTF8(" có giá trị không được phép");
    return false;
}

static bool stringIn(const juce::var& root, const juce::String& key, int maxLen,
                     bool allowEmpty, juce::String* error) {
    auto p = root.getProperty(key, juce::var());
    if (!p.isString() || p.toString().length() > maxLen
        || (!allowEmpty && p.toString().trim().isEmpty())) {
        if (error) *error = juce::String::fromUTF8("Trường ") + key + juce::String::fromUTF8(" phải là chuỗi tối đa ")
                          + juce::String(maxLen) + juce::String::fromUTF8(" ký tự");
        return false;
    }
    return true;
}

static bool boolIn(const juce::var& root, const juce::String& key, juce::String* error) {
    if (!root.getProperty(key, juce::var()).isBool()) {
        if (error) *error = juce::String::fromUTF8("Trường ") + key + juce::String::fromUTF8(" phải là true/false");
        return false;
    }
    return true;
}

static bool doubleIn(const juce::var& root, const juce::String& key, double lo, double hi,
                     juce::String* error) {
    auto v = root.getProperty(key, juce::var());
    if ((!v.isDouble() && !v.isInt()) || !std::isfinite((double)v)
        || (double)v < lo || (double)v > hi) {
        if (error) *error = juce::String::fromUTF8("Trường ") + key + juce::String::fromUTF8(" phải là số ")
                          + juce::String(lo) + ".." + juce::String(hi);
        return false;
    }
    return true;
}

bool SettingsStore::validate(const juce::var& root, juce::String* error) {
    auto fail = [&](const juce::String& why) { if (error) *error = why; return false; };
    if (!root.isObject()) return fail(juce::String::fromUTF8("Settings không phải object JSON"));
    auto* obj = root.getDynamicObject();
    if (obj == nullptr) return fail(juce::String::fromUTF8("Settings không phải object JSON"));
    // CI284/CI289: doc dang Main ghi 425 truong co dinh + dataFolderCount
    // ten thu muc + 9 truong/trace lich su. Khoi khung hinh
    // spec/tfFrameType (5) va khoi UiSettings/engine v0630 (84)
    // Main khong ghi: vang mat thi chap nhan (migrate dien mac
    // dinh khi nap/luu), co mat thi van kiem dung kieu/mien.
    auto optBool = [&](const juce::String& k) {
        return !obj->hasProperty(k) || boolIn(root, k, error); };
    auto optInt = [&](const juce::String& k, int lo, int hi) {
        return !obj->hasProperty(k) || intIn(root, k, lo, hi, error); };
    auto optDouble = [&](const juce::String& k, double lo, double hi) {
        return !obj->hasProperty(k) || doubleIn(root, k, lo, hi, error); };
    auto optString = [&](const juce::String& k, int maxLen, bool allowEmpty) {
        return !obj->hasProperty(k)
            || stringIn(root, k, maxLen, allowEmpty, error); };
    auto optOneOf = [&](const juce::String& k,
                        std::initializer_list<int> allowed) {
        return !obj->hasProperty(k) || intOneOf(root, k, allowed, error); };

    if (!intOneOf(root, "schemaVersion", {schemaVersion}, error)) return false;
    if (!intIn(root, "engines", 1, 4, error)) return false;
    if (!intIn(root, "oct", 1, 5, error)) return false;
    // Main ghi backend=5 khi Unknown (chua chon duong am thanh),
    // loadSettings de trong o backend; schema chan 5 thi doc dang
    // Main khong luu/nap duoc, mat configVersion/analysis* kem theo.
    if (!intIn(root, "backend", 1, 5, error)) return false;
    if (!intIn(root, "rate", 1, 3, error)) return false;
    if (!intIn(root, "buffer", 1, 4, error)) return false;
    if (!intIn(root, "sessionTraces", 0, CaptureStore::maxHistory, error)) return false;
    if (!intIn(root, "captureHistorySize", 0, CaptureStore::maxHistory, error)) return false;
    if ((int)root.getProperty("sessionTraces", -1)
        != (int)root.getProperty("captureHistorySize", -2))
        return fail(juce::String::fromUTF8("sessionTraces và captureHistorySize không khớp"));
    if (!stringIn(root, "sessionSavedAt", 64, false, error)) return false;
    if (!stringIn(root, "inputDeviceId", 512, true, error)) return false;
    if (!stringIn(root, "outputDeviceId", 512, true, error)) return false;
    if (!boolIn(root, "ioInTicked", error)) return false;
    if (!boolIn(root, "ioOutTicked", error)) return false;
    // ASIO/Driver v0630 giu nguyen so, khong bia backend/device id.
    if (!stringIn(root, "asioDriver", 512, true, error)) return false;
    if (!stringIn(root, "asioClsid", 512, true, error)) return false;
    if (!intOneOf(root, "asioPair", {0, 2, 4, 6}, error)) return false;
    if (!stringIn(root, "legacyDriver", 64, true, error)) return false;

    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        auto delay = root.getProperty("tfDelay" + s, juce::var());
        if ((!delay.isDouble() && !delay.isInt()) || !std::isfinite((double)delay)
            || (double)delay < -100.0 || (double)delay > 100.0)
            return fail(juce::String::fromUTF8("Trường tfDelay") + s + juce::String::fromUTF8(" phải là số -100..100 ms"));
        if (!intOneOf(root, "tfAvg" + s, {0, 1, 2, 4, 6, 8, 16, 32, 64}, error)) return false; // TF avg v0630/Main, 0=theo chung
        if (!intOneOf(root, "tfOct" + s, {3, 6, 12, 24, 48}, error)) return false;
        if (!intOneOf(root, "tfPhaseOct" + s, {3, 6, 12, 24, 48}, error)) return false;
        if (!intIn(root, "tfTopMode" + s, 0, 2, error)) return false;
        if (!root.getProperty("tfOn" + s, juce::var()).isBool())
            return fail(juce::String::fromUTF8("Trường tfOn") + s + juce::String::fromUTF8(" phải là true/false"));
        if (!intIn(root, "tfMeaCh" + s, 0, 7, error)) return false;
        if (!intIn(root, "tfRefCh" + s, 0, 7, error)) return false;
        if (!intOneOf(root, "specBands" + s, {3, 6, 12, 24, 48}, error)) return false;
        if (!stringIn(root, "tfDeviceId" + s, 512, true, error)) return false;
        if (!intIn(root, "specWeight" + s, 0, 4, error)) return false; // Z/A/C/InvA/InvC v0630
        if (!intIn(root, "specChan" + s, 0, 7, error)) return false; // In1..In8 v0630
        if (!intOneOf(root, "specAvg" + s, {-1, 1, 2, 4, 8, 16, 32, 64}, error)) return false;
        if (!intOneOf(root, "specFft" + s, {4096, 8192, 16384, 32768}, error)) return false;
        if (!stringIn(root, "captureMeta" + s, 1024, true, error)) return false;
        if (!stringIn(root, "tfName" + s, 64, false, error)) return false;
        if (!intIn(root, "tfColor" + s, 0, 3, error)) return false;
        if (!stringIn(root, "specName" + s, 64, true, error)) return false;
        if (!intIn(root, "specColor" + s, 0, 3, error)) return false;
        for (auto* key : {"captureMag", "captureHz", "capturePhase", "captureCoh"})
            if (!stringIn(root, juce::String(key) + s, 262144, true, error)) return false; // sweep full dai 8192 diem
        juce::String capError;
        if (!CaptureStore::validateFrameStrings(
                root.getProperty("captureMag" + s, "").toString(),
                root.getProperty("captureHz" + s, "").toString(),
                root.getProperty("capturePhase" + s, "").toString(),
                root.getProperty("captureCoh" + s, "").toString(), true, &capError))
            return fail("Capture engine " + s + ": " + capError);
    }

    // UI/preset/tab (run93): trang thai giao dien luu cung settings.
    if (!intIn(root, "uiMode", 0, 2, error)) return false;
    for (auto* key : {"uiTfView", "uiShowData", "uiShowCtrl", "uiShowTab",
                      "uiShowCommand", "uiShowMeters", "uiLightSkin"})
        if (!boolIn(root, key, error)) return false;
    if (!doubleIn(root, "uiDbTop", -140.0, 30.0, error)) return false;
    if (!doubleIn(root, "uiDbBottom", -140.0, 30.0, error)) return false;
    if ((double)root.getProperty("uiDbTop", 0) <= (double)root.getProperty("uiDbBottom", 0))
        return fail(juce::String::fromUTF8("uiDbTop phải lớn hơn uiDbBottom"));
    if (!doubleIn(root, "uiFMin", 10.0, 20000.0, error)) return false;
    if (!doubleIn(root, "uiFMax", 20.0, 40000.0, error)) return false;
    if ((double)root.getProperty("uiFMax", 0) <= (double)root.getProperty("uiFMin", 0) * 2.0)
        return fail(juce::String::fromUTF8("uiFMax phải lớn hơn 2 lần uiFMin"));
    // Dropdown khung theo Main: 1 Phase, 2 Magnitude, 5 RTA,
    // 6 Spectrograph; giu 0/3/4 cu de settings cu van nap duoc.
    for (int i = 0; i < 2; ++i)
        if (!optOneOf("specFrameType" + juce::String(i),
                      {0, 1, 2, 5, 6})) return false;
    if (!optOneOf("tfFrameType0", {0, 1, 2, 3, 4, 5, 6})) return false;
    // Dropdown khung Phase/Magnitude theo Main: 1 Phase, 2 Magnitude,
    // 5 RTA, 6 Spectrograph; giu 0/3 cu de settings cu van nap duoc.
    for (int i = 1; i < 3; ++i)
        if (!optOneOf("tfFrameType" + juce::String(i),
                      {0, 1, 2, 3, 5, 6})) return false;
    if (!intIn(root, "uiTabCount", 1, 9, error)) return false;
    if (!intIn(root, "uiActiveTab", 0, 8, error)) return false;
    if ((int)root.getProperty("uiActiveTab", 0) >= (int)root.getProperty("uiTabCount", 1))
        return fail(juce::String::fromUTF8("uiActiveTab vượt số tab"));
    for (int i = 0; i < 9; ++i) {
        juce::String s(i);
        if (!stringIn(root, "tabName" + s, 64, false, error)) return false;
        for (auto* key : {"tabTfView", "tabShowData", "tabShowCtrl"})
            if (!boolIn(root, juce::String(key) + s, error)) return false;
        if (!intIn(root, "tabMode" + s, 0, 2, error)) return false;
        for (auto* key : {"presetValid", "presetTfView", "presetShowData", "presetShowCtrl",
                          "presetShowTab", "presetShowCommand", "presetShowMeters", "presetLight"})
            if (!boolIn(root, juce::String(key) + s, error)) return false;
        if (!intIn(root, "presetMode" + s, 0, 2, error)) return false;
        if (!doubleIn(root, "presetDbTop" + s, -140.0, 30.0, error)) return false;
        if (!doubleIn(root, "presetDbBottom" + s, -140.0, 30.0, error)) return false;
        if ((double)root.getProperty("presetDbTop" + s, 0)
            <= (double)root.getProperty("presetDbBottom" + s, 0))
            return fail(juce::String::fromUTF8("presetDbTop") + s
                        + juce::String::fromUTF8(" phải lớn hơn presetDbBottom") + s);
        if (!doubleIn(root, "presetFMin" + s, 10.0, 20000.0, error)) return false;
        if (!doubleIn(root, "presetFMax" + s, 20.0, 40000.0, error)) return false;
        if ((double)root.getProperty("presetFMax" + s, 0)
            <= (double)root.getProperty("presetFMin" + s, 0) * 2.0)
            return fail(juce::String::fromUTF8("presetFMax") + s
                        + juce::String::fromUTF8(" phải lớn hơn 2 lần presetFMin") + s);
    }

    // Truong MainComponent::saveSettings ghi them ngoai schema cu
    // +144 co dinh + dataFolderN): thieu khoi nay settings Main ghi
    // bi validate tu choi vi thua truong, khong luu duoc.
    if (!boolIn(root, "suiteSpectrumV2", error)) return false;
    // Mask Generator: AudioEngine giu m&3 (0..3); UI chi dat 1/2/3,
    // mac dinh 3 = ca hai kenh. 0 van chap nhan de settings cu/nap
    // lai khong bi khoa cung (Main nap gm roi ghi lai nguyen gia tri).
    if (!intIn(root, "genOutputMask", 0, 3, error)) return false;
    // Generator settings: mac dinh -48, muc yeu cau toi 0 (RMS that
    // sau crest tinh o engine); nap settings luon ep tat phat.
    if (!intIn(root, "genType", 0, 7, error)) return false;
    if (!doubleIn(root, "genFreq", 10.0, 20000.0, error)) return false;
    if (!doubleIn(root, "genLevelDb", -60.0, 0.0, error)) return false;
    if (!intIn(root, "specEngines", 0, 4, error)) return false;
    if (!intIn(root, "tfEngines", 0, 4, error)) return false;
    if (!stringIn(root, "friendlyIn", 256, true, error)) return false;
    if (!stringIn(root, "friendlyOut", 256, true, error)) return false;
    if (!boolIn(root, "loopback", error)) return false;
    if (!intIn(root, "activeOutputPreset", 0, 8, error)) return false;
    for (int i = 0; i < 2; ++i) {
        juce::String s(i);
        if (!stringIn(root, "inChanName" + s, 256, true, error)) return false;
        if (!stringIn(root, "outChanName" + s, 256, true, error)) return false;
        // Khoang khop Main/ConfigSnapshot: Cal Offset -50..150 dB,
        // Trim ra clamp +-24 dB (clampTrimDb).
        if (!doubleIn(root, "calOffsetCh" + s, -50.0, 150.0, error)) return false;
        if (!doubleIn(root, "trimDb" + s, -24.0, 24.0, error)) return false;
        if (!boolIn(root, "inChanUse" + s, error)) return false;
        if (!boolIn(root, "outChanUse" + s, error)) return false;
    }
    for (int i = 0; i < 9; ++i) {
        juce::String s(i);
        if (!stringIn(root, "outputPreset" + s, 256, true, error)) return false;
        if (!stringIn(root, "configName" + s, 256, true, error)) return false;
        if (!boolIn(root, "configValid" + s, error)) return false;
        if (!intIn(root, "configMode" + s, 0, 2, error)) return false;
        if (!boolIn(root, "configTf" + s, error)) return false;
    }
    if (!boolIn(root, "showSpectroFrame", error)) return false;
    if (!boolIn(root, "showArchived", error)) return false;
    if (!doubleIn(root, "tfMagTop", -40.0, 40.0, error)) return false;
    if (!doubleIn(root, "tfMagBottom", -40.0, 40.0, error)) return false;
    if ((double)root.getProperty("tfMagTop", 0)
        <= (double)root.getProperty("tfMagBottom", 0))
        return fail(juce::String::fromUTF8("tfMagTop phải lớn hơn tfMagBottom"));
    for (int i = 0; i < 3; ++i)
        if (!boolIn(root, "tfSlotVisible" + juce::String(i), error)) return false;
    // Thu muc du lieu trace: Main nap kep 0..32, ten khong rong va
    // khong trung (newDataFolder chan ca hai); thieu/thua dataFolderN
    // so voi dataFolderCount bi bat o day + dem truong cuoi ham.
    if (!intIn(root, "dataFolderCount", 0, 32, error)) return false;
    const int dataFolderCount = (int)root.getProperty("dataFolderCount", 0);
    for (int i = 0; i < dataFolderCount; ++i) {
        juce::String s(i);
        if (!stringIn(root, "dataFolder" + s, 256, false, error)) return false;
        for (int j = 0; j < i; ++j)
            if (root.getProperty("dataFolder" + s, "").toString()
                == root.getProperty("dataFolder" + juce::String(j), "").toString())
                return fail(juce::String::fromUTF8("dataFolder") + s
                            + juce::String::fromUTF8(" trùng tên thư mục trước"));
    }
    for (int i = dataFolderCount; i < 32; ++i)
        if (obj->hasProperty("dataFolder" + juce::String(i)))
            return fail(juce::String::fromUTF8("Trường dataFolder")
                        + juce::String(i)
                        + juce::String::fromUTF8(" thừa ngoài dataFolderCount"));
    // Gan thu muc/archive cho tung trace (Main ghi du 32 o): -1 = chua
    // gan, con lai phai la chi so thu muc co that; o ngoai so trace
    // lich su phai la -1/false nhu Main ghi sau syncTraceMeta.
    const int histForTrace = (int)root.getProperty("captureHistorySize", 0);
    for (int i = 0; i < 32; ++i) {
        juce::String s(i);
        if (!intIn(root, "traceFolder" + s, -1, 31, error)) return false;
        if (!boolIn(root, "traceArchived" + s, error)) return false;
        const int folder = (int)root.getProperty("traceFolder" + s, -1);
        if (folder >= dataFolderCount)
            return fail(juce::String::fromUTF8("traceFolder") + s
                        + juce::String::fromUTF8(" trỏ tới thư mục không tồn tại"));
        if (i >= histForTrace
            && (folder != -1 || (bool)root.getProperty("traceArchived" + s, false)))
            return fail(juce::String::fromUTF8("traceFolder/traceArchived") + s
                        + juce::String::fromUTF8(" thừa ngoài số trace lịch sử"));
    }

    int hist = (int)root.getProperty("captureHistorySize", 0);
    for (int h = 0; h < CaptureStore::maxHistory; ++h) {
        juce::String s(h);
        if (h >= hist) {
            for (auto* key : {"histMag", "histHz", "histPhase", "histCoh", "histMeta", "histVisible",
                              "histKind", "histColour", "histOffset", "histDelayMs", "histStamp"})
                if (obj->hasProperty(juce::String(key) + s))
                    return fail(juce::String::fromUTF8("Trường lịch sử thừa ") + juce::String(key) + s);
            continue;
        }
        for (auto* key : {"histMag", "histHz", "histPhase", "histCoh"})
            if (!stringIn(root, juce::String(key) + s, 262144, false, error)) return false; // sweep full dai 8192 diem
        if (!stringIn(root, "histMeta" + s, 1024, true, error)) return false;
        if (!root.getProperty("histVisible" + s, juce::var()).isBool())
            return fail(juce::String::fromUTF8("Trường histVisible") + s + juce::String::fromUTF8(" phải là true/false"));
        // Loai/mau/offset capture (2026-12-28): Spectrum=0, TF=1.
        if (!intIn(root, "histKind" + s, 0, 1, error)) return false;
        if (!intIn(root, "histColour" + s, 0, CaptureStore::numColours - 1, error)) return false;
        if (!doubleIn(root, "histOffset" + s, -60.0, 60.0, error)) return false;
        {
            // Main/Capture ghi histDelayMs dang so hoac chuoi so,
            // histStamp dang chuoi hoac so (timestamp): nhan ca hai,
            // giu nguyen gia tri khi luu/nap.
            auto delayVar = root.getProperty("histDelayMs" + s, juce::var());
            const double delayVal = delayVar.isString()
                ? delayVar.toString().getDoubleValue() : (double)delayVar;
            const bool delayOk = delayVar.isVoid() // NaN ghi var rong
                || (delayVar.isString() && delayVar.toString().trim().isEmpty())
                || (delayVar.isDouble() || delayVar.isInt()
                    || (delayVar.isString()
                        && delayVar.toString().trim().isNotEmpty()
                        && delayVar.toString().containsOnly("0123456789+-.eE")))
                && std::isfinite(delayVal) && delayVal >= -100.0 && delayVal <= 100.0;
            if (!delayOk)
                return fail(juce::String::fromUTF8("Trường histDelayMs") + s
                            + juce::String::fromUTF8(" phải là số/chuỗi số -100..100"));
            auto stampVar = root.getProperty("histStamp" + s, juce::var());
            const bool stampOk = !obj->hasProperty("histStamp" + s)
                || (stampVar.isString()
                    && stampVar.toString().length() <= 64)
                || stampVar.isInt() || stampVar.isDouble();
            if (!stampOk)
                return fail(juce::String::fromUTF8("Trường histStamp") + s
                            + juce::String::fromUTF8(" phải là chuỗi ≤64 hoặc số"));
        }
        juce::String capError;
        if (!CaptureStore::validateFrameStrings(
                root.getProperty("histMag" + s, "").toString(),
                root.getProperty("histHz" + s, "").toString(),
                root.getProperty("histPhase" + s, "").toString(),
                root.getProperty("histCoh" + s, "").toString(), false, &capError))
            return fail(juce::String::fromUTF8("Lịch sử Capture ") + s + ": " + capError);
    }


    // Truong UiSettings/engine v0630: tuy chon nhu tren, co mat
    // thi kiem dung kieu/mien, vang mat migrate dien mac dinh.
    for (auto* key : {"uiGrid", "uiPeakHold", "uiShowAll", "uiMtw",
                      "uiPhaseUnwrap", "uiPhaseGd", "splMode"})
        if (!optBool(key)) return false;
    if (!optInt("uiTarget", 0, 2)) return false;
    if (!optDouble("uiCohBlank", 0.0, 100.0)) return false;
    if (!optInt("uiTfFreqMode", 0, 3)) return false;
    if (!optInt("splCombo", 0, 16)) return false;
    if (!optInt("legacyGenOut", 0, 16)) return false;
    if (!optInt("uiLinMode", 0, 16)) return false;
    if (!optInt("uiPhaseFrame", 0, 16)) return false;
    if (!optInt("uiMagFrame", 0, 16)) return false;
    if (!optInt("uiLeftCh", 0, 7)) return false;
    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        for (auto* key : {"tfInvert", "tfFollow", "specShow", "specFollow",
                          "specFftGlobal", "specAvgGlobal"})
            if (!optBool(juce::String(key) + s)) return false;
        if (!optInt("specSlot" + s, 0, 7)) return false;
    }

    if (!optInt("uiSpecType", 0, 16)) return false;
    if (!optDouble("uiUnwrapCenter", 0.0, 24000.0)) return false;
    if (!optDouble("uiGdRange", 0.0, 1000.0)) return false;
    if (!optInt("uiRtaColor", 0, 16)) return false;
    if (!optDouble("uiLineWidth", 0.0, 20.0)) return false;
    if (!optBool("uiLiveAvg")) return false;
    if (!optBool("uiWeakMode")) return false;
    if (!optString("legacySubMap", 16384, true)) return false;
    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        if (!optInt("tfFft" + s, 0, 65536)) return false;
        if (!optString("tfAvgType" + s, 64, true)) return false;
        if (!optString("tfPlot" + s, 64, true)) return false;
        if (!optInt("tfPhaseSmooth" + s, 0, 64)) return false;
        if (!optInt("tfMagSmooth" + s, 0, 64)) return false;
        if (!optString("tfWeighting" + s, 64, true)) return false;
        if (!optString("tfRefDeviceId" + s, 512, true)) return false;
        if (!optString("specDeviceName" + s, 512, true)) return false;
    }

    // Truong Analysis/Config tuy chon (ban Main/Cal/Settings/
    // Analysis ghi them): co mat thi dung kieu/mien, vang mat thi
    // ban cu van nap; giu nguyen khi luu/nap nhu field la hop le.
    if (obj->hasProperty("configVersion")
        && !intIn(root, "configVersion", 0, 1000000, error))
        return false;
    if (obj->hasProperty("analysisEnabled")
        && !boolIn(root, "analysisEnabled", error))
        return false;
    if (obj->hasProperty("analysisDeviceId")
        && !stringIn(root, "analysisDeviceId", 512, true, error))
        return false;
    // Main ghi ten/cal/use du 8 kenh vao; schema cu chi bat buoc
    // 0..1, kenh 2..7 co mat thi cung phai dung kieu/mien.
    for (int i = 2; i < 8; ++i) {
        juce::String s(i);
        if (obj->hasProperty("inChanName" + s)
            && !stringIn(root, "inChanName" + s, 256, true, error))
            return false;
        if (obj->hasProperty("calOffsetCh" + s)
            && !doubleIn(root, "calOffsetCh" + s, -50.0, 150.0, error))
            return false;
        if (obj->hasProperty("inChanUse" + s)
            && !boolIn(root, "inChanUse" + s, error))
            return false;
    }

    // Không thừa trường lạ: 285 schema cũ (31 gốc/UI/global + 9 tab x5
    // + 9 preset x13 + 23 trường/engine x4) + 140 trường cố định Main
    // ghi thêm (suite/genMask/genType/genFreq/genLevelDb/spec-tfEngines/
    // friendly/loopback/preset
    // ra + 6 trường kênh x2 + 5 trường outputPreset/config x9 +
    // spectro/archived/tfMag/tfSlotVisible/dataFolderCount +
    // traceFolder/traceArchived x32) + dataFolderCount tên thư mục
    // + 9 trường/trace lịch sử.
    // +2 truong global CaptureStore::writeTo: sessionTraces +
    // captureHistorySize (CI237: doc tot 538 = 512+2+2 thu muc+22 hist).
    // Field lạ (bản mới hơn/plugin ghi thêm) được GIỮ NGUYÊN khi
    // lưu/nạp theo chốt tương thích; mọi trường bắt buộc đã kiểm
    // riêng ở trên nên chỉ chặn THIẾU trường, không chặn thừa.
    // Trường động cũ thừa (hist/dataFolder ngoài count) vẫn bị
    // chặn ở các vòng kiểm phía trên, không hồi sinh dữ liệu cũ.
    int expected = 425 + dataFolderCount + 9 * hist; // CI289: dem lai 425
    if (obj->getProperties().size() < expected)
        return fail(juce::String::fromUTF8("Settings có ") + juce::String(obj->getProperties().size())
                    + juce::String::fromUTF8(" trường, schema yêu cầu tối thiểu ") + juce::String(expected));
    // Field lạ phải là dữ liệu JSON hữu hạn, giới hạn sâu/kích thước
    // để file hỏng/độc không làm phình bộ nhớ khi giữ nguyên.
    {
        int nodes = 0;
        std::function<bool(const juce::var&, int)> jsonOk =
            [&](const juce::var& v, int depth) -> bool {
                if (++nodes > 20000 || depth > 10) return false;
                if (v.isVoid() || v.isBool() || v.isInt() || v.isInt64())
                    return true;
                if (v.isDouble()) return std::isfinite((double)v);
                if (v.isString()) return v.toString().length() <= 1048576;
                if (v.isArray()) {
                    for (auto& e : *v.getArray())
                        if (!jsonOk(e, depth + 1)) return false;
                    return true;
                }
                if (v.isObject()) {
                    auto* o = v.getDynamicObject();
                    if (o == nullptr) return false;
                    auto& props = o->getProperties();
                    for (int i = 0; i < props.size(); ++i)
                        if (!jsonOk(props.getValueAt(i), depth + 1))
                            return false;
                    return true;
                }
                return false; // binary/method/native object: không giữ
            };
        if (!jsonOk(root, 0))
            return fail(juce::String::fromUTF8(
                "Settings chứa dữ liệu không phải JSON hữu hạn hoặc quá sâu/lớn"));
    }
    return true;
}


// Settings mặc định đầy đủ schema: nền cho chuyển đổi settings cũ và selftest.
static juce::var defaultSettings() {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("schemaVersion", SettingsStore::schemaVersion);
    obj->setProperty("engines", 1);
    obj->setProperty("oct", 1);
    obj->setProperty("backend", 4);
    obj->setProperty("rate", 2);
    obj->setProperty("buffer", 3);
    obj->setProperty("sessionSavedAt", "1970-01-01T00:00:00+07:00");
    obj->setProperty("inputDeviceId", "");
    obj->setProperty("outputDeviceId", "");
    obj->setProperty("ioInTicked", false);
    obj->setProperty("ioOutTicked", false);
    obj->setProperty("asioDriver", "");
    obj->setProperty("asioClsid", "");
    obj->setProperty("asioPair", 0);
    obj->setProperty("legacyDriver", "");
    // Mac dinh 226 truong Main ghi them: suiteSpectrumV2=false de
    // settings cu chuyen doi van qua nhanh chuan hoa Spectrum cua
    // Main (specBands=48/oct=1) lan nap dau; Main ghi true khi luu.
    // spec/tfEngines=1 khop engines mac dinh 1 (migrate tu engines
    // cu ghi de khi settings cu chua co hai truong nay).
    obj->setProperty("suiteSpectrumV2", false);
    obj->setProperty("genOutputMask", 3);
    obj->setProperty("genType", 0);
    obj->setProperty("genFreq", 1000.0);
    obj->setProperty("genLevelDb", -48.0);
    obj->setProperty("specEngines", 1);
    obj->setProperty("tfEngines", 1);
    obj->setProperty("friendlyIn", "");
    obj->setProperty("friendlyOut", "");
    obj->setProperty("loopback", false);
    obj->setProperty("activeOutputPreset", 0);
    for (int i = 0; i < 2; ++i) {
        juce::String s(i);
        obj->setProperty("inChanName" + s, i == 0 ? "Left" : "Right");
        obj->setProperty("outChanName" + s, i == 0 ? "Left" : "Right");
        obj->setProperty("calOffsetCh" + s, 0.0);
        obj->setProperty("trimDb" + s, 0.0);
        obj->setProperty("inChanUse" + s, true);
        obj->setProperty("outChanUse" + s, true);
    }
    for (int i = 0; i < 9; ++i) {
        juce::String s(i);
        obj->setProperty("outputPreset" + s, "");
        obj->setProperty("configName" + s, "");
        obj->setProperty("configValid" + s, false);
        obj->setProperty("configMode" + s, 0);
        obj->setProperty("configTf" + s, false);
    }
    obj->setProperty("showSpectroFrame", false);
    obj->setProperty("showArchived", false);
    obj->setProperty("tfMagTop", 18.0);
    obj->setProperty("tfMagBottom", -18.0);
    for (int i = 0; i < 3; ++i)
        obj->setProperty("tfSlotVisible" + juce::String(i), true);
    obj->setProperty("dataFolderCount", 0); // chua co dataFolderN nao
    for (int i = 0; i < 32; ++i) {
        juce::String s(i);
        obj->setProperty("traceFolder" + s, -1);
        obj->setProperty("traceArchived" + s, false);
    }
    obj->setProperty("uiMode", 0);
    obj->setProperty("uiTfView", false);
    obj->setProperty("uiShowData", true);
    obj->setProperty("uiShowCtrl", true);
    obj->setProperty("uiShowTab", true);
    obj->setProperty("uiShowCommand", true);
    obj->setProperty("uiShowMeters", true);
    obj->setProperty("uiLightSkin", false);
    obj->setProperty("uiDbTop", -12.0);
    obj->setProperty("uiDbBottom", -96.0);
    obj->setProperty("uiFMin", 20.0);
    obj->setProperty("uiFMax", 20000.0);
    obj->setProperty("specFrameType0", 0); obj->setProperty("specFrameType1", 1);
    obj->setProperty("tfFrameType0", 0); obj->setProperty("tfFrameType1", 1); obj->setProperty("tfFrameType2", 2);
    obj->setProperty("uiTabCount", 1);
    obj->setProperty("uiActiveTab", 0);
    for (int i = 0; i < 9; ++i) {
        juce::String s(i);
        obj->setProperty("tabName" + s, i == 0 ? juce::String("Default Tab")
                                               : "Tab " + juce::String(i + 1));
        obj->setProperty("tabTfView" + s, false);
        obj->setProperty("tabShowData" + s, true);
        obj->setProperty("tabShowCtrl" + s, true);
        obj->setProperty("tabMode" + s, 0);
        obj->setProperty("presetValid" + s, false);
        obj->setProperty("presetTfView" + s, false);
        obj->setProperty("presetShowData" + s, true);
        obj->setProperty("presetShowCtrl" + s, true);
        obj->setProperty("presetShowTab" + s, true);
        obj->setProperty("presetShowCommand" + s, true);
        obj->setProperty("presetShowMeters" + s, true);
        obj->setProperty("presetLight" + s, false);
        obj->setProperty("presetMode" + s, 0);
        obj->setProperty("presetDbTop" + s, -12.0);
        obj->setProperty("presetDbBottom" + s, -96.0);
        obj->setProperty("presetFMin" + s, 20.0);
        obj->setProperty("presetFMax" + s, 20000.0);
    }
    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        obj->setProperty("tfDelay" + s, 0.0);
        obj->setProperty("tfAvg" + s, 16);
        obj->setProperty("tfOct" + s, 6);
        obj->setProperty("tfPhaseOct" + s, 12);
        obj->setProperty("tfTopMode" + s, 0);
        obj->setProperty("tfOn" + s, true);
        obj->setProperty("tfMeaCh" + s, 0);
        obj->setProperty("tfRefCh" + s, 1);
        obj->setProperty("specBands" + s, 48);
        obj->setProperty("tfDeviceId" + s, "");
        obj->setProperty("specWeight" + s, 0);
        obj->setProperty("specChan" + s, 0);
        obj->setProperty("specAvg" + s, 4);
        obj->setProperty("specFft" + s, 8192);
        obj->setProperty("tfName" + s, "TF" + juce::String(i + 1));
        obj->setProperty("tfColor" + s, i);
        obj->setProperty("specName" + s, "TF" + juce::String(i + 1) + " Spectrum");
        obj->setProperty("specColor" + s, i);
    }
    for (auto* key : {"uiGrid", "uiPeakHold", "uiShowAll", "uiMtw",
                      "uiPhaseUnwrap", "uiPhaseGd", "splMode"})
        obj->setProperty(key, false);
    obj->setProperty("uiTarget", 0);
    obj->setProperty("uiCohBlank", 0.0);
    obj->setProperty("uiTfFreqMode", 0);
    obj->setProperty("splCombo", 0);
    obj->setProperty("legacyGenOut", 0);
    obj->setProperty("uiLinMode", 0);
    obj->setProperty("uiPhaseFrame", 0);
    obj->setProperty("uiMagFrame", 0);
    obj->setProperty("uiLeftCh", 0);
    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        for (auto* key : {"tfInvert", "tfFollow", "specShow", "specFollow",
                          "specFftGlobal", "specAvgGlobal"})
            obj->setProperty(juce::String(key) + s,
                             juce::String(key).startsWith("spec"));
        obj->setProperty("specSlot" + s, i);
    }
    obj->setProperty("uiSpecType", 0);
    obj->setProperty("uiUnwrapCenter", 0.0);
    obj->setProperty("uiGdRange", 0.0);
    obj->setProperty("uiRtaColor", 0);
    obj->setProperty("uiLineWidth", 0.0);
    obj->setProperty("uiLiveAvg", false);
    obj->setProperty("uiWeakMode", false);
    obj->setProperty("legacySubMap", "");
    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        obj->setProperty("tfFft" + s, 0);
        obj->setProperty("tfAvgType" + s, "");
        obj->setProperty("tfPlot" + s, "");
        obj->setProperty("tfPhaseSmooth" + s, 0);
        obj->setProperty("tfMagSmooth" + s, 0);
        obj->setProperty("tfWeighting" + s, "");
        obj->setProperty("tfRefDeviceId" + s, "");
        obj->setProperty("specDeviceName" + s, "");
    }
    CaptureStore empty;
    empty.writeTo(*obj); // capture rỗng + sessionTraces/captureHistorySize = 0
    return juce::var(obj);
}


namespace {
// Sao chep sau var JSON: juce::var chia se DynamicObject/Array theo
// tham chieu, gan thang thi ban migrate va ban cu dung chung object
// long nhau, sua ben nay tron sang ben kia. Scalar giu nguyen kieu.
juce::var cloneVarDeep(const juce::var& v, int depth = 0) {
    if (depth > 64) return juce::var();
    if (v.isObject()) {
        auto* src = v.getDynamicObject();
        if (src == nullptr) return v;
        auto* obj = new juce::DynamicObject();
        auto& props = src->getProperties();
        for (int i = 0; i < props.size(); ++i)
            obj->setProperty(props.getName(i),
                             cloneVarDeep(props.getValueAt(i), depth + 1));
        return juce::var(obj);
    }
    if (v.isArray()) {
        juce::Array<juce::var> arr;
        for (auto& e : *v.getArray()) arr.add(cloneVarDeep(e, depth + 1));
        return juce::var(arr);
    }
    return v;
}
// Doc key=value txt v0630: dong sai/thieu dau = bi bo qua, khoa trung
// lay gia tri sau cung nhu Load-UiSettings v0630.
std::map<juce::String, juce::String> legacyKv(const juce::String& text) {
    std::map<juce::String, juce::String> kv;
    for (auto line : juce::StringArray::fromLines(text)) {
        const int eq = line.indexOfChar('=');
        if (eq > 0)
            kv[line.substring(0, eq).trim()] = line.substring(eq + 1).trim();
    }
    return kv;
}
bool legacyNum(const std::map<juce::String, juce::String>& kv,
               const char* key, double& value) {
    auto it = kv.find(key);
    if (it == kv.end() || it->second.isEmpty()) return false;
    // Cua an toan khi nap (CI279): chuoi so khong lo (Cal hang nghin
    // chu so/exponent khung) chan truoc getDoubleValue, khong quet/
    // tran thanh inf roi kep/giu gia tri sai; so legacy that ngan.
    if (it->second.length() > 64) return false;
    const auto s = it->second.replace(",", ".");
    // Kiem toan chuoi la so (dau, chu so, mot dau cham, exponent
    // nho), khong lay tien to nhu getDoubleValue ("94.5abc"/"1e999").
    int i = 0;
    if (s[i] == '-' || s[i] == '+') ++i;
    bool digit = false; int digits = 0;
    while (i < s.length() && juce::CharacterFunctions::isDigit(s[i])) {
        digit = true; ++digits; ++i;
    }
    if (i < s.length() && s[i] == '.') {
        ++i;
        while (i < s.length()
               && juce::CharacterFunctions::isDigit(s[i])) {
            digit = true; ++digits; ++i;
        }
    }
    if (!digit || digits > 18) return false;
    if (i < s.length() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < s.length() && (s[i] == '-' || s[i] == '+')) ++i;
        bool expDigit = false; int expVal = 0;
        while (i < s.length()
               && juce::CharacterFunctions::isDigit(s[i])) {
            expDigit = true;
            expVal = expVal * 10 + (s[i] - '0');
            if (expVal > 308) return false;
            ++i;
        }
        if (!expDigit) return false;
    }
    if (i != s.length()) return false;
    value = s.getDoubleValue();
    return std::isfinite(value);
}
int legacyOct(const juce::String& s, int fallback) {
    for (int v : {3, 6, 12, 24, 48})
        if (s.contains("1/" + juce::String(v))) return v;
    return fallback;
}
juce::StringArray legacySplit(const juce::String& s, char sep) {
    juce::StringArray out;
    int start = 0;
    for (int i = 0; i <= s.length(); ++i)
        if (i == s.length() || s[i] == sep) {
            out.add(s.substring(start, i));
            start = i + 1;
        }
    return out;
}
} // namespace

bool SettingsStore::importLegacyV0630(const juce::String& uiText,
                                      const juce::String& tfEnginesText,
                                      const juce::String& specEnginesText,
                                      const juce::String& ioText,
                                      juce::var& out, juce::String* error) {
    // Transactional (CI277 settings): dung ban ung vien local, chi
    // gan out khi nap thanh cong. Nap file loi khong duoc ghi de
    // trang thai hien tai cua caller (Data Bar/duong dan du an).
    juce::var working = defaultSettings();
    auto* obj = working.getDynamicObject();
    if (obj == nullptr) return false;
    auto set = [&](const juce::String& key, const juce::var& value) {
        obj->setProperty(key, value);
    };
    // --- UiSettings (NghiaRTA-settings.txt) ---
    const auto ui = legacyKv(uiText);
    double v = 0;
    if (ui.count("View")) set("uiTfView", ui.at("View") == "TF");
    if (ui.count("Skin")) set("uiLightSkin", ui.at("Skin") == "Light");
    if (legacyNum(ui, "GenType", v) && v >= 0 && v <= 7 && v != 4)
        set("genType", (int)v);
    if (legacyNum(ui, "GenLevel", v) && v >= -60 && v <= 0)
        set("genLevelDb", v);
    if (legacyNum(ui, "FreqMin", v) && v >= 10 && v <= 20000)
        set("uiFMin", v);
    if (legacyNum(ui, "FreqMax", v) && v >= 20 && v <= 40000)
        set("uiFMax", v);
    if (legacyNum(ui, "DbTop", v) && v >= -140 && v <= 30) set("uiDbTop", v);
    if (legacyNum(ui, "DbBot", v) && v >= -140 && v <= 30)
        set("uiDbBottom", v);
    if (legacyNum(ui, "MagTop", v) && v >= -40 && v <= 40)
        set("tfMagTop", v);
    // Oct v0630 "1/6 Oct" -> so band/oct schema {3,6,12,24,48}.
    if (ui.count("OctMag"))
        for (int i = 0; i < 4; ++i)
            set("tfOct" + juce::String(i), legacyOct(ui.at("OctMag"), 6));
    if (ui.count("OctPhase"))
        for (int i = 0; i < 4; ++i)
            set("tfPhaseOct" + juce::String(i),
                legacyOct(ui.at("OctPhase"), 12));
    if (ui.count("OctSpec"))
        for (int i = 0; i < 4; ++i)
            set("specBands" + juce::String(i), legacyOct(ui.at("OctSpec"), 48));
    if (legacyNum(ui, "TfAvg", v)
        && (v == 2 || v == 4 || v == 6 || v == 8 || v == 16 || v == 32))
        for (int i = 0; i < 4; ++i) set("tfAvg" + juce::String(i), (int)v);
    auto uiInt = [&](const char* key, const char* field, int lo, int hi) {
        double x = 0;
        if (legacyNum(ui, key, x) && x >= lo && x <= hi && x == (int)x)
            set(field, (int)x);
    };
    auto uiBool = [&](const char* key, const char* field) {
        if (ui.count(key)) set(field, ui.at(key) == "1");
    };
    uiInt("LinMode", "uiLinMode", 0, 16);
    uiInt("PhaseFrame", "uiPhaseFrame", 0, 16);
    uiInt("MagFrame", "uiMagFrame", 0, 16);
    if (ui.count("LeftCh"))
        set("uiLeftCh", ui.at("LeftCh") == "Right" ? 1 : 0);
    if (legacyNum(ui, "Fft", v) && (v == 4096 || v == 8192 || v == 16384))
        for (int i = 0; i < 4; ++i) set("specFft" + juce::String(i), (int)v);
    if (legacyNum(ui, "SpecAvg", v)
        && (v == -1 || v == 1 || v == 2 || v == 4 || v == 8 || v == 16
            || v == 32))
        for (int i = 0; i < 4; ++i) set("specAvg" + juce::String(i), (int)v);
    if (ui.count("Weight")) {
        const auto w = ui.at("Weight");
        const int wi = w == "A" ? 1 : w == "C" ? 2 : w == "InvA" ? 3
                     : w == "InvC" ? 4 : 0;
        for (int i = 0; i < 4; ++i) set("specWeight" + juce::String(i), wi);
    }
    uiInt("GenOut", "legacyGenOut", 0, 16);
    uiBool("SplMode", "splMode");
    uiInt("SplCombo", "splCombo", 0, 16);
    uiBool("Grid", "uiGrid");
    uiInt("Target", "uiTarget", 0, 2);
    uiBool("PeakHold", "uiPeakHold");
    uiBool("ShowAll", "uiShowAll");
    if (legacyNum(ui, "CohBlank", v) && v >= 0 && v <= 100)
        set("uiCohBlank", v);
    uiBool("Mtw", "uiMtw");
    uiInt("TfFreqMode", "uiTfFreqMode", 0, 3);
    uiBool("PhaseUnwrap", "uiPhaseUnwrap");
    uiBool("PhaseGd", "uiPhaseGd");
    uiInt("SpecType", "uiSpecType", 0, 16);
    if (legacyNum(ui, "UnwrapCenter", v) && v >= 0 && v <= 24000)
        set("uiUnwrapCenter", v);
    if (legacyNum(ui, "GdRange", v) && v >= 0 && v <= 1000)
        set("uiGdRange", v);
    uiInt("RtaColor", "uiRtaColor", 0, 16);
    if (legacyNum(ui, "LineWidth", v) && v >= 0 && v <= 20)
        set("uiLineWidth", v);
    uiBool("LiveAvg", "uiLiveAvg");
    uiBool("WeakMode", "uiWeakMode");
    {
        juce::String sub;
        for (auto& entry : ui)
            if (entry.first.startsWith("SubMap"))
                sub += entry.first + "=" + entry.second + "\n";
        if (sub.isNotEmpty()) set("legacySubMap", sub.substring(0, 16384));
    }
    // --- TF engines (NghiaRTA-tf-engines.txt) ---
    int tfCount = 0;
    for (auto line : juce::StringArray::fromLines(tfEnginesText)) {
        line = line.trim();
        if (line.isEmpty() || line.startsWith("Sel=")) continue;
        const auto p = legacySplit(line, ';');
        if (p.size() < 6 || tfCount >= 4) continue;
        const auto name = p[0].trim().substring(0, 24).trim();
        const auto mea = p[1].trim(), ref = p[2].trim();
        if (name.isEmpty()
            || (mea != "Left" && mea != "Right")
            || (ref != "Left" && ref != "Right") || mea == ref)
            continue;
        bool dup = false;
        for (int i = 0; i < tfCount; ++i)
            if (working.getProperty("tfName" + juce::String(i), "")
                    .toString().equalsIgnoreCase(name))
                dup = true;
        if (dup) continue;
        const juce::String s(tfCount);
        set("tfName" + s, name);
        set("tfMeaCh" + s, mea == "Right" ? 1 : 0);
        set("tfRefCh" + s, ref == "Right" ? 1 : 0);
        const int col = p[3].trim().getIntValue();
        set("tfColor" + s, col >= 0 && col <= 3 ? col : tfCount % 4);
        // Delay v0630 -100..100, schema C++ -5..15: kep, ghi ro gioi han.
        set("tfDelay" + s,
            juce::jlimit(-100.0, 100.0,
                         p[4].trim().replace(",", ".").getDoubleValue()));
        set("tfOn" + s, false); // nap lai khong tu Run nhu v0630 Use=false
        if (p.size() >= 7) set("tfDeviceId" + s, p[6].trim());
        if (p.size() >= 8) set("tfRefDeviceId" + s, p[7].trim().substring(0, 512));
        if (p.size() >= 17) {
            const int fft = p[9].trim().getIntValue();
            if (fft >= 0 && fft <= 65536) set("tfFft" + s, fft);
            set("tfAvgType" + s, p[10].trim().substring(0, 64));
            set("tfPlot" + s, p[11].trim().substring(0, 64));
            set("tfInvert" + s, p[12].trim() == "1");
            const int ps = p[13].trim().getIntValue();
            if (ps >= 0 && ps <= 64) set("tfPhaseSmooth" + s, ps);
            const int ms = p[14].trim().getIntValue();
            if (ms >= 0 && ms <= 64) set("tfMagSmooth" + s, ms);
            set("tfWeighting" + s, p[15].trim().substring(0, 64));
            set("tfFollow" + s, p[16].trim() == "1");
        }
        if (p.size() >= 9) {
            const int av = p[8].trim().getIntValue();
            if (av == 2 || av == 4 || av == 6 || av == 8 || av == 16
                || av == 32)
                set("tfAvg" + s, av);
        }
        ++tfCount;
    }
    if (tfCount > 0) set("tfEngines", tfCount);
    // --- Spectrum engines (NghiaRTA-spectrum-engines.txt) ---
    const auto specKv = legacyKv(specEnginesText);
    int specCount = 0;
    for (auto line : juce::StringArray::fromLines(specEnginesText)) {
        line = line.trim();
        if (line.isEmpty() || line.containsChar('=')) continue;
        const auto p = legacySplit(line, ';');
        if (p.size() < 4 || specCount >= 4) continue;
        const auto name = p[0].trim().substring(0, 24).trim();
        const auto ch = p[2].trim();
        int chan = -1;
        if (ch == "Left") chan = 0;
        else if (ch == "Right") chan = 1;
        else if (ch.startsWith("In "))
            chan = ch.substring(3).trim().getIntValue() - 1;
        if (name.isEmpty() || chan < 0 || chan > 7) continue;
        bool dup = false;
        for (int i = 0; i < specCount; ++i)
            if (working.getProperty("specName" + juce::String(i), "")
                    .toString().equalsIgnoreCase(name))
                dup = true;
        if (dup) continue;
        const juce::String s(specCount);
        set("specName" + s, name);
        set("specChan" + s, chan);
        const int col = p[3].trim().getIntValue();
        set("specColor" + s, col >= 0 && col <= 3 ? col : specCount % 4);
        set("specDeviceName" + s, p[1].trim().substring(0, 512));
        if (p.size() >= 6) set("specShow" + s, p[5].trim() != "0");
        if (p.size() >= 7) {
            const int slot = p[6].trim().getIntValue();
            if (slot >= 0 && slot <= 7) set("specSlot" + s, slot);
        }
        if (p.size() >= 13) {
            const int fft = p[7].trim().getIntValue();
            if (fft == 4096 || fft == 8192 || fft == 16384)
                set("specFft" + s, fft);
            const int av = p[9].trim().getIntValue();
            if (av == -1 || av == 1 || av == 2 || av == 4 || av == 8
                || av == 16 || av == 32)
                set("specAvg" + s, av); // giu dung so v0630, khong lam tron
            const auto w = p[11].trim();
            set("specWeight" + s, w == "A" ? 1 : w == "C" ? 2
                                  : w == "InvA" ? 3 : w == "InvC" ? 4 : 0);
            set("specFftGlobal" + s, p[8].trim() != "0");
            set("specAvgGlobal" + s, p[10].trim() != "0");
            set("specFollow" + s, p[12].trim() != "0");
        }
        ++specCount;
    }
    if (specCount > 0) set("specEngines", specCount);
    if (legacyNum(specKv, "GlobalFft", v)
        && (v == 4096 || v == 8192 || v == 16384))
        for (int i = 0; i < 4; ++i) set("specFft" + juce::String(i), (int)v);
    set("engines", juce::jmax(1, juce::jmax(tfCount, specCount)));
    // --- I-O (NghiaRTA-io.txt + NghiaRTA-config.txt) ---
    const auto io = legacyKv(ioText);
    if (io.count("Friendly") && io.at("Friendly").isNotEmpty())
        set("friendlyIn", io.at("Friendly").substring(0, 256));
    if (io.count("In") && io.at("In").isNotEmpty())
        set("friendlyIn", io.at("In").substring(0, 256));
    if (io.count("Out") && io.at("Out").isNotEmpty())
        set("friendlyOut", io.at("Out").substring(0, 256));
    if (io.count("InWasapiId"))
        set("inputDeviceId", io.at("InWasapiId").substring(0, 512));
    if (io.count("OutWasapiId"))
        set("outputDeviceId", io.at("OutWasapiId").substring(0, 512));
    if (io.count("Use")) set("ioInTicked", io.at("Use") == "1");
    if (legacyNum(io, "Cal", v) && v >= -50 && v <= 150) {
        set("calOffsetCh0", v);
        set("calOffsetCh1", v);
    }
    if (io.count("AsioDriver"))
        set("asioDriver", io.at("AsioDriver").substring(0, 512));
    if (io.count("AsioClsid"))
        set("asioClsid", io.at("AsioClsid").substring(0, 512));
    if (legacyNum(io, "AsioPair", v)
        && (v == 0 || v == 2 || v == 4 || v == 6))
        set("asioPair", (int)v);
    if (io.count("Driver"))
        set("legacyDriver", io.at("Driver").substring(0, 64));
    // Khong tu Run/phat o day; Main doc asio*/legacyDriver khi khai I-O.
    // Quan he thang do legacy rac (DbTop<=DbBot, FreqMax<=2*FreqMin,
    // MagTop<=MagBot mac dinh) ve mac dinh thay vi lam ca ban nap
    // that bai: doc dang Main+legacy phai doc dung mac dinh, khong loi.
    if ((double)working.getProperty("uiDbTop", 0)
        <= (double)working.getProperty("uiDbBottom", 0)) {
        set("uiDbTop", -12.0); set("uiDbBottom", -96.0);
    }
    if ((double)working.getProperty("uiFMax", 0)
        <= (double)working.getProperty("uiFMin", 0) * 2.0) {
        set("uiFMin", 20.0); set("uiFMax", 20000.0);
    }
    if ((double)working.getProperty("tfMagTop", 0)
        <= (double)working.getProperty("tfMagBottom", 0)) {
        set("tfMagTop", 18.0); set("tfMagBottom", -18.0);
    }
    if (!validate(working, error)) return false;
    out = working;
    return true;
}

bool SettingsStore::migrateLegacy(const juce::var& root, juce::var& out, juce::String* error) {
    if (!root.isObject() || root.getDynamicObject() == nullptr) {
        if (error) *error = juce::String::fromUTF8("Settings cũ không phải object JSON");
        return false;
    }
    auto version = root.getProperty("schemaVersion", juce::var());
    // Ban cu schemaVersion thieu/0..hien tai deu chuyen doi duoc;
    // ban moi hon (lon hon schema hien tai) moi tu choi, khong nap
    // roi ghi de mat truong chua hieu.
    if (!version.isVoid()
        && (!version.isInt() || (int)version < 0
            || (int)version > schemaVersion)) {
        if (error) *error = juce::String::fromUTF8("schemaVersion không hỗ trợ chuyển đổi");
        return false;
    }
    // Giữ nguyên mọi giá trị cũ, chỉ điền mặc định cho trường còn thiếu.
    // Sao chep sau: object long nhau cua ban cu khong dung chung voi
    // ban migrate, sua ban moi khong tron nguoc vao ban cu.
    auto* obj = new juce::DynamicObject();
    auto& props = root.getDynamicObject()->getProperties();
    for (int i = 0; i < props.size(); ++i)
        obj->setProperty(props.getName(i), cloneVarDeep(props.getValueAt(i)));
    obj->setProperty("schemaVersion", schemaVersion);
    // Cap dem Capture ghi cung mot so o hai khoa: ban cu thieu mot
    // phia thi lay phia con lai, khong dien mac dinh 0 lam lech cap
    // roi validate tu choi ca doc du gia tri cu van dung.
    if (!obj->hasProperty("sessionTraces")
        && obj->hasProperty("captureHistorySize"))
        obj->setProperty("sessionTraces",
                         obj->getProperty("captureHistorySize"));
    if (!obj->hasProperty("captureHistorySize")
        && obj->hasProperty("sessionTraces"))
        obj->setProperty("captureHistorySize",
                         obj->getProperty("sessionTraces"));
    // Ban cu thieu uiTabCount nhung da co uiActiveTab: so tab toi
    // thieu phai chua tab dang mo, khong dien mac dinh 1 lam
    // uiActiveTab vuot so tab.
    if (!obj->hasProperty("uiTabCount")
        && obj->hasProperty("uiActiveTab")) {
        auto active = obj->getProperty("uiActiveTab");
        if (active.isInt())
            obj->setProperty("uiTabCount",
                             juce::jlimit(1, 9, (int)active + 1));
    }
    auto defaults = defaultSettings();
    auto& defProps = defaults.getDynamicObject()->getProperties();
    for (int i = 0; i < defProps.size(); ++i)
        if (!obj->hasProperty(defProps.getName(i)))
            obj->setProperty(defProps.getName(i),
                             cloneVarDeep(defProps.getValueAt(i)));
    // Settings cu chua co tick I-O: da co id thiet bi = da khai tu
    // truoc, mo I-O tick san + hien cong; chua co id thi chua tick.
    if (!root.getDynamicObject()->hasProperty("ioInTicked"))
        obj->setProperty("ioInTicked",
            obj->getProperty("inputDeviceId").toString().isNotEmpty());
    if (!root.getDynamicObject()->hasProperty("ioOutTicked"))
        obj->setProperty("ioOutTicked",
            obj->getProperty("outputDeviceId").toString().isNotEmpty());
    // Settings cu chua tach Spectrum/TF engine: ca hai lay tu engines
    // cu (Main nap cung fallback legacy nay); chi dien truong thieu,
    // truong da co giu nguyen ke ca khi lech engines. engines sai
    // khoang thi validate cuoi ham tu choi nhu truoc.
    if (!root.getDynamicObject()->hasProperty("specEngines"))
        obj->setProperty("specEngines", obj->getProperty("engines"));
    if (!root.getDynamicObject()->hasProperty("tfEngines"))
        obj->setProperty("tfEngines", obj->getProperty("engines"));
    // Settings cu co dataFolderN nhung chua co dataFolderCount: dem
    // day lien tuc tu 0; thua dut quang (co dataFolder2 thieu
    // dataFolder1) van bi dem truong o validate tu choi.
    if (!root.getDynamicObject()->hasProperty("dataFolderCount")) {
        int folders = 0;
        while (obj->hasProperty("dataFolder" + juce::String(folders)))
            ++folders;
        obj->setProperty("dataFolderCount", folders);
    }
    // Con lai cua 226 truong Main (suite=false, genMask=3, friendly
    // rong, kenh Left/Right + cal/trim 0 + use, preset/config rong,
    // tfMag 18/-18, tfSlotVisible, traceFolder=-1/traceArchived=false)
    // da duoc vong dien mac dinh o tren xu ly.
    // Settings cu chua tach Capture Spectrum/TF: capture cu deu la TF,
    // mau theo thu tu, offset 0 — giu nguyen du lieu, khong bao corrupt.
    int histN = juce::jlimit(0, CaptureStore::maxHistory,
                             (int)obj->getProperty("captureHistorySize"));
    for (int h = 0; h < histN; ++h) {
        juce::String hs(h);
        if (!obj->hasProperty("histKind" + hs))
            obj->setProperty("histKind" + hs, CaptureStore::kindTF);
        if (!obj->hasProperty("histColour" + hs))
            obj->setProperty("histColour" + hs, h % CaptureStore::numColours);
        if (!obj->hasProperty("histOffset" + hs))
            obj->setProperty("histOffset" + hs, 0.0);
        if (!obj->hasProperty("histDelayMs" + hs))
            obj->setProperty("histDelayMs" + hs, 0.0);
        if (!obj->hasProperty("histStamp" + hs))
            obj->setProperty("histStamp" + hs, "");
        if (!obj->hasProperty("histMeta" + hs))
            obj->setProperty("histMeta" + hs, "");
        if (!obj->hasProperty("histVisible" + hs))
            obj->setProperty("histVisible" + hs, true);
    }
    // Doc dang Main+legacy: quan he thang do rac ve mac dinh nhu
    // importLegacyV0630, khong lam ca doc bi tu choi khi nap.
    auto numProp = [&](const char* key) {
        auto v = obj->getProperty(key);
        return (v.isDouble() || v.isInt()) && std::isfinite((double)v)
                   ? (double)v : 0.0;
    };
    if (numProp("uiDbTop") <= numProp("uiDbBottom")) {
        obj->setProperty("uiDbTop", -12.0);
        obj->setProperty("uiDbBottom", -96.0);
    }
    if (numProp("uiFMax") <= numProp("uiFMin") * 2.0) {
        obj->setProperty("uiFMin", 20.0);
        obj->setProperty("uiFMax", 20000.0);
    }
    if (numProp("tfMagTop") <= numProp("tfMagBottom")) {
        obj->setProperty("tfMagTop", 18.0);
        obj->setProperty("tfMagBottom", -18.0);
    }
    for (int i = 0; i < 9; ++i) {
        const juce::String s(i);
        if (numProp(("presetDbTop" + s).toUTF8().getAddress())
            <= numProp(("presetDbBottom" + s).toUTF8().getAddress())) {
            obj->setProperty("presetDbTop" + s, -12.0);
            obj->setProperty("presetDbBottom" + s, -96.0);
        }
        if (numProp(("presetFMax" + s).toUTF8().getAddress())
            <= numProp(("presetFMin" + s).toUTF8().getAddress()) * 2.0) {
            obj->setProperty("presetFMin" + s, 20.0);
            obj->setProperty("presetFMax" + s, 20000.0);
        }
    }
    // Transactional (CI277 settings): validate ban ung vien truoc,
    // chi gan out khi thanh cong. Khoi phuc tu file loi khong duoc
    // ghi de trang thai hien tai (Data Bar/duong dan du an).
    juce::var candidate(obj);
    if (!validate(candidate, error)) return false;
    out = candidate;
    return true;
}

// Hợp lệ trực tiếp hoặc chuyển đổi được từ settings cũ.
static bool usableSettings(const juce::var& root, juce::var* usable = nullptr) {
    if (SettingsStore::validate(root)) { if (usable) *usable = root; return true; }
    juce::var migrated;
    if (SettingsStore::migrateLegacy(root, migrated)) {
        if (usable) *usable = migrated;
        return true;
    }
    return false;
}

// File tạm tên duy nhất cạnh file đích: hai lần lưu đồng thời (hoặc file
// tạm sót từ lần chạy trước) không giẫm lên nhau như tên cố định cũ.
static juce::File uniqueTmpSibling(const juce::File& target, const char* tag) {
    static std::atomic<unsigned long long> counter{0};
    for (int attempt = 0; attempt < 32; ++attempt) {
        auto name = target.getFileNameWithoutExtension() + ".tmp-" + tag + "-"
                  + juce::String(juce::Time::currentTimeMillis()) + "-"
                  + juce::String((juce::int64)counter.fetch_add(1)) + "-"
                  + juce::String(juce::Random().nextInt()) + ".json";
        auto f = target.getSiblingFile(name);
        if (!f.exists()) return f;
    }
    return {};
}

static bool writeTextVerified(const juce::File& file, const juce::String& text) {
    return file.replaceWithText(text) && file.existsAsFile()
        && file.loadFileAsString() == text;
}

// Move đè file đích rồi đọc lại đối chiếu; đích là thư mục thì từ chối
// ngay, không đụng gì. Move lỗi: file đích cũ giữ nguyên (REPLACE_EXISTING).
static bool moveVerified(const juce::File& tmp, const juce::File& target,
                         const juce::String& expectedText) {
    if (target.exists() && !target.existsAsFile()) return false;
    if (!tmp.moveFileTo(target)) return false;
    return target.existsAsFile() && target.loadFileAsString() == expectedText;
}

// So hardlink + ghi thang tai cho: .bak la symlink/hardlink thi
// ghi thang qua link toi dich/moi ten cung inode, thay nguyen tu
// qua tam se pha link va dich ngoai giu ban cu (CI279 ".bak
// symlink/hardlink ghi thang qua link").
static int hardlinkCount(const juce::File& file) {
#if JUCE_WINDOWS
    HANDLE h = CreateFileW(file.getFullPathName().toWideCharPointer(),
                           0, FILE_SHARE_READ | FILE_SHARE_WRITE
                               | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 1;
    BY_HANDLE_FILE_INFORMATION info {};
    const bool ok = GetFileInformationByHandle(h, &info) != FALSE;
    CloseHandle(h);
    return ok ? (int)info.nNumberOfLinks : 1;
#else
    struct stat st {};
    return ::stat(file.getFullPathName().toUTF8().getAddress(), &st) == 0
        ? (int)st.st_nlink : 1;
#endif
}
static bool sameFileIdentity(const juce::File& a, const juce::File& b) {
#if JUCE_WINDOWS
    auto identityOf = [](const juce::File& f, unsigned long long& vol,
                         unsigned long long& index) {
        HANDLE h = CreateFileW(f.getFullPathName().toWideCharPointer(),
                               0, FILE_SHARE_READ | FILE_SHARE_WRITE
                                   | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION info {};
        const bool ok = GetFileInformationByHandle(h, &info) != FALSE;
        CloseHandle(h);
        if (!ok) return false;
        vol = info.dwVolumeSerialNumber;
        index = ((unsigned long long) info.nFileIndexHigh << 32)
            | info.nFileIndexLow;
        return true;
    };
    unsigned long long volA = 0, idxA = 0, volB = 0, idxB = 0;
    return identityOf(a, volA, idxA) && identityOf(b, volB, idxB)
        && idxA != 0 && volA == volB && idxA == idxB;
#else
    struct stat sa {}, sb {};
    return ::stat(a.getFullPathName().toUTF8().getAddress(), &sa) == 0
        && ::stat(b.getFullPathName().toUTF8().getAddress(), &sb) == 0
        && sa.st_ino != 0
        && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
#endif
}

// CI284: giai symlink cua file va moi to tien thanh dich that.
// Luu qua symlink ghi vao dich, link con nguyen; tmp/.bak/corrupt
// canh dich that. Vong lap link dung o duong cuoi da qua.

// CI287: tren Windows, juce::File::isSymbolicLink() dung
// GetFileAttributes (di theo link) nen symlink treo (dich chua ton
// tai, vd link-configs.json -> dich-link.json chua co, .bak ->
// bak-dich.json chua co) tra false: effectiveDestFile khong giai
// link, thay file nguyen tu de len duong link pha link, dich khong
// bao gio duoc tao. Link dich da ton tai (alias/to tien/chuoi) van
// giai dung nen chi hai ca treo FAIL o CI286. Doc reparse point
// truc tiep (FindFirstFile khong di theo link + FSCTL_GET_REPARSE_POINT)
// de thay ca link treo; dich tuong doi ghep theo thu muc chua link.
static bool linkTargetIfSymlinkSettings(const juce::File& file, juce::File& target) {
#if defined(_WIN32)
    WIN32_FIND_DATAW findData {};
    HANDLE find = FindFirstFileW(
        file.getFullPathName().toWideCharPointer(), &findData);
    if (find == INVALID_HANDLE_VALUE) return false;
    const DWORD attrs = findData.dwFileAttributes;
    FindClose(find);
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0) return false;
    HANDLE h = CreateFileW(
        file.getFullPathName().toWideCharPointer(), 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    std::vector<char> buffer(16384);
    DWORD returned = 0;
    const bool ok = DeviceIoControl(
        h, FSCTL_GET_REPARSE_POINT, nullptr, 0, buffer.data(),
        (DWORD) buffer.size(), &returned, nullptr) != FALSE;
    CloseHandle(h);
    if (!ok || returned < 16) return false;
    struct ReparseLayout {
        ULONG tag; USHORT dataLength; USHORT reserved;
        USHORT substituteOffset; USHORT substituteLength;
        USHORT printOffset; USHORT printLength;
        ULONG flags; // chi symlink co truong nay truoc PathBuffer
    };
    const auto* layout =
        reinterpret_cast<const ReparseLayout*>(buffer.data());
    const bool isSymlink = layout->tag == 0xA000000Cu; // IO_REPARSE_TAG_SYMLINK
    const bool isJunction = layout->tag == 0xA0000003u; // IO_REPARSE_TAG_MOUNT_POINT
    if (!isSymlink && !isJunction) return false;
    const size_t pathBufferOffset = isSymlink ? 20u : 16u;
    if (returned < pathBufferOffset) return false;
    const auto* pathBuffer = reinterpret_cast<const wchar_t*>(
        buffer.data() + pathBufferOffset);
    auto nameAt = [&](USHORT offset, USHORT length) {
        if (pathBufferOffset + offset + length > returned)
            return juce::String();
        return juce::String(
            pathBuffer + offset / sizeof(wchar_t),
            length / sizeof(wchar_t));
    };
    auto name = nameAt(layout->printOffset, layout->printLength);
    if (name.isEmpty())
        name = nameAt(layout->substituteOffset,
                      layout->substituteLength);
    if (name.startsWith("\\\\?\\UNC\\"))
        name = "\\\\" + name.substring(8);
    else if (name.startsWith("\\\\?\\"))
        name = name.substring(4);
    if (name.isEmpty()) return false;
    const bool absolute = name.startsWithChar('\\')
        || name.startsWithChar('/')
        || (name.length() >= 2 && name[1] == ':');
    target = absolute ? juce::File(name)
                      : file.getParentDirectory().getChildFile(name);
    return true;
#else
    if (!file.isSymbolicLink()) return false;
    target = file.getLinkedTarget();
    return target.getFullPathName().isNotEmpty();
#endif
}
static juce::File resolveLinkPath(const juce::File& file) {
    auto result = file;
    for (int hop = 0; hop < 40; ++hop) {
        juce::File linkTarget;
        if (linkTargetIfSymlinkSettings(result, linkTarget)) {
            const auto target = linkTarget;
            if (target.getFullPathName().isEmpty() || target == result)
                break;
            result = target;
            continue;
        }
        bool resolved = false;
        for (auto anc = result.getParentDirectory();
             anc.getFullPathName().isNotEmpty();
             anc = anc.getParentDirectory()) {
            juce::File ancTarget;
            if (!linkTargetIfSymlinkSettings(anc, ancTarget)) {
                if (anc.getParentDirectory() == anc) break;
                continue;
            }
            const auto target = ancTarget;
            if (target.getFullPathName().isEmpty() || target == anc)
                break;
            std::vector<juce::String> tail;
            for (auto cur = result; cur != anc;
                 cur = cur.getParentDirectory())
                tail.push_back(cur.getFileName());
            auto rebuilt = target;
            for (int i = (int) tail.size() - 1; i >= 0; --i)
                rebuilt = rebuilt.getChildFile(tail[(size_t) i]);
            if (rebuilt == result) break;
            result = rebuilt;
            resolved = true;
            break;
        }
        if (!resolved) break;
    }
    return result;
}
// Don tmp settings mo coi qua 1 ngay, giu tmp moi (CI284).
static void pruneStaleSettingsTmp(const juce::File& target) {
    const auto cutoff = juce::Time::getCurrentTime()
                        - juce::RelativeTime::days(1);
    for (auto f : target.getParentDirectory().findChildFiles(
             juce::File::findFiles, false, "*.tmp-*"))
        if (f.getFileName().contains(".tmp-")
            && f.getLastModificationTime() < cutoff)
            f.deleteFile();
}
// Sao chép byte-exact qua file tạm duy nhất, kiểm copy + move + nội dung
// đích; bất kỳ bước lỗi nào cũng không ghi đè/mất bản đích tốt hiện có.
// Dich la symlink/hardlink: tu choi (CI280), khong ghi thang qua
// link nua; ban sao corrupt van giu dung byte goc qua duong tam
// thuong (CI279 "ban hong khong giai ma duoc").
static bool copyFileVerified(const juce::File& source, const juce::File& target,
                             const juce::String& sourceText) {
    // CI284: dich symlink ghi vao dich that, link con nguyen;
    // hardlink/cung file van tu choi. Ban sao giong het da co thi
    // khong ghi/sinh corrupt moi.
    const auto effTarget = resolveLinkPath(target);
    const auto effSource = resolveLinkPath(source);
    if (effTarget.exists() && !effTarget.existsAsFile()) return false;
    if (hardlinkCount(effTarget) > 1
        || sameFileIdentity(effSource, effTarget))
        return false;
    juce::MemoryBlock sourceBytes;
    if (!effSource.loadFileAsData(sourceBytes)) return false;
    if (effTarget.existsAsFile()) {
        juce::MemoryBlock existing;
        if (effTarget.loadFileAsData(existing)
            && existing == sourceBytes)
            return true;
    }
    auto tmp = uniqueTmpSibling(effTarget, "copy");
    if (tmp == juce::File()) return false;
    juce::MemoryBlock tmpBytes;
    if (!effSource.copyFileTo(tmp) || !tmp.loadFileAsData(tmpBytes)
        || tmpBytes != sourceBytes) {
        tmp.deleteFile();
        return false;
    }
    if (!tmp.moveFileTo(effTarget)) {
        tmp.deleteFile();
        return false;
    }
    juce::MemoryBlock targetBytes;
    return effTarget.existsAsFile()
        && effTarget.loadFileAsData(targetBytes)
        && targetBytes == sourceBytes;
}

static bool writeViaTmpVerified(const juce::String& text, const juce::File& targetIn) {
    const auto target = resolveLinkPath(targetIn);
    if (target.exists() && !target.existsAsFile()) return false;
    auto tmp = uniqueTmpSibling(target, "rollback");
    if (tmp == juce::File()) return false;
    if (!writeTextVerified(tmp, text) || !moveVerified(tmp, target, text)) {
        tmp.deleteFile();
        return false;
    }
    return true;
}

// Một mutex trong tiến trình + InterProcessLock khi ghi: bản thứ hai
// mở bằng --selftest/--view (bypass single-instance của JUCE) không
// chen nhau ghi settings/.bak/log. Lỗi chỉ ghi log, không hộp thoại.
static std::mutex& settingsIoMutex() {
    static std::mutex m;
    return m;
}
static void appendRuntimeLog(const juce::File& settingsFile,
                             const juce::String& message) {
    try {
        auto parent = settingsFile.getParentDirectory();
        if (!parent.isDirectory() && parent.createDirectory().failed())
            return;
        auto log = settingsFile.getSiblingFile("MakeNoise-runtime.log");
        if (log.exists() && !log.existsAsFile()) return;
        juce::String line = juce::Time::getCurrentTime().toISO8601(true)
            + " " + message.substring(0, 4096) + "\n";
        const juce::int64 limit = 1024 * 1024; // xoay vòng 1 MiB
        if (log.existsAsFile() && log.getSize() + line.getNumBytesAsUTF8() > limit) {
            auto old = settingsFile.getSiblingFile("MakeNoise-runtime.log.1");
            if (old.existsAsFile()) old.deleteFile();
            if (!log.moveFileTo(old))
                log.replaceWithText({}); // không xoay được vẫn giữ trần 1 MiB
        }
        log.appendText(line);
    } catch (...) {
        // Log lỗi không được làm app crash/văng hộp thoại chặn.
    }
}

SettingsDocument SettingsStore::load() const {
    std::lock_guard<std::mutex> ioLock(settingsIoMutex());
    SettingsDocument doc;
    auto bak = backupFile();
    const bool mainPresent = file_.exists();
    const bool bakPresent = bak.exists();
    doc.exists = mainPresent || bakPresent;
    if (!doc.exists) return doc; // chưa từng lưu: mặc định, không phải hỏng

    juce::String mainError;
    if (file_.existsAsFile()) {
        auto root = juce::JSON::parse(file_.loadFileAsString());
        if (validate(root, &mainError)) { doc.root = root; return doc; }
        juce::var migrated;
        if (migrateLegacy(root, migrated)) {
            doc.root = migrated; doc.migrated = true; return doc;
        }
        if (mainError.isEmpty())
            mainError = juce::String::fromUTF8("settings.json không dùng được");
    } else {
        mainError = mainPresent
            ? juce::String::fromUTF8("settings.json không phải file thường")
            : juce::String::fromUTF8("thiếu settings.json");
    }

    // settings chính thiếu/hỏng: bản dự phòng tốt vẫn phải được nạp.
    juce::String bakError;
    if (bak.existsAsFile()) {
        auto bakRoot = juce::JSON::parse(bak.loadFileAsString());
        if (validate(bakRoot, &bakError)) {
            doc.root = bakRoot;
            doc.usedBackup = true;
            doc.error = mainError;
            return doc;
        }
        juce::var bakMigrated;
        if (migrateLegacy(bakRoot, bakMigrated)) {
            doc.root = bakMigrated;
            doc.usedBackup = true;
            doc.migrated = true;
            doc.error = mainError;
            return doc;
        }
        bakError = juce::String::fromUTF8("bản dự phòng cũng hỏng: ") + bakError;
    } else {
        bakError = bakPresent
            ? juce::String::fromUTF8("settings.bak.json không phải file thường")
            : juce::String::fromUTF8("không có bản dự phòng");
    }
    doc.error = mainError + "; " + bakError;
    doc.corrupt = true;
    return doc;
}

bool SettingsStore::save(const juce::var& root, bool preserveCorrupt,
                         juce::String* error) const {
    std::lock_guard<std::mutex> ioLock(settingsIoMutex());
    // Khóa liên tiến trình tối đa 5 giây; quá hạn thì báo lỗi + log,
    // giữ nguyên file cũ, không hộp thoại chặn.
    juce::InterProcessLock processLock("MakeNoiseSettingsStore");
    if (!processLock.enter(5000)) {
        const auto why = juce::String::fromUTF8(
            "Settings đang được bản Make Noise khác ghi, chưa lưu");
        if (error != nullptr) *error = why;
        appendRuntimeLog(file_, "SettingsStore::save " + why);
        return false;
    }
    struct ProcessLockGuard {
        juce::InterProcessLock& lock;
        ~ProcessLockGuard() { lock.exit(); }
    } processLockGuard{processLock};
    auto fail = [&](const juce::String& why) {
        if (error != nullptr) *error = why;
        // v0651: loi luu ghi MakeNoise-runtime.log canh settings,
        // xoay vong 1 MiB, khong vang hop thoai chan; app chay tiep.
        appendRuntimeLog(file_, "SettingsStore::save " + why);
        return false;
    };
    juce::String validateError;
    juce::var rootToSave = root;
    if (!validate(rootToSave, &validateError)) {
        // Root Main cu thieu truong moi (ASIO/Driver): migrate dien mac
        // dinh de khong gay luu; truong sai that van bi tu choi.
        juce::var migrated;
        if (!migrateLegacy(root, migrated, &validateError))
            return fail(juce::String::fromUTF8("Cài đặt không hợp lệ, không lưu: ")
                        + validateError);
        rootToSave = migrated;
    }

    // CI284: luu qua symlink ghi vao dich that, link con nguyen;
    // .bak/corrupt/tmp canh dich that. Hardlink file chinh van
    // tu choi de khong ghi de inode dung chung.
    const auto effFile = resolveLinkPath(file_);
    if (hardlinkCount(effFile) > 1) {
        if (error != nullptr)
            *error = juce::String::fromUTF8(
                "settings.json đang là hardlink dùng chung, không lưu: ")
                + file_.getFullPathName();
        return false;
    }
    auto parent = effFile.getParentDirectory();
    if (parent.exists() && !parent.isDirectory())
        return fail(juce::String::fromUTF8("Thư mục chứa settings không phải thư mục: ")
                    + parent.getFullPathName());
    auto dirResult = parent.createDirectory();
    if (dirResult.failed() || !parent.isDirectory())
        return fail(juce::String::fromUTF8("Không tạo được thư mục settings: ")
                    + dirResult.getErrorMessage());
    if (effFile.exists() && !effFile.existsAsFile())
        return fail(juce::String::fromUTF8("settings.json đang là thư mục, không ghi đè: ")
                    + file_.getFullPathName());
    auto bak = effFile.getSiblingFile("settings.bak.json");
    if (bak.exists() && !bak.existsAsFile())
        return fail(juce::String::fromUTF8("settings.bak.json đang là thư mục, không ghi đè bản dự phòng: ")
                    + bak.getFullPathName());

    const bool mainExists = effFile.existsAsFile();
    const bool bakExists = bak.existsAsFile();
    const juce::String mainText = mainExists ? effFile.loadFileAsString() : juce::String();
    const juce::String bakText = bakExists ? bak.loadFileAsString() : juce::String();
    juce::var mainUsableRoot, bakUsableRoot;
    const bool mainUsable = mainExists
        && usableSettings(juce::JSON::parse(mainText), &mainUsableRoot);
    const bool bakUsable = bakExists
        && usableSettings(juce::JSON::parse(bakText), &bakUsableRoot);
    // Main dựng root mới mỗi lần lưu nên field lạ của bản mới hơn dễ
    // bị rơi: chép lại field không thuộc schema mặc định từ bản đĩa
    // còn dùng được (main trước, .bak sau), trừ field động cũ.
    {
        const juce::var& diskRoot = mainUsable ? mainUsableRoot : bakUsableRoot;
        if ((mainUsable || bakUsable) && diskRoot.isObject()
            && rootToSave.isObject()) {
            auto defaults = defaultSettings();
            auto* defObj = defaults.getDynamicObject();
            auto* outObj = rootToSave.getDynamicObject();
            auto& diskProps = diskRoot.getDynamicObject()->getProperties();
            for (int i = 0; i < diskProps.size(); ++i) {
                const auto name = diskProps.getName(i).toString();
                if (outObj->hasProperty(name) || defObj->hasProperty(name)
                    || name.startsWith("hist") || name.startsWith("dataFolder")
                    || name.startsWith("traceFolder")
                    || name.startsWith("traceArchived"))
                    continue;
                outObj->setProperty(name, diskProps.getValueAt(i));
            }
            juce::String mergedError;
            if (!validate(rootToSave, &mergedError))
                return fail(juce::String::fromUTF8(
                    "Cài đặt sau khi giữ field lạ không hợp lệ, không lưu: ")
                    + mergedError);
        }
    }

    // Sao lưu file hỏng trước; copy lỗi thì dừng, chưa ghi đè gì cả.
    if (preserveCorrupt) {
        if (mainExists && !mainUsable
            && !copyFileVerified(effFile, effFile.getSiblingFile("settings.corrupt.json"),
                                 mainText))
            return fail(juce::String::fromUTF8(
                "Không sao lưu được settings hỏng thành settings.corrupt.json, chưa lưu gì"));
        if (bakExists && !bakUsable
            && !copyFileVerified(bak, effFile.getSiblingFile("settings.bak.corrupt.json"),
                                 bakText))
            return fail(juce::String::fromUTF8(
                "Không sao lưu được bản dự phòng hỏng thành settings.bak.corrupt.json, chưa lưu gì"));
    }

    // Ghi nội dung mới vào file tạm duy nhất + verify trước khi thay chính.
    const juce::String newText = juce::JSON::toString(rootToSave);
    pruneStaleSettingsTmp(effFile);
    auto tmp = uniqueTmpSibling(effFile, "save");
    if (tmp == juce::File())
        return fail(juce::String::fromUTF8("Không tạo được tên file tạm duy nhất để lưu settings"));
    if (!writeTextVerified(tmp, newText)
        || !validate(juce::JSON::parse(tmp.loadFileAsString()))) {
        tmp.deleteFile();
        return fail(juce::String::fromUTF8("Ghi/kiểm tra file tạm settings lỗi, bản cũ giữ nguyên"));
    }

    // Chỉ file chính còn hợp lệ mới thành .bak mới; copy lỗi thì dừng,
    // settings chính và .bak tốt hiện có đều giữ nguyên.
    if (mainUsable && !copyFileVerified(effFile, bak, mainText)) {
        tmp.deleteFile();
        return fail(juce::String::fromUTF8(
            "Không sao chép được settings hiện tại sang settings.bak.json, chưa ghi đè settings chính"));
    }

    if (!moveVerified(tmp, effFile, newText)) {
        tmp.deleteFile();
        // Move/verify lỗi mà file chính đã đổi khác bản cũ: rollback bản cũ.
        const bool mainIntact = mainExists
            ? (effFile.existsAsFile() && effFile.loadFileAsString() == mainText)
            : !effFile.existsAsFile();
        bool rolledBack = mainIntact;
        if (!mainIntact)
            rolledBack = mainExists ? writeViaTmpVerified(mainText, effFile)
                                    : effFile.deleteFile();
        return fail(juce::String::fromUTF8("Thay settings.json bằng bản mới lỗi")
                    + (rolledBack
                           ? juce::String::fromUTF8(", bản cũ đã giữ/khôi phục nguyên")
                           : juce::String::fromUTF8(", KHÔNG khôi phục được bản cũ")));
    }

    // Verify sau ghi: đọc lại từ đĩa, đúng nội dung + đúng schema.
    if (!effFile.existsAsFile() || effFile.loadFileAsString() != newText
        || !validate(juce::JSON::parse(effFile.loadFileAsString()))) {
        bool rolledBack = mainExists ? writeViaTmpVerified(mainText, effFile)
                                     : effFile.deleteFile();
        return fail(juce::String::fromUTF8("Verify settings sau khi ghi lỗi")
                    + (rolledBack
                           ? juce::String::fromUTF8(", đã khôi phục bản cũ")
                           : juce::String::fromUTF8(", KHÔNG khôi phục được bản cũ")));
    }

    if (error != nullptr) *error = {};
    return true;
}

// ---- Tự kiểm tra ----

static juce::var makeGoodSettings(int engines) {
    auto root = defaultSettings();
    auto* obj = root.getDynamicObject();
    obj->setProperty("engines", engines);
    obj->setProperty("sessionSavedAt", "2026-12-26T15:58:00+07:00");
    obj->setProperty("inputDeviceId", "thiet-bi-vao");
    obj->setProperty("outputDeviceId", "thiet-bi-ra");
    // Trang thai UI/preset/tab mau de selftest kiem tra dong bo luu-nap.
    obj->setProperty("uiMode", 2);
    obj->setProperty("uiTfView", true);
    obj->setProperty("uiLightSkin", true);
    obj->setProperty("uiDbTop", -6.0);
    obj->setProperty("uiDbBottom", -84.0);
    obj->setProperty("uiTabCount", 2);
    obj->setProperty("uiActiveTab", 1);
    obj->setProperty("tabName1", juce::String::fromUTF8("Tab đo sub"));
    obj->setProperty("tabTfView1", true);
    obj->setProperty("tabMode1", 1);
    obj->setProperty("presetValid0", true);
    obj->setProperty("presetTfView0", true);
    obj->setProperty("presetLight0", true);
    obj->setProperty("presetMode0", 2);
    obj->setProperty("presetDbTop0", -3.0);
    // Dang MainComponent::saveSettings ghi that: suite=true, mask
    // mot kenh, spec/tf tach nhau, ten than thien/kenh, preset ra +
    // config, khung spectro/archive/tfMag/slot, 2 thu muc du lieu
    // gan cho 2 trace lich su o duoi (traceFolder0=1, traceFolder1=0).
    obj->setProperty("suiteSpectrumV2", true);
    obj->setProperty("genOutputMask", 1);
    obj->setProperty("genType", 2);
    obj->setProperty("genFreq", 1000.0);
    obj->setProperty("genLevelDb", 0.0);
    obj->setProperty("specEngines", 2);
    obj->setProperty("tfEngines", 1);
    obj->setProperty("friendlyIn", juce::String::fromUTF8("Mic đo"));
    obj->setProperty("friendlyOut", juce::String::fromUTF8("Loa chính"));
    obj->setProperty("loopback", true);
    obj->setProperty("activeOutputPreset", 3);
    obj->setProperty("inChanName0", "Mic L");
    obj->setProperty("inChanName1", "Ref R");
    obj->setProperty("outChanName0", "Main L");
    obj->setProperty("outChanName1", "Main R");
    obj->setProperty("calOffsetCh0", 94.5);
    obj->setProperty("calOffsetCh1", 0.0);
    obj->setProperty("trimDb0", -3.0);
    obj->setProperty("trimDb1", 1.5);
    obj->setProperty("inChanUse1", false);
    obj->setProperty("outChanUse1", false);
    obj->setProperty("outputPreset3", juce::String::fromUTF8("Preset sân khấu"));
    obj->setProperty("configName0", juce::String::fromUTF8("Cấu hình đo sub"));
    obj->setProperty("configValid0", true);
    obj->setProperty("configMode0", 1);
    obj->setProperty("configTf0", true);
    obj->setProperty("showSpectroFrame", true);
    obj->setProperty("showArchived", true);
    obj->setProperty("tfMagTop", 12.0);
    obj->setProperty("tfMagBottom", -24.0);
    obj->setProperty("tfSlotVisible1", false);
    obj->setProperty("dataFolderCount", 2);
    obj->setProperty("dataFolder0", juce::String::fromUTF8("Đo loa full"));
    obj->setProperty("dataFolder1", juce::String::fromUTF8("Đo sub"));
    obj->setProperty("traceFolder0", 1);
    obj->setProperty("traceFolder1", 0);
    obj->setProperty("traceArchived0", true);
    CaptureStore capture;
    capture.perEngine[0].magDb = {-6.0, -12.0};
    capture.perEngine[0].centerHz = {100.0, 1000.0};
    capture.perEngine[0].phaseDeg = {0.0, -45.0};
    capture.perEngine[0].coherence = {0.99, 0.95};
    capture.perEngine[0].valid = true;
    capture.meta[0] = juce::String::fromUTF8("TF1 kiểm tra");
    capture.addToHistory(capture.perEngine[0], capture.meta[0]);
    auto second = capture.perEngine[0];
    second.magDb = {-3.0, -9.0};
    capture.addToHistory(second, juce::String::fromUTF8("TF1 kiểm tra 2"));
    capture.setVisible(1, false);
    for (int i = 0; i < 4; ++i)
        obj->setProperty("tfDelay" + juce::String(i), 1.25);
    capture.writeTo(*obj);
    return root;
}

bool settingsSelfTest(juce::String& log) {
    bool allOk = true;
    auto check = [&](const juce::String& name, bool ok) {
        log += juce::String(ok ? "PASS " : "FAIL ") + name + "\n";
        allOk = allOk && ok;
    };
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                   .getChildFile("MakeNoiseSelfTest-" + juce::String(juce::Random().nextInt()));
    dir.createDirectory();
    auto file = dir.getChildFile("settings.json");
    SettingsStore store(file);
    auto bak = store.backupFile();

    auto good = makeGoodSettings(2);
    juce::String error;
    {
        const bool schemaOk = SettingsStore::validate(good, &error);
        check(juce::String::fromUTF8("schema tốt được chấp nhận")
                  + (schemaOk ? juce::String() : " [" + error + "]"), schemaOk);
    }
    {
        juce::var legacy; juce::String legacyErr;
        const bool legacyOk = SettingsStore::importLegacyV0630(
            "View=TF\nSkin=Light\nGenLevel=-36\nOctMag=1/12 Oct\n"
            "FreqMin=20\nFreqMax=20000\nDbTop=-6\nDbBot=-90\nKhoaLa=xyz\n"
            "LinMode=1\nPhaseFrame=2\nMagFrame=1\nLeftCh=Right\nFft=4096\n"
            "SpecAvg=2\nWeight=InvC\nGenOut=1\nSplMode=1\nSplCombo=2\n"
            "Grid=1\nTarget=2\nPeakHold=1\nShowAll=1\nCohBlank=35\nMtw=1\n"
            "TfFreqMode=2\nPhaseUnwrap=1\nPhaseGd=1\nSpecType=1\nUnwrapCenter=1000\n"
            "GdRange=10\nRtaColor=2\nLineWidth=2.5\nLiveAvg=1\nWeakMode=1\n"
            "SubMapMode=1\nSubMapN=4\n"
            "GenType=hong\n",
            "Sel=0\nMain TF;Left;Right;2;-50.50;1;UMC202HD;UMC202HD;16;8192;MTW;Polar;1;12;6;None;1\n"
            "Sai;Left;Left;0;0;1\n",
            "GlobalFft=16384\nSel=0\nRTA Main;UMC202HD;In 8;1;1;1;0;8192;1;8;1;InvC;1\n",
            "Friendly=UMC202HD\nUse=1\nChannel=Left\nCal=94.5\n"
            "AsioDriver=UMC ASIO\nAsioClsid={clsid}\nAsioPair=4\nDriver=ASIO\nInWasapiId={in-id}\nOutWasapiId={out-id}\n",
            legacy, &legacyErr);
        check(juce::String::fromUTF8("nap txt v0630 Ui/TF/Spec/I-O, truong sai bo qua, engine tat"),
              legacyOk
                  && (bool)legacy.getProperty("uiTfView", false)
                  && (bool)legacy.getProperty("uiLightSkin", false)
                  && (double)legacy.getProperty("genLevelDb", 0) == -36.0
                  && (int)legacy.getProperty("tfEngines", 0) == 1
                  && !(bool)legacy.getProperty("tfOn0", true)
                  && (double)legacy.getProperty("tfDelay0", 0) == -50.5
                  && (int)legacy.getProperty("specEngines", 0) == 1
                  && (int)legacy.getProperty("specFft0", 0) == 16384
                  && (int)legacy.getProperty("specAvg0", 0) == 8
                  && (int)legacy.getProperty("specChan0", -1) == 7
                  && legacy.getProperty("inputDeviceId", "").toString() == "{in-id}"
                  && (double)legacy.getProperty("calOffsetCh0", 0) == 94.5
                  && legacy.getProperty("asioDriver", "").toString() == "UMC ASIO"
                  && legacy.getProperty("asioClsid", "").toString() == "{clsid}"
                  && (int)legacy.getProperty("asioPair", -1) == 4
                  && legacy.getProperty("legacyDriver", "").toString() == "ASIO"
                  && (int)legacy.getProperty("uiLinMode", -1) == 1
                  && (int)legacy.getProperty("uiLeftCh", -1) == 1
                  && (int)legacy.getProperty("specWeight0", -1) == 4
                  && (bool)legacy.getProperty("uiGrid", false)
                  && (bool)legacy.getProperty("uiPhaseUnwrap", false)
                  && (bool)legacy.getProperty("tfInvert0", false)
                  && (bool)legacy.getProperty("tfFollow0", false)
                  && (bool)legacy.getProperty("specShow0", false)
                  && (bool)legacy.getProperty("specFollow0", false)
                  && (int)legacy.getProperty("tfFft0", 0) == 8192
                  && legacy.getProperty("tfAvgType0", "").toString() == "MTW"
                  && legacy.getProperty("tfRefDeviceId0", "").toString() == "UMC202HD"
                  && legacy.getProperty("specDeviceName0", "").toString() == "UMC202HD"
                  && legacy.getProperty("legacySubMap", "").toString().contains("SubMapMode=1"));
        juce::var legacyEmpty;
        check(juce::String::fromUTF8("nap txt v0630 rong lay mac dinh hop le"),
              SettingsStore::importLegacyV0630("", "", "", "", legacyEmpty));
    }
    check(juce::String::fromUTF8("thiếu trường bị từ chối"),
          !SettingsStore::validate(juce::JSON::parse("{\"engines\":2}")));
    check(juce::String::fromUTF8("JSON hỏng bị từ chối"), !SettingsStore::validate(juce::JSON::parse("hong")));
    auto outOfRange = makeGoodSettings(2);
    outOfRange.getDynamicObject()->setProperty("specFft0", 2048);
    check(juce::String::fromUTF8("giá trị ngoài khoảng bị từ chối"), !SettingsStore::validate(outOfRange));
    auto extra = makeGoodSettings(2);
    extra.getDynamicObject()->setProperty("truongLa", 1);
    check(juce::String::fromUTF8("trường lạ được giữ tương thích"),
          SettingsStore::validate(extra)
              && (int)extra.getProperty("truongLa", 0) == 1);

    check(juce::String::fromUTF8("lưu/nạp giữ trường lạ"),
          store.save(extra, false)
              && (int)store.load().root.getProperty("truongLa", 0) == 1);
    check(juce::String::fromUTF8("root mới thiếu trường lạ vẫn giữ từ đĩa"),
          store.save(makeGoodSettings(3), false)
              && (int)store.load().root.getProperty("truongLa", 0) == 1);
    check(juce::String::fromUTF8("lưu settings tốt"), store.save(good, false));
    auto loaded = store.load();
    check(juce::String::fromUTF8("nạp lại settings tốt"),
          loaded.exists && !loaded.usedBackup && !loaded.corrupt
              && (int)loaded.root.getProperty("engines", 0) == 2);

    // Lưu lần hai: bản tốt trước đó thành .bak.
    check(juce::String::fromUTF8("lưu lần hai tạo bản dự phòng"), store.save(makeGoodSettings(3), false) && bak.existsAsFile());
    auto bakText = bak.loadFileAsString();

    // settings hỏng, .bak tốt: nạp .bak; lưu tiếp không ghi đè .bak tốt bằng file hỏng.
    file.replaceWithText("{hong");
    auto fromBak = store.load();
    check(juce::String::fromUTF8("settings hỏng nạp bản dự phòng tốt"),
          fromBak.usedBackup && !fromBak.corrupt
              && (int)fromBak.root.getProperty("engines", 0) == 2);
    check(juce::String::fromUTF8("lưu sau khi hỏng không ghi đè bản dự phòng tốt"),
          store.save(makeGoodSettings(4), true) && bak.loadFileAsString() == bakText
              && dir.getChildFile("settings.corrupt.json").existsAsFile());

    // Cả hai hỏng: báo corrupt; lần lưu sau giữ dấu vết .corrupt.json.
    file.replaceWithText("hong-1");
    bak.replaceWithText("hong-2");
    auto bothBad = store.load();
    check(juce::String::fromUTF8("cả settings và bản dự phòng hỏng thì báo corrupt"),
          bothBad.corrupt && !bothBad.usedBackup);
    check(juce::String::fromUTF8("lưu sau cả hai hỏng giữ file .corrupt.json"),
          store.save(makeGoodSettings(1), true)
              && dir.getChildFile("settings.corrupt.json").loadFileAsString() == "hong-1"
              && dir.getChildFile("settings.bak.corrupt.json").loadFileAsString() == "hong-2");

    // Root sai schema: từ chối lưu, file hiện tại giữ nguyên.
    auto before = file.loadFileAsString();
    check(juce::String::fromUTF8("root sai schema bị từ chối, không ghi đè file hiện tại"),
          !store.save(juce::JSON::parse("{\"engines\":9}"), false)
              && file.loadFileAsString() == before);

    // ---- Thiếu settings chính / mô phỏng copy-move lỗi (Electro) ----
    {
        auto dir2 = dir.getChildFile("thieu-main");
        dir2.createDirectory();
        SettingsStore store2(dir2.getChildFile("settings.json"));
        auto main2 = store2.file();
        auto bak2 = store2.backupFile();
        auto fresh = store2.load();
        check(juce::String::fromUTF8("thiếu cả settings lẫn .bak: mặc định, không corrupt"),
              !fresh.exists && !fresh.corrupt && !fresh.usedBackup);
        const auto goodText = juce::JSON::toString(makeGoodSettings(2));
        check(juce::String::fromUTF8("dựng .bak tốt khi thiếu settings chính"),
              bak2.replaceWithText(goodText));
        auto fromBakOnly = store2.load();
        check(juce::String::fromUTF8("thiếu settings chính vẫn nạp .bak tốt"),
              fromBakOnly.exists && fromBakOnly.usedBackup && !fromBakOnly.corrupt
                  && (int)fromBakOnly.root.getProperty("engines", 0) == 2);
        bak2.replaceWithText("hong-bak");
        auto bakOnlyBad = store2.load();
        check(juce::String::fromUTF8("thiếu settings chính, .bak hỏng thì báo corrupt"),
              bakOnlyBad.exists && bakOnlyBad.corrupt && !bakOnlyBad.usedBackup);
        bak2.replaceWithText(goodText);
        main2.replaceWithText("");
        auto emptyMain = store2.load();
        check(juce::String::fromUTF8("settings chính rỗng nạp .bak tốt"),
              emptyMain.usedBackup && !emptyMain.corrupt
                  && (int)emptyMain.root.getProperty("engines", 0) == 2);
        // Move lỗi mô phỏng: settings chính là thư mục -> save phải false,
        // .bak tốt giữ nguyên, lỗi có lý do.
        main2.deleteFile();
        main2.createDirectory();
        juce::String saveErr;
        check(juce::String::fromUTF8("settings chính là thư mục: save lỗi rõ, .bak tốt giữ nguyên"),
              !store2.save(makeGoodSettings(3), true, &saveErr)
                  && saveErr.isNotEmpty() && bak2.loadFileAsString() == goodText
                  && main2.isDirectory());
        main2.deleteRecursively();
        // Copy .bak lỗi mô phỏng: .bak là thư mục -> save false,
        // settings chính tốt giữ nguyên từng byte.
        check(juce::String::fromUTF8("dựng lại settings chính tốt cho ca copy .bak lỗi"),
              main2.replaceWithText(goodText));
        bak2.deleteFile();
        bak2.createDirectory();
        saveErr = {};
        check(juce::String::fromUTF8(".bak là thư mục: save lỗi rõ, settings chính giữ nguyên"),
              !store2.save(makeGoodSettings(3), false, &saveErr)
                  && saveErr.isNotEmpty() && main2.loadFileAsString() == goodText
                  && bak2.isDirectory());
        bak2.deleteRecursively();
        // Lưu thật thành công: verify sau ghi + .bak là bản trước +
        // không sót file tạm cố định/duy nhất.
        check(juce::String::fromUTF8("lưu thành công verify sau ghi, .bak giữ bản trước"),
              store2.save(makeGoodSettings(4), false, &saveErr) && saveErr.isEmpty()
                  && (int)store2.load().root.getProperty("engines", 0) == 4
                  && bak2.loadFileAsString() == goodText);
        check(juce::String::fromUTF8("không sót file tạm settings sau khi lưu"),
              !dir2.getChildFile("settings.tmp.json").exists()
                  && dir2.findChildFiles(juce::File::findFiles, false,
                                         "*.tmp-*.json").isEmpty());
        // Root hỏng hẳn (null/mảng): từ chối, file hiện tại giữ nguyên.
        auto mainBefore = main2.loadFileAsString();
        check(juce::String::fromUTF8("root null/mảng bị từ chối, không ghi đè"),
              !store2.save(juce::var(), false) && !store2.save(juce::JSON::parse("[1,2]"), false)
                  && main2.loadFileAsString() == mainBefore);
    }
    {
        // preserveCorrupt copy lỗi mô phỏng: đích .corrupt.json là thư mục
        // -> save false, settings hỏng và .bak tốt đều giữ nguyên.
        auto dir3 = dir.getChildFile("preserve-loi");
        dir3.createDirectory();
        SettingsStore store3(dir3.getChildFile("settings.json"));
        const auto goodText = juce::JSON::toString(makeGoodSettings(2));
        store3.file().replaceWithText("hong-main");
        store3.backupFile().replaceWithText(goodText);
        dir3.getChildFile("settings.corrupt.json").createDirectory();
        juce::String saveErr;
        check(juce::String::fromUTF8("sao lưu file hỏng lỗi: save dừng, main/.bak giữ nguyên"),
              !store3.save(makeGoodSettings(3), true, &saveErr)
                  && saveErr.isNotEmpty()
                  && store3.file().loadFileAsString() == "hong-main"
                  && store3.backupFile().loadFileAsString() == goodText);
        // Thư mục cha là file: save false có lý do, file cha giữ nguyên.
        auto parentFile = dir.getChildFile("cha-la-file");
        parentFile.replaceWithText("cha");
        SettingsStore store4(parentFile.getChildFile("settings.json"));
        saveErr = {};
        check(juce::String::fromUTF8("thư mục cha là file: save lỗi rõ, không mất dữ liệu"),
              !store4.save(makeGoodSettings(2), false, &saveErr)
                  && saveErr.isNotEmpty()
                  && parentFile.loadFileAsString() == "cha");
    }


    // ---- Capture/session: luu-nap, chon/xoa/an-hien trace (khong can cua so) ----
    {
        CaptureStore cap;
        TFFrame fr; fr.magDb = {-6.0, -12.0}; fr.centerHz = {100.0, 1000.0};
        fr.phaseDeg = {0.0, -45.0}; fr.coherence = {0.99, 0.95}; fr.valid = true;
        cap.perEngine[0] = fr; cap.meta[0] = juce::String::fromUTF8("Trace A");
        cap.addToHistory(fr, juce::String::fromUTF8("Trace A"));
        auto fr2 = fr; fr2.magDb = {-3.0, -9.0};
        cap.addToHistory(fr2, juce::String::fromUTF8("Trace B"));
        cap.addToHistory(fr, juce::String::fromUTF8("Trace C"));
        check(juce::String::fromUTF8("Capture thêm 3 trace lịch sử"),
              cap.history.size() == 3 && cap.visibleCount() == 3);
        check(juce::String::fromUTF8("Capture chọn trace hợp lệ/không hợp lệ"),
              cap.isValidIndex(1) && !cap.isValidIndex(3) && !cap.isValidIndex(-1));
        check(juce::String::fromUTF8("Capture ẩn trace chọn"),
              cap.toggleVisible(1) && cap.visibleCount() == 2 && !cap.histVisible[1]);
        check(juce::String::fromUTF8("Capture hiện lại trace chọn"),
              cap.toggleVisible(1) && cap.visibleCount() == 3);
        check(juce::String::fromUTF8("Capture ẩn trace index sai bị từ chối"),
              !cap.toggleVisible(99) && cap.visibleCount() == 3);
        cap.setVisible(2, false);
        auto* capObj = new juce::DynamicObject();
        cap.writeTo(*capObj);
        CaptureStore capBack;
        capBack.readFrom(juce::var(capObj));
        check(juce::String::fromUTF8("Capture lưu-nạp giữ trace/meta/ẩn-hiện"),
              capBack.history.size() == 3 && capBack.histMeta[1].contains("Trace B")
                  && capBack.visibleCount() == 2 && capBack.perEngine[0].valid
                  && std::abs(capBack.history[1].magDb[0] + 3.0) < 0.01);
        capBack.eraseHistory(0);
        check(juce::String::fromUTF8("Capture xóa trace chọn"),
              capBack.history.size() == 2 && capBack.histMeta[0].contains("Trace B"));
        capBack.eraseHistory(99);
        check(juce::String::fromUTF8("Capture xóa index sai không đổi dữ liệu"),
              capBack.history.size() == 2);
        CaptureStore capCap;
        for (int i = 0; i < CaptureStore::maxHistory + 5; ++i)
            capCap.addToHistory(fr, "Trace " + juce::String(i));
        check(juce::String::fromUTF8("Capture lịch sử tối đa 32 trace"),
              (int)capCap.history.size() == CaptureStore::maxHistory
                  && capCap.histMeta[0].contains("Trace 5"));
        capCap.clearAll();
        check(juce::String::fromUTF8("Capture xóa tất cả"),
              capCap.history.empty() && !capCap.hasCapture && capCap.visibleCount() == 0);
    }

    // ---- UI/preset/tab dong bo qua luu-nap settings ----
    {
        check(juce::String::fromUTF8("lưu settings có UI/preset/tab"), store.save(good, false));
        auto uiLoaded = store.load();
        auto& r = uiLoaded.root;
        check(juce::String::fromUTF8("nạp UI mode/skin/thang dB đồng bộ"),
              (int)r.getProperty("uiMode", -1) == 2 && (bool)r.getProperty("uiTfView", false)
                  && (bool)r.getProperty("uiLightSkin", false)
                  && (double)r.getProperty("uiDbTop", 0) == -6.0);
        check(juce::String::fromUTF8("nạp tab đang chọn/tên tab đồng bộ"),
              (int)r.getProperty("uiTabCount", 0) == 2
                  && (int)r.getProperty("uiActiveTab", -1) == 1
                  && r.getProperty("tabName1", "").toString().contains("sub"));
        check(juce::String::fromUTF8("nạp View Preset 1 đồng bộ"),
              (bool)r.getProperty("presetValid0", false)
                  && (int)r.getProperty("presetMode0", -1) == 2
                  && (double)r.getProperty("presetDbTop0", 0) == -3.0);
        check(juce::String::fromUTF8("nạp session Capture 2 trace, 1 ẩn"),
              (int)r.getProperty("sessionTraces", 0) == 2
                  && !(bool)r.getProperty("histVisible1", true));
        {
            // Sweep full dai >512 diem (chot 8192): chuoi capture dai
            // phai qua validate Settings, khong bi cat o 16384 ky tu.
            auto sweep = makeGoodSettings(2);
            juce::String mag, hz, phase, coh;
            for (int i = 0; i < 1024; ++i) {
                const double f = 20.0 * std::pow(1000.0, i / 1023.0);
                mag += "-3.00,"; hz += juce::String(f, 1) + ",";
                phase += "0.0,"; coh += "0.990,";
            }
            auto* so = sweep.getDynamicObject();
            so->setProperty("histMag0", mag);
            so->setProperty("histHz0", hz);
            so->setProperty("histPhase0", phase);
            so->setProperty("histCoh0", coh);
            check(juce::String::fromUTF8("capture sweep 1024 điểm full dải qua validate"),
                  mag.length() > 512 && SettingsStore::validate(sweep));
        }
        auto badUi = makeGoodSettings(2);
        badUi.getDynamicObject()->setProperty("uiMode", 9);
        check(juce::String::fromUTF8("UI mode ngoài khoảng bị từ chối"),
              !SettingsStore::validate(badUi));
        auto badPreset = makeGoodSettings(2);
        badPreset.getDynamicObject()->setProperty("presetDbTop0", -120.0);
        check(juce::String::fromUTF8("preset thang dB ngược bị từ chối"),
              !SettingsStore::validate(badPreset));
    }

    // ---- Doc dang Main ghi (+140 + dataFolderN): validate/luu/nap,
    // lech thu muc/thua truong/sai khoang bi tu choi ----
    {
        auto mainShaped = makeGoodSettings(2);
        {
            // CI287 fixture: makeGoodSettings dung defaultSettings
            // day du gom khoi khung hinh (5) + UiSettings/engine
            // v0630 (84) ma Main khong ghi va validate CI284 cho
            // vang mat. Khong go hai khoi nay thi doc 538 truong,
            // khong phai dang Main 449 truong check duoi yeu cau.
            auto* mo = mainShaped.getDynamicObject();
            for (auto* key : {"specFrameType0", "specFrameType1",
                              "tfFrameType0", "tfFrameType1",
                              "tfFrameType2",
                              "uiGrid", "uiPeakHold", "uiShowAll",
                              "uiMtw", "uiPhaseUnwrap", "uiPhaseGd",
                              "splMode", "uiTarget", "uiCohBlank",
                              "uiTfFreqMode", "splCombo",
                              "legacyGenOut", "uiLinMode",
                              "uiPhaseFrame", "uiMagFrame",
                              "uiLeftCh", "uiSpecType",
                              "uiUnwrapCenter", "uiGdRange",
                              "uiRtaColor", "uiLineWidth",
                              "uiLiveAvg", "uiWeakMode",
                              "legacySubMap"})
                mo->removeProperty(key);
            for (int i = 0; i < 4; ++i) {
                juce::String si(i);
                for (auto* key : {"tfInvert", "tfFollow",
                                  "specShow", "specFollow",
                                  "specFftGlobal", "specAvgGlobal",
                                  "specSlot", "tfFft", "tfAvgType",
                                  "tfPlot", "tfPhaseSmooth",
                                  "tfMagSmooth", "tfWeighting",
                                  "tfRefDeviceId", "specDeviceName"})
                    mo->removeProperty(juce::String(key) + si);
            }
        }
        juce::String mainErr;
        check(juce::String::fromUTF8("doc dạng Main ghi qua validate (426+2 thư mục+18 lịch sử trường)"),
              SettingsStore::validate(mainShaped, &mainErr)
                  && mainShaped.getDynamicObject()->getProperties().size()
                         == 285 + 140 + 2 + 11 * 2);
        check(juce::String::fromUTF8("lưu doc dạng Main ghi"), store.save(mainShaped, false));
        auto mainLoaded = store.load();
        auto& mr = mainLoaded.root;
        check(juce::String::fromUTF8("nạp doc Main giữ suite/mask/spec-tf/friendly/loopback"),
              !mainLoaded.corrupt && (bool)mr.getProperty("suiteSpectrumV2", false)
                  && (int)mr.getProperty("genOutputMask", 0) == 1
                  && (int)mr.getProperty("specEngines", 0) == 2
                  && (int)mr.getProperty("tfEngines", 0) == 1
                  && mr.getProperty("friendlyIn", "").toString().contains("Mic")
                  && (bool)mr.getProperty("loopback", false)
                  && (int)mr.getProperty("activeOutputPreset", -1) == 3);
        check(juce::String::fromUTF8("nạp doc Main giữ kênh/cal/trim/use + preset/config"),
              mr.getProperty("inChanName1", "").toString() == "Ref R"
                  && (double)mr.getProperty("calOffsetCh0", 0) == 94.5
                  && (double)mr.getProperty("trimDb1", 0) == 1.5
                  && !(bool)mr.getProperty("inChanUse1", true)
                  && mr.getProperty("outputPreset3", "").toString().isNotEmpty()
                  && (bool)mr.getProperty("configValid0", false)
                  && (int)mr.getProperty("configMode0", -1) == 1
                  && (bool)mr.getProperty("configTf0", false));
        check(juce::String::fromUTF8("nạp doc Main giữ spectro/archived/tfMag/slot/thư mục trace"),
              (bool)mr.getProperty("showSpectroFrame", false)
                  && (bool)mr.getProperty("showArchived", false)
                  && (double)mr.getProperty("tfMagTop", 0) == 12.0
                  && (double)mr.getProperty("tfMagBottom", 0) == -24.0
                  && !(bool)mr.getProperty("tfSlotVisible1", true)
                  && (int)mr.getProperty("dataFolderCount", 0) == 2
                  && mr.getProperty("dataFolder1", "").toString().contains("sub")
                  && (int)mr.getProperty("traceFolder0", -9) == 1
                  && (int)mr.getProperty("traceFolder1", -9) == 0
                  && (bool)mr.getProperty("traceArchived0", false)
                  && (int)mr.getProperty("traceFolder31", -9) == -1);

        auto folderMissing = makeGoodSettings(2);
        folderMissing.getDynamicObject()->removeProperty("dataFolder1");
        check(juce::String::fromUTF8("thiếu dataFolder1 so với dataFolderCount bị từ chối"),
              !SettingsStore::validate(folderMissing));
        auto folderExtra = makeGoodSettings(2);
        folderExtra.getDynamicObject()->setProperty("dataFolder2", "Thua");
        check(juce::String::fromUTF8("thừa dataFolder2 ngoài dataFolderCount bị từ chối"),
              !SettingsStore::validate(folderExtra));
        auto folderCountLow = makeGoodSettings(2);
        folderCountLow.getDynamicObject()->setProperty("dataFolderCount", 1);
        check(juce::String::fromUTF8("dataFolderCount nhỏ hơn số tên thư mục bị từ chối"),
              !SettingsStore::validate(folderCountLow));
        auto folderDup = makeGoodSettings(2);
        folderDup.getDynamicObject()->setProperty(
            "dataFolder1", folderDup.getProperty("dataFolder0", ""));
        check(juce::String::fromUTF8("tên thư mục trùng bị từ chối"),
              !SettingsStore::validate(folderDup));
        auto folderEmpty = makeGoodSettings(2);
        folderEmpty.getDynamicObject()->setProperty("dataFolder0", "");
        check(juce::String::fromUTF8("tên thư mục rỗng bị từ chối"),
              !SettingsStore::validate(folderEmpty));
        auto traceFolderBad = makeGoodSettings(2);
        traceFolderBad.getDynamicObject()->setProperty("traceFolder0", 2);
        check(juce::String::fromUTF8("traceFolder trỏ thư mục không tồn tại bị từ chối"),
              !SettingsStore::validate(traceFolderBad));
        auto traceExtra = makeGoodSettings(2);
        traceExtra.getDynamicObject()->setProperty("traceFolder5", 0);
        check(juce::String::fromUTF8("traceFolder thừa ngoài số trace lịch sử bị từ chối"),
              !SettingsStore::validate(traceExtra));
        auto traceArchivedExtra = makeGoodSettings(2);
        traceArchivedExtra.getDynamicObject()->setProperty("traceArchived5", true);
        check(juce::String::fromUTF8("traceArchived thừa ngoài số trace lịch sử bị từ chối"),
              !SettingsStore::validate(traceArchivedExtra));

        // Sai khoang tung nhom truong Main: moi ca chi doi mot truong.
        auto rangeBad = [](const juce::String& key, const juce::var& value) {
            auto doc = makeGoodSettings(2);
            doc.getDynamicObject()->setProperty(key, value);
            return !SettingsStore::validate(doc);
        };
        check(juce::String::fromUTF8("genOutputMask ngoài 0..3 bị từ chối"),
              rangeBad("genOutputMask", 4) && rangeBad("genOutputMask", -1));
        check(juce::String::fromUTF8("spec/tfEngines ngoài 0..4 bị từ chối"),
              rangeBad("specEngines", 5) && rangeBad("tfEngines", -1));
        check(juce::String::fromUTF8("activeOutputPreset/configMode ngoài khoảng bị từ chối"),
              rangeBad("activeOutputPreset", 9) && rangeBad("configMode0", 3));
        check(juce::String::fromUTF8("calOffsetCh/trimDb ngoài khoảng bị từ chối"),
              rangeBad("calOffsetCh0", 150.1) && rangeBad("trimDb0", -24.1));
        check(juce::String::fromUTF8("dataFolderCount ngoài 0..32 bị từ chối"),
              rangeBad("dataFolderCount", 33) && rangeBad("dataFolderCount", -1));
        check(juce::String::fromUTF8("tfMag ngược/ngoài khoảng bị từ chối"),
              rangeBad("tfMagTop", -24.0) && rangeBad("tfMagBottom", -41.0));
        check(juce::String::fromUTF8("suite/loopback/use/slot không phải bool bị từ chối"),
              rangeBad("suiteSpectrumV2", "yes") && rangeBad("loopback", 1)
                  && rangeBad("inChanUse0", 0) && rangeBad("tfSlotVisible0", 1)
                  && rangeBad("showSpectroFrame", 0) && rangeBad("configValid0", 1));
        check(juce::String::fromUTF8("friendly/tên kênh/preset/config không phải chuỗi bị từ chối"),
              rangeBad("friendlyIn", 7) && rangeBad("inChanName0", 7)
                  && rangeBad("outputPreset0", 7) && rangeBad("configName0", 7));
        // Bien hop le: mask 0, spec/tf 0, khong thu muc nao.
        auto edgeOk = makeGoodSettings(1);
        auto* eo = edgeOk.getDynamicObject();
        eo->setProperty("genOutputMask", 0);
        eo->setProperty("specEngines", 0);
        eo->setProperty("tfEngines", 0);
        eo->setProperty("dataFolderCount", 0);
        eo->removeProperty("dataFolder0");
        eo->removeProperty("dataFolder1");
        eo->setProperty("traceFolder0", -1);
        eo->setProperty("traceFolder1", -1);
        check(juce::String::fromUTF8("biên mask 0/spec-tf 0/không thư mục vẫn hợp lệ"),
              SettingsStore::validate(edgeOk));
    }

    // ---- Settings cu thieu schemaVersion/truong moi: chuyen doi giu du lieu ----
    {
        auto legacy = makeGoodSettings(3);
        auto* lo = legacy.getDynamicObject();
        lo->removeProperty("schemaVersion");
        for (auto* key : {"uiMode", "uiTfView", "uiShowData", "uiShowCtrl", "uiShowTab",
                          "uiShowCommand", "uiShowMeters", "uiLightSkin", "uiDbTop",
                          "uiDbBottom", "uiFMin", "uiFMax", "uiTabCount", "uiActiveTab"})
            lo->removeProperty(key);
        for (int i = 0; i < 9; ++i) {
            juce::String s(i);
            for (auto* key : {"tabName", "tabTfView", "tabShowData", "tabShowCtrl", "tabMode",
                              "presetValid", "presetTfView", "presetShowData", "presetShowCtrl",
                              "presetShowTab", "presetShowCommand", "presetShowMeters",
                              "presetLight", "presetMode", "presetDbTop", "presetDbBottom",
                              "presetFMin", "presetFMax"})
                lo->removeProperty(juce::String(key) + s);
        }
        check(juce::String::fromUTF8("settings cũ thiếu schemaVersion không qua schema thẳng"),
              !SettingsStore::validate(legacy));
        file.replaceWithText(juce::JSON::toString(legacy));
        auto migrated = store.load();
        check(juce::String::fromUTF8("settings cũ chuyển đổi mặc định, giữ engines/Capture"),
              migrated.migrated && !migrated.corrupt
                  && (int)migrated.root.getProperty("engines", 0) == 3
                  && (int)migrated.root.getProperty("sessionTraces", 0) == 2
                  && (int)migrated.root.getProperty("uiMode", -1) == 0
                  && migrated.root.getProperty("tabName0", "").toString() == "Default Tab");
        auto legacyBad = makeGoodSettings(2);
        legacyBad.getDynamicObject()->removeProperty("schemaVersion");
        legacyBad.getDynamicObject()->setProperty("engines", 99);
        juce::var migOut;
        check(juce::String::fromUTF8("settings cũ giá trị sai khoảng vẫn bị từ chối chuyển đổi"),
              !SettingsStore::migrateLegacy(legacyBad, migOut));
        // CI277: khoi phuc/nap file loi giu nguyen trang thai hien
        // tai cua caller (Data Bar + duong dan du an nam trong root
        // hien tai), khong ghi de out truoc khi biet thanh cong.
        {
            auto current = makeGoodSettings(2);
            current.getDynamicObject()->setProperty("dataFolder0", "Du an hien tai");
            auto beforeText = juce::JSON::toString(current);
            juce::var restoreOut = current;
            const bool restoreOk =
                SettingsStore::migrateLegacy(legacyBad, restoreOut);
            check(juce::String::fromUTF8("Settings: khoi phuc tu file loi giu nguyen ca Data Bar va duong dan du an"),
                  !restoreOk
                      && juce::JSON::toString(restoreOut) == beforeText);
            juce::var loadOut = current;
            // TF device id dai hon gioi han schema 512: nap that bai
            // o validate cuoi, out hien tai phai nguyen ven.
            const bool loadOk = SettingsStore::importLegacyV0630(
                "", "TF A;Left;Right;1;0;1;"
                    + juce::String::repeatedString("x", 600) + "\n",
                "", "", loadOut);
            check(juce::String::fromUTF8("Settings: nap file loi giu nguyen Data Bar va duong dan du an"),
                  !loadOk
                      && juce::JSON::toString(loadOut) == beforeText);
        }

        // Settings cu truoc khi Main ghi +137 truong: go sach cac
        // truong do (+ dataFolderN), migrate dien mac dinh, spec/tf
        // lay tu engines cu, du lieu cu (engines/Capture) giu nguyen.
        auto legacyMain = makeGoodSettings(3);
        auto* lmo = legacyMain.getDynamicObject();
        for (auto* key : {"suiteSpectrumV2", "genOutputMask", "specEngines", "tfEngines",
                          "friendlyIn", "friendlyOut", "loopback", "activeOutputPreset",
                          "showSpectroFrame", "showArchived", "tfMagTop", "tfMagBottom",
                          "dataFolderCount", "dataFolder0", "dataFolder1"})
            lmo->removeProperty(key);
        for (int i = 0; i < 2; ++i) {
            juce::String s(i);
            for (auto* key : {"inChanName", "outChanName", "calOffsetCh", "trimDb",
                              "inChanUse", "outChanUse"})
                lmo->removeProperty(juce::String(key) + s);
        }
        for (int i = 0; i < 9; ++i) {
            juce::String s(i);
            for (auto* key : {"outputPreset", "configName", "configValid",
                              "configMode", "configTf"})
                lmo->removeProperty(juce::String(key) + s);
        }
        for (int i = 0; i < 3; ++i)
            lmo->removeProperty("tfSlotVisible" + juce::String(i));
        for (int i = 0; i < 32; ++i) {
            juce::String s(i);
            lmo->removeProperty("traceFolder" + s);
            lmo->removeProperty("traceArchived" + s);
        }
        check(juce::String::fromUTF8("settings cũ thiếu 137 trường Main không qua schema thẳng"),
              !SettingsStore::validate(legacyMain));
        juce::var legacyMainOut;
        check(juce::String::fromUTF8("settings cũ thiếu 137 trường Main chuyển đổi được"),
              SettingsStore::migrateLegacy(legacyMain, legacyMainOut)
                  && SettingsStore::validate(legacyMainOut));
        check(juce::String::fromUTF8("migrate spec/tfEngines lấy từ engines cũ, giữ Capture"),
              (int)legacyMainOut.getProperty("engines", 0) == 3
                  && (int)legacyMainOut.getProperty("specEngines", 0) == 3
                  && (int)legacyMainOut.getProperty("tfEngines", 0) == 3
                  && (int)legacyMainOut.getProperty("sessionTraces", 0) == 2);
        check(juce::String::fromUTF8("migrate mặc định suite=false/mask=3/tfMag 18/-18/thư mục trống"),
              !(bool)legacyMainOut.getProperty("suiteSpectrumV2", true)
                  && (int)legacyMainOut.getProperty("genOutputMask", 0) == 3
                  && (double)legacyMainOut.getProperty("tfMagTop", 0) == 18.0
                  && (double)legacyMainOut.getProperty("tfMagBottom", 0) == -18.0
                  && (int)legacyMainOut.getProperty("dataFolderCount", -1) == 0
                  && (int)legacyMainOut.getProperty("traceFolder0", -9) == -1
                  && !(bool)legacyMainOut.getProperty("traceArchived0", true)
                  && (bool)legacyMainOut.getProperty("tfSlotVisible0", false)
                  && !(bool)legacyMainOut.getProperty("showSpectroFrame", true)
                  && !(bool)legacyMainOut.getProperty("loopback", true));
        check(juce::String::fromUTF8("migrate mặc định kênh Left/Right/use/preset-config trống"),
              legacyMainOut.getProperty("inChanName0", "").toString() == "Left"
                  && legacyMainOut.getProperty("outChanName1", "").toString() == "Right"
                  && (bool)legacyMainOut.getProperty("inChanUse0", false)
                  && (double)legacyMainOut.getProperty("calOffsetCh0", -1) == 0.0
                  && (double)legacyMainOut.getProperty("trimDb0", -1) == 0.0
                  && legacyMainOut.getProperty("friendlyIn", "x").toString().isEmpty()
                  && legacyMainOut.getProperty("outputPreset0", "x").toString().isEmpty()
                  && !(bool)legacyMainOut.getProperty("configValid0", true));
        // Chi thieu mot phia spec/tf: phia co san giu nguyen, phia
        // thieu lay engines; co dataFolderN thieu count thi dem day.
        auto legacyPartial = makeGoodSettings(3);
        auto* lpo = legacyPartial.getDynamicObject();
        lpo->removeProperty("tfEngines");
        lpo->removeProperty("dataFolderCount");
        juce::var legacyPartialOut;
        check(juce::String::fromUTF8("migrate một phía spec/tf + đếm dataFolderN thiếu count"),
              SettingsStore::migrateLegacy(legacyPartial, legacyPartialOut)
                  && (int)legacyPartialOut.getProperty("specEngines", 0) == 2
                  && (int)legacyPartialOut.getProperty("tfEngines", 0) == 3
                  && (int)legacyPartialOut.getProperty("dataFolderCount", 0) == 2
                  && (int)legacyPartialOut.getProperty("traceFolder0", -9) == 1);
        auto legacyFolderGap = makeGoodSettings(2);
        legacyFolderGap.getDynamicObject()->removeProperty("dataFolderCount");
        legacyFolderGap.getDynamicObject()->removeProperty("dataFolder0");
        juce::var legacyFolderGapOut;
        check(juce::String::fromUTF8("migrate thư mục đứt quãng vẫn bị từ chối"),
              !SettingsStore::migrateLegacy(legacyFolderGap, legacyFolderGapOut));
    }

    // ---- Hieu nang compute don gian (so do tren may chay selftest) ----
    {
        using Clock = std::chrono::steady_clock;
        SpectrumEngine spec; spec.prepare(48000);
        std::vector<float> sine(48000);
        for (int i = 0; i < 48000; ++i)
            sine[(size_t)i] = 0.1f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * i / 48000.0);
        spec.push(sine.data(), 48000);
        auto t0 = Clock::now();
        SpectrumFrame sf;
        for (int i = 0; i < 10; ++i) sf = spec.compute(6, 8192);
        double specMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count() / 10.0;
        log += "PERF Spectrum compute 1/6 Oct FFT8192: " + juce::String(specMs, 2) + " ms/lan\n";
        check(juce::String::fromUTF8("hiệu năng Spectrum compute hợp lệ"),
              sf.valid && std::isfinite(specMs) && specMs < 1000.0);
        TFEngine tf; tf.prepare(48000);
        tf.push(sine.data(), sine.data(), 48000);
        t0 = Clock::now();
        TFFrame tfr;
        for (int i = 0; i < 10; ++i) tfr = tf.compute(6, 0.0, 16);
        double tfMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count() / 10.0;
        log += "PERF TF compute 1/6 Oct Avg16: " + juce::String(tfMs, 2) + " ms/lan\n";
        check(juce::String::fromUTF8("hiệu năng TF compute hợp lệ"),
              tfr.valid && std::isfinite(tfMs) && tfMs < 1000.0);
        t0 = Clock::now();
        for (int i = 0; i < 100; ++i) (void)SettingsStore::validate(good);
        double valMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count() / 100.0;
        log += "PERF Settings validate: " + juce::String(valMs, 3) + " ms/lan\n";
        check(juce::String::fromUTF8("hiệu năng validate settings hợp lệ"),
              std::isfinite(valMs) && valMs < 1000.0);
        // Khoi dong logic (khong cua so/thiet bi): dung engine + prepare +
        // validate settings, trung binh 10 lan. Khong phai thoi gian mo cua so.
        t0 = Clock::now();
        for (int i = 0; i < 10; ++i) {
            SpectrumEngine s2; s2.prepare(48000);
            TFEngine t2; t2.prepare(48000);
            (void)SettingsStore::validate(good);
        }
        double startupMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count() / 10.0;
        log += "PERF Startup logic (engine prepare + validate, khong cua so/thiet bi): "
             + juce::String(startupMs, 2) + " ms/lan\n";
        check(juce::String::fromUTF8("thời gian khởi động logic hợp lệ"),
              std::isfinite(startupMs) && startupMs < 5000.0);
        // FPS repaint uoc luong tu compute: 1000/(Spectrum+TF ms); UI timer
        // 20Hz nen FPS thuc te <=20 ke ca compute nhanh hon. Khong phai do repaint that.
        double computeMs = specMs + tfMs;
        double fpsEst = computeMs > 0 ? 1000.0 / computeMs : 0.0;
        log += "PERF FPS repaint uoc luong tu compute Spectrum+TF: " + juce::String(fpsEst, 1)
             + " fps (compute " + juce::String(computeMs, 2)
             + " ms/khung; timer UI 20Hz nen thuc te <=20 fps; repaint paint that do rieng o duoi)\n";
        check(juce::String::fromUTF8("FPS repaint ước lượng hợp lệ"),
              std::isfinite(fpsEst) && fpsEst > 0.0);
        // CPU/RAM tien trinh tai thoi diem cuoi selftest.
        double cpuSec = processCpuSeconds();
        double ramMb = processRamMb();
        log += "PERF Process CPU time (kernel+user tu luc khoi dong selftest): "
             + (cpuSec >= 0 ? juce::String(cpuSec, 2) + " s" : juce::String("khong do duoc tren nen nay")) + "\n";
        log += "PERF Process RAM working set: "
             + (ramMb >= 0 ? juce::String(ramMb, 1) + " MB" : juce::String("khong do duoc tren nen nay")) + "\n";
        check(juce::String::fromUTF8("CPU/RAM tiến trình đo được hoặc ghi rõ không đo được"),
              (cpuSec >= 0 && ramMb > 0) || (cpuSec < 0 && ramMb < 0));
    }

    // Repaint paint that offscreen + tai CPU compute lap + latency uoc
    // luong (GraphPaint, run102). Du lieu tong hop, ghi ro trong log.
    allOk = ui::graphPaintPerfSelfTest(log) && allOk;

    // Log xoay 1 MiB: log cu vuot tran -> .1, log moi chi dong loi moi.
    {
        auto runtimeLog = dir.getChildFile("MakeNoise-runtime.log");
        runtimeLog.replaceWithText(juce::String::repeatedString("x", 1024 * 1024 + 16));
        juce::String logErr;
        const bool rejected = !store.save(juce::var(), false, &logErr);
        auto rotated = dir.getChildFile("MakeNoise-runtime.log.1");
        check(juce::String::fromUTF8("lỗi lưu ghi runtime log xoay 1 MiB, không hộp thoại"),
              rejected && logErr.isNotEmpty() && rotated.existsAsFile()
                  && rotated.getSize() > 1024 * 1024
                  && runtimeLog.existsAsFile()
                  && runtimeLog.getSize() < 1024 * 1024
                  && runtimeLog.loadFileAsString().contains("SettingsStore::save"));
    }

    dir.deleteRecursively();
    log += allOk ? "SELFTEST PASS settings/capture/session/ui-preset-tab/migration/perf/paint-offscreen\n"
                 : "SELFTEST FAIL settings\n";
    return allOk;
}

} // namespace mn
