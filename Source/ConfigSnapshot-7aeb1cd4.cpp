#include "ConfigSnapshot.h"
#include <algorithm>
#include <cmath>
#include <vector>

// CHUA LAM / DIEM CHAN RA: importLegacyCfgV0630 khai trong header cay
// e0d7d496... nhung header cay khong co trong shared/workspace de doi
// chieu chu ky, nen successor nay KHONG bia than/chu ky legacy. Noise
// cap header cay roi moi dung than that (dinh dang I-O txt v0630 da
// biet o SettingsStore) hoac go khai bao + ghi CHUA LAM o UI; truoc luc
// do khai bao khong than van la no P0, khong trinh nhu da xong.
// Snapshot cung KHONG luu GBF: khoi phuc o khong khoi phuc GBF. Them
// truong GBF can Main capture/apply + validate o day cung luc; truong
// la bi tu choi nen Main khong tu them truong ma khong sua validate.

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

namespace {
// So huu han that: NaN/Infinity/chuoi deu khong phai so hop le.
bool isFiniteNum(const juce::var& v) {
    return (v.isInt() || v.isInt64() || v.isDouble())
           && std::isfinite((double)v);
}
// Kiem mien tren double TRUOC khi cast int: 1e20 bi tu choi, khong UB
// cast tran nhu (int)(double)v cu. Chi cast sau khi da trong [lo,hi].
bool intValueIn(const juce::var& v, int lo, int hi, int* out = nullptr) {
    if (!isFiniteNum(v)) return false;
    const double d = (double)v;
    if (d < (double)lo || d > (double)hi || d != std::floor(d)) return false;
    if (out) *out = (int)d;
    return true;
}
// Khoa schema: truong la o bat ky cap nao bi tu choi kem ten truong,
// khong luu/nap im lang truong khong ai validate.
bool knownKeysOnly(const juce::var& obj,
                   const std::vector<juce::String>& allowed,
                   juce::String* unknown) {
    auto* dyn = obj.getDynamicObject();
    if (dyn == nullptr) return false;
    auto& props = dyn->getProperties();
    for (int i = 0; i < props.size(); ++i) {
        const auto name = props.getName(i).toString();
        if (std::find(allowed.begin(), allowed.end(), name) == allowed.end()) {
            if (unknown) *unknown = name;
            return false;
        }
    }
    return true;
}
bool hasField(const juce::var& g, const juce::String& k) {
    auto* dyn = g.getDynamicObject();
    return dyn != nullptr && dyn->hasProperty(k);
}

// Validate mot o (entry name+snapshot). Tach rieng de load() cuu tung
// o tot khi mot o hong, thay vi ca document corrupt mat 8 o con lai.
bool validateSlotEntry(const juce::var& s, int i, juce::String* error) {
    auto fail = [&](const juce::String& why) {
        if (error) *error = why;
        return false;
    };
    const juce::String slotLabel = juce::String::fromUTF8("Ô cấu hình ")
                                   + juce::String(i + 1);
    if (!s.isObject() || s.getDynamicObject() == nullptr)
        return fail(slotLabel + juce::String::fromUTF8(" không phải object"));
    juce::String unknown;
    if (!knownKeysOnly(s, {"name", "snapshot"}, &unknown))
        return fail(slotLabel + juce::String::fromUTF8(" có trường lạ ")
                    + unknown);
    auto name = s.getProperty("name", juce::var());
    if (!name.isString() || name.toString().trim().isEmpty()
        || name.toString().length() > 64)
        return fail(slotLabel + juce::String::fromUTF8(" thiếu tên hợp lệ"));
    auto snap = s.getProperty("snapshot", juce::var());
    if (!snap.isObject() || snap.getDynamicObject() == nullptr)
        return fail(slotLabel + juce::String::fromUTF8(" thiếu snapshot"));
    // Snapshot toan bo phai co du cac nhom chinh; thieu la ban cu/hong,
    // khong nap nua voi roi bao da khoi phuc toan bo.
    for (auto* key : {"device", "engines", "tabs", "ui", "generator", "spl"})
        if (!snap.getProperty(key, juce::var()).isObject())
            return fail(juce::String::fromUTF8("Snapshot ô ")
                        + juce::String(i + 1)
                        + juce::String::fromUTF8(" thiếu nhóm ") + key);
    if (!knownKeysOnly(snap, {"savedAt", "device", "engines", "tabs", "ui",
                              "generator", "spl"}, &unknown))
        return fail(juce::String::fromUTF8("Snapshot ô ")
                    + juce::String(i + 1)
                    + juce::String::fromUTF8(" có trường lạ ") + unknown);
    auto bad = [&](const char* what) {
        return fail(juce::String::fromUTF8("Snapshot ô ")
                    + juce::String(i + 1)
                    + juce::String::fromUTF8(" sai trường ") + what);
    };
    auto badUnknown = [&](const char* group) {
        return fail(juce::String::fromUTF8("Snapshot ô ")
                    + juce::String(i + 1)
                    + juce::String::fromUTF8(" nhóm ") + group
                    + juce::String::fromUTF8(" có trường lạ ") + unknown);
    };
    auto intIn = [&](const juce::var& g, const juce::String& k, int lo, int hi,
                     int* out = nullptr) {
        return intValueIn(g.getProperty(k, juce::var()), lo, hi, out);
    };
    auto numIn = [&](const juce::var& g, const juce::String& k, double lo,
                     double hi) {
        auto v = g.getProperty(k, juce::var());
        return isFiniteNum(v) && (double)v >= lo && (double)v <= hi;
    };
    auto boolF = [](const juce::var& g, const juce::String& k) {
        return g.getProperty(k, juce::var()).isBool();
    };
    auto strF = [](const juce::var& g, const juce::String& k, int maxLen = 256) {
        auto v = g.getProperty(k, juce::var());
        return v.isString() && v.toString().length() <= maxLen;
    };
    // Truong capture dang luu nhung ban cu co the chua co: co mat thi
    // phai dung kieu/mien, vang mat thi Main dung mac dinh nhu truoc.
    auto optStr = [&](const juce::var& g, const juce::String& k, int maxLen) {
        return !hasField(g, k) || strF(g, k, maxLen);
    };
    auto optBool = [&](const juce::var& g, const juce::String& k) {
        return !hasField(g, k) || boolF(g, k);
    };
    auto optInt = [&](const juce::var& g, const juce::String& k, int lo,
                      int hi) {
        return !hasField(g, k) || intIn(g, k, lo, hi);
    };
    if (!optStr(snap, "savedAt", 64)) return bad("savedAt");
    auto dev = snap.getProperty("device", juce::var());
    auto eng = snap.getProperty("engines", juce::var());
    auto tb = snap.getProperty("tabs", juce::var());
    auto ui = snap.getProperty("ui", juce::var());
    auto gen = snap.getProperty("generator", juce::var());
    auto spl = snap.getProperty("spl", juce::var());
    {
        std::vector<juce::String> keys = {
            "backend", "rate", "buffer", "inputId", "outputId", "friendlyIn",
            "friendlyOut", "loopback", "activeOutputPreset", "ioIncomplete"};
        for (int c = 0; c < 8; ++c) {
            keys.push_back("inChanName" + juce::String(c));
            keys.push_back("inChanUse" + juce::String(c));
            keys.push_back("calOffsetCh" + juce::String(c));
        }
        for (int c = 0; c < 2; ++c) {
            keys.push_back("outChanName" + juce::String(c));
            keys.push_back("outChanUse" + juce::String(c));
            keys.push_back("trimDb" + juce::String(c));
        }
        for (int c = 0; c < 9; ++c)
            keys.push_back("outputPreset" + juce::String(c));
        if (!knownKeysOnly(dev, keys, &unknown)) return badUnknown("device");
    }
    if (!intIn(dev, "backend", 1, 4) || !intIn(dev, "rate", 1, 3)
        || !intIn(dev, "buffer", 1, 4) || !strF(dev, "inputId")
        || !strF(dev, "outputId") || !boolF(dev, "ioIncomplete")
        || !boolF(dev, "loopback") || !intIn(dev, "activeOutputPreset", 0, 8)
        || !optStr(dev, "friendlyIn", 256) || !optStr(dev, "friendlyOut", 256))
        return bad("device");
    for (int c = 0; c < 9; ++c)
        if (!optStr(dev, "outputPreset" + juce::String(c), 256))
            return bad("device outputPreset");
    // ioIncomplete=false ma thieu id la hong. ioIncomplete=true khi du
    // id van hop le: capture ghi true khi nguoi dung khai thieu I-O
    // (ioIncompleteDeclared) du id cu con do, khong chan oan ban that.
    bool incomplete = (bool)dev.getProperty("ioIncomplete", false);
    bool missingId = dev.getProperty("inputId", "").toString().isEmpty()
                     || dev.getProperty("outputId", "").toString().isEmpty();
    if (missingId && !incomplete) return bad("device.ioIncomplete");
    bool inUse[8] = {};
    for (int c = 0; c < 8; ++c) { juce::String cs(c);
        if (!strF(dev, "inChanName" + cs, 64) || !boolF(dev, "inChanUse" + cs)
            || !numIn(dev, "calOffsetCh" + cs, -50, 150))
            return bad("device in channel");
        inUse[c] = (bool)dev.getProperty("inChanUse" + cs, false); }
    for (int c = 0; c < 2; ++c) { juce::String cs(c);
        if (!strF(dev, "outChanName" + cs, 64) || !boolF(dev, "outChanUse" + cs)
            || !numIn(dev, "trimDb" + cs, -60, 12))
            return bad("device out channel"); }
    {
        std::vector<juce::String> keys = {"specCount", "tfCount", "selected"};
        for (int e = 0; e < 4; ++e) {
            const juce::String es(e);
            for (auto* base : {"delayMs", "bands", "phaseBands", "avg",
                               "enabled", "meaCh", "refCh", "specBands",
                               "deviceId", "specName", "specColor", "specChan",
                               "specWeight", "specAvg", "specFft", "tfName",
                               "tfColor", "traceDbOffset", "specRunning",
                               "tfRunning", "tfTopMode"})
                keys.push_back(juce::String(base) + es);
        }
        if (!knownKeysOnly(eng, keys, &unknown)) return badUnknown("engines");
    }
    int specCount = 0, tfCount = 0, selected = 0;
    if (!intIn(eng, "specCount", 0, 4, &specCount)
        || !intIn(eng, "tfCount", 0, 4, &tfCount)
        || !intIn(eng, "selected", 0, 3, &selected))
        return bad("engines count");
    if (selected >= juce::jmax(1, juce::jmax(specCount, tfCount)))
        return bad("engines.selected");
    auto octOk = [&](const juce::var& g, const juce::String& k) {
        int v = 0;
        return intIn(g, k, 3, 48, &v)
               && (v == 3 || v == 6 || v == 12 || v == 24 || v == 48);
    };
    for (int e = 0; e < 4; ++e) {
        juce::String es(e);
        int avg = 0, specAvg = 0, fft = 0, meaCh = 0, refCh = 0, specChan = 0;
        if (!numIn(eng, "delayMs" + es, -100, 100) || !octOk(eng, "bands" + es)
            || !octOk(eng, "phaseBands" + es) || !octOk(eng, "specBands" + es)
            || !intIn(eng, "avg" + es, 0, 64, &avg)
            || !(avg == 0 || avg == 1 || avg == 2 || avg == 4 || avg == 6
                 || avg == 8 || avg == 16 || avg == 32 || avg == 64)
            || !intIn(eng, "specAvg" + es, -1, 64, &specAvg)
            || !(specAvg == -1 || specAvg == 1 || specAvg == 2 || specAvg == 4
                 || specAvg == 8 || specAvg == 16 || specAvg == 32
                 || specAvg == 64)
            || !boolF(eng, "enabled" + es)
            || !intIn(eng, "meaCh" + es, 0, 7, &meaCh)
            || !intIn(eng, "refCh" + es, 0, 7, &refCh)
            || !intIn(eng, "specChan" + es, 0, 7, &specChan)
            || !intIn(eng, "specColor" + es, 0, 3)
            || !intIn(eng, "tfColor" + es, 0, 3)
            || !intIn(eng, "specWeight" + es, 0, 4)
            || !intIn(eng, "specFft" + es, 4096, 32768, &fft)
            || !(fft == 4096 || fft == 8192 || fft == 16384 || fft == 32768)
            || !numIn(eng, "traceDbOffset" + es, -60, 60)
            || !boolF(eng, "specRunning" + es) || !boolF(eng, "tfRunning" + es)
            || !optStr(eng, "deviceId" + es, 512)
            || !optStr(eng, "specName" + es, 64)
            || !optStr(eng, "tfName" + es, 64)
            // Snapshot cu chua co tfTopMode: mac dinh Lin khi nap,
            // co truong thi phai dung 0 Lin/1 Log/2 ETC.
            || !optInt(eng, "tfTopMode" + es, 0, 2))
            return bad("engines slot");
        // Engine dang khai moi doi chieu kenh: TF Mea phai khac Ref va
        // ca Mea/Ref/Spectrum phai nam tren kenh da tick Use. Slot chua
        // khai (ngoai specCount/tfCount) chi kiem mien 0..7 o tren, de
        // snapshot chua khai engine nao van hop le.
        if (e < tfCount && (meaCh == refCh || !inUse[meaCh] || !inUse[refCh]))
            return bad("engines mea/ref/use");
        if (e < specCount && !inUse[specChan])
            return bad("engines specChan/use");
    }
    {
        std::vector<juce::String> keys = {"count", "active"};
        for (int t = 0; t < 9; ++t) {
            const juce::String ts(t);
            for (auto* base : {"name", "tfView", "showData", "showCtrl", "mode"})
                keys.push_back(juce::String(base) + ts);
        }
        if (!knownKeysOnly(tb, keys, &unknown)) return badUnknown("tabs");
    }
    int tabCount = 0, tabActive = 0;
    if (!intIn(tb, "count", 1, 9, &tabCount)
        || !intIn(tb, "active", 0, 8, &tabActive) || tabActive >= tabCount)
        return bad("tabs");
    for (int t = 0; t < 9; ++t) {
        juce::String ts(t);
        if (t < tabCount) {
            if (!strF(tb, "name" + ts, 64)
                || tb.getProperty("name" + ts, "").toString().trim().isEmpty()
                || !boolF(tb, "tfView" + ts) || !boolF(tb, "showData" + ts)
                || !boolF(tb, "showCtrl" + ts) || !intIn(tb, "mode" + ts, 0, 2))
                return bad("tabs slot");
        } else if (!optStr(tb, "name" + ts, 64)
                   || !optBool(tb, "tfView" + ts)
                   || !optBool(tb, "showData" + ts)
                   || !optBool(tb, "showCtrl" + ts)
                   || !optInt(tb, "mode" + ts, 0, 2)) {
            return bad("tabs slot");
        }
    }
    {
        std::vector<juce::String> keys = {
            "mode", "tfView", "showData", "showCtrl", "showTab", "showCommand",
            "showMeters", "lightSkin", "dbTop", "dbBottom", "fMin", "fMax",
            "tfMagTop", "tfMagBottom", "showSpectro", "showArchived",
            "peakHold"};
        for (int i = 0; i < 2; ++i)
            keys.push_back("specFrameType" + juce::String(i));
        for (int i = 0; i < 3; ++i) {
            keys.push_back("tfFrameType" + juce::String(i));
            keys.push_back("tfSlotVisible" + juce::String(i));
        }
        if (!knownKeysOnly(ui, keys, &unknown)) return badUnknown("ui");
    }
    if (!intIn(ui, "mode", 0, 2) || !boolF(ui, "tfView")
        || !boolF(ui, "showData") || !boolF(ui, "showCtrl")
        || !boolF(ui, "lightSkin")
        || !optBool(ui, "showTab") || !optBool(ui, "showCommand")
        || !optBool(ui, "showMeters") || !optBool(ui, "showSpectro")
        || !optBool(ui, "showArchived") || !optBool(ui, "peakHold")
        || !optInt(ui, "specFrameType0", 0, 1)
        || !optInt(ui, "specFrameType1", 0, 1)
        || !optInt(ui, "tfFrameType0", 0, 2)
        || !optInt(ui, "tfFrameType1", 0, 2)
        || !optInt(ui, "tfFrameType2", 0, 2)
        || !optBool(ui, "tfSlotVisible0") || !optBool(ui, "tfSlotVisible1")
        || !optBool(ui, "tfSlotVisible2")
        || !numIn(ui, "dbTop", -60, 30) || !numIn(ui, "dbBottom", -140, 30)
        || (double)ui.getProperty("dbBottom", 0)
               > (double)ui.getProperty("dbTop", 0) - 6
        || !numIn(ui, "fMin", 10, 19999) || !numIn(ui, "fMax", 0, 40000)
        || (double)ui.getProperty("fMax", 0)
               <= (double)ui.getProperty("fMin", 0) * 2
        || !numIn(ui, "tfMagTop", -40, 40) || !numIn(ui, "tfMagBottom", -40, 40)
        || (double)ui.getProperty("tfMagTop", 0)
               <= (double)ui.getProperty("tfMagBottom", 0))
        return bad("ui");
    if (!knownKeysOnly(gen, {"type", "freq", "levelDb", "mask", "wavPath"},
                       &unknown))
        return badUnknown("generator");
    // Generator: freq/level dung mien UI, mask 1..3. Type 5 = WAV
    // (thu tu genBox Main): chon WAV ma wavPath rong la snapshot thieu
    // file, tu choi ngay thay vi nap roi moi bao.
    int genType = 0;
    if (!intIn(gen, "type", 0, 7, &genType)
        || !numIn(gen, "freq", 10, 20000)
        || !numIn(gen, "levelDb", -60, 0) || !intIn(gen, "mask", 1, 3)
        || !strF(gen, "wavPath", 1024)
        || (genType == 5
            && gen.getProperty("wavPath", "").toString().trim().isEmpty()))
        return bad("generator");
    if (!knownKeysOnly(spl, {"weight", "fast", "calOffset"}, &unknown))
        return badUnknown("spl");
    if (!intIn(spl, "weight", 0, 2) || !boolF(spl, "fast")
        || !numIn(spl, "calOffset", -50, 150))
        return bad("spl");
    return true;
}

// Cau truc root: object + schemaVersion nguyen dung + dung 9 o + khong
// truong la. Hong cau truc thi khong cuu tung o duoc (khong biet o nao
// la o nao); hong tung o thi load() cuu cac o tot con lai.
bool rootStructureOk(const juce::var& root, juce::String* error) {
    auto fail = [&](const juce::String& why) {
        if (error) *error = why;
        return false;
    };
    if (!root.isObject() || root.getDynamicObject() == nullptr)
        return fail(juce::String::fromUTF8("configs.json không phải object JSON"));
    juce::String unknown;
    if (!knownKeysOnly(root, {"schemaVersion", "slots"}, &unknown))
        return fail(juce::String::fromUTF8("configs.json có trường lạ ")
                    + unknown);
    // 1.9 khong duoc ep (int) thanh 1: phai nguyen dung schemaVersion.
    if (!intValueIn(root.getProperty("schemaVersion", juce::var()),
                    ConfigSnapshotStore::schemaVersion,
                    ConfigSnapshotStore::schemaVersion))
        return fail(juce::String::fromUTF8("configs.json schemaVersion không hỗ trợ"));
    auto slots = root.getProperty("slots", juce::var());
    if (!slots.isArray() || slots.getArray() == nullptr
        || slots.getArray()->size() != ConfigSnapshotStore::slotCount)
        return fail(juce::String::fromUTF8("configs.json phải có đúng 9 ô cấu hình"));
    return true;
}
} // namespace

bool ConfigSnapshotStore::validate(const juce::var& root, juce::String* error) {
    if (!rootStructureOk(root, error)) return false;
    auto slots = root.getProperty("slots", juce::var());
    juce::StringArray names;
    for (int i = 0; i < slotCount; ++i) {
        auto s = (*slots.getArray())[(size_t)i];
        if (s.isVoid() || s.isUndefined()) continue;
        if (!validateSlotEntry(s, i, error)) return false;
        const auto nm = s.getProperty("name", "").toString().trim();
        for (auto& seen : names)
            if (seen.equalsIgnoreCase(nm)) {
                if (error)
                    *error = juce::String::fromUTF8("Trùng tên ô cấu hình: ")
                             + nm;
                return false;
            }
        names.add(nm);
    }
    return true;
}

ConfigSnapshotStore::Document ConfigSnapshotStore::load() const {
    Document doc;
    doc.exists = file_.existsAsFile();
    if (!doc.exists) { doc.root = emptyRoot(); return doc; }
    const auto text = file_.loadFileAsString();
    if (text.isEmpty()) {
        doc.corrupt = true;
        doc.error = file_.getSize() == 0
            ? juce::String::fromUTF8("configs.json rỗng")
            : juce::String::fromUTF8(
                  "Không đọc được configs.json (quyền/khóa file)");
        doc.root = emptyRoot();
        return doc;
    }
    auto root = juce::JSON::parse(text);
    juce::String error;
    if (!rootStructureOk(root, &error)) {
        doc.corrupt = true;
        doc.error = error;
        doc.root = emptyRoot();
        return doc;
    }
    // Cuu tung o: o hong thanh o trong + bao ro o nao, 8 o tot giu
    // nguyen de lan luu sau khong xoa mat chung. corrupt=true de
    // saveSlot sao luu file goc thanh configs.corrupt*.json truoc khi
    // ghi de, va Main hien canh bao kem error nay.
    auto slots = root.getProperty("slots", juce::var());
    juce::StringArray badSlots, names;
    juce::String firstError;
    int goodSlots = 0;
    for (int i = 0; i < slotCount; ++i) {
        auto s = (*slots.getArray())[(size_t)i];
        if (s.isVoid() || s.isUndefined()) continue;
        juce::String slotError;
        bool ok = validateSlotEntry(s, i, &slotError);
        if (ok) {
            const auto nm = s.getProperty("name", "").toString().trim();
            for (auto& seen : names)
                if (seen.equalsIgnoreCase(nm)) {
                    ok = false;
                    slotError = juce::String::fromUTF8("Trùng tên ô cấu hình: ")
                                + nm;
                }
            if (ok) names.add(nm);
        }
        if (!ok) {
            if (firstError.isEmpty()) firstError = slotError;
            badSlots.add(juce::String::fromUTF8("ô ") + juce::String(i + 1));
            slots.getArray()->set(i, juce::var());
        } else {
            ++goodSlots;
        }
    }
    doc.root = root;
    if (!badSlots.isEmpty()) {
        doc.corrupt = true;
        doc.error = juce::String::fromUTF8("configs.json hỏng ")
                    + badSlots.joinIntoString(", ")
                    + juce::String::fromUTF8(" (") + firstError
                    + juce::String::fromUTF8("); đã cứu ")
                    + juce::String(goodSlots)
                    + juce::String::fromUTF8(" ô tốt còn lại");
    }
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
    const auto trimmedName = name.trim();
    if (trimmedName.length() > 64) {
        if (error)
            *error = juce::String::fromUTF8(
                "Tên ô cấu hình quá 64 ký tự, không cắt im lặng");
        return false;
    }
    auto doc = load();
    auto root = doc.root;
    auto* entry = new juce::DynamicObject();
    entry->setProperty("name", trimmedName.isEmpty()
                                   ? juce::String::fromUTF8("Cấu hình ")
                                         + juce::String(slot + 1)
                                   : trimmedName);
    entry->setProperty("snapshot", snapshot);
    auto slots = root.getProperty("slots", juce::var());
    slots.getArray()->set(slot, juce::var(entry));
    // Validate ca root moi (gom trung ten voi 8 o con lai) truoc khi
    // cham file: snapshot sai thi file cu giu nguyen.
    if (!validate(root, error)) return false;
    auto parent = file_.getParentDirectory();
    if (!parent.isDirectory() && !parent.createDirectory()) {
        if (error)
            *error = juce::String::fromUTF8("Không tạo được thư mục configs.json");
        return false;
    }
    // File cu hong (ke ca hong mot o da cuu): sao luu goc truoc khi ghi
    // de, khong ghi de ban corrupt cu khac noi dung, copy loi thi dung.
    if (doc.corrupt && file_.existsAsFile()) {
        auto backup = file_.getSiblingFile("configs.corrupt.json");
        if (backup.existsAsFile()
            && backup.loadFileAsString() != file_.loadFileAsString())
            backup = file_.getSiblingFile(
                "configs.corrupt-"
                + juce::String(juce::Time::currentTimeMillis()) + "-"
                + juce::String(juce::Random().nextInt(1000000000)) + ".json");
        if (!file_.copyFileTo(backup)) {
            if (error)
                *error = juce::String::fromUTF8(
                    "Không sao lưu được configs.json hỏng, không ghi đè");
            return false;
        }
    }
    // Tmp duy nhat theo thoi gian+ngau nhien: hai instance/luu dong
    // thoi khong tranh mot ten configs.tmp.json co dinh.
    auto tmp = file_.getSiblingFile(
        "configs.tmp-" + juce::String(juce::Time::currentTimeMillis()) + "-"
        + juce::String(juce::Random().nextInt(1000000000)) + ".json");
    const auto written = juce::JSON::toString(root);
    if (!tmp.replaceWithText(written)) {
        tmp.deleteFile();
        if (error) *error = juce::String::fromUTF8("Không ghi được file tạm configs");
        return false;
    }
    if (!validate(juce::JSON::parse(tmp.loadFileAsString()), error)) {
        tmp.deleteFile();
        return false;
    }
    // .bak ban tot truoc: chi cap nhat khi file hien tai khong hong,
    // de ban hong khong de mat ban tot cuoi cung.
    auto bak = file_.getSiblingFile(file_.getFileName() + ".bak");
    const bool haveBak = bak.existsAsFile();
    if (file_.existsAsFile() && !doc.corrupt && !file_.copyFileTo(bak)) {
        tmp.deleteFile();
        if (error)
            *error = juce::String::fromUTF8("Không sao lưu được configs.json.bak");
        return false;
    }
    if (!tmp.moveFileTo(file_)) {
        tmp.deleteFile();
        if (!file_.existsAsFile() && haveBak) bak.copyFileTo(file_);
        if (error) *error = juce::String::fromUTF8("Không thay được configs.json");
        return false;
    }
    // Read-back sau move: noi dung dich phai dung byte da ghi va
    // validate lai duoc; sai thi khoi phuc .bak neu co.
    const auto readBack = file_.loadFileAsString();
    juce::String readError;
    if (readBack != written
        || !validate(juce::JSON::parse(readBack), &readError)) {
        const bool restored = haveBak && bak.copyFileTo(file_);
        if (error)
            *error = juce::String::fromUTF8("Đọc lại configs.json sau khi lưu không khớp")
                     + (restored
                            ? juce::String::fromUTF8(", đã khôi phục configs.json.bak")
                            : juce::String::fromUTF8(", không có .bak để khôi phục"));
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
        dev->setProperty("inChanUse" + cs, c==0||c==1||c==6||c==7);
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

    reject("Mea=Ref bị từ chối", "engines", "meaCh0", 7);
    reject("Mea trên kênh bỏ tick Use bị từ chối", "device", "inChanUse6", false);
    reject("Spectrum trên kênh bỏ tick Use bị từ chối", "engines", "specChan0", 2);
    reject("trường lạ trong device bị từ chối", "device", "truongLa", 1);
    reject("friendlyIn sai kiểu bị từ chối", "device", "friendlyIn", 123);
    reject("outputPreset sai kiểu bị từ chối", "device", "outputPreset0", 123);
    reject("deviceId engine sai kiểu bị từ chối", "engines", "deviceId0", 123);
    reject("specFrameType ngoài miền bị từ chối", "ui", "specFrameType0", 9);
    reject("số nguyên khổng lồ 1e20 bị từ chối không tràn cast", "engines",
           "meaCh0", 1.0e20);
    { auto v = sampleSnapshot("x", 0);
      auto* g = v.getProperty("generator", juce::var()).getDynamicObject();
      g->setProperty("type", 5); g->setProperty("wavPath", "");
      check(juce::String::fromUTF8("Generator WAV mà wavPath rỗng bị từ chối"),
            !store.saveSlot(4, "Sai", v, &error)); }
    { auto v = sampleSnapshot("x", 0);
      v.getDynamicObject()->setProperty("truongLa", 1);
      check(juce::String::fromUTF8("trường lạ trong snapshot bị từ chối"),
            !store.saveSlot(4, "Sai", v, &error)); }
    { auto r = juce::JSON::parse(juce::JSON::toString(store.load().root));
      r.getDynamicObject()->setProperty("schemaVersion", 1.9);
      check(juce::String::fromUTF8("schemaVersion 1.9 bị từ chối"),
            !ConfigSnapshotStore::validate(r, &error));
      r.getDynamicObject()->setProperty("schemaVersion", 1);
      r.getDynamicObject()->setProperty("truongLa", 1);
      check(juce::String::fromUTF8("trường lạ ở root bị từ chối"),
            !ConfigSnapshotStore::validate(r, &error)); }
    check(juce::String::fromUTF8("tên ô trùng bị từ chối"),
          !store.saveSlot(4, juce::String::fromUTF8("Dàn cưới"),
                          sampleSnapshot("x", 0), &error));
    check(juce::String::fromUTF8("tên ô quá 64 bị từ chối không cắt"),
          !store.saveSlot(4, juce::String::repeatedString("A", 65),
                          sampleSnapshot("x", 0), &error));
    {   // Hong mot o cuu o tot + atomic .bak/tmp duy nhat/read-back.
        auto dir2 = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("MakeNoiseConfigSelfTest2-"
                                      + juce::String(juce::Random().nextInt()));
        dir2.createDirectory();
        ConfigSnapshotStore store2(dir2.getChildFile("configs.json"));
        bool ok2 = store2.saveSlot(0, "Tot1", sampleSnapshot("a-in", 0), &error)
                   && store2.saveSlot(1, "SeHong", sampleSnapshot("b-in", 1),
                                      &error);
        check(juce::String::fromUTF8("lưu 2 ô để test cứu ô + .bak"), ok2);
        check(juce::String::fromUTF8("có configs.json.bak, không còn file tạm"),
              dir2.getChildFile("configs.json.bak").existsAsFile()
                  && dir2.findChildFiles(juce::File::findFiles, false,
                                         "configs.tmp-*.json").isEmpty());
        auto broken = juce::JSON::parse(store2.file().loadFileAsString());
        (*broken.getProperty("slots", juce::var()).getArray())[(size_t)1]
            .getProperty("snapshot", juce::var())
            .getProperty("engines", juce::var())
            .getDynamicObject()->setProperty("delayMs0", 999.0);
        store2.file().replaceWithText(juce::JSON::toString(broken));
        auto rescued = store2.load();
        check(juce::String::fromUTF8("hỏng ô 2 vẫn cứu ô 1, báo rõ ô hỏng"),
              rescued.corrupt
                  && rescued.error.contains(juce::String::fromUTF8("ô 2"))
                  && ConfigSnapshotStore::slotName(rescued.root, 0) == "Tot1"
                  && ConfigSnapshotStore::slotSnapshot(rescued.root, 1).isVoid());
        check(juce::String::fromUTF8("lưu ô 3 sau hỏng không mất ô 1 đã cứu"),
              store2.saveSlot(2, "Tot3", sampleSnapshot("c-in", 2), &error)
                  && ConfigSnapshotStore::slotName(store2.load().root, 0) == "Tot1"
                  && ConfigSnapshotStore::slotName(store2.load().root, 2) == "Tot3"
                  && dir2.getChildFile("configs.corrupt.json").existsAsFile());
        dir2.deleteRecursively();
    }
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
