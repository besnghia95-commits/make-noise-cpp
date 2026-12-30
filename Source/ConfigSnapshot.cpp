#include "ConfigSnapshot.h"
#if defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <map>
#include <vector>

// importLegacyCfgV0630: than that theo header cay e0d7d496... (Noise
// cap tu cay 006ebec3). Dinh dang NghiaRTA-cfg-*.txt v0630 doi chieu
// thang .ps1 v0630 (In/InWinMMIdx/InWasapi/InWasapiId/Out/OutWinMMIdx/
// OutWasapi/OutWasapiId/Driver/Friendly/Channel/Cal/Use/AsioDriver/
// AsioClsid/TfMea/TfRef) + SettingsStore::importLegacyV0630. Chi doi
// nhom device id/friendly/ASIO/Driver/Cal; Channel/Use/TfMea/TfRef
// KHONG ap o day (engine/Use la trang thai Main, khong tu Run/phat).
// Snapshot KHONG luu GBF: khoi phuc o khong khoi phuc GBF. Them truong
// GBF can Main capture/apply + validate o day cung luc; truong la bi
// tu choi nen Main khong tu them truong ma khong sua validate.

namespace mn {

ConfigSnapshotStore::ConfigSnapshotStore(juce::File file) : file_(std::move(file)) {}

namespace {
// Ghi toan bo byte xuong file va flush xuong dia truoc khi dong:
// tren Windows CreateFileW + WriteFile lap + FlushFileBuffers (fsync
// that, khong chi flush buffer cua stream); ngoai Windows dung JUCE
// replaceWithText nhu cu. Loi giua chung: file dich co the do dang,
// nen chi goi tren file tam roi thay nguyen tu sang dich that.
bool writeBytesDurable(const juce::File& file, const void* data,
                       size_t bytes) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(file.getFullPathName().toWideCharPointer(),
                           GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const auto* p = static_cast<const unsigned char*>(data);
    size_t left = bytes;
    bool ok = true;
    while (ok && left > 0) {
        const DWORD chunk = (DWORD)std::min<size_t>(left, 1u << 20);
        DWORD done = 0;
        ok = WriteFile(h, p, chunk, &done, nullptr) != FALSE && done > 0;
        if (ok) { p += done; left -= done; }
    }
    if (ok) ok = FlushFileBuffers(h) != FALSE;
    ok = (CloseHandle(h) != FALSE) && ok;
    return ok;
#else
    juce::MemoryBlock block(data, bytes);
    return file.replaceWithData(block.getData(), block.getSize());
#endif
}
bool writeTextDurable(const juce::File& file, const juce::String& text) {
    const auto utf8 = text.toUTF8();
    return writeBytesDurable(file, utf8.getAddress(),
                             utf8.sizeInBytes() - 1);
}
// Thay dich bang file tam nguyen tu: Windows MoveFileExW
// REPLACE_EXISTING|WRITE_THROUGH (metadata thay doi ghi thang xuong
// dia); dich dang bi khoa chia se thi thu lai vai lan ngan roi bao
// loi, khong xoa dich truoc de tranh khoang trong mat file. Ngoai
// Windows: moveFileTo cua JUCE nhu cu.
bool replaceFileDurable(const juce::File& tmp, const juce::File& dest) {
#if defined(_WIN32)
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (MoveFileExW(tmp.getFullPathName().toWideCharPointer(),
                        dest.getFullPathName().toWideCharPointer(),
                        MOVEFILE_REPLACE_EXISTING
                            | MOVEFILE_WRITE_THROUGH)
            != FALSE)
            return true;
        const DWORD err = GetLastError();
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED
            && err != ERROR_LOCK_VIOLATION)
            return false;
        juce::Thread::sleep(20);
    }
    return false;
#else
    return tmp.moveFileTo(dest);
#endif
}
// Flush thu muc chua file (best-effort): Windows mo thu muc bang
// FILE_FLAG_BACKUP_SEMANTICS roi FlushFileBuffers; loi o day khong
// lam hong lan luu da thay file + doc lai khop.
void flushParentDirectory(const juce::File& file) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(
        file.getParentDirectory().getFullPathName().toWideCharPointer(),
        GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(h);
        CloseHandle(h);
    }
#else
    juce::ignoreUnused(file);
#endif
}
juce::File uniqueSiblingTmp(const juce::File& dest, const char* tag) {
    return dest.getSiblingFile(
        dest.getFileName() + "." + tag + "-"
        + juce::String(juce::Time::currentTimeMillis()) + "-"
        + juce::String(juce::Random().nextInt(1000000000)) + ".tmp");
}
// Sao chep nguyen byte src -> dest an toan: ghi tam duy nhat cung
// thu muc + flush + thay nguyen tu + doc lai so byte; loi thi xoa
// tam, dest cu giu nguyen. Dung cho .bak/configs.corrupt/di tru.
bool atomicCopyDurable(const juce::File& src, const juce::File& dest) {
    juce::MemoryBlock bytes;
    if (!src.loadFileAsData(bytes)) return false;
    auto parent = dest.getParentDirectory();
    if (!parent.isDirectory() && !parent.createDirectory()) return false;
    auto tmp = uniqueSiblingTmp(dest, "copy");
    if (!writeBytesDurable(tmp, bytes.getData(), bytes.getSize())
        || !replaceFileDurable(tmp, dest)) {
        tmp.deleteFile();
        return false;
    }
    flushParentDirectory(dest);
    juce::MemoryBlock back;
    return dest.loadFileAsData(back) && back == bytes;
}
} // namespace

bool ConfigSnapshotStore::migrateLegacyConfigsFile(const juce::File& dest,
                                                   const juce::File& legacy,
                                                   juce::String* error) {
    if (dest.existsAsFile()) return true; // ban moi thang, khong dung cu
    if (!legacy.existsAsFile()) {
        if (error)
            *error = juce::String::fromUTF8(
                "Không có configs.json cũ để di trú");
        return false;
    }
    if (!atomicCopyDurable(legacy, dest)) {
        if (error)
            *error = juce::String::fromUTF8(
                "Không di trú được configs.json cũ sang thư mục Make Noise, "
                "bản cũ vẫn giữ nguyên");
        return false;
    }
    if (error) *error = {};
    return true;
}

juce::File ConfigSnapshotStore::defaultFile() {
    const auto appData = juce::File::getSpecialLocation(
        juce::File::userApplicationDataDirectory);
    auto dir = appData.getChildFile("Make Noise");
    dir.createDirectory();
    auto dest = dir.getChildFile("configs.json");
    // Di tru mot lan tu thu muc cu "MakeNoise" (chi ConfigSnapshot
    // tung dung ten nay, Main/settings/log deu "Make Noise"): sao
    // chep khi dich chua co, khong xoa ban cu; loi di tru khong chan
    // mo app, load() se bao chua co file va ban cu van con de cuu tay.
    if (!dest.existsAsFile())
        migrateLegacyConfigsFile(
            dest, appData.getChildFile("MakeNoise")
                      .getChildFile("configs.json"));
    return dest;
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
    // Truong tuy chon nhung chi nhan dung tap gia tri cua pane do:
    // so nguyen trong khoang chung ma sai pane van bi tu choi.
    auto optIntOneOf = [&](const juce::var& g, const juce::String& k,
                           std::initializer_list<int> allowed) {
        if (!hasField(g, k)) return true;
        int v = 0;
        if (!intIn(g, k, -1000000, 1000000, &v)) return false;
        for (int a : allowed)
            if (v == a) return true;
        return false;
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
        // tfFrameType theo tung pane TF: pane tren 0/3/4, pane giua
        // 1/5/6/2, pane duoi 2/5/1/6. Gia tri cua pane khac (du
        // trong 0..6) la snapshot hong, khong nap roi hien sai khung.
        || !optIntOneOf(ui, "tfFrameType0", {0, 3, 4})
        || !optIntOneOf(ui, "tfFrameType1", {1, 5, 6, 2})
        || !optIntOneOf(ui, "tfFrameType2", {2, 5, 1, 6})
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

// --- Legacy cfg v0630 helpers ---
// Doc key=value: dong khong co dau = bo qua, khoa trung lay gia tri
// sau cung (nhu .ps1 nap cfg + SettingsStore::legacyKv). BOM UTF-8
// dau file (Out-File -Encoding UTF8 cua PS5.1 ghi BOM) bo khoi khoa
// dau tien, khong thi khoa dau tien khong bao gio khop.
std::map<juce::String, juce::String> legacyCfgKv(const juce::String& text) {
    std::map<juce::String, juce::String> kv;
    for (auto line : juce::StringArray::fromLines(text)) {
        const int eq = line.indexOfChar('=');
        if (eq <= 0) continue;
        auto key = line.substring(0, eq).trim();
        if (key.isNotEmpty() && key[0] == (juce::juce_wchar) 0xfeff)
            key = key.substring(1).trim();
        if (key.isNotEmpty())
            kv[key] = line.substring(eq + 1).trim();
    }
    return kv;
}
// Parse so tron chuoi nhu SettingsStore::legacyParseNum: "--1",
// "1abc", "1.2.3", "NaN", "Infinity" bi tu choi, khong lay tien to.
bool legacyCfgParseNum(const juce::String& text, double& value) {
    const auto t = text.trim().replace(",", ".");
    if (t.isEmpty()) return false;
    int i = 0;
    if (t[i] == '+' || t[i] == '-') ++i;
    bool digit = false;
    while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
        digit = true; ++i;
    }
    if (i < t.length() && t[i] == '.') {
        ++i;
        while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
            digit = true; ++i;
        }
    }
    if (!digit) return false;
    if (i < t.length() && (t[i] == 'e' || t[i] == 'E')) {
        ++i;
        if (i < t.length() && (t[i] == '+' || t[i] == '-')) ++i;
        bool expDigit = false;
        while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
            expDigit = true; ++i;
        }
        if (!expDigit) return false;
    }
    if (i != t.length()) return false;
    value = t.getDoubleValue();
    return std::isfinite(value);
}
// Gia tri legacy dung duoc lam id/friendly: khong rong, khong phai
// placeholder "(...)" cua combo chua chon (.ps1 tu xoa Out dang
// "(...)" khi luu), khong qua gioi han validate 256 ky tu. Sai thi
// bo qua truong, khong cat im lang thanh id khac.
bool legacyCfgUsable(const std::map<juce::String, juce::String>& kv,
                     const char* key, juce::String& out) {
    auto it = kv.find(key);
    if (it == kv.end()) return false;
    out = it->second.trim();
    return out.isNotEmpty() && !out.startsWithChar('(')
           && out.length() <= 256;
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

bool ConfigSnapshotStore::importLegacyCfgV0630(const juce::var& baseSnapshot,
                                               const juce::String& cfgText,
                                               juce::var& outSnapshot,
                                               juce::String* error) {
    // Snapshot nen phai hop le nguyen ven truoc khi de legacy len:
    // validate dung validateSlotEntry nhu mot o that, khong nap nua
    // voi len nen hong roi bao da nhap xong.
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty("name", "legacy-base");
        entry->setProperty("snapshot", baseSnapshot);
        juce::String baseError;
        if (!validateSlotEntry(juce::var(entry), 0, &baseError)) {
            if (error)
                *error = juce::String::fromUTF8(
                             "Snapshot nền không hợp lệ, không nhập cfg cũ: ")
                         + baseError;
            return false;
        }
    }
    // Ban sao sau qua JSON: sua device khong cham snapshot nen cua
    // Main (DynamicObject dung chung), ke ca khi nhap that bai giua
    // chung. Nen da validate nen JSON parse lai phai thanh cong.
    auto snap = juce::JSON::parse(juce::JSON::toString(baseSnapshot));
    auto* dev = snap.getProperty("device", juce::var()).getDynamicObject();
    if (dev == nullptr) {
        if (error)
            *error = juce::String::fromUTF8(
                "Snapshot nền thiếu nhóm device, không nhập cfg cũ");
        return false;
    }
    const auto kv = legacyCfgKv(cfgText);
    // DynamicObject::getProperty chi 1 doi so (khac var::getProperty
    // 2 doi so): thieu khoa tra var void -> mac dinh 4 nhu truoc.
    const juce::var backendVar = dev->getProperty("backend");
    const int baseBackend = backendVar.isVoid() ? 4 : (int) backendVar;
    // Driver: WinMM=1, WASAPI=2 Shared/3 Exclusive (cfg cu khong ghi
    // shared/exclusive: nen dang WASAPI thi giu nguyen 2/3, nen khac
    // thi Shared nhu .ps1), ASIO=4. Driver la/rong bo qua, giu nen.
    int backend = baseBackend;
    bool driverKnown = false;
    auto driverIt = kv.find("Driver");
    if (driverIt != kv.end()) {
        const auto d = driverIt->second.trim();
        if (d.equalsIgnoreCase("WinMM")) { backend = 1; driverKnown = true; }
        else if (d.equalsIgnoreCase("WASAPI")) {
            backend = (baseBackend == 2 || baseBackend == 3) ? baseBackend : 2;
            driverKnown = true;
        } else if (d.equalsIgnoreCase("ASIO")) { backend = 4; driverKnown = true; }
    }
    if (driverKnown) dev->setProperty("backend", backend);
    const bool backendChanged = driverKnown
        && ((backend == 1) != (baseBackend == 1)
            || (backend == 4) != (baseBackend == 4)
            || ((backend == 2 || backend == 3)
                != (baseBackend == 2 || baseBackend == 3)));
    // Id theo dung Driver hieu luc. ASIO mot thiet bi cho ca thu/phat:
    // AsioClsid uu tien "asio:{CLSID}" nhu DeviceInfo.id C++, thieu
    // CLSID moi "asio:<ten driver>" (Main/AsioBackend nhan id cu).
    // WASAPI giu nguyen endpoint id legacy nhu SettingsStore (khong
    // bia tien to wasapi: ContainerId khac endpoint GUID, thiet bi
    // vang mat thi Main bao incomplete, khong mo nham). WinMM giu ten
    // legacy In/Out (idx khong co trong schema snapshot).
    juce::String inId, outId;
    bool haveIn = false, haveOut = false;
    if (backend == 4) {
        juce::String asioId;
        if (legacyCfgUsable(kv, "AsioClsid", asioId)
            || legacyCfgUsable(kv, "AsioDriver", asioId)) {
            if (!asioId.startsWith("asio:")) asioId = "asio:" + asioId;
            if (asioId.length() <= 256) {
                inId = outId = asioId;
                haveIn = haveOut = true;
            }
        }
    } else if (backend == 2 || backend == 3) {
        haveIn = legacyCfgUsable(kv, "InWasapiId", inId);
        haveOut = legacyCfgUsable(kv, "OutWasapiId", outId);
    } else {
        haveIn = legacyCfgUsable(kv, "In", inId);
        haveOut = legacyCfgUsable(kv, "Out", outId);
    }
    if (haveIn) dev->setProperty("inputId", inId);
    if (haveOut) dev->setProperty("outputId", outId);
    // Doi Driver ma cfg khong co id cho Driver moi: xoa id cu cua
    // Driver khac + incomplete, khong giu id WASAPI duoi backend ASIO
    // de Main mo nham. Cung Driver thi id thieu giu nguyen nen.
    if (backendChanged && !haveIn) dev->setProperty("inputId", "");
    if (backendChanged && !haveOut) dev->setProperty("outputId", "");
    const bool missingId
        = dev->getProperty("inputId").toString().isEmpty()
          || dev->getProperty("outputId").toString().isEmpty();
    if (missingId)
        dev->setProperty("ioIncomplete", true);
    else if (haveIn && haveOut)
        dev->setProperty("ioIncomplete", false);
    // Friendly: Friendly la ten than thien thu (SettingsStore map
    // friendlyIn), thieu thi ten thiet bi theo Driver; phat tu ten
    // Out/OutWasapi, ASIO dung ten driver cho ca hai phia.
    juce::String friendly;
    if (legacyCfgUsable(kv, "Friendly", friendly)
        || (backend == 4 && legacyCfgUsable(kv, "AsioDriver", friendly))
        || ((backend == 2 || backend == 3)
            && legacyCfgUsable(kv, "InWasapi", friendly))
        || (backend == 1 && legacyCfgUsable(kv, "In", friendly)))
        dev->setProperty("friendlyIn", friendly);
    if ((backend == 4 && legacyCfgUsable(kv, "AsioDriver", friendly))
        || ((backend == 2 || backend == 3)
            && legacyCfgUsable(kv, "OutWasapi", friendly))
        || (backend == 1 && legacyCfgUsable(kv, "Out", friendly)))
        dev->setProperty("friendlyOut", friendly);
    // Cal chung v0630 ap In1/In2 nhu SettingsStore; InNCal rieng
    // (txt 8 kenh moi hon) ghi de tung kenh, da khai ma hong/ngoai
    // -50..150 thi ve 0 dung kenh do, khong kep/giu Cal chung.
    // Cal sai/thieu: giu nguyen nen, khong dat 0 im lang.
    double cal = 0;
    auto calIt = kv.find("Cal");
    if (calIt != kv.end() && legacyCfgParseNum(calIt->second, cal)
        && cal >= -50.0 && cal <= 150.0) {
        dev->setProperty("calOffsetCh0", cal);
        dev->setProperty("calOffsetCh1", cal);
    }
    for (int c = 0; c < 8; ++c) {
        auto it = kv.find("In" + juce::String(c + 1) + "Cal");
        if (it == kv.end()) continue;
        double v = 0;
        dev->setProperty("calOffsetCh" + juce::String(c),
                         legacyCfgParseNum(it->second, v)
                                     && v >= -50.0 && v <= 150.0
                             ? v : 0.0);
    }
    // Validate lai ket qua truoc khi tra; hong thi khong giao ban
    // nua voi, outSnapshot giu nguyen gia tri nguoi goi dang co.
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty("name", "legacy-result");
        entry->setProperty("snapshot", snap);
        juce::String resultError;
        if (!validateSlotEntry(juce::var(entry), 0, &resultError)) {
            if (error)
                *error = juce::String::fromUTF8(
                             "Cfg cũ cho snapshot không hợp lệ: ")
                         + resultError;
            return false;
        }
    }
    outSnapshot = snap;
    if (error) *error = {};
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
                    + (goodSlots > 0
                           ? juce::String::fromUTF8("); đã cứu ")
                                 + juce::String(goodSlots)
                                 + juce::String::fromUTF8(" ô tốt còn lại")
                           : juce::String::fromUTF8(
                                 "); không cứu được ô nào"));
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
        if (!atomicCopyDurable(file_, backup)) {
            if (error)
                *error = juce::String::fromUTF8(
                    "Không sao lưu được configs.json hỏng, không ghi đè");
            return false;
        }
    }
    // Tmp duy nhat theo thoi gian+ngau nhien: hai instance/luu dong
    // thoi khong tranh mot ten configs.tmp.json co dinh.
    auto tmp = uniqueSiblingTmp(file_, "tmp");
    const auto written = juce::JSON::toString(root);
    // Ghi tam + FlushFileBuffers truoc khi thay: mat dien sau khi
    // thay khong de lai configs.json nua voi/trong.
    if (!writeTextDurable(tmp, written)) {
        tmp.deleteFile();
        if (error) *error = juce::String::fromUTF8("Không ghi được file tạm configs");
        return false;
    }
    if (!validate(juce::JSON::parse(tmp.loadFileAsString()), error)) {
        tmp.deleteFile();
        return false;
    }
    // .bak ban tot truoc: chi cap nhat khi file hien tai khong hong,
    // de ban hong khong de mat ban tot cuoi cung. Trang thai dich
    // truoc khi ghi duoc ghi lai de rollback dung ca lan luu dau
    // (chua co file dich/.bak) va lan luu tao .bak dau tien: ban cu
    // chi kiem haveBak TRUOC khi copy nen .bak vua tao khong duoc
    // dung de khoi phuc, file moi hong o lai tren dia.
    auto bak = file_.getSiblingFile(file_.getFileName() + ".bak");
    const bool hadDest = file_.existsAsFile();
    const auto priorText = hadDest ? file_.loadFileAsString() : juce::String();
    bool bakReady = bak.existsAsFile();
    if (hadDest && !doc.corrupt) {
        if (!atomicCopyDurable(file_, bak)) {
            tmp.deleteFile();
            if (error)
                *error = juce::String::fromUTF8("Không sao lưu được configs.json.bak");
            return false;
        }
        bakReady = true;
    }
    // Rollback ve dung trang thai truoc khi ghi: co file dich thi
    // khoi phuc noi dung cu (uu tien .bak vua sao luu khi ban cu
    // tot), chua co file dich thi xoa file moi ghi do dang.
    auto rollback = [&]() -> bool {
        if (!hadDest)
            return !file_.existsAsFile() || file_.deleteFile();
        if (!doc.corrupt && bakReady && atomicCopyDurable(bak, file_)
            && file_.loadFileAsString() == priorText)
            return true;
        // Khoi phuc qua tam + thay nguyen tu, khong ghi de truc tiep
        // len dich dang can cuu.
        auto restoreTmp = uniqueSiblingTmp(file_, "restore");
        const bool restored = writeTextDurable(restoreTmp, priorText)
                              && replaceFileDurable(restoreTmp, file_);
        if (!restored) restoreTmp.deleteFile();
        if (restored && file_.loadFileAsString() == priorText)
            return true;
        return bakReady && atomicCopyDurable(bak, file_);
    };
    if (!replaceFileDurable(tmp, file_)) {
        tmp.deleteFile();
        const bool rolledBack = rollback();
        if (error)
            *error = juce::String::fromUTF8("Không thay được configs.json")
                     + (rolledBack
                            ? juce::String::fromUTF8(", đã giữ nguyên bản trước")
                            : juce::String::fromUTF8(", không khôi phục được bản trước"));
        return false;
    }
    // Read-back sau move: noi dung dich phai dung byte da ghi va
    // validate lai duoc; sai thi rollback ve trang thai truoc khi
    // ghi, ke ca khi chua tung co .bak/file dich.
    flushParentDirectory(file_);
    const auto readBack = file_.loadFileAsString();
    juce::String readError;
    if (readBack != written
        || !validate(juce::JSON::parse(readBack), &readError)) {
        const bool restored = rollback();
        if (error)
            *error = juce::String::fromUTF8("Đọc lại configs.json sau khi lưu không khớp")
                     + (restored
                            ? (hadDest
                                   ? juce::String::fromUTF8(", đã khôi phục bản trước")
                                   : juce::String::fromUTF8(
                                         ", đã xóa file mới lỗi vì chưa có bản trước"))
                            : juce::String::fromUTF8(", không khôi phục được bản trước"));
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
    // tfFrameType theo pane: gia tri cua pane khac bi tu choi du
    // trong 0..6; dung tap tung pane thi hop le.
    reject("tfFrameType0=1 (của pane giữa) bị từ chối", "ui", "tfFrameType0", 1);
    reject("tfFrameType0=6 bị từ chối", "ui", "tfFrameType0", 6);
    reject("tfFrameType1=0 (của pane trên) bị từ chối", "ui", "tfFrameType1", 0);
    reject("tfFrameType1=3 bị từ chối", "ui", "tfFrameType1", 3);
    reject("tfFrameType1=4 bị từ chối", "ui", "tfFrameType1", 4);
    reject("tfFrameType2=0 bị từ chối", "ui", "tfFrameType2", 0);
    reject("tfFrameType2=3 bị từ chối", "ui", "tfFrameType2", 3);
    reject("tfFrameType2=4 bị từ chối", "ui", "tfFrameType2", 4);
    { auto v = sampleSnapshot("x", 0);
      auto* ui2 = v.getProperty("ui", juce::var()).getDynamicObject();
      ui2->setProperty("tfFrameType0", 4);
      ui2->setProperty("tfFrameType1", 6);
      ui2->setProperty("tfFrameType2", 5);
      auto root = ConfigSnapshotStore::emptyRoot();
      auto* entry = new juce::DynamicObject();
      entry->setProperty("name", "TfPane");
      entry->setProperty("snapshot", v);
      root.getProperty("slots", juce::var()).getArray()->set(0, juce::var(entry));
      check(juce::String::fromUTF8("tfFrameType 4/6/5 đúng pane hợp lệ"),
            ConfigSnapshotStore::validate(root, &error)); }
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

    {   // Rescue 0/9: ca 9 o hong thi bao khong cuu duoc o nao,
        // khong ghi "da cuu 0 o". Lan luu dau chua co file dich:
        // luu thanh cong khong de .bak/tmp, noi dung doc lai dung.
        auto dir3 = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("MakeNoiseConfigSelfTest3-"
                                      + juce::String(juce::Random().nextInt()));
        dir3.createDirectory();
        ConfigSnapshotStore store3(dir3.getChildFile("configs.json"));
        check(juce::String::fromUTF8("lưu đầu chưa có file đích thành công, không .bak/tmp thừa"),
              !store3.file().existsAsFile()
                  && store3.saveSlot(0, "DauTien", sampleSnapshot("dau-in", 0), &error)
                  && store3.file().existsAsFile()
                  && !dir3.getChildFile("configs.json.bak").existsAsFile()
                  && dir3.findChildFiles(juce::File::findFiles, false,
                                         "configs.tmp-*.json").isEmpty()
                  && ConfigSnapshotStore::slotName(store3.load().root, 0) == "DauTien");
        auto allBad = juce::JSON::parse(store3.file().loadFileAsString());
        for (int i = 0; i < 9; ++i) {
            auto* entry = new juce::DynamicObject();
            entry->setProperty("name", "Hong" + juce::String(i + 1));
            auto snapBad = sampleSnapshot("x", 0);
            snapBad.getProperty("engines", juce::var())
                .getDynamicObject()->setProperty("delayMs0", 999.0);
            entry->setProperty("snapshot", snapBad);
            allBad.getProperty("slots", juce::var()).getArray()
                ->set(i, juce::var(entry));
        }
        store3.file().replaceWithText(juce::JSON::toString(allBad));
        auto none = store3.load();
        check(juce::String::fromUTF8("hỏng cả 9 ô báo không cứu được ô nào, không ghi đã cứu 0"),
              none.corrupt
                  && none.error.contains(juce::String::fromUTF8("không cứu được ô nào"))
                  && !none.error.contains(juce::String::fromUTF8("đã cứu 0"))
                  && ConfigSnapshotStore::slotSnapshot(none.root, 0).isVoid()
                  && ConfigSnapshotStore::slotSnapshot(none.root, 8).isVoid());
        dir3.deleteRecursively();
    }

    {   // Legacy cfg v0630: chi doi device, khong cham engine/Generator.
        auto base = sampleSnapshot("base-in", 1);
        const auto baseJson = juce::JSON::toString(base);
        juce::var out;
        const juce::String cfgAsio =
            "In=Mic WinMM\r\nDriver=ASIO\r\nFriendly=ECM8000\r\n"
            "Cal=3,5\r\nUse=1\r\nChannel=Right\r\n"
            "AsioDriver=UMC204HD ASIO\r\n"
            "AsioClsid={12345678-1234-1234-1234-1234567890AB}\r\n"
            "TfMea=Right\r\nTfRef=Left\r\n";
        bool okAsio = ConfigSnapshotStore::importLegacyCfgV0630(
            base, cfgAsio, out, &error);
        auto devOut = out.getProperty("device", juce::var());
        check(juce::String::fromUTF8("legacy ASIO: backend/id/friendly/Cal đúng, nền không bị sửa"),
              okAsio
                  && juce::JSON::toString(base) == baseJson
                  && (int) devOut.getProperty("backend", 0) == 4
                  && devOut.getProperty("inputId", "").toString()
                         == "asio:{12345678-1234-1234-1234-1234567890AB}"
                  && devOut.getProperty("outputId", "").toString()
                         == devOut.getProperty("inputId", "").toString()
                  && devOut.getProperty("friendlyIn", "").toString() == "ECM8000"
                  && devOut.getProperty("friendlyOut", "").toString()
                         == "UMC204HD ASIO"
                  && (double) devOut.getProperty("calOffsetCh0", 0.0) == 3.5
                  && (double) devOut.getProperty("calOffsetCh1", 0.0) == 3.5
                  && (double) devOut.getProperty("calOffsetCh2", 0.0) == 3.5
                  && !(bool) devOut.getProperty("ioIncomplete", true)
                  && juce::JSON::toString(out.getProperty("engines", juce::var()))
                         == juce::JSON::toString(
                                base.getProperty("engines", juce::var()))
                  && juce::JSON::toString(out.getProperty("generator", juce::var()))
                         == juce::JSON::toString(
                                base.getProperty("generator", juce::var())));
        juce::var outWasapi;
        check(juce::String::fromUTF8("legacy WASAPI thiếu OutWasapiId khi đổi Driver: xóa id phát cũ, incomplete, Cal riêng hỏng về 0"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  base,
                  "Driver=WASAPI\nInWasapi=Mic WASAPI\n"
                  "InWasapiId={0.0.1.00000000}.{aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa}\n"
                  "Cal=2\nIn2Cal=hong\nIn3Cal=7.5\n",
                  outWasapi, &error)
                  && (int) outWasapi.getProperty("device", juce::var())
                                 .getProperty("backend", 0) == 2
                  && outWasapi.getProperty("device", juce::var())
                             .getProperty("inputId", "").toString()
                         .startsWith("{0.0.1.")
                  && outWasapi.getProperty("device", juce::var())
                             .getProperty("outputId", "x").toString()
                         .isEmpty()
                  && (bool) outWasapi.getProperty("device", juce::var())
                                    .getProperty("ioIncomplete", false)
                  && (double) outWasapi.getProperty("device", juce::var())
                                      .getProperty("calOffsetCh0", 0.0) == 2.0
                  && (double) outWasapi.getProperty("device", juce::var())
                                      .getProperty("calOffsetCh1", 9.0) == 0.0
                  && (double) outWasapi.getProperty("device", juce::var())
                                      .getProperty("calOffsetCh2", 0.0) == 7.5);
        juce::var outBad;
        check(juce::String::fromUTF8("legacy Driver/Cal sai bị bỏ qua, snapshot giữ nguyên nền"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  base, "Driver=Foo\nCal=999\nInWasapiId=\n", outBad, &error)
                  && juce::JSON::toString(outBad) == baseJson);
        juce::var outEmpty;
        check(juce::String::fromUTF8("legacy cfg rỗng/thiếu trường: trả snapshot nền hợp lệ"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  base, "", outEmpty, &error)
                  && juce::JSON::toString(outEmpty) == baseJson);
        juce::var outWinMm;
        check(juce::String::fromUTF8("legacy WinMM: backend 1, id là tên In/Out"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  base, "Driver=WinMM\nIn=Mic USB\nOut=Loa USB\n",
                  outWinMm, &error)
                  && (int) outWinMm.getProperty("device", juce::var())
                                 .getProperty("backend", 0) == 1
                  && outWinMm.getProperty("device", juce::var())
                             .getProperty("inputId", "").toString() == "Mic USB"
                  && outWinMm.getProperty("device", juce::var())
                             .getProperty("friendlyOut", "").toString()
                         == "Loa USB");
        auto brokenBase = sampleSnapshot("x", 0);
        brokenBase.getDynamicObject()->removeProperty("generator");
        juce::var outBroken = sampleSnapshot("giu-nguyen", 0);
        const auto outBrokenJson = juce::JSON::toString(outBroken);
        check(juce::String::fromUTF8("legacy nền hỏng bị từ chối, out giữ nguyên"),
              !ConfigSnapshotStore::importLegacyCfgV0630(
                   brokenBase, cfgAsio, outBroken, &error)
                  && error.isNotEmpty()
                  && juce::JSON::toString(outBroken) == outBrokenJson);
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
    {   // Di tru thu muc cu MakeNoise -> Make Noise + luu ben vung.
        auto migRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("MakeNoiseConfigSelfTestMig-"
                                         + juce::String(juce::Random().nextInt(1000000000)));
        auto legacyDir = migRoot.getChildFile("MakeNoise");
        auto newDir = migRoot.getChildFile("Make Noise");
        legacyDir.createDirectory();
        auto legacyFile = legacyDir.getChildFile("configs.json");
        auto destFile = newDir.getChildFile("configs.json");
        ConfigSnapshotStore legacyStore(legacyFile);
        check(juce::String::fromUTF8("dựng configs cũ ở MakeNoise để test di trú"),
              legacyStore.saveSlot(0, juce::String::fromUTF8("Cũ"),
                                   sampleSnapshot("legacy-in", 0), &error));
        const auto legacyBytes = legacyFile.loadFileAsString();
        check(juce::String::fromUTF8("di trú sao chép nguyên byte, bản cũ giữ nguyên"),
              ConfigSnapshotStore::migrateLegacyConfigsFile(destFile, legacyFile, &error)
                  && destFile.loadFileAsString() == legacyBytes
                  && legacyFile.loadFileAsString() == legacyBytes
                  && !ConfigSnapshotStore(destFile).load().corrupt
                  && ConfigSnapshotStore::slotName(
                         ConfigSnapshotStore(destFile).load().root, 0)
                         == juce::String::fromUTF8("Cũ"));
        // Ca hai cung co: ban moi thang, khong de ban cu len.
        ConfigSnapshotStore destStore(destFile);
        check(juce::String::fromUTF8("lưu tiếp ở thư mục mới sau di trú"),
              destStore.saveSlot(1, juce::String::fromUTF8("Mới"),
                                 sampleSnapshot("new-in", 1), &error));
        const auto destBytes = destFile.loadFileAsString();
        check(juce::String::fromUTF8("cả hai cùng có thì không di trú đè bản mới"),
              ConfigSnapshotStore::migrateLegacyConfigsFile(destFile, legacyFile, &error)
                  && destFile.loadFileAsString() == destBytes
                  && legacyFile.loadFileAsString() == legacyBytes);
        check(juce::String::fromUTF8(".bak bằng đúng bản trước, không còn file tạm"),
              newDir.getChildFile("configs.json.bak").loadFileAsString()
                      == legacyBytes
                  && newDir.findChildFiles(juce::File::findFiles, false,
                                           "*.tmp").isEmpty());
        // Khong co nguon: bao loi, khong tao dich rong.
        auto orphanDest = migRoot.getChildFile("Trong")
                              .getChildFile("configs.json");
        check(juce::String::fromUTF8("không có bản cũ thì báo lỗi, không tạo file rỗng"),
              !ConfigSnapshotStore::migrateLegacyConfigsFile(
                   orphanDest,
                   migRoot.getChildFile("KhongCo").getChildFile("configs.json"),
                   &error)
                  && error.isNotEmpty() && !orphanDest.existsAsFile());
        // Ban cu hong van di tru nguyen byte de load() bao corrupt +
        // saveSlot giu configs.corrupt.json, khong mat du lieu cu.
        legacyFile.replaceWithText("{cu-hong");
        destFile.deleteFile();
        check(juce::String::fromUTF8("bản cũ hỏng di trú nguyên byte, load báo corrupt"),
              ConfigSnapshotStore::migrateLegacyConfigsFile(destFile, legacyFile, &error)
                  && destFile.loadFileAsString() == "{cu-hong"
                  && ConfigSnapshotStore(destFile).load().corrupt);
        check(juce::String::fromUTF8("thư mục mặc định chuẩn Make Noise"),
              ConfigSnapshotStore::defaultFile().getParentDirectory()
                      .getFileName() == "Make Noise");
        migRoot.deleteRecursively();
    }
    dir.deleteRecursively();
    log += allOk ? "SELFTEST PASS config-snapshot\n" : "SELFTEST FAIL config-snapshot\n";
    return allOk;
}

} // namespace mn
