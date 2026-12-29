#include "ConfigSnapshot.h"
#include <cmath>

namespace mn {

ConfigSnapshotStore::ConfigSnapshotStore(juce::File file) : file_(std::move(file)) {}

juce::File ConfigSnapshotStore::defaultFile() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("MakeNoise");
    dir.createDirectory();
    return dir.getChildFile("configs.json");
}

juce::var ConfigSnapshotStore::emptyRoot() {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("schemaVersion", schemaVersion);
    juce::Array<juce::var> slots;
    for (int i = 0; i < slotCount; ++i) slots.add(juce::var());
    obj->setProperty("slots", juce::var(slots));
    return juce::var(obj);
}

bool ConfigSnapshotStore::validate(const juce::var& root, juce::String* error) {
    auto fail = [&](const juce::String& why) { if (error) *error = why; return false; };
    if (!root.isObject() || root.getDynamicObject() == nullptr)
        return fail(juce::String::fromUTF8("configs.json không phải object JSON"));
    if ((int)root.getProperty("schemaVersion", -1) != schemaVersion)
        return fail(juce::String::fromUTF8("configs.json schemaVersion không hỗ trợ"));
    auto slots = root.getProperty("slots", juce::var());
    if (!slots.isArray() || slots.getArray()->size() != slotCount)
        return fail(juce::String::fromUTF8("configs.json phải có đúng 9 ô cấu hình"));
    for (int i = 0; i < slotCount; ++i) {
        auto s = (*slots.getArray())[(size_t)i];
        if (s.isVoid() || s.isUndefined()) continue;
        if (!s.isObject() || s.getDynamicObject() == nullptr)
            return fail(juce::String::fromUTF8("Ô cấu hình ") + juce::String(i + 1)
                        + juce::String::fromUTF8(" không phải object"));
        auto name = s.getProperty("name", juce::var());
        if (!name.isString() || name.toString().trim().isEmpty()
            || name.toString().length() > 64)
            return fail(juce::String::fromUTF8("Ô cấu hình ") + juce::String(i + 1)
                        + juce::String::fromUTF8(" thiếu tên hợp lệ"));
        auto snap = s.getProperty("snapshot", juce::var());
        if (!snap.isObject() || snap.getDynamicObject() == nullptr)
            return fail(juce::String::fromUTF8("Ô cấu hình ") + juce::String(i + 1)
                        + juce::String::fromUTF8(" thiếu snapshot"));
        // Snapshot toan bo phai co du cac nhom chinh; thieu la ban cu/hong,
        // khong nap nua voi roi bao da khoi phuc toan bo.
        for (auto* key : {"device", "engines", "tabs", "ui", "generator", "spl"})
            if (!snap.getProperty(key, juce::var()).isObject())
                return fail(juce::String::fromUTF8("Snapshot ô ") + juce::String(i + 1)
                            + juce::String::fromUTF8(" thiếu nhóm ") + key);
        // Validate chat tung truong: sai kieu/ngoai mien la hong, khong
        // kep am tham roi bao khoi phuc dung snapshot.
        auto bad = [&](const char* what) {
            return fail(juce::String::fromUTF8("Snapshot ô ") + juce::String(i + 1)
                        + juce::String::fromUTF8(" sai trường ") + what);
        };
        auto isNum = [](const juce::var& v) {
            return (v.isInt() || v.isInt64() || v.isDouble())
                   && std::isfinite((double)v);
        };
        auto intIn = [&](const juce::var& g, const juce::String& k, int lo, int hi) {
            auto v = g.getProperty(k, juce::var());
            return isNum(v) && (double)v == (int)(double)v
                   && (int)v >= lo && (int)v <= hi;
        };
        auto numIn = [&](const juce::var& g, const juce::String& k, double lo, double hi) {
            auto v = g.getProperty(k, juce::var());
            return isNum(v) && (double)v >= lo && (double)v <= hi;
        };
        auto boolF = [](const juce::var& g, const juce::String& k) {
            return g.getProperty(k, juce::var()).isBool();
        };
        auto strF = [](const juce::var& g, const juce::String& k, int maxLen = 256) {
            auto v = g.getProperty(k, juce::var());
            return v.isString() && v.toString().length() <= maxLen;
        };
        auto dev = snap.getProperty("device", juce::var());
        auto eng = snap.getProperty("engines", juce::var());
        auto tb = snap.getProperty("tabs", juce::var());
        auto ui = snap.getProperty("ui", juce::var());
        auto gen = snap.getProperty("generator", juce::var());
        auto spl = snap.getProperty("spl", juce::var());
        if (!intIn(dev, "backend", 1, 4) || !intIn(dev, "rate", 1, 3)
            || !intIn(dev, "buffer", 1, 4) || !strF(dev, "inputId")
            || !strF(dev, "outputId") || !boolF(dev, "ioIncomplete")
            || !boolF(dev, "loopback") || !intIn(dev, "activeOutputPreset", 0, 8))
            return bad("device");
        // ioIncomplete phai khop id: thieu mot phia ma ghi false la hong,
        // nap vao se tu dien thiet bi mac dinh mo nham.
        bool incomplete = (bool)dev.getProperty("ioIncomplete", false);
        bool missingId = dev.getProperty("inputId", "").toString().isEmpty()
                         || dev.getProperty("outputId", "").toString().isEmpty();
        if (missingId && !incomplete) return bad("device.ioIncomplete");
        for (int c = 0; c < 8; ++c) { juce::String cs(c);
            if (!strF(dev, "inChanName" + cs, 64) || !boolF(dev, "inChanUse" + cs)
                || !numIn(dev, "calOffsetCh" + cs, -50, 150)) return bad("device in channel"); }
        for (int c = 0; c < 2; ++c) { juce::String cs(c);
            if (!strF(dev, "outChanName" + cs, 64) || !boolF(dev, "outChanUse" + cs)
                || !numIn(dev, "trimDb" + cs, -60, 12)) return bad("device out channel"); }
        if (!intIn(eng, "specCount", 0, 4) || !intIn(eng, "tfCount", 0, 4)
            || !intIn(eng, "selected", 0, 3))
            return bad("engines count");
        int maxCount = juce::jmax((int)eng.getProperty("specCount", 0),
                                  (int)eng.getProperty("tfCount", 0));
        if ((int)eng.getProperty("selected", 0) >= juce::jmax(1, maxCount))
            return bad("engines.selected");
        auto octOk = [&](const juce::var& g, const juce::String& k) {
            int v = (int)g.getProperty(k, 0);
            return intIn(g, k, 3, 48) && (v == 3 || v == 6 || v == 12 || v == 24 || v == 48);
        };
        for (int e = 0; e < 4; ++e) {
            juce::String es(e);
            int fft = (int)eng.getProperty("specFft" + es, 0);
            if (!numIn(eng, "delayMs" + es, -100, 100) || !octOk(eng, "bands" + es)
                || !octOk(eng, "phaseBands" + es) || !octOk(eng, "specBands" + es)
                || !(intIn(eng, "avg" + es, 0, 64) && ([](int v){return v==0||v==1||v==2||v==4||v==6||v==8||v==16||v==32||v==64;})((int)eng.getProperty("avg" + es, -1)))
                || !(intIn(eng, "specAvg" + es, -1, 64) && ([](int v){return v==-1||v==1||v==2||v==4||v==8||v==16||v==32||v==64;})((int)eng.getProperty("specAvg" + es, 0)))
                || !boolF(eng, "enabled" + es)
                || !intIn(eng, "meaCh" + es, 0, 7) || !intIn(eng, "refCh" + es, 0, 7)
                || !intIn(eng, "specChan" + es, 0, 7)
                || !intIn(eng, "specColor" + es, 0, 3) || !intIn(eng, "tfColor" + es, 0, 3)
                || !intIn(eng, "specWeight" + es, 0, 4)
                || !(fft == 4096 || fft == 8192 || fft == 16384 || fft == 32768)
                || !numIn(eng, "traceDbOffset" + es, -60, 60)
                || !boolF(eng, "specRunning" + es) || !boolF(eng, "tfRunning" + es)
                // Snapshot cu chua co tfTopMode: mac dinh Lin khi nap,
                // co truong thi phai dung 0 Lin/1 Log/2 ETC.
                || (eng.getProperty("tfTopMode" + es, juce::var()).isVoid()
                    ? false : !intIn(eng, "tfTopMode" + es, 0, 2)))
                return bad("engines slot");
        }
        if (!intIn(tb, "count", 1, 9) || !intIn(tb, "active", 0, 8)
            || (int)tb.getProperty("active", 0) >= (int)tb.getProperty("count", 1))
            return bad("tabs");
        for (int t = 0; t < (int)tb.getProperty("count", 1); ++t) {
            juce::String ts(t);
            if (!strF(tb, "name" + ts, 64)
                || tb.getProperty("name" + ts, "").toString().trim().isEmpty()
                || !boolF(tb, "tfView" + ts) || !boolF(tb, "showData" + ts)
                || !boolF(tb, "showCtrl" + ts) || !intIn(tb, "mode" + ts, 0, 2))
                return bad("tabs slot");
        }
        if (!intIn(ui, "mode", 0, 2) || !boolF(ui, "tfView") || !boolF(ui, "showData")
            || !boolF(ui, "showCtrl") || !boolF(ui, "lightSkin")
            || !numIn(ui, "dbTop", -60, 30) || !numIn(ui, "dbBottom", -140, 30)
            || (double)ui.getProperty("dbBottom", 0) > (double)ui.getProperty("dbTop", 0) - 6
            || !numIn(ui, "fMin", 10, 19999) || !numIn(ui, "fMax", 0, 40000)
            || (double)ui.getProperty("fMax", 0) <= (double)ui.getProperty("fMin", 0) * 2
            || !numIn(ui, "tfMagTop", -40, 40) || !numIn(ui, "tfMagBottom", -40, 40)
            || (double)ui.getProperty("tfMagTop", 0) <= (double)ui.getProperty("tfMagBottom", 0))
            return bad("ui");
        // Generator: freq/level dung mien UI, mask 1..3, wavPath chuoi
        // (rong khi khong dung WAV; type WAV ma khong co duong dan thi
        // nap se bao thieu file, khong phat im lang tuong da co).
        if (!intIn(gen, "type", 0, 7) || !numIn(gen, "freq", 10, 20000)
            || !numIn(gen, "levelDb", -60, 0) || !intIn(gen, "mask", 1, 3)
            || !strF(gen, "wavPath", 1024))
            return bad("generator");
        if (!intIn(spl, "weight", 0, 2) || !boolF(spl, "fast")
            || !numIn(spl, "calOffset", -50, 150))
            return bad("spl");
    }
    return true;
}

ConfigSnapshotStore::Document ConfigSnapshotStore::load() const {
    Document doc;
    doc.exists = file_.existsAsFile();
    if (!doc.exists) { doc.root = emptyRoot(); return doc; }
    auto root = juce::JSON::parse(file_.loadFileAsString());
    juce::String error;
    if (validate(root, &error)) { doc.root = root; return doc; }
    doc.corrupt = true;
    doc.error = error;
    doc.root = emptyRoot();
    return doc;
}

juce::var ConfigSnapshotStore::slotSnapshot(const juce::var& root, int slot) {
    if (slot < 0 || slot >= slotCount || !validate(root)) return {};
    auto s = (*root.getProperty("slots", juce::var()).getArray())[(size_t)slot];
    if (!s.isObject()) return {};
    return s.getProperty("snapshot", juce::var());
}

juce::String ConfigSnapshotStore::slotName(const juce::var& root, int slot) {
    if (slot < 0 || slot >= slotCount || !validate(root)) return {};
    auto s = (*root.getProperty("slots", juce::var()).getArray())[(size_t)slot];
    if (!s.isObject()) return {};
    return s.getProperty("name", "").toString();
}

bool ConfigSnapshotStore::saveSlot(int slot, const juce::String& name,
                                   const juce::var& snapshot,
                                   juce::String* error) const {
    if (slot < 0 || slot >= slotCount) {
        if (error) *error = juce::String::fromUTF8("Ô cấu hình ngoài 1..9");
        return false;
    }
    auto doc = load();
    auto root = doc.root;
    auto* entry = new juce::DynamicObject();
    entry->setProperty("name", name.trim().isEmpty()
                                   ? juce::String::fromUTF8("Cấu hình ") + juce::String(slot + 1)
                                   : name.trim().substring(0, 64));
    entry->setProperty("snapshot", snapshot);
    auto slots = root.getProperty("slots", juce::var());
    slots.getArray()->set(slot, juce::var(entry));
    if (!validate(root, error)) return false;
    file_.getParentDirectory().createDirectory();
    if (doc.corrupt && file_.existsAsFile())
        file_.copyFileTo(file_.getSiblingFile("configs.corrupt.json"));
    auto tmp = file_.getSiblingFile("configs.tmp.json");
    if (!tmp.replaceWithText(juce::JSON::toString(root))) {
        if (error) *error = juce::String::fromUTF8("Không ghi được configs.tmp.json");
        return false;
    }
    if (!validate(juce::JSON::parse(tmp.loadFileAsString()), error)) {
        tmp.deleteFile();
        return false;
    }
    if (!tmp.moveFileTo(file_)) {
        if (error) *error = juce::String::fromUTF8("Không thay được configs.json");
        return false;
    }
    return true;
}

static juce::var sampleSnapshot(const juce::String& deviceId, int mode) {
    // Snapshot mau DAY DU truong that nhu captureConfigSnapshot ghi,
    // gia tri phan biet de round-trip kiem tung truong, khong mau rut gon.
    auto* snap = new juce::DynamicObject();
    auto* dev = new juce::DynamicObject();
    dev->setProperty("backend", 4); dev->setProperty("rate", 2);
    dev->setProperty("buffer", 3);
    dev->setProperty("inputId", deviceId);
    dev->setProperty("outputId", deviceId + "-out");
    dev->setProperty("friendlyIn", "Mic"); dev->setProperty("friendlyOut", "Loa");
    dev->setProperty("loopback", true); dev->setProperty("activeOutputPreset", 2);
    dev->setProperty("ioIncomplete", false);
    for (int c = 0; c < 8; ++c) { juce::String cs(c);
        dev->setProperty("inChanName" + cs, c==0?juce::String::repeatedString("M",64):"In"+cs);
        dev->setProperty("inChanUse" + cs, c < 3);
        dev->setProperty("calOffsetCh" + cs, 1.5 + c);
        if (c < 2) { dev->setProperty("outChanName" + cs, "Out" + cs);
            dev->setProperty("outChanUse" + cs, true);
            dev->setProperty("trimDb" + cs, c==0?-60.0:12.0); } }
    for (int i = 0; i < 9; ++i)
        dev->setProperty("outputPreset" + juce::String(i), "Preset" + juce::String(i));
    snap->setProperty("device", juce::var(dev));
    auto* eng = new juce::DynamicObject();
    eng->setProperty("specCount", 2); eng->setProperty("tfCount", 3);
    eng->setProperty("selected", 1);
    for (int e = 0; e < 4; ++e) { juce::String es(e);
        eng->setProperty("delayMs" + es, e==0?-42.5:5.46-e);
        eng->setProperty("bands" + es, 6); eng->setProperty("phaseBands" + es, 12);
        eng->setProperty("avg" + es, e==0?0:16); eng->setProperty("enabled" + es, e != 3);
        eng->setProperty("meaCh" + es, e==0?6:0); eng->setProperty("refCh" + es, e==0?7:1);
        eng->setProperty("specBands" + es, 48);
        eng->setProperty("deviceId" + es, deviceId);
        eng->setProperty("specName" + es, "Spec" + es);
        eng->setProperty("specColor" + es, e); eng->setProperty("specChan" + es, e==0?7:0);
        eng->setProperty("specWeight" + es, e==0?4:1); eng->setProperty("specAvg" + es, e==0?-1:4);
        eng->setProperty("specFft" + es, 8192);
        eng->setProperty("tfName" + es, "TF" + es);
        eng->setProperty("tfColor" + es, e);
        eng->setProperty("traceDbOffset" + es, 0.5 * e);
        eng->setProperty("specRunning" + es, true);
        eng->setProperty("tfRunning" + es, e < 3);
        eng->setProperty("tfTopMode" + es, e % 3); }
    snap->setProperty("engines", juce::var(eng));
    auto* tb = new juce::DynamicObject();
    tb->setProperty("count", 2); tb->setProperty("active", 1);
    for (int t = 0; t < 9; ++t) { juce::String ts(t);
        tb->setProperty("name" + ts, "Tab " + juce::String(t + 1));
        tb->setProperty("tfView" + ts, t == 1);
        tb->setProperty("showData" + ts, true);
        tb->setProperty("showCtrl" + ts, t != 1);
        tb->setProperty("mode" + ts, t == 1 ? mode : 0); }
    snap->setProperty("tabs", juce::var(tb));
    auto* ui = new juce::DynamicObject();
    ui->setProperty("mode", mode); ui->setProperty("tfView", true);
    ui->setProperty("showData", true); ui->setProperty("showCtrl", false);
    ui->setProperty("showTab", true); ui->setProperty("showCommand", true);
    ui->setProperty("showMeters", true); ui->setProperty("lightSkin", false);
    ui->setProperty("dbTop", -12.0); ui->setProperty("dbBottom", -96.0);
    ui->setProperty("fMin", 20.0); ui->setProperty("fMax", 20000.0);
    ui->setProperty("tfMagTop", 18.0); ui->setProperty("tfMagBottom", -18.0);
    ui->setProperty("showSpectro", false); ui->setProperty("showArchived", false);
    ui->setProperty("peakHold", true);
    for (int i = 0; i < 2; ++i) ui->setProperty("specFrameType" + juce::String(i), i);
    for (int i = 0; i < 3; ++i) {
        ui->setProperty("tfFrameType" + juce::String(i), i);
        ui->setProperty("tfSlotVisible" + juce::String(i), true); }
    snap->setProperty("ui", juce::var(ui));
    auto* gen = new juce::DynamicObject();
    gen->setProperty("type", 4); gen->setProperty("freq", 440.0);
    gen->setProperty("levelDb", -36.0); gen->setProperty("mask", 1);
    gen->setProperty("wavPath", "C:/audio/test.wav");
    snap->setProperty("generator", juce::var(gen));
    auto* spl = new juce::DynamicObject();
    spl->setProperty("weight", 1); spl->setProperty("fast", true);
    spl->setProperty("calOffset", 2.5);
    snap->setProperty("spl", juce::var(spl));
    return juce::var(snap);
}

bool configSnapshotSelfTest(juce::String& log) {
    bool allOk = true;
    auto check = [&](const juce::String& name, bool ok) {
        log += juce::String(ok ? "PASS " : "FAIL ") + name + "\n";
        allOk = allOk && ok;
    };
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                   .getChildFile("MakeNoiseConfigSelfTest-"
                                 + juce::String(juce::Random().nextInt()));
    dir.createDirectory();
    ConfigSnapshotStore store(dir.getChildFile("configs.json"));
    juce::String error;
    check(juce::String::fromUTF8("configs chưa có file thì 9 ô trống"),
          !store.load().exists
              && ConfigSnapshotStore::slotSnapshot(store.load().root, 0).isVoid());
    check(juce::String::fromUTF8("lưu snapshot ô 1"),
          store.saveSlot(0, juce::String::fromUTF8("Dàn cưới"),
                         sampleSnapshot("umc204hd-in", 0), &error));
    check(juce::String::fromUTF8("lưu snapshot ô 9 không đè ô 1"),
          store.saveSlot(8, juce::String::fromUTF8("Đo sub"),
                         sampleSnapshot("xs-in", 2), &error));
    auto doc = store.load();
    check(juce::String::fromUTF8("nạp lại đúng tên/thiết bị/mode từng ô"),
          !doc.corrupt
              && ConfigSnapshotStore::slotName(doc.root, 0).contains("cưới")
              && ConfigSnapshotStore::slotSnapshot(doc.root, 0)
                         .getProperty("device", juce::var())
                         .getProperty("inputId", "").toString() == "umc204hd-in"
              && (int)ConfigSnapshotStore::slotSnapshot(doc.root, 8)
                         .getProperty("ui", juce::var())
                         .getProperty("mode", -1) == 2
              && ConfigSnapshotStore::slotSnapshot(doc.root, 4).isVoid());
    auto bad = sampleSnapshot("x", 0);
    bad.getDynamicObject()->removeProperty("generator");
    check(juce::String::fromUTF8("snapshot thiếu nhóm Generator bị từ chối"),
          !store.saveSlot(1, "Hỏng", bad, &error)
              && ConfigSnapshotStore::slotSnapshot(store.load().root, 1).isVoid());
    check(juce::String::fromUTF8("ô ngoài 1..9 bị từ chối"),
          !store.saveSlot(9, "Ngoài", sampleSnapshot("x", 0), &error));
    // Round-trip that: JSON snapshot nap lai khop nguyen van ban da luu.
    {
        auto want = sampleSnapshot("roundtrip-in", 1);
        bool saved = store.saveSlot(3, "RoundTrip", want, &error);
        auto got = ConfigSnapshotStore::slotSnapshot(store.load().root, 3);
        check(juce::String::fromUTF8("round-trip snapshot khớp nguyên JSON"),
              saved && juce::JSON::toString(got) == juce::JSON::toString(want));
    }
    // Validate chat: tung truong sai bi tu choi, khong kep am tham.
    auto reject = [&](const char* name, const juce::String& group,
                      const juce::String& key, const juce::var& value) {
        auto v = sampleSnapshot("x", 0);
        v.getProperty(group, juce::var()).getDynamicObject()->setProperty(key, value);
        check(juce::String::fromUTF8(name),
              !store.saveSlot(4, "Sai", v, &error)
                  && ConfigSnapshotStore::slotSnapshot(store.load().root, 4).isVoid());
    };
    reject("ioIncomplete false mà thiếu inputId bị từ chối", "device", "inputId", "");
    reject("generator freq ngoài miền bị từ chối", "generator", "freq", 5.0);
    reject("generator level ngoài miền bị từ chối", "generator", "levelDb", 0.1);
    reject("generator mask sai bị từ chối", "generator", "mask", 0);
    reject("In8 cal sai miền bị từ chối", "device", "calOffsetCh7", 999.0);
    reject("In3 use sai kiểu bị từ chối", "device", "inChanUse2", "x");
    reject("trim ngoài -60..12 bị từ chối", "device", "trimDb0", -60.1);
    reject("tên kênh quá 64 bị từ chối", "device", "inChanName0", juce::String::repeatedString("A",65));
    reject("tab active ngoài count bị từ chối", "tabs", "active", 5);
    reject("engine FFT sai bị từ chối", "engines", "specFft0", 12345);
    reject("engine selected ngoài count bị từ chối", "engines", "selected", 3);
    reject("ui dbTop<=dbBottom bị từ chối", "ui", "dbTop", -100.0);
    {   // Chua khai engine nao (0/0) la snapshot hop le: nap vao khong hien the.
        auto v = sampleSnapshot("x", 0);
        auto* e = v.getProperty("engines", juce::var()).getDynamicObject();
        e->setProperty("specCount", 0); e->setProperty("tfCount", 0);
        e->setProperty("selected", 0);
        check(juce::String::fromUTF8("snapshot 0 Spectrum/0 TF (chưa khai) hợp lệ"),
              store.saveSlot(5, "ChuaKhai", v, &error));
    }
    reject("avg=3 bị từ chối", "engines", "avg0", 3);
    reject("specAvg=0 bị từ chối", "engines", "specAvg0", 0);
    reject("specAvg=3 bị từ chối", "engines", "specAvg0", 3);
    { auto v = sampleSnapshot("x", 0); auto* ui2 = v.getProperty("ui", juce::var()).getDynamicObject();
      ui2->setProperty("dbTop", 0.0); ui2->setProperty("dbBottom", -5.9);
      check(juce::String::fromUTF8("hở dB 5.9 bị từ chối"), !store.saveSlot(4, "Sai", v, &error)); }
    { auto v = sampleSnapshot("x", 0); auto* ui2 = v.getProperty("ui", juce::var()).getDynamicObject();
      ui2->setProperty("fMin", 5000.0); ui2->setProperty("fMax", 20000.0);
      ui2->setProperty("dbTop", 0.0); ui2->setProperty("dbBottom", -6.0);
      check(juce::String::fromUTF8("fMin5000/fMax20000 + hở dB đúng 6 hợp lệ"),
            store.saveSlot(6, "Bien", v, &error)); }
    { auto v = sampleSnapshot("x", 0); auto* ui2 = v.getProperty("ui", juce::var()).getDynamicObject();
      ui2->setProperty("fMin", 20.0); ui2->setProperty("fMax", 50.0);
      check(juce::String::fromUTF8("fMin20/fMax50 hợp lệ"), store.saveSlot(7, "Bien2", v, &error));
      ui2->setProperty("fMax", 40.0);
      check(juce::String::fromUTF8("fMax=2*fMin bị từ chối"), !store.saveSlot(4, "Sai", v, &error)); }
    store.file().replaceWithText("{hong");
    auto corrupt = store.load();
    check(juce::String::fromUTF8("configs hỏng báo corrupt, không nạp mù"),
          corrupt.corrupt && corrupt.error.isNotEmpty());
    check(juce::String::fromUTF8("lưu sau hỏng giữ configs.corrupt.json"),
          store.saveSlot(2, juce::String::fromUTF8("Khôi phục"),
                         sampleSnapshot("umc204hd-in", 1), &error)
              && dir.getChildFile("configs.corrupt.json").loadFileAsString() == "{hong"
              && !store.load().corrupt);
    dir.deleteRecursively();
    log += allOk ? "SELFTEST PASS config-snapshot\n" : "SELFTEST FAIL config-snapshot\n";
    return allOk;
}

} // namespace mn
