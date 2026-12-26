#include "SettingsStore.h"
#include "CaptureStore.h"
#include <cmath>
#include <initializer_list>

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

bool SettingsStore::validate(const juce::var& root, juce::String* error) {
    auto fail = [&](const juce::String& why) { if (error) *error = why; return false; };
    if (!root.isObject()) return fail(juce::String::fromUTF8("Settings không phải object JSON"));
    auto* obj = root.getDynamicObject();
    if (obj == nullptr) return fail(juce::String::fromUTF8("Settings không phải object JSON"));

    if (!intOneOf(root, "schemaVersion", {schemaVersion}, error)) return false;
    if (!intIn(root, "engines", 1, 4, error)) return false;
    if (!intIn(root, "oct", 1, 3, error)) return false;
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

    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        auto delay = root.getProperty("tfDelay" + s, juce::var());
        if ((!delay.isDouble() && !delay.isInt()) || !std::isfinite((double)delay)
            || (double)delay < -5.0 || (double)delay > 15.0)
            return fail(juce::String::fromUTF8("Trường tfDelay") + s + juce::String::fromUTF8(" phải là số -5..15 ms"));
        if (!intIn(root, "tfAvg" + s, 1, 64, error)) return false;
        if (!intOneOf(root, "tfOct" + s, {3, 6, 12}, error)) return false;
        if (!root.getProperty("tfOn" + s, juce::var()).isBool())
            return fail(juce::String::fromUTF8("Trường tfOn") + s + juce::String::fromUTF8(" phải là true/false"));
        if (!intIn(root, "tfMeaCh" + s, 0, 7, error)) return false;
        if (!intIn(root, "tfRefCh" + s, 0, 7, error)) return false;
        if (!intOneOf(root, "specBands" + s, {3, 6, 12}, error)) return false;
        if (!stringIn(root, "tfDeviceId" + s, 512, true, error)) return false;
        if (!intIn(root, "specWeight" + s, 0, 2, error)) return false;
        if (!intIn(root, "specChan" + s, 0, 1, error)) return false;
        if (!intOneOf(root, "specAvg" + s, {1, 4, 16}, error)) return false;
        if (!intOneOf(root, "specFft" + s, {8192, 16384}, error)) return false;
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

    int hist = (int)root.getProperty("captureHistorySize", 0);
    for (int h = 0; h < CaptureStore::maxHistory; ++h) {
        juce::String s(h);
        if (h >= hist) {
            for (auto* key : {"histMag", "histHz", "histPhase", "histCoh", "histMeta", "histVisible"})
                if (root.hasProperty(juce::String(key) + s))
                    return fail(juce::String::fromUTF8("Trường lịch sử thừa ") + juce::String(key) + s);
            continue;
        }
        for (auto* key : {"histMag", "histHz", "histPhase", "histCoh"})
            if (!stringIn(root, juce::String(key) + s, 16384, false, error)) return false;
        if (!stringIn(root, "histMeta" + s, 1024, true, error)) return false;
        if (!root.getProperty("histVisible" + s, juce::var()).isBool())
            return fail(juce::String::fromUTF8("Trường histVisible") + s + juce::String::fromUTF8(" phải là true/false"));
        juce::String capError;
        if (!CaptureStore::validateFrameStrings(
                root.getProperty("histMag" + s, "").toString(),
                root.getProperty("histHz" + s, "").toString(),
                root.getProperty("histPhase" + s, "").toString(),
                root.getProperty("histCoh" + s, "").toString(), false, &capError))
            return fail(juce::String::fromUTF8("Lịch sử Capture ") + s + ": " + capError);
    }

    // Không thừa trường lạ: 11 trường gốc + 21 trường/engine + 6 trường/trace lịch sử.
    int expected = 11 + 21 * 4 + 6 * hist;
    if (obj->getProperties().size() != expected)
        return fail(juce::String::fromUTF8("Settings có ") + juce::String(obj->getProperties().size())
                    + juce::String::fromUTF8(" trường, schema yêu cầu đúng ") + juce::String(expected));
    return true;
}

SettingsDocument SettingsStore::load() const {
    SettingsDocument doc;
    doc.exists = file_.existsAsFile();
    if (!doc.exists) return doc;
    juce::String error;
    auto root = juce::JSON::parse(file_.loadFileAsString());
    if (validate(root, &error)) { doc.root = root; return doc; }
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
        if (file_.existsAsFile() && !validate(juce::JSON::parse(file_.loadFileAsString())))
            file_.copyFileTo(file_.getSiblingFile("settings.corrupt.json"));
        if (bak.existsAsFile() && !validate(juce::JSON::parse(bak.loadFileAsString())))
            bak.copyFileTo(file_.getSiblingFile("settings.bak.corrupt.json"));
    }
    // Chỉ file chính còn hợp lệ mới được thành bản dự phòng mới.
    if (file_.existsAsFile() && validate(juce::JSON::parse(file_.loadFileAsString())))
        file_.copyFileTo(bak);
    auto tmp = file_.getSiblingFile("settings.tmp.json");
    if (!tmp.replaceWithText(juce::JSON::toString(root))) return false;
    if (!validate(juce::JSON::parse(tmp.loadFileAsString()))) { tmp.deleteFile(); return false; }
    return tmp.moveFileTo(file_);
}

// ---- Tự kiểm tra ----

static juce::var makeGoodSettings(int engines) {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("schemaVersion", SettingsStore::schemaVersion);
    obj->setProperty("engines", engines);
    obj->setProperty("oct", 2);
    obj->setProperty("backend", 4);
    obj->setProperty("rate", 2);
    obj->setProperty("buffer", 3);
    obj->setProperty("sessionSavedAt", "2026-12-26T15:58:00+07:00");
    obj->setProperty("inputDeviceId", "thiet-bi-vao");
    obj->setProperty("outputDeviceId", "thiet-bi-ra");
    CaptureStore capture;
    capture.perEngine[0].magDb = {-6.0, -12.0};
    capture.perEngine[0].centerHz = {100.0, 1000.0};
    capture.perEngine[0].phaseDeg = {0.0, -45.0};
    capture.perEngine[0].coherence = {0.99, 0.95};
    capture.perEngine[0].valid = true;
    capture.meta[0] = juce::String::fromUTF8("TF1 kiểm tra");
    capture.addToHistory(capture.perEngine[0], capture.meta[0]);
    for (int i = 0; i < 4; ++i) {
        juce::String s(i);
        obj->setProperty("tfDelay" + s, 1.25);
        obj->setProperty("tfAvg" + s, 16);
        obj->setProperty("tfOct" + s, 6);
        obj->setProperty("tfOn" + s, true);
        obj->setProperty("tfMeaCh" + s, 0);
        obj->setProperty("tfRefCh" + s, 1);
        obj->setProperty("specBands" + s, 6);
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
    capture.writeTo(*obj);
    return juce::var(obj);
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
    outOfRange.getDynamicObject()->setProperty("specFft0", 4096);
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

    dir.deleteRecursively();
    log += allOk ? "SELFTEST PASS settings schema/backup/corrupt/no-overwrite\n"
                 : "SELFTEST FAIL settings\n";
    return allOk;
}

} // namespace mn
