#include "SettingsStore.h"
#include "CaptureStore.h"
#include "SpectrumEngine.h"
#include "TFEngine.h"
#include "GraphPaint.h"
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
    if (!stringIn(root, "inputDeviceId", 512, true, error)) return false;
    if (!stringIn(root, "outputDeviceId", 512, true, error)) return false;
    if (!boolIn(root, "ioInTicked", error)) return false;
    if (!boolIn(root, "ioOutTicked", error)) return false;

    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        auto delay = root.getProperty("tfDelay" + s, juce::var());
        if ((!delay.isDouble() && !delay.isInt()) || !std::isfinite((double)delay)
            || (double)delay < -5.0 || (double)delay > 15.0)
            return fail(juce::String::fromUTF8("Trường tfDelay") + s + juce::String::fromUTF8(" phải là số -5..15 ms"));
        if (!intIn(root, "tfAvg" + s, 1, 64, error)) return false;
        if (!intOneOf(root, "tfOct" + s, {3, 6, 12, 24, 48}, error)) return false;
        if (!intOneOf(root, "tfPhaseOct" + s, {3, 6, 12, 24, 48}, error)) return false;
        if (!intIn(root, "tfTopMode" + s, 0, 2, error)) return false;
        if (!root.getProperty("tfOn" + s, juce::var()).isBool())
            return fail(juce::String::fromUTF8("Trường tfOn") + s + juce::String::fromUTF8(" phải là true/false"));
        if (!intIn(root, "tfMeaCh" + s, 0, 7, error)) return false;
        if (!intIn(root, "tfRefCh" + s, 0, 7, error)) return false;
        if (!intOneOf(root, "specBands" + s, {3, 6, 12, 24, 48}, error)) return false;
        if (!stringIn(root, "tfDeviceId" + s, 512, true, error)) return false;
        if (!intIn(root, "specWeight" + s, 0, 2, error)) return false;
        if (!intIn(root, "specChan" + s, 0, 1, error)) return false;
        if (!intOneOf(root, "specAvg" + s, {1, 4, 16, 64}, error)) return false;
        if (!intOneOf(root, "specFft" + s, {4096, 8192, 16384, 32768}, error)) return false;
        if (!stringIn(root, "captureMeta" + s, 1024, true, error)) return false;
        if (!stringIn(root, "tfName" + s, 64, false, error)) return false;
        if (!intIn(root, "tfColor" + s, 0, 3, error)) return false;
        if (!stringIn(root, "specName" + s, 64, true, error)) return false;
        if (!intIn(root, "specColor" + s, 0, 3, error)) return false;
        for (auto* key : {"captureMag", "captureHz", "capturePhase", "captureCoh"})
            if (!stringIn(root, juce::String(key) + s, 16384, true, error)) return false;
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
    for (int i = 0; i < 2; ++i)
        if (!intIn(root, "specFrameType" + juce::String(i), 0, 1, error)) return false;
    // Khung tren TF: 0 Lin, 3 Log, 4 ETC; settings cu doi cho khung
    // 0..2 van nap duoc roi MainComponent chuan hoa Phase/Magnitude.
    if (!intIn(root, "tfFrameType0", 0, 4, error)) return false;
    for (int i = 1; i < 3; ++i)
        if (!intIn(root, "tfFrameType" + juce::String(i), 0, 2, error)) return false;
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

    int hist = (int)root.getProperty("captureHistorySize", 0);
    for (int h = 0; h < CaptureStore::maxHistory; ++h) {
        juce::String s(h);
        if (h >= hist) {
            for (auto* key : {"histMag", "histHz", "histPhase", "histCoh", "histMeta", "histVisible",
                              "histKind", "histColour", "histOffset"})
                if (obj->hasProperty(juce::String(key) + s))
                    return fail(juce::String::fromUTF8("Trường lịch sử thừa ") + juce::String(key) + s);
            continue;
        }
        for (auto* key : {"histMag", "histHz", "histPhase", "histCoh"})
            if (!stringIn(root, juce::String(key) + s, 16384, false, error)) return false;
        if (!stringIn(root, "histMeta" + s, 1024, true, error)) return false;
        if (!root.getProperty("histVisible" + s, juce::var()).isBool())
            return fail(juce::String::fromUTF8("Trường histVisible") + s + juce::String::fromUTF8(" phải là true/false"));
        // Loai/mau/offset capture (2026-12-28): Spectrum=0, TF=1.
        if (!intIn(root, "histKind" + s, 0, 1, error)) return false;
        if (!intIn(root, "histColour" + s, 0, CaptureStore::numColours - 1, error)) return false;
        if (!doubleIn(root, "histOffset" + s, -60.0, 60.0, error)) return false;
        juce::String capError;
        if (!CaptureStore::validateFrameStrings(
                root.getProperty("histMag" + s, "").toString(),
                root.getProperty("histHz" + s, "").toString(),
                root.getProperty("histPhase" + s, "").toString(),
                root.getProperty("histCoh" + s, "").toString(), false, &capError))
            return fail(juce::String::fromUTF8("Lịch sử Capture ") + s + ": " + capError);
    }

    // Không thừa trường lạ: 11 gốc + 14 UI + 9 tab x5 + 9 preset x13
    // + 23 trường/engine (them tfPhaseOct + tfTopMode Lin/Log/ETC)
    // + 9 trường/trace lịch sử
    // (them histKind/histColour/histOffset tach Capture Spectrum/TF).
    int expected = 13 + 19 + 45 + 117 + 23 * 4 + 9 * hist;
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
    CaptureStore empty;
    empty.writeTo(*obj); // capture rỗng + sessionTraces/captureHistorySize = 0
    return juce::var(obj);
}

bool SettingsStore::migrateLegacy(const juce::var& root, juce::var& out, juce::String* error) {
    if (!root.isObject() || root.getDynamicObject() == nullptr) {
        if (error) *error = juce::String::fromUTF8("Settings cũ không phải object JSON");
        return false;
    }
    auto version = root.getProperty("schemaVersion", juce::var());
    if (!version.isVoid() && (!version.isInt() || (int)version != schemaVersion)) {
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
    // Settings cu chua co tick I-O: da co id thiet bi = da khai tu
    // truoc, mo I-O tick san + hien cong; chua co id thi chua tick.
    if (!root.getDynamicObject()->hasProperty("ioInTicked"))
        obj->setProperty("ioInTicked",
            obj->getProperty("inputDeviceId").toString().isNotEmpty());
    if (!root.getDynamicObject()->hasProperty("ioOutTicked"))
        obj->setProperty("ioOutTicked",
            obj->getProperty("outputDeviceId").toString().isNotEmpty());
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

SettingsDocument SettingsStore::load() const {
    SettingsDocument doc;
    doc.exists = file_.existsAsFile();
    if (!doc.exists) return doc;
    juce::String error;
    auto root = juce::JSON::parse(file_.loadFileAsString());
    if (validate(root, &error)) { doc.root = root; return doc; }
    juce::var migrated;
    if (migrateLegacy(root, migrated)) {
        doc.root = migrated; doc.migrated = true; return doc;
    }
    doc.error = error;
    auto bak = backupFile();
    if (bak.existsAsFile()) {
        auto bakRoot = juce::JSON::parse(bak.loadFileAsString());
        juce::String bakError;
        if (validate(bakRoot, &bakError)) {
            doc.root = bakRoot;
            doc.usedBackup = true;
            return doc;
        }
        juce::var bakMigrated;
        if (migrateLegacy(bakRoot, bakMigrated)) {
            doc.root = bakMigrated;
            doc.usedBackup = true;
            doc.migrated = true;
            return doc;
        }
        doc.error += juce::String::fromUTF8("; bản dự phòng cũng hỏng: ") + bakError;
    } else {
        doc.error += juce::String::fromUTF8("; không có bản dự phòng");
    }
    doc.corrupt = true;
    return doc;
}

bool SettingsStore::save(const juce::var& root, bool preserveCorrupt) const {
    if (!validate(root)) return false; // root sai schema: không đụng file hiện tại
    file_.getParentDirectory().createDirectory();
    auto bak = backupFile();
    if (preserveCorrupt) {
        if (file_.existsAsFile() && !usableSettings(juce::JSON::parse(file_.loadFileAsString())))
            file_.copyFileTo(file_.getSiblingFile("settings.corrupt.json"));
        if (bak.existsAsFile() && !usableSettings(juce::JSON::parse(bak.loadFileAsString())))
            bak.copyFileTo(file_.getSiblingFile("settings.bak.corrupt.json"));
    }
    // Chỉ file chính còn hợp lệ mới được thành bản dự phòng mới.
    if (file_.existsAsFile() && usableSettings(juce::JSON::parse(file_.loadFileAsString())))
        file_.copyFileTo(bak);
    auto tmp = file_.getSiblingFile("settings.tmp.json");
    if (!tmp.replaceWithText(juce::JSON::toString(root))) return false;
    if (!validate(juce::JSON::parse(tmp.loadFileAsString()))) { tmp.deleteFile(); return false; }
    return tmp.moveFileTo(file_);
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
    check(juce::String::fromUTF8("schema tốt được chấp nhận"), SettingsStore::validate(good, &error));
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
        auto badUi = makeGoodSettings(2);
        badUi.getDynamicObject()->setProperty("uiMode", 9);
        check(juce::String::fromUTF8("UI mode ngoài khoảng bị từ chối"),
              !SettingsStore::validate(badUi));
        auto badPreset = makeGoodSettings(2);
        badPreset.getDynamicObject()->setProperty("presetDbTop0", -120.0);
        check(juce::String::fromUTF8("preset thang dB ngược bị từ chối"),
              !SettingsStore::validate(badPreset));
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
