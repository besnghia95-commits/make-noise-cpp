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
#if JUCE_WINDOWS
 #include <windows.h>
 #include <psapi.h>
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
    // JUCE var::isInt() gom ca int64: so sanh o int64 truoc, khong
    // cast xuong int roi moi kiem mien (4294967297 tung thanh 1).
    if (!p.isInt() || (juce::int64)p < (juce::int64)lo
        || (juce::int64)p > (juce::int64)hi) {
        if (error) *error = juce::String::fromUTF8("Trường ") + key + juce::String::fromUTF8(" phải là số nguyên ") + juce::String(lo)
                          + ".." + juce::String(hi);
        return false;
    }
    return true;
}

static bool intOneOf(const juce::var& root, const juce::String& key,
                     std::initializer_list<int> allowed, juce::String* error) {
    auto p = root.getProperty(key, juce::var());
    if (p.isInt())
        for (int a : allowed)
            if ((juce::int64)p == (juce::int64)a) return true;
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

static bool idStringIn(const juce::var& root, const juce::String& key,
                       int maxLen, juce::String* error) {
    if (!stringIn(root, key, maxLen, true, error)) return false;
    const auto value = root.getProperty(key, "").toString();
    if (value.isNotEmpty() && value.trim().isEmpty()) {
        if (error) *error = juce::String::fromUTF8("Trường ") + key
            + juce::String::fromUTF8(" không được chỉ gồm khoảng trắng");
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

    if (!intOneOf(root, "schemaVersion", {schemaVersion}, error)) return false;
    if (!intIn(root, "engines", 1, 4, error)) return false;
    if (!intIn(root, "oct", 1, 5, error)) return false;
    if (!intIn(root, "backend", 1, 4, error)) return false;
    if (!intIn(root, "rate", 1, 3, error)) return false;
    if (!intIn(root, "buffer", 1, 4, error)) return false;
    if (!intIn(root, "sessionTraces", 0, CaptureStore::maxHistory, error)) return false;
    if (!intIn(root, "captureHistorySize", 0, CaptureStore::maxHistory, error)) return false;
    if ((int)root.getProperty("sessionTraces", -1)
        != (int)root.getProperty("captureHistorySize", -2))
        return fail(juce::String::fromUTF8("sessionTraces và captureHistorySize không khớp"));
    if (!stringIn(root, "sessionSavedAt", 64, false, error)) return false;
    if (!idStringIn(root, "inputDeviceId", 512, error)) return false;
    if (!idStringIn(root, "outputDeviceId", 512, error)) return false;
    if (!boolIn(root, "ioInTicked", error)) return false;
    if (!boolIn(root, "ioOutTicked", error)) return false;
    // Tick thiet bi ma ID rong la trang thai I-O gia: da khai cong
    // thi phai co dinh danh thiet bi that.
    if ((bool)root.getProperty("ioInTicked", false)
        && root.getProperty("inputDeviceId", "").toString().trim().isEmpty())
        return fail(juce::String::fromUTF8("ioInTicked=true nhưng inputDeviceId rỗng"));
    if ((bool)root.getProperty("ioOutTicked", false)
        && root.getProperty("outputDeviceId", "").toString().trim().isEmpty())
        return fail(juce::String::fromUTF8("ioOutTicked=true nhưng outputDeviceId rỗng"));
    // ASIO/Driver v0630 giu nguyen so, khong bia backend/device id.
    if (!idStringIn(root, "asioDriver", 512, error)) return false;
    if (!idStringIn(root, "asioClsid", 512, error)) return false;
    if (!intOneOf(root, "asioPair", {0, 2, 4, 6}, error)) return false;
    if (!idStringIn(root, "legacyDriver", 512, error)) return false;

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
        if ((int)root.getProperty("tfMeaCh" + s, -1)
            == (int)root.getProperty("tfRefCh" + s, -2))
            return fail(juce::String::fromUTF8("tfMeaCh") + s
                + juce::String::fromUTF8(" và tfRefCh") + s
                + juce::String::fromUTF8(" trùng kênh tuyệt đối In1-In8"));
        if (!intOneOf(root, "specBands" + s, {3, 6, 12, 24, 48}, error)) return false;
        if (!idStringIn(root, "tfDeviceId" + s, 512, error)) return false;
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
    if (!doubleIn(root, "uiDbTop", -60.0, 30.0, error)) return false;
    if (!doubleIn(root, "uiDbBottom", -140.0, 30.0, error)) return false;
    if ((double)root.getProperty("uiDbTop", 0)
        < (double)root.getProperty("uiDbBottom", 0) + 6.0)
        return fail(juce::String::fromUTF8("uiDbTop phải cao hơn uiDbBottom ít nhất 6 dB"));
    if (!doubleIn(root, "uiFMin", 10.0, 19999.0, error)) return false;
    if (!doubleIn(root, "uiFMax", 20.0, 40000.0, error)) return false;
    if ((double)root.getProperty("uiFMax", 0) <= (double)root.getProperty("uiFMin", 0) * 2.0)
        return fail(juce::String::fromUTF8("uiFMax phải lớn hơn 2 lần uiFMin"));
    // Dropdown khung theo Main: 1 Phase, 2 Magnitude, 5 RTA,
    // 6 Spectrograph; giu 0/3/4 cu de settings cu van nap duoc.
    for (int i = 0; i < 2; ++i)
        if (!intOneOf(root, "specFrameType" + juce::String(i),
                      {0, 1, 2, 5, 6}, error)) return false;
    if (!intOneOf(root, "tfFrameType0", {0, 1, 2, 3, 4, 5, 6}, error)) return false;
    // Dropdown khung Phase/Magnitude theo Main: 1 Phase, 2 Magnitude,
    // 5 RTA, 6 Spectrograph; giu 0/3 cu de settings cu van nap duoc.
    for (int i = 1; i < 3; ++i)
        if (!intOneOf(root, "tfFrameType" + juce::String(i),
                      {0, 1, 2, 3, 5, 6}, error)) return false;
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
        if (!doubleIn(root, "presetDbTop" + s, -60.0, 30.0, error)) return false;
        if (!doubleIn(root, "presetDbBottom" + s, -140.0, 30.0, error)) return false;
        if ((double)root.getProperty("presetDbTop" + s, 0)
            < (double)root.getProperty("presetDbBottom" + s, 0) + 6.0)
            return fail(juce::String::fromUTF8("presetDbTop") + s
                        + juce::String::fromUTF8(" phải cao hơn presetDbBottom") + s
                        + juce::String::fromUTF8(" ít nhất 6 dB"));
        if (!doubleIn(root, "presetFMin" + s, 10.0, 19999.0, error)) return false;
        if (!doubleIn(root, "presetFMax" + s, 20.0, 40000.0, error)) return false;
        if ((double)root.getProperty("presetFMax" + s, 0)
            <= (double)root.getProperty("presetFMin" + s, 0) * 2.0)
            return fail(juce::String::fromUTF8("presetFMax") + s
                        + juce::String::fromUTF8(" phải lớn hơn 2 lần presetFMin") + s);
    }

    // Truong MainComponent::saveSettings ghi them ngoai schema cu:
    // thieu khoi nay settings Main ghi bi validate tu choi vi thua
    // truong, khong luu duoc.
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
    // Main/ConfigSnapshot: 8 kênh vào + 2 kênh ra, tên kênh tối đa
    // 64 ký tự, Cal Offset -50..150 dB, Trim ra -60..12 dB.
    for (int i = 0; i < 8; ++i) {
        juce::String s(i);
        if (!stringIn(root, "inChanName" + s, 64, true, error)) return false;
        if (!doubleIn(root, "calOffsetCh" + s, -50.0, 150.0, error)) return false;
        if (!boolIn(root, "inChanUse" + s, error)) return false;
    }
    for (int i = 0; i < 2; ++i) {
        juce::String s(i);
        if (!stringIn(root, "outChanName" + s, 64, true, error)) return false;
        if (!doubleIn(root, "trimDb" + s, -60.0, 12.0, error)) return false;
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
            // CaptureStore ghi histDelayMs là số hữu hạn hoặc var rỗng
            // khi chưa biết/NaN, histStamp là chuỗi. Dạng chuỗi số/số
            // timestamp cũ chỉ được chuẩn hóa ở migrateLegacy.
            auto delayVar = root.getProperty("histDelayMs" + s, juce::var());
            const bool delayOk = delayVar.isVoid()
                || ((delayVar.isDouble() || delayVar.isInt())
                    && std::isfinite((double)delayVar)
                    && (double)delayVar >= -100.0
                    && (double)delayVar <= 100.0);
            if (!delayOk)
                return fail(juce::String::fromUTF8("Trường histDelayMs") + s
                            + juce::String::fromUTF8(" phải là số -100..100 hoặc rỗng khi chưa biết"));
            if (!stringIn(root, "histStamp" + s, 64, true, error)) return false;
        }
        juce::String capError;
        if (!CaptureStore::validateFrameStrings(
                root.getProperty("histMag" + s, "").toString(),
                root.getProperty("histHz" + s, "").toString(),
                root.getProperty("histPhase" + s, "").toString(),
                root.getProperty("histCoh" + s, "").toString(), false, &capError))
            return fail(juce::String::fromUTF8("Lịch sử Capture ") + s + ": " + capError);
    }


    // Truong UiSettings/engine v0630 giu nguyen so, khong mat am tham.
    for (auto* key : {"uiGrid", "uiPeakHold", "uiShowAll", "uiMtw",
                      "uiPhaseUnwrap", "uiPhaseGd", "splMode"})
        if (!boolIn(root, key, error)) return false;
    if (!intIn(root, "uiTarget", 0, 2, error)) return false;
    if (!doubleIn(root, "uiCohBlank", 0.0, 100.0, error)) return false;
    if (!intIn(root, "uiTfFreqMode", 0, 3, error)) return false;
    if (!intIn(root, "splCombo", 0, 16, error)) return false;
    if (!intIn(root, "legacyGenOut", 0, 16, error)) return false;
    if (!intIn(root, "uiLinMode", 0, 16, error)) return false;
    if (!intIn(root, "uiPhaseFrame", 0, 16, error)) return false;
    if (!intIn(root, "uiMagFrame", 0, 16, error)) return false;
    if (!intIn(root, "uiLeftCh", 0, 7, error)) return false;
    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        for (auto* key : {"tfInvert", "tfFollow", "specShow", "specFollow",
                          "specFftGlobal", "specAvgGlobal"})
            if (!boolIn(root, juce::String(key) + s, error)) return false;
        if (!intIn(root, "specSlot" + s, 0, 7, error)) return false;
    }

    if (!intIn(root, "uiSpecType", 0, 16, error)) return false;
    if (!doubleIn(root, "uiUnwrapCenter", 0.0, 24000.0, error)) return false;
    if (!doubleIn(root, "uiGdRange", 0.0, 1000.0, error)) return false;
    if (!intIn(root, "uiRtaColor", 0, 16, error)) return false;
    if (!doubleIn(root, "uiLineWidth", 0.0, 20.0, error)) return false;
    if (!boolIn(root, "uiLiveAvg", error)) return false;
    if (!boolIn(root, "uiWeakMode", error)) return false;
    if (!stringIn(root, "legacySubMap", 16384, true, error)) return false;
    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        if (!intIn(root, "tfFft" + s, 0, 65536, error)) return false;
        if (!stringIn(root, "tfAvgType" + s, 64, true, error)) return false;
        if (!stringIn(root, "tfPlot" + s, 64, true, error)) return false;
        if (!intIn(root, "tfPhaseSmooth" + s, 0, 64, error)) return false;
        if (!intIn(root, "tfMagSmooth" + s, 0, 64, error)) return false;
        if (!stringIn(root, "tfWeighting" + s, 64, true, error)) return false;
        if (!idStringIn(root, "tfRefDeviceId" + s, 512, error)) return false;
        if (!stringIn(root, "specDeviceName" + s, 512, true, error)) return false;
    }

    // Không thừa trường lạ: schema canonical có 532 trường cố định
    // (gồm 8 kênh vào/2 kênh ra và 2 trường global CaptureStore)
    // + dataFolderCount tên thư mục + 11 trường/trace lịch sử.
    int expected = 532 + dataFolderCount + 11 * hist;
    if (obj->getProperties().size() != expected)
        return fail(juce::String::fromUTF8("Settings có ") + juce::String(obj->getProperties().size())
                    + juce::String::fromUTF8(" trường, schema yêu cầu đúng ") + juce::String(expected));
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
    // Mac dinh truong Main ghi them: suiteSpectrumV2=false de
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
    for (int i = 0; i < 8; ++i) {
        juce::String s(i);
        obj->setProperty("inChanName" + s,
                         i == 0 ? "Left" : i == 1 ? "Right"
                                                  : "Ch " + juce::String(i + 1));
        obj->setProperty("calOffsetCh" + s, 0.0);
        // Use mac dinh false: chi tick/khai cong moi bat kenh vao.
        obj->setProperty("inChanUse" + s, false);
    }
    for (int i = 0; i < 2; ++i) {
        juce::String s(i);
        obj->setProperty("outChanName" + s, i == 0 ? "Left" : "Right");
        obj->setProperty("trimDb" + s, 0.0);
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
// Parser so legacy tron chuoi: "--1", "1abc", "1.2.3", "NaN",
// "Infinity" deu bi tu choi, khong lay tien to hop le thanh so that.
bool legacyParseNum(const juce::String& text, double& value) {
    const auto s = text.trim().replace(",", ".");
    if (s.isEmpty()) return false;
    int i = 0;
    if (s[i] == '+' || s[i] == '-') ++i;
    bool digit = false;
    while (i < s.length() && juce::CharacterFunctions::isDigit(s[i])) {
        digit = true; ++i;
    }
    if (i < s.length() && s[i] == '.') {
        ++i;
        while (i < s.length() && juce::CharacterFunctions::isDigit(s[i])) {
            digit = true; ++i;
        }
    }
    if (!digit) return false;
    if (i < s.length() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < s.length() && (s[i] == '+' || s[i] == '-')) ++i;
        bool expDigit = false;
        while (i < s.length() && juce::CharacterFunctions::isDigit(s[i])) {
            expDigit = true; ++i;
        }
        if (!expDigit) return false;
    }
    if (i != s.length()) return false;
    value = s.getDoubleValue();
    return std::isfinite(value);
}
bool legacyParseInt(const juce::String& text, int& value) {
    double v = 0;
    // Kiem mien/so nguyen tren double truoc khi cast: cast 1e20 sang
    // int la UB tran, ke ca khi sau do moi kiem mien.
    if (!legacyParseNum(text, v)
        || v < -2147483648.0 || v > 2147483647.0
        || std::trunc(v) != v)
        return false;
    value = (int)v;
    return true;
}
bool legacyChannel(const juce::String& text, int& channel) {
    const auto ch = text.trim();
    if (ch == "Left") { channel = 0; return true; }
    if (ch == "Right") { channel = 1; return true; }
    if (!ch.startsWith("In ")) return false;
    int inNo = -1;
    if (!legacyParseInt(ch.substring(3), inNo)
        || inNo < 1 || inNo > 8)
        return false;
    channel = inNo - 1;
    return true;
}
bool legacyNum(const std::map<juce::String, juce::String>& kv,
               const char* key, double& value) {
    auto it = kv.find(key);
    if (it == kv.end()) return false;
    return legacyParseNum(it->second, value);
}
bool legacyNum(const std::map<juce::String, juce::String>& kv,
               const juce::String& key, double& value) {
    auto it = kv.find(key);
    if (it == kv.end()) return false;
    return legacyParseNum(it->second, value);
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
    out = defaultSettings();
    auto* obj = out.getDynamicObject();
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
        int meaCh = -1, refCh = -1;
        if (name.isEmpty()
            || !legacyChannel(p[1], meaCh)
            || !legacyChannel(p[2], refCh) || meaCh == refCh)
            continue;
        bool dup = false;
        for (int i = 0; i < tfCount; ++i)
            if (out.getProperty("tfName" + juce::String(i), "")
                    .toString().equalsIgnoreCase(name))
                dup = true;
        if (dup) continue;
        const juce::String s(tfCount);
        set("tfName" + s, name);
        set("tfMeaCh" + s, meaCh);
        set("tfRefCh" + s, refCh);
        int col = -1;
        legacyParseInt(p[3], col);
        set("tfColor" + s, col >= 0 && col <= 3 ? col : tfCount % 4);
        // Delay legacy parse tron chuoi; hong thi giu mac dinh,
        // khong lay tien to "--1"/"1abc" thanh so that.
        double delay = 0;
        if (legacyParseNum(p[4], delay))
            set("tfDelay" + s, juce::jlimit(-100.0, 100.0, delay));
        set("tfOn" + s, false); // nap lai khong tu Run nhu v0630 Use=false
        if (p.size() >= 7) set("tfDeviceId" + s, p[6].trim());
        if (p.size() >= 8) set("tfRefDeviceId" + s, p[7].trim().substring(0, 512));
        if (p.size() >= 17) {
            int fft = -1;
            if (legacyParseInt(p[9], fft) && fft >= 0 && fft <= 65536)
                set("tfFft" + s, fft);
            set("tfAvgType" + s, p[10].trim().substring(0, 64));
            set("tfPlot" + s, p[11].trim().substring(0, 64));
            set("tfInvert" + s, p[12].trim() == "1");
            int ps = -1, ms = -1;
            if (legacyParseInt(p[13], ps) && ps >= 0 && ps <= 64)
                set("tfPhaseSmooth" + s, ps);
            if (legacyParseInt(p[14], ms) && ms >= 0 && ms <= 64)
                set("tfMagSmooth" + s, ms);
            set("tfWeighting" + s, p[15].trim().substring(0, 64));
            set("tfFollow" + s, p[16].trim() == "1");
        }
        if (p.size() >= 9) {
            int av = -1;
            if (legacyParseInt(p[8], av)
                && (av == 2 || av == 4 || av == 6 || av == 8 || av == 16
                    || av == 32))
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
        int chan = -1;
        if (name.isEmpty() || !legacyChannel(p[2], chan)) continue;
        bool dup = false;
        for (int i = 0; i < specCount; ++i)
            if (out.getProperty("specName" + juce::String(i), "")
                    .toString().equalsIgnoreCase(name))
                dup = true;
        if (dup) continue;
        const juce::String s(specCount);
        set("specName" + s, name);
        set("specChan" + s, chan);
        int col = -1;
        legacyParseInt(p[3], col);
        set("specColor" + s, col >= 0 && col <= 3 ? col : specCount % 4);
        set("specDeviceName" + s, p[1].trim().substring(0, 512));
        if (p.size() >= 6) set("specShow" + s, p[5].trim() != "0");
        if (p.size() >= 7) {
            int slot = -1;
            if (legacyParseInt(p[6], slot) && slot >= 0 && slot <= 7)
                set("specSlot" + s, slot);
        }
        if (p.size() >= 13) {
            int fft = -1, av = 0;
            if (legacyParseInt(p[7], fft)
                && (fft == 4096 || fft == 8192 || fft == 16384))
                set("specFft" + s, fft);
            if (legacyParseInt(p[9], av)
                && (av == -1 || av == 1 || av == 2 || av == 4 || av == 8
                    || av == 16 || av == 32))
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
    // Use=1 nhung khong co InWasapiId (vd ASIO cu) thi chua khai
    // duoc cong WASAPI: tick false, khong tao trang thai I-O gia.
    if (io.count("Use"))
        set("ioInTicked", io.at("Use") == "1"
            && out.getProperty("inputDeviceId", "").toString().trim().isNotEmpty());
    if (legacyNum(io, "Cal", v) && v >= -50 && v <= 150) {
        set("calOffsetCh0", v);
        set("calOffsetCh1", v);
    }
    // I-O 8 kenh v0652: InNUse/InNName/InNCal (N=1..8) ghi de Cal
    // chung tung kenh. Use chi "1" moi bat; gia tri khac ke ca "2"
    // la false. Cal rieng da khai ma hong/ngoai mien -50..150 thi
    // ve 0, khong giu Cal chung cho In1/In2 va khong kep am tham.
    for (int i = 0; i < 8; ++i) {
        const juce::String n(i + 1), s(i);
        const auto useKey = "In" + n + "Use";
        if (io.count(useKey))
            set("inChanUse" + s, io.at(useKey).trim() == "1");
        const auto nameKey = "In" + n + "Name";
        if (io.count(nameKey)) {
            auto name = io.at(nameKey).trim()
                .replace(";", " ").replace("=", " ")
                .replace("\r", " ").replace("\n", " ")
                .substring(0, 64).trim();
            if (name.isNotEmpty()) set("inChanName" + s, name);
        }
        const auto calKey = "In" + n + "Cal";
        if (io.count(calKey)) {
            double cal = 0;
            set("calOffsetCh" + s,
                legacyNum(io, calKey, cal)
                        && cal >= -50.0 && cal <= 150.0
                    ? cal : 0.0);
        }
    }
    if (io.count("AsioDriver"))
        set("asioDriver", io.at("AsioDriver").substring(0, 512));
    if (io.count("AsioClsid"))
        set("asioClsid", io.at("AsioClsid").substring(0, 512));
    if (legacyNum(io, "AsioPair", v)
        && (v == 0 || v == 2 || v == 4 || v == 6))
        set("asioPair", (int)v);
    if (io.count("Driver"))
        set("legacyDriver", io.at("Driver").substring(0, 512));
    // Txt cũ có thể cho thang dB/tần số từng trường hợp lệ nhưng quan
    // hệ không hợp lệ; chuẩn hóa như migrateLegacy trước khi validate.
    juce::var normalized;
    // migrateLegacy da validate ban chuan hoa; neu that bai thi giu
    // nguyen loi do, khong validate lai ban chua chuan hoa de ghi de loi.
    if (!migrateLegacy(out, normalized, error)) return false;
    out = normalized;
    // Khong tu Run/phat o day; Main doc asio*/legacyDriver khi khai I-O.
    return true;
}

namespace {
// Chuỗi số cũ phải parse trọn vẹn; không nhận tiền tố hợp lệ của
// chuỗi hỏng như "--1" hay "1.2.3" thành số thật.
bool parseStrictNumber(const juce::String& text, double& value) {
    const auto s = text.trim().replace(",", ".");
    if (s.isEmpty()) return false;
    int i = 0;
    if (s[i] == '+' || s[i] == '-') ++i;
    bool digit = false;
    while (i < s.length() && juce::CharacterFunctions::isDigit(s[i])) {
        digit = true; ++i;
    }
    if (i < s.length() && s[i] == '.') {
        ++i;
        while (i < s.length() && juce::CharacterFunctions::isDigit(s[i])) {
            digit = true; ++i;
        }
    }
    if (!digit) return false;
    if (i < s.length() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < s.length() && (s[i] == '+' || s[i] == '-')) ++i;
        bool expDigit = false;
        while (i < s.length() && juce::CharacterFunctions::isDigit(s[i])) {
            expDigit = true; ++i;
        }
        if (!expDigit) return false;
    }
    if (i != s.length()) return false;
    value = s.getDoubleValue();
    return std::isfinite(value);
}

void normalizeScale(juce::DynamicObject& obj, const juce::String& topKey,
                    const juce::String& bottomKey,
                    const juce::String& fMinKey,
                    const juce::String& fMaxKey) {
    auto num = [&](const juce::String& key, double& value) {
        auto v = obj.getProperty(key);
        if (!(v.isDouble() || v.isInt()) || !std::isfinite((double)v))
            return false;
        value = (double)v;
        return true;
    };
    double rawTop = 0.0, rawBottom = 0.0, rawFMin = 0.0, rawFMax = 0.0;
    // Chỉ chuẩn hóa giá trị số trong miền cũ/Main đã biết; chuỗi,
    // NaN/inf hoặc số cực đoan giữ nguyên để validate từ chối.
    if (num(topKey, rawTop) && num(bottomKey, rawBottom)
        && rawTop >= -140.0 && rawTop <= 30.0
        && rawBottom >= -160.0 && rawBottom <= 30.0) {
        const double top = juce::jlimit(-60.0, 30.0, rawTop);
        const double bottom = juce::jlimit(-140.0, top - 6.0, rawBottom);
        obj.setProperty(topKey, top);
        obj.setProperty(bottomKey, bottom);
    }

    if (!num(fMinKey, rawFMin) || !num(fMaxKey, rawFMax)
        || rawFMin < 10.0 || rawFMin > 20000.0
        || rawFMax < 20.0 || rawFMax > 40000.0)
        return;
    double fMin = juce::jmin(rawFMin, 19999.0);
    double fMax = rawFMax;
    if (fMax <= fMin * 2.0) {
        fMax = juce::jmin(40000.0, fMin * 2.0 + juce::jmax(0.1, fMin * 0.001));
        if (fMax <= fMin * 2.0) fMin = fMax / 2.0 - 0.1;
    }
    obj.setProperty(fMinKey, fMin);
    obj.setProperty(fMaxKey, fMax);
}
} // namespace

bool SettingsStore::migrateLegacy(const juce::var& root, juce::var& out, juce::String* error) {
    if (!root.isObject() || root.getDynamicObject() == nullptr) {
        if (error) *error = juce::String::fromUTF8("Settings cũ không phải object JSON");
        return false;
    }
    auto version = root.getProperty("schemaVersion", juce::var());
    if (!version.isVoid()
        && (!version.isInt()
            || (juce::int64)version != (juce::int64)schemaVersion)) {
        if (error) *error = juce::String::fromUTF8("schemaVersion không hỗ trợ chuyển đổi");
        return false;
    }
    // Giữ nguyên mọi giá trị cũ, chỉ điền mặc định cho trường còn thiếu.
    auto* obj = new juce::DynamicObject();
    auto& props = root.getDynamicObject()->getProperties();
    for (int i = 0; i < props.size(); ++i)
        obj->setProperty(props.getName(i), props.getValueAt(i));
    auto defaults = defaultSettings();
    auto& defProps = defaults.getDynamicObject()->getProperties();
    for (int i = 0; i < defProps.size(); ++i)
        if (!obj->hasProperty(defProps.getName(i)))
            obj->setProperty(defProps.getName(i), defProps.getValueAt(i));
    // ID cu chi gom khoang trang khong phai dinh danh thiet bi:
    // chuan hoa ve rong de bo tick, validate thang van tu choi dang nay.
    for (auto* key : {"inputDeviceId", "outputDeviceId", "asioDriver",
                      "asioClsid", "legacyDriver"}) {
        auto v = obj->getProperty(key);
        if (v.isString() && v.toString().isNotEmpty()
            && v.toString().trim().isEmpty())
            obj->setProperty(key, "");
    }
    for (int i = 0; i < 4; ++i) {
        for (auto* prefix : {"tfDeviceId", "tfRefDeviceId"}) {
            const auto key = juce::String(prefix) + juce::String(i);
            auto v = obj->getProperty(key);
            if (v.isString() && v.toString().isNotEmpty()
                && v.toString().trim().isEmpty())
                obj->setProperty(key, "");
        }
        // Settings cu Mea=Ref: giu Mea, dua Ref sang kenh ke tiep
        // thay vi bao corrupt toan bo settings. Validate thang cho
        // settings moi van tu choi Mea=Ref.
        auto mea = obj->getProperty("tfMeaCh" + juce::String(i));
        auto ref = obj->getProperty("tfRefCh" + juce::String(i));
        if (mea.isInt() && ref.isInt()
            && (juce::int64)mea >= 0 && (juce::int64)mea <= 7
            && (juce::int64)ref >= 0 && (juce::int64)ref <= 7
            && (juce::int64)mea == (juce::int64)ref)
            obj->setProperty("tfRefCh" + juce::String(i),
                             (int)(((juce::int64)mea + 1) % 8));
    }
    // Settings cu chua co tick I-O: da co id thiet bi = da khai tu
    // truoc, mo I-O tick san + hien cong; chua co id thi chua tick.
    if (!root.getDynamicObject()->hasProperty("ioInTicked"))
        obj->setProperty("ioInTicked",
            obj->getProperty("inputDeviceId").toString().trim().isNotEmpty());
    if (!root.getDynamicObject()->hasProperty("ioOutTicked"))
        obj->setProperty("ioOutTicked",
            obj->getProperty("outputDeviceId").toString().trim().isNotEmpty());
    // Settings cu tick=true ma ID rong: bo tick khi chuyen doi,
    // validate thang van tu choi trang thai gia nay.
    if (obj->getProperty("ioInTicked").isBool()
        && (bool)obj->getProperty("ioInTicked")
        && obj->getProperty("inputDeviceId").toString().trim().isEmpty())
        obj->setProperty("ioInTicked", false);
    if (obj->getProperty("ioOutTicked").isBool()
        && (bool)obj->getProperty("ioOutTicked")
        && obj->getProperty("outputDeviceId").toString().trim().isEmpty())
        obj->setProperty("ioOutTicked", false);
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
    // Con lai cua truong Main (suite=false, genMask=3, friendly rong,
    // 8 kenh vao/2 kenh ra + cal/trim 0 + use, preset/config rong,
    // tfMag 18/-18, tfSlotVisible, traceFolder=-1/traceArchived=false)
    // da duoc vong dien mac dinh o tren xu ly.

    // Chuẩn hóa dạng cũ đã biết, không nới validate:
    // - asioPair bool của Main cũ không chứa PairStart nên về 0;
    //   số thực nguyên {0,2,4,6} thành số nguyên.
    {
        auto pair = obj->getProperty("asioPair");
        if (pair.isBool()) obj->setProperty("asioPair", 0);
        else if (pair.isDouble() && std::isfinite((double)pair)
                 && ((double)pair == 0.0 || (double)pair == 2.0
                     || (double)pair == 4.0 || (double)pair == 6.0))
            obj->setProperty("asioPair", (int)(double)pair);
    }
    // - Tên kênh cũ tối đa 256: quá 64 thì về tên mặc định như Main
    //   saveSettings, không cắt cụt âm thầm; quá 256 vẫn bị từ chối.
    for (int i = 0; i < 8; ++i) {
        const auto key = "inChanName" + juce::String(i);
        auto v = obj->getProperty(key);
        if (v.isString() && v.toString().length() > 64
            && v.toString().length() <= 256)
            obj->setProperty(key, "In" + juce::String(i + 1));
    }
    for (int i = 0; i < 2; ++i) {
        const auto key = "outChanName" + juce::String(i);
        auto v = obj->getProperty(key);
        if (v.isString() && v.toString().length() > 64
            && v.toString().length() <= 256)
            obj->setProperty(key, i == 0 ? "Left" : "Right");
        // Trim cũ -24..24: phần dương quá trần mới 12 được kẹp về 12;
        // ngoài miền cũ vẫn để validate từ chối.
        const auto trimKey = "trimDb" + juce::String(i);
        auto trim = obj->getProperty(trimKey);
        if ((trim.isDouble() || trim.isInt())
            && std::isfinite((double)trim)
            && (double)trim >= -24.0 && (double)trim <= 24.0)
            obj->setProperty(trimKey,
                             juce::jlimit(-60.0, 12.0, (double)trim));
    }
    // - Thang dB/tần số ui + preset về cùng miền validate/Main save.
    normalizeScale(*obj, "uiDbTop", "uiDbBottom", "uiFMin", "uiFMax");
    for (int i = 0; i < 9; ++i) {
        const juce::String s(i);
        normalizeScale(*obj, "presetDbTop" + s, "presetDbBottom" + s,
                       "presetFMin" + s, "presetFMax" + s);
    }
    // Settings cu chua tach Capture Spectrum/TF: capture cu deu la TF,
    // mau theo thu tu, offset 0 — giu nguyen du lieu, khong bao corrupt.
    auto histVar = obj->getProperty("captureHistorySize");
    int histN = histVar.isInt()
        ? (int)juce::jlimit((juce::int64)0,
                            (juce::int64)CaptureStore::maxHistory,
                            (juce::int64)histVar)
        : 0;
    for (int h = 0; h < histN; ++h) {
        juce::String hs(h);
        if (!obj->hasProperty("histKind" + hs))
            obj->setProperty("histKind" + hs, CaptureStore::kindTF);
        if (!obj->hasProperty("histColour" + hs))
            obj->setProperty("histColour" + hs, h % CaptureStore::numColours);
        if (!obj->hasProperty("histOffset" + hs))
            obj->setProperty("histOffset" + hs, 0.0);
        if (!obj->hasProperty("histDelayMs" + hs))
            obj->setProperty("histDelayMs" + hs, juce::var()); // chưa biết, không bịa 0 ms
        else {
            auto delay = obj->getProperty("histDelayMs" + hs);
            if (delay.isString()) {
                if (delay.toString().trim().isEmpty())
                    obj->setProperty("histDelayMs" + hs, juce::var());
                else {
                    double parsed = 0.0;
                    if (parseStrictNumber(delay.toString(), parsed))
                        obj->setProperty("histDelayMs" + hs, parsed);
                }
            }
        }
        if (!obj->hasProperty("histStamp" + hs))
            obj->setProperty("histStamp" + hs, "");
        else {
            auto stamp = obj->getProperty("histStamp" + hs);
            if (stamp.isInt() || stamp.isDouble()) {
                const double n = (double)stamp;
                if (std::isfinite(n) && n == std::floor(n)
                    && std::abs(n) <= 9007199254740991.0)
                    obj->setProperty("histStamp" + hs,
                                     juce::String((juce::int64)n));
                else if (std::isfinite(n))
                    obj->setProperty("histStamp" + hs, juce::String(n, 6));
            }
        }
    }
    out = juce::var(obj);
    return validate(out, error);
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

// Sao chép byte-exact qua file tạm duy nhất, kiểm copy + move + nội dung
// đích; bất kỳ bước lỗi nào cũng không ghi đè/mất bản đích tốt hiện có.
static bool copyFileVerified(const juce::File& source, const juce::File& target,
                             const juce::String& sourceText) {
    if (target.exists() && !target.existsAsFile()) return false;
    auto tmp = uniqueTmpSibling(target, "copy");
    if (tmp == juce::File()) return false;
    if (!source.copyFileTo(tmp) || tmp.loadFileAsString() != sourceText
        || tmp.getSize() != source.getSize()) {
        tmp.deleteFile();
        return false;
    }
    if (!moveVerified(tmp, target, sourceText)) {
        tmp.deleteFile();
        return false;
    }
    return true;
}

static bool writeViaTmpVerified(const juce::String& text, const juce::File& target) {
    if (target.exists() && !target.existsAsFile()) return false;
    auto tmp = uniqueTmpSibling(target, "rollback");
    if (tmp == juce::File()) return false;
    if (!writeTextVerified(tmp, text) || !moveVerified(tmp, target, text)) {
        tmp.deleteFile();
        return false;
    }
    return true;
}

SettingsDocument SettingsStore::load() const {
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
    auto fail = [&](const juce::String& why) {
        if (error != nullptr) *error = why;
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

    auto parent = file_.getParentDirectory();
    if (parent.exists() && !parent.isDirectory())
        return fail(juce::String::fromUTF8("Thư mục chứa settings không phải thư mục: ")
                    + parent.getFullPathName());
    auto dirResult = parent.createDirectory();
    if (dirResult.failed() || !parent.isDirectory())
        return fail(juce::String::fromUTF8("Không tạo được thư mục settings: ")
                    + dirResult.getErrorMessage());
    if (file_.exists() && !file_.existsAsFile())
        return fail(juce::String::fromUTF8("settings.json đang là thư mục, không ghi đè: ")
                    + file_.getFullPathName());
    auto bak = backupFile();
    if (bak.exists() && !bak.existsAsFile())
        return fail(juce::String::fromUTF8("settings.bak.json đang là thư mục, không ghi đè bản dự phòng: ")
                    + bak.getFullPathName());

    const bool mainExists = file_.existsAsFile();
    const bool bakExists = bak.existsAsFile();
    const juce::String mainText = mainExists ? file_.loadFileAsString() : juce::String();
    const juce::String bakText = bakExists ? bak.loadFileAsString() : juce::String();
    const bool mainUsable = mainExists && usableSettings(juce::JSON::parse(mainText));
    const bool bakUsable = bakExists && usableSettings(juce::JSON::parse(bakText));
    (void)bakUsable;

    // Sao lưu file hỏng trước; copy lỗi thì dừng, chưa ghi đè gì cả.
    if (preserveCorrupt) {
        if (mainExists && !mainUsable
            && !copyFileVerified(file_, file_.getSiblingFile("settings.corrupt.json"),
                                 mainText))
            return fail(juce::String::fromUTF8(
                "Không sao lưu được settings hỏng thành settings.corrupt.json, chưa lưu gì"));
        if (bakExists && !bakUsable
            && !copyFileVerified(bak, file_.getSiblingFile("settings.bak.corrupt.json"),
                                 bakText))
            return fail(juce::String::fromUTF8(
                "Không sao lưu được bản dự phòng hỏng thành settings.bak.corrupt.json, chưa lưu gì"));
    }

    // Ghi nội dung mới vào file tạm duy nhất + verify trước khi thay chính.
    const juce::String newText = juce::JSON::toString(rootToSave);
    auto tmp = uniqueTmpSibling(file_, "save");
    if (tmp == juce::File())
        return fail(juce::String::fromUTF8("Không tạo được tên file tạm duy nhất để lưu settings"));
    if (!writeTextVerified(tmp, newText)
        || !validate(juce::JSON::parse(tmp.loadFileAsString()))) {
        tmp.deleteFile();
        return fail(juce::String::fromUTF8("Ghi/kiểm tra file tạm settings lỗi, bản cũ giữ nguyên"));
    }

    // Chỉ file chính còn hợp lệ mới thành .bak mới; copy lỗi thì dừng,
    // settings chính và .bak tốt hiện có đều giữ nguyên.
    if (mainUsable && !copyFileVerified(file_, bak, mainText)) {
        tmp.deleteFile();
        return fail(juce::String::fromUTF8(
            "Không sao chép được settings hiện tại sang settings.bak.json, chưa ghi đè settings chính"));
    }

    if (!moveVerified(tmp, file_, newText)) {
        tmp.deleteFile();
        // Move/verify lỗi mà file chính đã đổi khác bản cũ: rollback bản cũ.
        const bool mainIntact = mainExists
            ? (file_.existsAsFile() && file_.loadFileAsString() == mainText)
            : !file_.existsAsFile();
        bool rolledBack = mainIntact;
        if (!mainIntact)
            rolledBack = mainExists ? writeViaTmpVerified(mainText, file_)
                                    : file_.deleteFile();
        return fail(juce::String::fromUTF8("Thay settings.json bằng bản mới lỗi")
                    + (rolledBack
                           ? juce::String::fromUTF8(", bản cũ đã giữ/khôi phục nguyên")
                           : juce::String::fromUTF8(", KHÔNG khôi phục được bản cũ")));
    }

    // Verify sau ghi: đọc lại từ đĩa, đúng nội dung + đúng schema.
    if (!file_.existsAsFile() || file_.loadFileAsString() != newText
        || !validate(juce::JSON::parse(file_.loadFileAsString()))) {
        bool rolledBack = mainExists ? writeViaTmpVerified(mainText, file_)
                                     : file_.deleteFile();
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
    obj->setProperty("inChanName7", "In 8 do");
    obj->setProperty("calOffsetCh0", 94.5);
    obj->setProperty("calOffsetCh1", 0.0);
    obj->setProperty("calOffsetCh7", -1.25);
    obj->setProperty("trimDb0", -60.0);
    obj->setProperty("trimDb1", 12.0);
    obj->setProperty("inChanUse1", false);
    obj->setProperty("inChanUse7", false);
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
    {
        // Mea=Ref trung kenh tuyet doi va tick thiet bi ID rong bi tu choi.
        auto meaRef = makeGoodSettings(2);
        meaRef.getDynamicObject()->setProperty("tfMeaCh0", 3);
        meaRef.getDynamicObject()->setProperty("tfRefCh0", 3);
        auto tickNoId = makeGoodSettings(2);
        tickNoId.getDynamicObject()->setProperty("ioInTicked", true);
        tickNoId.getDynamicObject()->setProperty("inputDeviceId", "");
        auto tickOutNoId = makeGoodSettings(2);
        tickOutNoId.getDynamicObject()->setProperty("ioOutTicked", true);
        tickOutNoId.getDynamicObject()->setProperty("outputDeviceId", "  ");
        check(juce::String::fromUTF8("tfMeaCh=tfRefCh va tick ID rong bi tu choi"),
              !SettingsStore::validate(meaRef)
                  && !SettingsStore::validate(tickNoId)
                  && !SettingsStore::validate(tickOutNoId));
        {
            auto whitespaceId = makeGoodSettings(2);
            whitespaceId.getDynamicObject()->setProperty("ioInTicked", false);
            whitespaceId.getDynamicObject()->setProperty("inputDeviceId", "   ");
            juce::var migratedOld;
            const bool migratedOk =
                SettingsStore::migrateLegacy(meaRef, migratedOld);
            auto oldWhitespace = makeGoodSettings(2);
            oldWhitespace.getDynamicObject()->setProperty("inputDeviceId", "   ");
            oldWhitespace.getDynamicObject()->setProperty("ioInTicked", true);
            juce::var migratedWhitespace;
            const bool migratedWhitespaceOk =
                SettingsStore::migrateLegacy(oldWhitespace, migratedWhitespace);
            check(juce::String::fromUTF8("ID khoang trang validate tu choi, migrate cu chuan hoa; Mea=Ref cu khong corrupt"),
                  !SettingsStore::validate(whitespaceId)
                      && migratedOk
                      && (int)migratedOld.getProperty("tfMeaCh0", -1) == 3
                      && (int)migratedOld.getProperty("tfRefCh0", -1) == 4
                      && migratedWhitespaceOk
                      && migratedWhitespace.getProperty("inputDeviceId", "x")
                             .toString().isEmpty()
                      && !(bool)migratedWhitespace.getProperty("ioInTicked", true));
            juce::var hugeLegacy;
            const bool hugeOk = SettingsStore::importLegacyV0630(
                "", "TF A;Left;Right;1e20;0;1;dev;dev;16;1e20;MTW;Polar;1;1e20;6;None;1\n",
                "", "", hugeLegacy);
            check(juce::String::fromUTF8("legacy int 1e20 bi tu choi truoc cast, giu mac dinh"),
                  hugeOk
                      && (int)hugeLegacy.getProperty("tfColor0", -1) == 0
                      && (int)hugeLegacy.getProperty("tfFft0", -1) == 0);
        }
        // Parser legacy tron chuoi + import In1-In8 Use/Name/Cal.
        juce::var io8; juce::String io8Err;
        const bool io8Ok = SettingsStore::importLegacyV0630(
            "GenLevel=--1\n",
            "TF A;Left;Right;1abc;1abc;1\n"
            "TF B;In 3;In 8;1;0;1\n",
            "",
            "Cal=10\n"
            "In1Use=1\nIn1Name=Mic chinh\nIn1Cal=11.5\n"
            "In2Cal=999\n"
            "In3Use=0\nIn3Name=Sub mic\nIn3Cal=-2.25\n"
            "In8Use=1\nIn8Name=Ref xa\nIn8Cal=149.5\n"
            "In5Cal=999\nIn6Cal=NaN\nIn7Cal=Infinity\nIn4Use=2\n",
            io8, &io8Err);
        check(juce::String::fromUTF8("legacy GenLevel=--1/delay 1abc khong thanh so, In1-In8 Use/Name/Cal giu nguyen"),
              io8Ok
                  && (double)io8.getProperty("genLevelDb", 0) == -48.0
                  && (double)io8.getProperty("tfDelay0", -999) == 0.0
                  && (int)io8.getProperty("tfEngines", 0) == 2
                  && (int)io8.getProperty("tfMeaCh1", -1) == 2
                  && (int)io8.getProperty("tfRefCh1", -1) == 7
                  && (bool)io8.getProperty("inChanUse0", false)
                  && io8.getProperty("inChanName0", "").toString() == "Mic chinh"
                  && (double)io8.getProperty("calOffsetCh0", 0) == 11.5
                  && (double)io8.getProperty("calOffsetCh1", -1) == 0.0
                  && !(bool)io8.getProperty("inChanUse3", true)
                  && !(bool)io8.getProperty("inChanUse2", true)
                  && io8.getProperty("inChanName2", "").toString() == "Sub mic"
                  && (double)io8.getProperty("calOffsetCh2", 0) == -2.25
                  && (bool)io8.getProperty("inChanUse7", false)
                  && io8.getProperty("inChanName7", "").toString() == "Ref xa"
                  && (double)io8.getProperty("calOffsetCh7", 0) == 149.5
                  && (double)io8.getProperty("calOffsetCh4", -1) == 0.0
                  && (double)io8.getProperty("calOffsetCh5", -1) == 0.0
                  && (double)io8.getProperty("calOffsetCh6", -1) == 0.0);
        for (const char* bad : {"GenLevel=1abc\n", "GenLevel=1.2.3\n",
                                "GenLevel=NaN\n", "GenLevel=Infinity\n"}) {
            juce::var badOut;
            check(juce::String::fromUTF8("legacy so hong giu mac dinh -48: ") + bad,
                  SettingsStore::importLegacyV0630(bad, "", "", "", badOut)
                      && (double)badOut.getProperty("genLevelDb", 0) == -48.0);
        }
        // In3-In8 qua save/load giu nguyen.
        SettingsStore io8Store(dir.getChildFile("settings-io8.json"));
        juce::var io8Back;
        const bool io8RoundTrip = io8Ok && io8Store.save(io8, false)
            && io8Store.load().root.isObject();
        if (io8RoundTrip) io8Back = io8Store.load().root;
        check(juce::String::fromUTF8("In3-In8 Use/Name/Cal qua save/load"),
              io8RoundTrip
                  && !(bool)io8Back.getProperty("inChanUse2", true)
                  && io8Back.getProperty("inChanName7", "").toString() == "Ref xa"
                  && (double)io8Back.getProperty("calOffsetCh7", 0) == 149.5);
    }
    check(juce::String::fromUTF8("thiếu trường bị từ chối"),
          !SettingsStore::validate(juce::JSON::parse("{\"engines\":2}")));
    check(juce::String::fromUTF8("JSON hỏng bị từ chối"), !SettingsStore::validate(juce::JSON::parse("hong")));
    auto outOfRange = makeGoodSettings(2);
    outOfRange.getDynamicObject()->setProperty("specFft0", 2048);
    check(juce::String::fromUTF8("giá trị ngoài khoảng bị từ chối"), !SettingsStore::validate(outOfRange));
    auto extra = makeGoodSettings(2);
    extra.getDynamicObject()->setProperty("truongLa", 1);
    check(juce::String::fromUTF8("trường lạ bị từ chối"), !SettingsStore::validate(extra));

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
        auto badUiScale = makeGoodSettings(2);
        badUiScale.getDynamicObject()->setProperty("uiFMin", 19999.5);
        badUiScale.getDynamicObject()->setProperty("uiFMax", 40000.0);
        auto badPresetScale = makeGoodSettings(2);
        badPresetScale.getDynamicObject()->setProperty("presetFMin0", 19999.5);
        badPresetScale.getDynamicObject()->setProperty("presetFMax0", 40000.0);
        check(juce::String::fromUTF8("ui/preset fMin trên 19999 bị từ chối"),
              !SettingsStore::validate(badUiScale)
                  && !SettingsStore::validate(badPresetScale));
    }

    // ---- Doc dang Main ghi (532 + dataFolderN + 11*hist): validate/luu/nap,
    // lech thu muc/thua truong/sai khoang bi tu choi ----
    {
        auto mainShaped = makeGoodSettings(2);
        juce::String mainErr;
        check(juce::String::fromUTF8("doc dạng Main ghi qua validate (532+2 thư mục+22 lịch sử trường)"),
              SettingsStore::validate(mainShaped, &mainErr)
                  && mainShaped.getDynamicObject()->getProperties().size()
                         == 532 + 2 + 11 * 2);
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
                  && (double)mr.getProperty("trimDb0", 0) == -60.0
                  && (double)mr.getProperty("trimDb1", 0) == 12.0
                  && mr.getProperty("inChanName7", "").toString() == "In 8 do"
                  && (double)mr.getProperty("calOffsetCh7", 0) == -1.25
                  && !(bool)mr.getProperty("inChanUse7", true)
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
        check(juce::String::fromUTF8("int64 vượt int không bị cắt thành giá trị hợp lệ"),
              rangeBad("engines", juce::int64(4294967297LL))
                  && rangeBad("schemaVersion",
                              (juce::int64)SettingsStore::schemaVersion
                                  + juce::int64(4294967296LL))
                  && rangeBad("tfMeaCh0", juce::int64(4294967299LL)));
        check(juce::String::fromUTF8("spec/tfEngines ngoài 0..4 bị từ chối"),
              rangeBad("specEngines", 5) && rangeBad("tfEngines", -1));
        check(juce::String::fromUTF8("activeOutputPreset/configMode ngoài khoảng bị từ chối"),
              rangeBad("activeOutputPreset", 9) && rangeBad("configMode0", 3));
        check(juce::String::fromUTF8("calOffsetCh/trimDb ngoài khoảng bị từ chối"),
              rangeBad("calOffsetCh0", 150.1) && rangeBad("calOffsetCh7", -50.1)
                  && rangeBad("trimDb0", -60.1) && rangeBad("trimDb1", 12.1));
        check(juce::String::fromUTF8("tên kênh quá 64/asioPair bool bị từ chối ở validate"),
              rangeBad("inChanName7", juce::String::repeatedString("x", 65))
                  && rangeBad("outChanName1", juce::String::repeatedString("x", 65))
                  && rangeBad("asioPair", true) && rangeBad("asioPair", 1));
        check(juce::String::fromUTF8("histDelayMs chuỗi/histStamp số bị từ chối ở validate"),
              rangeBad("histDelayMs0", "1.25")
                  && rangeBad("histDelayMs0", "--1")
                  && rangeBad("histStamp0", 123));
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

        // Settings cu truoc khi Main ghi truong moi: go sach cac
        // truong do (+ dataFolderN), migrate dien mac dinh, spec/tf
        // lay tu engines cu, du lieu cu (engines/Capture) giu nguyen.
        auto legacyMain = makeGoodSettings(3);
        auto* lmo = legacyMain.getDynamicObject();
        for (auto* key : {"suiteSpectrumV2", "genOutputMask", "specEngines", "tfEngines",
                          "friendlyIn", "friendlyOut", "loopback", "activeOutputPreset",
                          "showSpectroFrame", "showArchived", "tfMagTop", "tfMagBottom",
                          "dataFolderCount", "dataFolder0", "dataFolder1"})
            lmo->removeProperty(key);
        for (int i = 0; i < 8; ++i) {
            juce::String s(i);
            for (auto* key : {"inChanName", "calOffsetCh", "inChanUse"})
                lmo->removeProperty(juce::String(key) + s);
        }
        for (int i = 0; i < 2; ++i) {
            juce::String s(i);
            for (auto* key : {"outChanName", "trimDb", "outChanUse"})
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
        check(juce::String::fromUTF8("settings cũ thiếu trường Main không qua schema thẳng"),
              !SettingsStore::validate(legacyMain));
        juce::var legacyMainOut;
        check(juce::String::fromUTF8("settings cũ thiếu trường Main chuyển đổi được"),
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
                  && legacyMainOut.getProperty("inChanName7", "").toString() == "Ch 8"
                  && legacyMainOut.getProperty("outChanName1", "").toString() == "Right"
                  && !(bool)legacyMainOut.getProperty("inChanUse0", true)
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

        // Dạng cũ đã biết được chuẩn hóa ở migrate, validate vẫn chặt.
        auto legacyForms = makeGoodSettings(2);
        auto* lfo = legacyForms.getDynamicObject();
        lfo->setProperty("asioPair", true);
        lfo->setProperty("inChanName7", juce::String::repeatedString("x", 80));
        lfo->setProperty("outChanName1", juce::String::repeatedString("y", 80));
        lfo->setProperty("trimDb1", 24.0);
        lfo->setProperty("uiDbTop", -70.0);
        lfo->setProperty("uiDbBottom", -150.0);
        lfo->setProperty("uiFMin", 20000.0);
        lfo->setProperty("uiFMax", 40000.0);
        lfo->setProperty("presetFMin0", 19999.5);
        lfo->setProperty("presetFMax0", 40000.0);
        lfo->setProperty("presetDbTop0", 30.0);
        lfo->setProperty("presetDbBottom0", 29.0);
        lfo->setProperty("histDelayMs0", "1,25");
        lfo->setProperty("histStamp0", 123456);
        lfo->removeProperty("histDelayMs1");
        juce::var legacyFormsOut;
        check(juce::String::fromUTF8("migrate asioPair bool/tên kênh/trim/thang/hist dạng cũ"),
              SettingsStore::migrateLegacy(legacyForms, legacyFormsOut)
                  && SettingsStore::validate(legacyFormsOut)
                  && (int)legacyFormsOut.getProperty("asioPair", -1) == 0
                  && legacyFormsOut.getProperty("inChanName7", "").toString() == "In8"
                  && legacyFormsOut.getProperty("outChanName1", "").toString() == "Right"
                  && (double)legacyFormsOut.getProperty("trimDb1", 0) == 12.0
                  && (double)legacyFormsOut.getProperty("uiDbTop", 0) == -60.0
                  && (double)legacyFormsOut.getProperty("uiDbBottom", 0) == -140.0
                  && (double)legacyFormsOut.getProperty("uiFMin", 0) == 19999.0
                  && (double)legacyFormsOut.getProperty("uiFMax", 0)
                         > (double)legacyFormsOut.getProperty("uiFMin", 0) * 2.0
                  && (double)legacyFormsOut.getProperty("presetFMin0", 0) == 19999.0
                  && (double)legacyFormsOut.getProperty("presetDbTop0", 0) == 30.0
                  && (double)legacyFormsOut.getProperty("presetDbBottom0", 0) == 24.0
                  && (double)legacyFormsOut.getProperty("histDelayMs0", 0) == 1.25
                  && legacyFormsOut.getProperty("histStamp0", "").toString() == "123456"
                  && legacyFormsOut.getProperty("histDelayMs1", juce::var(1)).isVoid());
        auto legacyBadDelay = makeGoodSettings(2);
        legacyBadDelay.getDynamicObject()->setProperty("histDelayMs0", "--1");
        juce::var legacyBadDelayOut;
        check(juce::String::fromUTF8("migrate histDelayMs chuỗi hỏng vẫn bị từ chối"),
              !SettingsStore::migrateLegacy(legacyBadDelay, legacyBadDelayOut));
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

    dir.deleteRecursively();
    log += allOk ? "SELFTEST PASS settings/capture/session/ui-preset-tab/migration/perf/paint-offscreen\n"
                 : "SELFTEST FAIL settings\n";
    return allOk;
}

} // namespace mn
