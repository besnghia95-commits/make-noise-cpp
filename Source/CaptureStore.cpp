#include "CaptureStore.h"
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
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <atomic>
#if !defined(_WIN32)
 #include <fcntl.h>
 #include <sys/file.h>
 #include <unistd.h>
#endif

namespace mn {

static bool validDelayMs(double v) {
    return std::isfinite(v) && v >= -100.0 && v <= 100.0;
}
static double delayOrNan(double v) {
    return validDelayMs(v) ? v
        : std::numeric_limits<double>::quiet_NaN();
}
// Số thập phân chặt: toàn chuỗi phải là một số ("1.2.3", "1abc", "e5"
// bị từ chối thay vì getDoubleValue cắt cụt thành số giả).
static bool strictNumber(const juce::String& text, double& value) {
    const auto s = text.trim();
    if (s.isEmpty() || !s.containsOnly("0123456789+-.eE")) return false;
    const std::string utf8 = s.toStdString();
    char* end = nullptr;
    errno = 0;
    value = std::strtod(utf8.c_str(), &end);
    // ERANGE: tran 1e999 thanh inf, duoi tran 1e-999 thanh 0 gia.
    return end != utf8.c_str() && *end == '\0' && errno != ERANGE
        && std::isfinite(value);
}
static bool strictInt(const juce::String& text, int& value) {
    double d = 0.0;
    if (!strictNumber(text, d) || d != std::floor(d)
        || d < -2147483648.0 || d > 2147483647.0)
        return false;
    value = (int)d;
    return true;
}
static double wrapPhase(double phase) {
    double w = std::fmod(phase + 180.0, 360.0);
    if (w <= 0.0) w += 360.0;
    return w - 180.0;
}
static int clampVarCount(const juce::var& v, int lo, int hi, int fallback) {
    if (v.isVoid() || v.isString() || v.isBool() || v.isObject()
        || v.isArray())
        return fallback;
    const double d = (double)v;
    if (!std::isfinite(d)) return fallback;
    if (d <= (double)lo) return lo;
    if (d >= (double)hi) return hi;
    return (int)d;
}


namespace {
// Ghi toan bo byte + flush xuong dia truoc khi dong: Windows
// CreateFileW(CREATE_NEW: khong ghi de file tam cua tien trinh khac)
// + WriteFile lap + FlushFileBuffers (fsync that). Chi goi tren file
// tam duy nhat roi thay nguyen tu sang dich.
bool writeBytesDurableNew(const juce::File& file, const void* data,
                          size_t bytes) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(file.getFullPathName().toWideCharPointer(),
                           GENERIC_WRITE, 0, nullptr, CREATE_NEW,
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
    if (!ok) file.deleteFile();
    return ok;
#else
    if (file.exists()) return false;
    juce::MemoryBlock block(data, bytes);
    if (!file.replaceWithData(block.getData(), block.getSize())) {
        file.deleteFile();
        return false;
    }
    return true;
#endif
}
bool writeTextDurableNew(const juce::File& file, const juce::String& text) {
    const auto utf8 = text.toUTF8();
    return writeBytesDurableNew(file, utf8.getAddress(),
                                utf8.sizeInBytes() - 1);
}
// Thay dich bang tam nguyen tu: MoveFileExW REPLACE_EXISTING|
// WRITE_THROUGH, khong co khoang trong dich bien mat nhu doi ten
// dich->old roi tam->dich; dich bi khoa thi thu lai ngan roi bao loi,
// khong xoa dich truoc. Ngoai Windows moveFileTo cung thu muc.
bool replaceFileDurable(const juce::File& tmp, const juce::File& dest) {
#if defined(_WIN32)
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (MoveFileExW(tmp.getFullPathName().toWideCharPointer(),
                        dest.getFullPathName().toWideCharPointer(),
                        MOVEFILE_REPLACE_EXISTING
                            | MOVEFILE_WRITE_THROUGH) != FALSE)
            return true;
        const DWORD err = GetLastError();
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED
            && err != ERROR_LOCK_VIOLATION)
            return false;
        juce::Thread::sleep(20);
    }
    return false;
#else
    // moveFileTo cua JUCE ghi de dich; tam cung thu muc nen la rename.
    return tmp.moveFileTo(dest);
#endif
}
void flushParentDirectory(const juce::File& file) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(
        file.getParentDirectory().getFullPathName().toWideCharPointer(),
        GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(h); // best-effort, loi khong hong lan luu
        CloseHandle(h);
    }
#else
    juce::ignoreUnused(file);
#endif
}
juce::File uniqueSiblingTmp(const juce::File& dest, const char* tag) {
    static std::atomic<unsigned int> counter {0};
    return dest.getSiblingFile(
        dest.getFileName() + "." + tag + "-"
        + juce::String(juce::Time::currentTimeMillis()) + "-"
        + juce::String(juce::Random::getSystemRandom().nextInt()) + "-"
        + juce::String((int) counter.fetch_add(1))
        + ".tmp");
}
bool fileBytesEqual(const juce::File& file, const juce::MemoryBlock& want) {
    juce::MemoryBlock back;
    return file.loadFileAsData(back) && back == want;
}
// Sao chep nguyen byte src->dest an toan (.bak): tam duy nhat + flush
// + thay nguyen tu + doc lai so byte; loi thi dest cu giu nguyen,
// khong copyFileTo ghi de truc tiep lam .bak do dang.
bool atomicCopyDurable(const juce::File& src, const juce::File& dest) {
    // Tran truoc khi doc het vao RAM: file dich/.bak qua 64 MB khong
    // sao luu duoc thi giu nguyen ca hai, khong OOM.
    if (src.getSize() < 0 || src.getSize() > 64 * 1024 * 1024)
        return false;
    juce::MemoryBlock bytes;
    if (!src.loadFileAsData(bytes)) return false;
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto tmp = uniqueSiblingTmp(dest, "copy");
        if (!writeBytesDurableNew(tmp, bytes.getData(), bytes.getSize()))
            continue; // trung ten tam: thu ten khac
        if (!replaceFileDurable(tmp, dest)) { tmp.deleteFile(); return false; }
        flushParentDirectory(dest);
        return fileBytesEqual(dest, bytes);
    }
    return false;
}
// Khoa lien tien trinh theo duong dan dich (kieu Config vong F):
// hai instance cung autosave mot file khong chen nhau lam .bak moi
// hon dich/dich cu de ban moi. Windows named mutex hash duong dan,
// POSIX flock file .lock canh dich. Cho 5 giay roi bao loi giu file
// cu, khong ghi de mu. Load khong khoa vi thay file nguyen tu.
class CaptureFileLock {
public:
    explicit CaptureFileLock(const juce::File& dest) {
#if defined(_WIN32)
        const auto path = dest.getFullPathName().toLowerCase();
        unsigned long long hash = 1469598103934665603ull;
        for (auto c : path) {
            hash ^= (unsigned long long) (unsigned int) c;
            hash *= 1099511628211ull;
        }
        const auto name = "Local\\MakeNoiseCapture-"
                          + juce::String::toHexString((long long) hash);
        handle_ = CreateMutexW(nullptr, FALSE, name.toWideCharPointer());
        if (handle_ != nullptr) {
            const DWORD wait = WaitForSingleObject(handle_, 5000);
            locked_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        }
#else
        auto parent = dest.getParentDirectory();
        if (!parent.isDirectory()) parent.createDirectory();
        const auto lockPath = dest.getFullPathName() + ".lock";
        const auto lockUtf8 = lockPath.toUTF8();
        fd_ = ::open(lockUtf8.getAddress(), O_CREAT | O_RDWR, 0600);
        if (fd_ >= 0) {
            for (int i = 0; i < 250 && !locked_; ++i) {
                locked_ = ::flock(fd_, LOCK_EX | LOCK_NB) == 0;
                if (!locked_) juce::Thread::sleep(20);
            }
        }
#endif
    }
    ~CaptureFileLock() {
#if defined(_WIN32)
        if (locked_) ReleaseMutex(handle_);
        if (handle_ != nullptr) CloseHandle(handle_);
#else
        if (locked_) ::flock(fd_, LOCK_UN);
        if (fd_ >= 0) ::close(fd_);
#endif
    }
    CaptureFileLock(const CaptureFileLock&) = delete;
    CaptureFileLock& operator=(const CaptureFileLock&) = delete;
    bool locked() const { return locked_; }
private:
    bool locked_ = false;
#if defined(_WIN32)
    HANDLE handle_ = nullptr;
#else
    int fd_ = -1;
#endif
};
bool numericVar(const juce::var& v, double& out) {
    if (v.isVoid() || v.isString() || v.isBool() || v.isObject()
        || v.isArray())
        return false;
    out = (double)v;
    return std::isfinite(out);
}
juce::String cappedText(const juce::String& s, int maxChars) {
    return s.length() > maxChars ? s.substring(0, maxChars) : s;
}
} // namespace

juce::Colour CaptureStore::captureColour(int colourIndex) {
    static const juce::Colour cols[numColours] = {
        juce::Colour(0xffffff00), juce::Colour(0xff00c8ff),
        juce::Colour(0xffff4fd8), juce::Colour(0xffff8c1a),
        juce::Colour(0xffb6ff00), juce::Colour(0xffc792ff),
        juce::Colour(0xffffffff), juce::Colour(0xff00ffd0)};
    return cols[((colourIndex % numColours) + numColours) % numColours];
}
juce::String CaptureStore::captureColourName(int colourIndex) {
    static const char* names[numColours] = {"Vàng", "Xanh trời", "Hồng",
        "Cam", "Xanh chanh", "Tím nhạt", "Trắng", "Ngọc"};
    int i = ((colourIndex % numColours) + numColours) % numColours;
    return juce::String::fromUTF8(names[i]);
}
juce::String CaptureStore::kindLabel(int kind) {
    return kind == kindSpectrum ? "[Spectrum]" : "[TF]";
}
void CaptureStore::syncParallel() {
    while (histMeta.size() < history.size()) histMeta.push_back(juce::String());
    while (histVisible.size() < history.size()) histVisible.push_back(true);
    while (histKind.size() < history.size()) histKind.push_back(kindTF);
    while (histColour.size() < history.size())
        histColour.push_back((int)histColour.size() % numColours);
    while (histOffset.size() < history.size()) histOffset.push_back(0.0);
    while (histDelayMs.size() < history.size())
        histDelayMs.push_back(std::numeric_limits<double>::quiet_NaN());
    while (histStamp.size() < history.size()) histStamp.push_back(juce::String());
    histMeta.resize(history.size()); histVisible.resize(history.size());
    histKind.resize(history.size()); histColour.resize(history.size());
    histOffset.resize(history.size()); histDelayMs.resize(history.size());
    histStamp.resize(history.size());
}
int CaptureStore::kindAt(int index) const {
    return (index >= 0 && index < (int)histKind.size()
            && histKind[(size_t)index] == kindSpectrum) ? kindSpectrum : kindTF;
}
int CaptureStore::colourAt(int index) const {
    int c = (index >= 0 && index < (int)histColour.size())
                ? histColour[(size_t)index] : index;
    return ((c % numColours) + numColours) % numColours;
}
double CaptureStore::offsetAt(int index) const {
    return (index >= 0 && index < (int)histOffset.size())
               ? histOffset[(size_t)index] : 0.0;
}
bool CaptureStore::setOffset(int index, double offsetDb) {
    if (!isValidIndex(index) || !std::isfinite(offsetDb)) return false;
    if ((int)histOffset.size() <= index) histOffset.resize(history.size(), 0.0);
    histOffset[(size_t)index] = juce::jlimit(-60.0, 60.0, offsetDb);
    return true;
}
bool CaptureStore::shownInView(int index, bool tfView) const {
    if (!isValidIndex(index)) return false;
    if (index < (int)histVisible.size() && !histVisible[(size_t)index]) return false;
    return tfView ? kindAt(index) == kindTF : kindAt(index) == kindSpectrum;
}
std::vector<int> CaptureStore::indicesForView(bool tfView) const {
    std::vector<int> out;
    for (int i = 0; i < (int)history.size(); ++i)
        if (shownInView(i, tfView)) out.push_back(i);
    return out;
}
int CaptureStore::countKind(int kind) const {
    int n = 0;
    for (int i = 0; i < (int)history.size(); ++i) if (kindAt(i) == kind) ++n;
    return n;
}
bool CaptureStore::addToHistory(const TFFrame& frameIn, const juce::String& frameMeta,
                                int kind, int colourIndex, double delayMs, const juce::String& stamp) {
    // Chan Capture hong: Hz phai huu han tang dan, it nhat 1 Mag
    // huu han; Inf -> NaN khoang trong, khong luu Inf xuong settings.
    if (kind != kindSpectrum && kind != kindTF) return false;
    TFFrame frame = frameIn;
    if (frame.centerHz.empty() || frame.centerHz.size() > 65536
        || frame.magDb.size() != frame.centerHz.size()
        || frame.phaseDeg.size() != frame.centerHz.size()
        || frame.coherence.size() != frame.centerHz.size())
        return false;
    bool anyMag = false;
    for (size_t i = 0; i < frame.centerHz.size(); ++i) {
        if (!std::isfinite(frame.centerHz[i]) || frame.centerHz[i] <= 0
            || frame.centerHz[i] > 100000.0
            || (i > 0 && frame.centerHz[i] <= frame.centerHz[i - 1]))
            return false;
        for (double* v : {&frame.magDb[i], &frame.phaseDeg[i],
                          &frame.coherence[i]})
            if (std::isinf(*v))
                *v = std::numeric_limits<double>::quiet_NaN();
        // Ngoai dai vat ly -> khoang trong NaN, khong luu so gia:
        // Mag -200..50 dB, Coherence 0..1, Phase goi (-180,180].
        if (std::isfinite(frame.magDb[i])
            && (frame.magDb[i] < -200.0 || frame.magDb[i] > 50.0))
            frame.magDb[i] = std::numeric_limits<double>::quiet_NaN();
        if (std::isfinite(frame.coherence[i])
            && (frame.coherence[i] < 0.0 || frame.coherence[i] > 1.0))
            frame.coherence[i] = std::numeric_limits<double>::quiet_NaN();
        if (std::isfinite(frame.phaseDeg[i])) {
            double w = std::fmod(frame.phaseDeg[i] + 180.0, 360.0);
            if (w <= 0) w += 360.0;
            frame.phaseDeg[i] = w - 180.0;
        }
        if (std::isfinite(frame.magDb[i])) anyMag = true;
    }
    if (!anyMag) return false;
    frame.valid = true;
    syncParallel();
    if (colourIndex < 0) { // mau it dung nhat trong cac capture dang hien
        int used[numColours] = {};
        for (size_t i = 0; i < history.size(); ++i)
            if (histVisible[i]) used[colourAt((int)i)]++;
        colourIndex = 0;
        for (int c = 1; c < numColours; ++c)
            if (used[c] < used[colourIndex]) colourIndex = c;
    }
    history.push_back(frame); // ban sao sau: dong bang, live doi khong anh huong
    histMeta.push_back(cappedText(frameMeta, 256));
    histVisible.push_back(true);
    histKind.push_back(kind);
    histColour.push_back(((colourIndex % numColours) + numColours) % numColours);
    histOffset.push_back(0.0);
    histDelayMs.push_back(delayOrNan(delayMs));
    histStamp.push_back(cappedText(stamp, 64));
    while ((int)history.size() > maxHistory) eraseHistory(0);
    return true;
}

void CaptureStore::eraseHistory(int index) {
    if (index < 0 || index >= (int)history.size()) return;
    syncParallel();
    history.erase(history.begin() + index);
    histMeta.erase(histMeta.begin() + index);
    histVisible.erase(histVisible.begin() + index);
    histKind.erase(histKind.begin() + index);
    histColour.erase(histColour.begin() + index);
    histOffset.erase(histOffset.begin() + index);
    histDelayMs.erase(histDelayMs.begin() + index);
    histStamp.erase(histStamp.begin() + index);
}

bool CaptureStore::toggleVisible(int index) {
    if (!isValidIndex(index)) return false;
    if ((int)histVisible.size() <= index) histVisible.resize(history.size(), true);
    histVisible[(size_t)index] = !histVisible[(size_t)index];
    return true;
}
bool CaptureStore::setVisible(int index, bool visible) {
    if (!isValidIndex(index)) return false;
    if ((int)histVisible.size() <= index) histVisible.resize(history.size(), true);
    histVisible[(size_t)index] = visible;
    return true;
}
int CaptureStore::visibleCount() const {
    int n = 0;
    for (size_t i = 0; i < history.size(); ++i)
        if (i >= histVisible.size() || histVisible[i]) ++n;
    return n;
}
void CaptureStore::clearAll() {
    current = TFFrame();
    for (int i = 0; i < 4; ++i) { perEngine[i] = TFFrame(); meta[i].clear(); }
    history.clear(); histMeta.clear(); histVisible.clear();
    histKind.clear(); histColour.clear(); histOffset.clear();
    histDelayMs.clear(); histStamp.clear();
    hasCapture = false;
}

juce::String CaptureStore::joinCsv(const std::vector<double>& values, int decimals) {
    decimals = juce::jlimit(0, 10, decimals);
    juce::String out;
    // NaN = khoang trong chuan TF (khong du Ref/coherence chua du
    // trung binh): ghi token "nan" de nap lai van la khoang trong,
    // khong bien thanh so do gia va khong lam hong ca Capture.
    for (double v : values)
        out += (std::isfinite(v) ? juce::String(v, decimals)
                                 : juce::String("nan")) + ",";
    return out;
}

std::vector<double> CaptureStore::splitCsv(const juce::String& text) {
    std::vector<double> out;
    for (auto& t : juce::StringArray::fromTokens(text, ",", ""))
        if (t.isNotEmpty())
            { if (out.size() > 65536) break; // tran + 1 de frameFrom bat lech
              double v = std::numeric_limits<double>::quiet_NaN();
              // Token hong/"inf"/so tran -> NaN, khong thanh 0/so cat cut.
              if (!t.trim().equalsIgnoreCase("nan"))
                  strictNumber(t, v);
              out.push_back(v); }
    return out;
}

static bool parseStrict(const juce::String& text, std::vector<double>& out) {
    out.clear();
    if (text.length() > 4 * 1024 * 1024) return false; // 65536 so dai nhat
    if (text.isEmpty()) return true;
    if (!text.endsWithChar(',')) return false;
    auto tokens = juce::StringArray::fromTokens(text, ",", "");
    // Chuỗi kết thúc bằng dấu phẩy cho token rỗng cuối; bỏ token đó.
    if (!tokens.isEmpty() && tokens[tokens.size() - 1].isEmpty()) tokens.remove(tokens.size() - 1);
    if (tokens.isEmpty() || tokens.size() > 65536) return false; // Sweep dai khong cat diem
    for (auto& t : tokens) {
        auto s = t.trim();
        // Legacy settings: nan/inf/1e999 -> khoang trong NaN khi
        // nap (frameFrom), validate khong duoc lam hong ca settings.
        if (s.equalsIgnoreCase("nan") || s.equalsIgnoreCase("inf")
            || s.equalsIgnoreCase("+inf") || s.equalsIgnoreCase("-inf")) {
            out.push_back(std::numeric_limits<double>::quiet_NaN());
            continue;
        }
        double v = 0.0;
        if (!strictNumber(s, v)) {
            // So tran 1e999 legacy -> khoang trong, chuoi hong that -> loi.
            if (s.containsOnly("0123456789+-.eE")
                && (s.containsIgnoreCase("e999") || s.length() > 24))
                out.push_back(std::numeric_limits<double>::quiet_NaN());
            else
                return false;
            continue;
        }
        out.push_back(v);
    }
    return true;
}

bool CaptureStore::validateFrameStrings(const juce::String& mag, const juce::String& hz,
                                        const juce::String& phase, const juce::String& coh,
                                        bool allowEmpty, juce::String* error) {
    if (error) *error = juce::String();
    auto fail = [&](const juce::String& why) { if (error) *error = why; return false; };
    std::vector<double> m, h, p, c;
    if (!parseStrict(mag, m) || !parseStrict(hz, h) || !parseStrict(phase, p) || !parseStrict(coh, c))
        return fail(juce::String::fromUTF8("chuỗi Capture không phải CSV số hợp lệ"));
    if (m.empty() && h.empty() && p.empty() && c.empty())
        return allowEmpty ? true : fail(juce::String::fromUTF8("Capture rỗng"));
    if (m.size() != h.size() || m.size() != p.size() || m.size() != c.size() || m.empty())
        return fail(juce::String::fromUTF8("Capture Mag/Hz/Phase/Coh lệch số phần tử"));
    // Legacy migrate duoc thi validate phai nhan: Phase huu han
    // bat ky (720 do cu) goi (-180,180], Mag/Coh ngoai dai/inf
    // thanh NaN o frameFrom. Chi chan Hz hong + toan NaN sau migrate.
    bool anyMag = false;
    for (size_t i = 0; i < m.size(); ++i) {
        if (std::isfinite(m[i]) && m[i] >= -200.0 && m[i] <= 50.0)
            anyMag = true;
        if (!std::isfinite(h[i]) || h[i] <= 0.0 || h[i] > 100000.0) return fail(juce::String::fromUTF8("Tần số Capture ngoài khoảng 0..100000 Hz"));
        if (i > 0 && h[i] <= h[i - 1]) return fail(juce::String::fromUTF8("Tần số Capture không tăng dần"));
    }
    if (!anyMag) return fail(juce::String::fromUTF8("Capture toàn NaN/không có Magnitude hợp lệ"));
    return true;
}

void CaptureStore::writeTo(juce::DynamicObject& obj) const {
    for (int i = 0; i < 4; ++i) {
        obj.setProperty("captureMeta" + juce::String(i),
                        meta[i].substring(0, 256));
        obj.setProperty("captureMag" + juce::String(i), joinCsv(perEngine[i].magDb, 2));
        obj.setProperty("captureHz" + juce::String(i), joinCsv(perEngine[i].centerHz, 2));
        obj.setProperty("capturePhase" + juce::String(i), joinCsv(perEngine[i].phaseDeg, 1));
        obj.setProperty("captureCoh" + juce::String(i), joinCsv(perEngine[i].coherence, 3));
    }
    const int written = juce::jmin((int)history.size(), maxHistory);
    obj.setProperty("sessionTraces", written);
    obj.setProperty("captureHistorySize", written);
    for (size_t h = 0; h < history.size() && h < (size_t)maxHistory; ++h) {
        obj.setProperty("histMag" + juce::String((int)h), joinCsv(history[h].magDb, 2));
        obj.setProperty("histHz" + juce::String((int)h), joinCsv(history[h].centerHz, 2));
        obj.setProperty("histPhase" + juce::String((int)h), joinCsv(history[h].phaseDeg, 1));
        obj.setProperty("histCoh" + juce::String((int)h), joinCsv(history[h].coherence, 3));
        obj.setProperty("histMeta" + juce::String((int)h),
                        h < histMeta.size() ? histMeta[h].substring(0, 256)
                                            : juce::String());
        obj.setProperty("histVisible" + juce::String((int)h),
                        h < histVisible.size() ? histVisible[h] : true);
        obj.setProperty("histKind" + juce::String((int)h), kindAt((int)h));
        obj.setProperty("histColour" + juce::String((int)h), colourAt((int)h));
        { const double off = offsetAt((int)h);
          obj.setProperty("histOffset" + juce::String((int)h),
                          std::isfinite(off) ? juce::jlimit(-60.0, 60.0, off) : 0.0); }
        obj.setProperty("histDelayMs" + juce::String((int)h),
                        h < histDelayMs.size() && validDelayMs(histDelayMs[h])
                            ? juce::var(histDelayMs[h]) : juce::var());
        obj.setProperty("histStamp" + juce::String((int)h),
                        h < histStamp.size() ? histStamp[h].substring(0, 64)
                                             : juce::String());
    }
}

static TFFrame frameFrom(const juce::var& root, const juce::String& magKey,
                         const juce::String& hzKey, const juce::String& phaseKey,
                         const juce::String& cohKey) {
    TFFrame fr;
    fr.magDb = CaptureStore::splitCsv(root.getProperty(magKey, "").toString());
    fr.centerHz = CaptureStore::splitCsv(root.getProperty(hzKey, "").toString());
    fr.phaseDeg = CaptureStore::splitCsv(root.getProperty(phaseKey, "").toString());
    fr.coherence = CaptureStore::splitCsv(root.getProperty(cohKey, "").toString());
    bool anyMag = false, hzOk = !fr.centerHz.empty();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (size_t i = 0; i < fr.centerHz.size(); ++i) {
        if (!std::isfinite(fr.centerHz[i]) || fr.centerHz[i] <= 0
            || fr.centerHz[i] > 100000.0
            || (i > 0 && fr.centerHz[i] <= fr.centerHz[i - 1])) hzOk = false;
        // Settings cu Inf/ngoai dai: thanh khoang trong, Phase
        // goi (-180,180] (-180 cu thanh +180).
        if (i < fr.magDb.size() && std::isfinite(fr.magDb[i])
            && (fr.magDb[i] < -200.0 || fr.magDb[i] > 50.0))
            fr.magDb[i] = nan;
        if (i < fr.coherence.size() && std::isfinite(fr.coherence[i])
            && (fr.coherence[i] < 0.0 || fr.coherence[i] > 1.0))
            fr.coherence[i] = nan;
        if (i < fr.phaseDeg.size() && std::isfinite(fr.phaseDeg[i])) {
            double w = std::fmod(fr.phaseDeg[i] + 180.0, 360.0);
            if (w <= 0) w += 360.0;
            fr.phaseDeg[i] = w - 180.0;
        }
        if (i < fr.magDb.size() && std::isfinite(fr.magDb[i])) anyMag = true;
    }
    fr.valid = hzOk && anyMag && fr.centerHz.size() == fr.magDb.size()
            && fr.phaseDeg.size() == fr.magDb.size() && fr.coherence.size() == fr.magDb.size();
    return fr;
}

void CaptureStore::readFrom(const juce::var& root) {
    clearAll();
    lastReadSkipped = 0;
    for (int i = 0; i < 4; ++i) {
        meta[i] = root.getProperty("captureMeta" + juce::String(i), "").toString();
        perEngine[i] = frameFrom(root, "captureMag" + juce::String(i), "captureHz" + juce::String(i),
                                 "capturePhase" + juce::String(i), "captureCoh" + juce::String(i));
        hasCapture = hasCapture || perEngine[i].valid;
        if (!perEngine[i].valid && !perEngine[i].centerHz.empty())
            ++lastReadSkipped; // engine co du lieu nhung hong: dem, khong nuot
    }
    // captureHistorySize mat/hong thi dung sessionTraces cung ghi luc
    // writeTo, khong mat het trace vi mot truong.
    const auto sizeVar = root.getProperty("captureHistorySize", juce::var());
    const int n = clampVarCount(sizeVar.isVoid()
            ? root.getProperty("sessionTraces", 0) : sizeVar,
        0, maxHistory, 0);
    for (int h = 0; h < n; ++h) {
        auto fr = frameFrom(root, "histMag" + juce::String(h), "histHz" + juce::String(h),
                            "histPhase" + juce::String(h), "histCoh" + juce::String(h));
        if (!fr.valid) { ++lastReadSkipped; continue; }
        history.push_back(fr);
        histMeta.push_back(cappedText(
            root.getProperty("histMeta" + juce::String(h), "").toString(), 256));
        { const auto visVar = root.getProperty("histVisible" + juce::String(h), true);
          bool vis = true;
          if (visVar.isBool()) vis = (bool)visVar;
          else if (visVar.isString()) {
              const auto t = visVar.toString().trim().toLowerCase();
              if (t == "false" || t == "0") vis = false;
              else if (t != "true" && t != "1") ++lastReadSkipped;
          } else if (visVar.isVoid() || visVar.isObject()
                     || visVar.isArray()) {
              ++lastReadSkipped;
          } else {
              vis = clampVarCount(visVar, 0, 1, 1) != 0;
          }
          histVisible.push_back(vis); }
        // Settings cu chua co loai/mau/offset: mac dinh TF (capture cu deu TF).
        histKind.push_back(clampVarCount(
            root.getProperty("histKind" + juce::String(h), kindTF),
            kindSpectrum, kindTF, kindTF) == kindSpectrum ? kindSpectrum : kindTF);
        histColour.push_back(clampVarCount(
            root.getProperty("histColour" + juce::String(h), h % numColours),
            0, numColours - 1, h % numColours));
        // Chuoi/bool hong khong thanh offset/delay 0 gia.
        double off = 0.0;
        if (!numericVar(root.getProperty("histOffset" + juce::String(h), 0.0), off))
            { off = 0.0; ++lastReadSkipped; }
        histOffset.push_back(juce::jlimit(-60.0, 60.0, off));
        double delayVal = std::numeric_limits<double>::quiet_NaN();
        const auto delayVar = root.getProperty("histDelayMs" + juce::String(h), juce::var());
        if (!delayVar.isVoid() && !numericVar(delayVar, delayVal))
            { delayVal = std::numeric_limits<double>::quiet_NaN();
              ++lastReadSkipped; }
        histDelayMs.push_back(delayOrNan(delayVal));
        histStamp.push_back(cappedText(
            root.getProperty("histStamp" + juce::String(h), "").toString(), 64));
    }
    syncParallel();
}

static juce::String szsNumber(double value, int decimals) {
    if (!std::isfinite(value)) return {};
    // PowerShell v0630 ghi Hz/Level/Phase/Coherence theo vi-VN (dau phay).
    return juce::String(value, decimals).replaceCharacter('.', ',');
}

static bool parseSzsNumber(const juce::String& text, double& value) {
    return strictNumber(text.trim().replaceCharacter(',', '.'), value);
}

static juce::String cleanSzsField(juce::String s, bool commaToo) {
    // Ky tu dieu khien/NUL trong ten lam file nap lai bi chan nhi
    // phan: doi thanh khoang trang ngay luc ghi.
    juce::String cleaned;
    for (auto c : s)
        cleaned += (c < 0x20 || c == 0x7F) ? juce::String(" ")
                                            : juce::String::charToString(c);
    s = cleaned.replaceCharacter(';', ' ');
    if (commaToo) s = s.replaceCharacter(',', ' ');
    juce::String out;
    bool lastSpace = true;
    for (auto c : s) {
        if (c == ' ') {
            if (!lastSpace) out += ' ';
            lastSpace = true;
        } else {
            out += c;
            lastSpace = false;
        }
    }
    return out.trim();
}

juce::String CaptureStore::serializeSessionSzs() const {
    juce::String out =
        "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp\r\n";
    for (size_t h = 0; h < history.size() && h < (size_t)maxHistory; ++h) {
        const auto& fr = history[h];
        const size_t n = juce::jmin(fr.centerHz.size(), fr.magDb.size());
        if (n < 1) continue;
        juce::String name = h < histMeta.size() ? histMeta[h] : juce::String();
        if (name.isEmpty()) name = kindLabel(kindAt((int)h)) + " Capture";
        name = cappedText(cleanSzsField(name, true), 256);
        juce::String stamp = h < histStamp.size() ? histStamp[h] : juce::String();
        stamp = cappedText(cleanSzsField(stamp, false), 64);
        const double offset = offsetAt((int)h);
        const bool visible = h >= histVisible.size() || histVisible[h];
        const bool extra = (std::isfinite(offset) && offset != 0.0) || !visible;
        for (size_t i = 0; i < n; ++i) {
            if (!std::isfinite(fr.centerHz[i]) || fr.centerHz[i] <= 0)
                continue; // Hz hong khong ghi duoc; Mag NaN van ghi hang rong
            const bool isTf = kindAt((int)h) == kindTF;
            const bool hasPhase = isTf && i < fr.phaseDeg.size()
                && std::isfinite(fr.phaseDeg[i]);
            const bool hasCoh = isTf && i < fr.coherence.size()
                && std::isfinite(fr.coherence[i])
                && fr.coherence[i] >= 0.0 && fr.coherence[i] <= 1.0;
            out += name + " #" + juce::String((int)h + 1) + ";"
                + szsNumber(fr.centerHz[i], 2) + ";"
                + szsNumber(fr.magDb[i], 2) + ";"
                + juce::String(colourAt((int)h)) + ";"
                + (hasPhase ? szsNumber(wrapPhase(fr.phaseDeg[i]), 2)
                            : juce::String()) + ";"
                + (hasCoh ? szsNumber(fr.coherence[i] * 100.0, 1)
                          : juce::String()) + ";"
                + (kindAt((int)h) == kindTF ? "1" : "") + ";"
                + (h < histDelayMs.size() && validDelayMs(histDelayMs[h])
                       ? juce::String(histDelayMs[h], 2) : juce::String())
                + ";" + stamp
                + (extra ? ";" + szsNumber(juce::jlimit(-60.0, 60.0,
                                std::isfinite(offset) ? offset : 0.0), 2)
                           + ";" + (visible ? "1" : "0")
                         : juce::String())
                + "\r\n";
        }
    }
    return out;
}

bool CaptureStore::parseSessionSzs(const juce::String& text,
                                   juce::String* error) {
    struct Group {
        juce::String key;
        juce::String name;
        TFFrame frame;
        int colour = 0;
        bool tf = false;
        bool hasTfColumn = false;
        bool hasPhase = false;
        double delayMs = std::numeric_limits<double>::quiet_NaN();
        bool delaySeen = false;
        juce::String stamp;
        double offset = 0.0;
        bool visible = true;
        bool extraSeen = false;
        bool colourSeen = false;
        bool tfSeen = false;
    };
    std::vector<Group> groups;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    int skippedLines = 0;
    int skippedDelay = 0;
    int skippedFields = 0;
    if (error != nullptr) *error = juce::String();
    juce::String body = text;
    if (body.startsWithChar((juce::juce_wchar)0xFEFF))
        body = body.substring(1); // BOM UTF-8 khong thanh dong hong
    if (body.length() > 64 * 1024 * 1024) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("File Phiên quá lớn (>64 MB)");
        return false;
    }
    bool sawHeader = false;
    bool sawDataLine = false;

    for (const auto& line : juce::StringArray::fromLines(body)) {
        if (line.trim().isEmpty()) continue;
        if (line.trim().startsWith("Trace;FrequencyHz;")) {
            sawHeader = true;
            continue; // header khong tinh skipped
        }
        sawDataLine = true;
        auto parts = juce::StringArray::fromTokens(line, ";", "");
        if (parts.size() < 3) { ++skippedLines; continue; }
        double hz = 0.0, db = nan;
        const bool dbEmpty = parts[2].trim().isEmpty(); // khoang trong Sweep
        if (!parseSzsNumber(parts[1], hz)
            || (!dbEmpty && !parseSzsNumber(parts[2], db))
            || hz <= 0.0 || hz > 100000.0
            || (std::isfinite(db) && (db < -200.0 || db > 50.0))) {
            ++skippedLines; continue;
        }
        const auto key = parts[0].trim();
        if (key.isEmpty()) { ++skippedLines; continue; }
        Group* group = nullptr;
        for (auto& candidate : groups)
            if (candidate.key == key) { group = &candidate; break; }
        if (group == nullptr) {
            if ((int)groups.size() >= maxHistory) { ++skippedLines; continue; }
            groups.push_back(Group());
            group = &groups.back();
            group->key = key;
            group->name = key;
            const int hash = key.lastIndexOf(" #");
            if (hash > 0
                && key.substring(hash + 2).containsOnly("0123456789"))
                group->name = key.substring(0, hash).trim();
            group->colour = (int)groups.size() - 1;
        }
        // Mau/Delay/Offset dong dau hong thi thu dong sau, khong khoa
        // ca trace vao gia tri mac dinh vi mot dong loi.
        if (!group->colourSeen && parts.size() >= 4
            && parts[3].trim().isNotEmpty()) {
            int colour = 0;
            if (strictInt(parts[3], colour)) {
                group->colour = ((colour % numColours) + numColours)
                                % numColours;
                group->colourSeen = true;
            } else
                ++skippedFields;
        }
        if ((!group->frame.centerHz.empty()
             && hz <= group->frame.centerHz.back())
            || group->frame.centerHz.size() >= 65536) {
            ++skippedLines; continue;
        }
        group->frame.centerHz.push_back(hz);
        group->frame.magDb.push_back(db);
        double phase = nan, coh = nan;
        if (parts.size() >= 5 && parts[4].trim().isNotEmpty()) {
            if (parseSzsNumber(parts[4], phase)) {
                phase = wrapPhase(phase);
                group->hasPhase = true;
            } else { phase = nan; ++skippedFields; }
        }
        if (parts.size() >= 6 && parts[5].trim().isNotEmpty()) {
            double pct = nan;
            if (parseSzsNumber(parts[5], pct) && pct >= 0.0 && pct <= 100.0)
                coh = pct / 100.0;
            else ++skippedFields;
        }
        group->frame.phaseDeg.push_back(phase);
        group->frame.coherence.push_back(coh);
        if (parts.size() >= 7) {
            group->hasTfColumn = true;
            const auto tfText = parts[6].trim();
            if (tfText == "1") { group->tf = true; group->tfSeen = true; }
            else if (tfText == "0" || tfText.isEmpty()) group->tfSeen = true;
            else if (!group->tfSeen) ++skippedFields;
        }
        // Delay/Stamp doc lap: Delay khong Stamp van giu, dem loi 1 lan/trace.
        if (!group->delaySeen && parts.size() >= 8
            && parts[7].trim().isNotEmpty()) {
            double metaDelay = 0.0;
            if (parseSzsNumber(parts[7], metaDelay) && validDelayMs(metaDelay)) {
                group->delayMs = metaDelay;
                group->delaySeen = true;
            } else
                ++skippedDelay; // Delay ngoai -100..100 ms -> NaN, thu dong sau
        }
        if (group->stamp.isEmpty() && parts.size() >= 9
            && parts[8].trim().isNotEmpty())
            group->stamp = parts[8].trim();
        if (!group->extraSeen && parts.size() >= 10) {
            double off = 0.0;
            bool extraOk = parts[9].trim().isEmpty()
                || parseSzsNumber(parts[9], off);
            if (extraOk) {
                group->extraSeen = true;
                if (parts[9].trim().isNotEmpty())
                    group->offset = juce::jlimit(-60.0, 60.0, off);
            } else ++skippedFields;
            if (extraOk && parts.size() >= 11) {
                const auto vis = parts[10].trim();
                if (vis == "0") group->visible = false;
                else if (vis.isNotEmpty() && vis != "1") ++skippedFields;
            }
            if (extraOk && parts.size() > 11) ++skippedFields;
        }
    }

    std::vector<Group> valid;
    for (auto& group : groups) {
        bool anyMag = false;
        for (double m : group.frame.magDb) anyMag = anyMag || std::isfinite(m);
        if (!group.frame.centerHz.empty() && anyMag) {
            group.frame.valid = true;
            valid.push_back(std::move(group));
        } else {
            skippedLines += (int)group.frame.centerHz.size();
        }
    }
    if (valid.empty() && sawHeader && !sawDataLine) {
        // Phien rong hop le (autosave khi da xoa het trace): nap thanh
        // Data Bar rong, khong bao loi/giữ trace cu da xoa.
        history.clear(); histMeta.clear(); histVisible.clear();
        histKind.clear(); histColour.clear(); histOffset.clear();
        histDelayMs.clear(); histStamp.clear();
        hasCapture = false;
        syncParallel();
        if (error != nullptr) *error = juce::String();
        return true;
    }
    if (valid.empty()) {
        if (error != nullptr) {
            *error = juce::String::fromUTF8(
                "File Phiên không có trace hợp lệ - giữ nguyên Data Bar");
            if (skippedLines > 0 || skippedDelay > 0 || skippedFields > 0)
                *error += juce::String::fromUTF8(" (đã bỏ qua ")
                    + juce::String(skippedLines)
                    + juce::String::fromUTF8(" dòng hỏng, ")
                    + juce::String(skippedDelay)
                    + juce::String::fromUTF8(" DelayMs ngoài -100..100 ms, ")
                    + juce::String(skippedFields)
                    + juce::String::fromUTF8(" trường hỏng)");
        }
        return false;
    }

    history.clear(); histMeta.clear(); histVisible.clear();
    histKind.clear(); histColour.clear(); histOffset.clear();
    histDelayMs.clear(); histStamp.clear();
    for (auto& group : valid) {
        history.push_back(std::move(group.frame));
        histMeta.push_back(group.name);
        histVisible.push_back(group.visible);
        histKind.push_back(group.hasTfColumn
            ? (group.tf ? kindTF : kindSpectrum)
            : (group.hasPhase ? kindTF : kindSpectrum));
        histColour.push_back(group.colour);
        histOffset.push_back(group.offset);
        histDelayMs.push_back(group.delayMs);
        histStamp.push_back(group.stamp);
    }
    hasCapture = true;
    syncParallel();
    if (error != nullptr
        && (skippedLines > 0 || skippedDelay > 0 || skippedFields > 0))
        *error = juce::String::fromUTF8("Đã bỏ qua ")
            + juce::String(skippedLines)
            + juce::String::fromUTF8(" dòng hỏng, ")
            + juce::String(skippedDelay)
            + juce::String::fromUTF8(" DelayMs ngoài -100..100 ms, ")
            + juce::String(skippedFields)
            + juce::String::fromUTF8(" trường hỏng");
    return true;
}

bool CaptureStore::saveSessionSzsAtomic(const juce::File& file,
                                        juce::String* error) const {
    auto fail = [&](const juce::String& why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (file == juce::File() || file.isDirectory())
        return fail(juce::String::fromUTF8("Đường dẫn Phiên không hợp lệ"));
    const juce::String snapshot = serializeSessionSzs();
    // Validate snapshot truoc khi dung dich/.bak: serialize ra phai
    // nap lai du so trace (phien rong = header), lech thi giu file cu.
    {
        CaptureStore probe; juce::String probeErr;
        const int want = juce::jmin((int)history.size(), maxHistory);
        if (!probe.parseSessionSzs(snapshot, &probeErr)
            || (int)probe.history.size() != want)
            return fail(juce::String::fromUTF8(
                "Dữ liệu Phiên không tự kiểm tra được - giữ file cũ"));
    }
    auto parent = file.getParentDirectory();
    if (!parent.isDirectory() && !parent.createDirectory())
        return fail(juce::String::fromUTF8(
            "Không tạo được thư mục lưu Phiên - giữ file cũ"));
    CaptureFileLock lock(file);
    if (!lock.locked())
        return fail(juce::String::fromUTF8(
            "File Phiên đang được instance khác lưu - giữ file cũ"));
    const auto utf8 = snapshot.toUTF8();
    juce::MemoryBlock want(utf8.getAddress(), utf8.sizeInBytes() - 1);
    auto bak = file.getSiblingFile(file.getFileName() + ".bak");
    try {
        // .bak nguyen tu + doc lai so byte truoc khi thay dich.
        if (file.existsAsFile() && !atomicCopyDurable(file, bak))
            return fail(juce::String::fromUTF8(
                "Không sao lưu được Phiên cũ (.bak) - chưa ghi đè"));
        for (int attempt = 0; attempt < 8; ++attempt) {
            auto tmp = uniqueSiblingTmp(file, "tmp");
            if (!writeTextDurableNew(tmp, snapshot))
                continue; // trung ten tam/khong ghi duoc: thu ten khac
            if (!fileBytesEqual(tmp, want)) {
                tmp.deleteFile();
                return fail(juce::String::fromUTF8(
                    "Đọc lại file tạm Phiên lệch - giữ file cũ"));
            }
            if (!replaceFileDurable(tmp, file)) {
                tmp.deleteFile();
                return fail(juce::String::fromUTF8(
                    "Không thay được file Phiên (đang bị khóa?) - giữ file cũ"));
            }
            flushParentDirectory(file);
            if (!fileBytesEqual(file, want)) {
                // Dich da thay nhung doc lai lech: khoi phuc .bak neu co.
                if (bak.existsAsFile()) atomicCopyDurable(bak, file);
                return fail(juce::String::fromUTF8(
                    "Đọc lại Phiên sau khi lưu lệch - đã cố khôi phục .bak"));
            }
            if (error != nullptr) *error = juce::String();
            return true;
        }
        return fail(juce::String::fromUTF8(
            "Không ghi được file tạm Phiên - giữ file cũ"));
    } catch (...) {
        return fail(juce::String::fromUTF8(
            "Lỗi khi lưu Phiên - file cũ/.bak vẫn giữ nguyên"));
    }
}

static bool decodeSessionBytes(const juce::MemoryBlock& bytes,
                               juce::String& text) {
    const auto* p = static_cast<const unsigned char*>(bytes.getData());
    const size_t n = bytes.getSize();
    if (n >= 2 && ((p[0] == 0xFF && p[1] == 0xFE)
                   || (p[0] == 0xFE && p[1] == 0xFF))) {
        // UTF-16LE/BE (PowerShell 5.1 Out-File mac dinh UTF-16LE):
        // ghep cap surrogate, chan surrogate le/byte du cuoi file.
        if ((n - 2) % 2 != 0) return false;
        const bool littleEndian = p[0] == 0xFF;
        auto unitAt = [&](size_t i) {
            return (unsigned int)(littleEndian
                ? (p[i] | (p[i + 1] << 8)) : ((p[i] << 8) | p[i + 1]));
        };
        text.clear();
        for (size_t i = 2; i + 1 < n; i += 2) {
            const unsigned int unit = unitAt(i);
            if (unit == 0) return false;
            if (unit >= 0xD800 && unit <= 0xDBFF) {
                if (i + 3 >= n) return false;
                const unsigned int low = unitAt(i + 2);
                if (low < 0xDC00 || low > 0xDFFF) return false;
                const auto cp = (juce::juce_wchar)(
                    0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00));
                text += juce::String::charToString(cp);
                i += 2;
            } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
                return false;
            } else {
                text += juce::String::charToString((juce::juce_wchar)unit);
            }
        }
        return true;
    }
    // UTF-8 chat: chan NUL/overlong/surrogate/qua U+10FFFF thay vi
    // fromUTF8 thay ky tu hong thanh dau ? roi nap ten sai im lang.
    for (size_t i = 0; i < n;) {
        const unsigned char c = p[i];
        if (c == 0) return false;
        if (c < 0x80) { ++i; continue; }
        size_t len = 0;
        unsigned int cp = 0, minCp = 0;
        if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; minCp = 0x80; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; minCp = 0x800; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; minCp = 0x10000; }
        else return false;
        if (i + len > n) return false;
        for (size_t k = 1; k < len; ++k) {
            if ((p[i + k] & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (p[i + k] & 0x3F);
        }
        if (cp < minCp || cp > 0x10FFFF
            || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += len;
    }
    text = juce::String::fromUTF8(static_cast<const char*>(bytes.getData()),
                                  (int)n);
    return true;
}

bool CaptureStore::loadSessionSzsFile(const juce::File& file,
                                      juce::String* error) {
    auto bak = file.getSiblingFile(file.getFileName() + ".bak");
    if (!file.existsAsFile()) {
        // Mat file chinh (crash giua lan luu kieu cu): khoi phuc .bak
        // neu nap duoc, bao ro la ban sao luu; khong co thi bao thieu.
        if (bak.existsAsFile()) {
            juce::String bakErr;
            if (loadSessionSzsFile(bak, &bakErr)) {
                if (error != nullptr)
                    *error = juce::String::fromUTF8(
                        "Không thấy file Phiên, đã khôi phục từ .bak")
                        + (bakErr.isNotEmpty()
                               ? juce::String::fromUTF8(" — cảnh báo: ")
                                     + bakErr
                               : juce::String());
                return true;
            }
        }
        if (error != nullptr)
            *error = juce::String::fromUTF8("Không thấy file Phiên: ")
                + file.getFullPathName();
        return false;
    }
    // Tran truoc khi doc het vao RAM (file ngoai co the rat lon).
    if (file.getSize() < 0 || file.getSize() > 64 * 1024 * 1024) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("File Phiên quá lớn (>64 MB)");
        return false;
    }
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes)) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("Không đọc được file Phiên: ")
                + file.getFullPathName();
        return false;
    }
    if (bytes.getSize() > 64 * 1024 * 1024) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("File Phiên quá lớn (>64 MB)");
        return false;
    }
    juce::String text;
    if (!decodeSessionBytes(bytes, text)) {
        if (error != nullptr)
            *error = juce::String::fromUTF8(
                "File Phiên không phải text UTF-8/UTF-16 - giữ nguyên Data Bar");
        return false;
    }
    juce::String err;
    if (parseSessionSzs(text, &err)) {
        if (error != nullptr) *error = err;
        return true;
    }
    if (error != nullptr) {
        *error = err;
        if (bak.existsAsFile())
            *error += juce::String::fromUTF8(
                " (còn bản .bak cạnh file, chưa tự nạp để tránh mất dấu lỗi)");
    }
    return false;
}

juce::String CaptureStore::serializeTraceFile(int index) const {
    if (!isValidIndex(index)) return {};
    CaptureStore one;
    one.history.push_back(history[(size_t)index]);
    one.histMeta.push_back(index < (int)histMeta.size()
                               ? histMeta[(size_t)index] : juce::String());
    one.histVisible.push_back(index >= (int)histVisible.size()
                              || histVisible[(size_t)index]);
    one.histKind.push_back(kindAt(index));
    one.histColour.push_back(colourAt(index));
    one.histOffset.push_back(offsetAt(index));
    one.histDelayMs.push_back(index < (int)histDelayMs.size()
                                  ? histDelayMs[(size_t)index]
                                  : std::numeric_limits<double>::quiet_NaN());
    one.histStamp.push_back(index < (int)histStamp.size()
                                ? histStamp[(size_t)index] : juce::String());
    return one.serializeSessionSzs();
}

bool CaptureStore::parseTraceFile(const juce::String& text, int expectedKind,
                                  juce::String* error) {
    if (expectedKind != kindSpectrum && expectedKind != kindTF) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("Loại trace cần nạp không hợp lệ");
        return false;
    }
    CaptureStore scratch;
    juce::String err;
    if (!scratch.parseSessionSzs(text, &err)) {
        if (error != nullptr) *error = err;
        return false;
    }
    if (scratch.history.size() != 1) {
        if (error != nullptr)
            *error = juce::String::fromUTF8(
                "File .trf/.srf phải chứa đúng một trace - giữ nguyên Data Bar");
        return false;
    }
    if (scratch.kindAt(0) != expectedKind) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("File trace sai loại (cần ")
                + kindLabel(expectedKind)
                + juce::String::fromUTF8(") - giữ nguyên Data Bar");
        return false;
    }
    // Nap tren ban tam roi moi commit: loi giua chung khong them do dang.
    CaptureStore trial = *this;
    if (!trial.addToHistory(scratch.history[0], scratch.histMeta[0],
                            scratch.kindAt(0), scratch.colourAt(0),
                            scratch.histDelayMs[0], scratch.histStamp[0])) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("Trace trong file không hợp lệ");
        return false;
    }
    trial.setOffset((int)trial.history.size() - 1, scratch.offsetAt(0));
    trial.setVisible((int)trial.history.size() - 1, scratch.histVisible[0]);
    const bool evicted = (int)history.size() >= maxHistory;
    *this = std::move(trial);
    if (error != nullptr) {
        *error = err;
        if (evicted) {
            if ((*error).isNotEmpty()) *error += "; ";
            *error += juce::String::fromUTF8(
                "Data Bar đầy 32 trace, trace cũ nhất đã bị đẩy ra");
        }
    }
    return true;
}

juce::String CaptureStore::serializeTraceCsv(int index) const {
    if (!isValidIndex(index)) return {};
    const auto& fr = history[(size_t)index];
    juce::String name = index < (int)histMeta.size()
                            ? histMeta[(size_t)index] : juce::String();
    name = cleanSzsField(name, false);
    juce::String out = "# " + name + "\nHz,Magnitude_dB,Phase_deg,Coherence\n";
    const size_t n = juce::jmin(fr.centerHz.size(), fr.magDb.size());
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(fr.centerHz[i]) || fr.centerHz[i] <= 0) continue;
        auto num = [](double v, int dec) {
            return std::isfinite(v) ? juce::String(v, dec) : juce::String();
        };
        out += num(fr.centerHz[i], 3) + "," + num(fr.magDb[i], 3) + ","
            + num(i < fr.phaseDeg.size() ? wrapPhase(fr.phaseDeg[i])
                                         : std::numeric_limits<double>::quiet_NaN(), 2)
            + ","
            + num(i < fr.coherence.size() && fr.coherence[i] >= 0.0
                      && fr.coherence[i] <= 1.0
                      ? fr.coherence[i]
                      : std::numeric_limits<double>::quiet_NaN(), 4)
            + "\n";
    }
    return out;
}

bool CaptureStore::parseTraceCsv(const juce::String& text, int kind,
                                 juce::String* error) {
    if (kind != kindSpectrum && kind != kindTF) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("Loại trace CSV không hợp lệ");
        return false;
    }
    if (text.length() > 64 * 1024 * 1024) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("File CSV quá lớn (>64 MB)");
        return false;
    }
    struct Block { juce::String name; TFFrame frame; };
    std::vector<Block> blocks;
    int skipped = 0;
    bool overflowBlock = false; // khoi >32: bo ca du lieu, khong gop khoi cuoi
    const double nan = std::numeric_limits<double>::quiet_NaN();
    juce::String body = text;
    if (body.startsWithChar((juce::juce_wchar)0xFEFF)) body = body.substring(1);
    for (const auto& raw : juce::StringArray::fromLines(body)) {
        const auto line = raw.trim();
        if (line.isEmpty()) continue;
        if (line.startsWith("#")) {
            if ((int)blocks.size() >= maxHistory) {
                overflowBlock = true; ++skipped; continue;
            }
            overflowBlock = false;
            blocks.push_back(Block());
            blocks.back().name = cappedText(
                cleanSzsField(line.substring(1).trim(), false), 256);
            continue;
        }
        if (line.startsWithIgnoreCase("Hz,")
            || line.startsWithIgnoreCase("Hz;")) {
            if (blocks.empty() && !overflowBlock) blocks.push_back(Block());
            continue;
        }
        if (overflowBlock) { ++skipped; continue; }
        // CSV Excel vi-VN dung ';' + thap phan phay; CSV Main dung
        // ',' + thap phan cham. Nhan ca hai theo dau phan cach dong.
        const bool semicolon = line.containsChar(';');
        auto parts = juce::StringArray::fromTokens(
            line, semicolon ? ";" : ",", "");
        auto num = [&](const juce::String& t, double& v) {
            return semicolon ? parseSzsNumber(t, v) : strictNumber(t, v);
        };
        if (parts.size() > 4) ++skipped; // truong la khong nuot im lang
        double hz = 0.0, db = nan, phase = nan, coh = nan;
        if (parts.size() < 2 || !num(parts[0], hz)
            || hz <= 0.0 || hz > 100000.0
            || (parts[1].trim().isNotEmpty()
                && (!num(parts[1], db) || db < -200.0 || db > 50.0))) {
            ++skipped; continue;
        }
        if (parts.size() >= 3 && parts[2].trim().isNotEmpty()) {
            if (num(parts[2], phase)) phase = wrapPhase(phase);
            else { phase = nan; ++skipped; }
        }
        if (parts.size() >= 4 && parts[3].trim().isNotEmpty()) {
            double c = nan;
            if (num(parts[3], c) && c >= 0.0 && c <= 1.0) coh = c;
            else ++skipped;
        }
        if (blocks.empty()) blocks.push_back(Block());
        auto& fr = blocks.back().frame;
        if ((!fr.centerHz.empty() && hz <= fr.centerHz.back())
            || fr.centerHz.size() >= 65536) {
            ++skipped; continue;
        }
        fr.centerHz.push_back(hz); fr.magDb.push_back(db);
        fr.phaseDeg.push_back(phase); fr.coherence.push_back(coh);
    }
    CaptureStore trial = *this;
    const int beforeCount = (int)history.size();
    int added = 0;
    for (auto& block : blocks) {
        block.frame.valid = true;
        if (trial.addToHistory(block.frame,
                               block.name.isEmpty()
                                   ? kindLabel(kind) + " CSV" : block.name,
                               kind))
            ++added;
        else
            skipped += (int)block.frame.centerHz.size();
    }
    if (added == 0) {
        if (error != nullptr)
            *error = juce::String::fromUTF8(
                "File CSV không có trace hợp lệ - giữ nguyên Data Bar");
        return false;
    }
    *this = std::move(trial);
    const int evicted = juce::jmax(0, beforeCount + added - maxHistory);
    if (error != nullptr && (skipped > 0 || evicted > 0)) {
        *error = juce::String();
        if (skipped > 0)
            *error += juce::String::fromUTF8("Đã bỏ qua ")
                + juce::String(skipped)
                + juce::String::fromUTF8(" dòng/trường/khối CSV hỏng hoặc quá 32 khối");
        if (evicted > 0) {
            if ((*error).isNotEmpty()) *error += "; ";
            *error += juce::String::fromUTF8("Data Bar đầy, đã đẩy ra ")
                + juce::String(evicted)
                + juce::String::fromUTF8(" trace cũ nhất");
        }
    } else if (error != nullptr) {
        *error = juce::String();
    }
    return true;
}

bool captureKindSelfTest(juce::String& log) {
    bool allOk = true;
    auto check = [&](const juce::String& name, bool ok) {
        log += juce::String(ok ? "PASS " : "FAIL ") + name + "\n";
        allOk = allOk && ok;
    };
    CaptureStore cap;
    // Capture Spectrum: chup xong live doi manh, ban dong bang khong doi.
    TFFrame spec; spec.centerHz = {100.0, 1000.0, 10000.0};
    spec.magDb = {-30.0, -20.0, -40.0};
    spec.phaseDeg = {0.0, 0.0, 0.0}; spec.coherence = {0.0, 0.0, 0.0};
    spec.valid = true;
    cap.addToHistory(spec, "[Spectrum] Spectrum 1", CaptureStore::kindSpectrum);
    spec.magDb = {-90.0, -90.0, -90.0}; // live tiep tuc nhay
    check(juce::String::fromUTF8("Capture Spectrum đóng băng không đổi theo live"),
          cap.history.size() == 1 && cap.history[0].magDb[1] == -20.0);
    // Capture TF: Magnitude + Phase + Coherence cung mot ban chup.
    TFFrame tf; tf.centerHz = {100.0, 1000.0, 10000.0};
    tf.magDb = {-3.0, 0.0, -6.0}; tf.phaseDeg = {45.0, 0.0, -90.0};
    tf.coherence = {0.9, 0.99, 0.8}; tf.valid = true;
    cap.addToHistory(tf, "[TF] TF1", CaptureStore::kindTF);
    check(juce::String::fromUTF8("Capture TF giữ Magnitude/Phase/Coherence"),
          cap.history.size() == 2 && cap.history[1].phaseDeg[2] == -90.0
              && cap.history[1].coherence[1] == 0.99);
    // Loc theo view: Spectrum chi thay capture Spectrum, TF chi thay TF.
    check(juce::String::fromUTF8("Capture Spectrum/TF không chồng chéo view"),
          cap.indicesForView(false) == std::vector<int>{0}
              && cap.indicesForView(true) == std::vector<int>{1});
    check(juce::String::fromUTF8("Nhiều capture màu khác nhau"),
          cap.colourAt(0) != cap.colourAt(1));
    // An/hien + offset rieng tung capture.
    cap.setVisible(0, false);
    check(juce::String::fromUTF8("Ẩn capture Spectrum khỏi RTA"),
          cap.indicesForView(false).empty() && cap.indicesForView(true).size() == 1);
    cap.setVisible(0, true);
    check(juce::String::fromUTF8("Offset capture riêng, kẹp biên"),
          cap.setOffset(1, 3.0) && cap.offsetAt(1) == 3.0 && cap.offsetAt(0) == 0.0
              && cap.setOffset(1, 999.0) && cap.offsetAt(1) == 60.0
              && !cap.setOffset(9, 1.0));
    cap.setOffset(1, 3.0);
    // Luu-nap round-trip giu loai/mau/offset/an-hien.
    auto* obj = new juce::DynamicObject();
    cap.writeTo(*obj);
    CaptureStore back; back.readFrom(juce::var(obj));
    check(juce::String::fromUTF8("Lưu/nạp capture giữ loại/màu/offset"),
          back.history.size() == 2 && back.kindAt(0) == CaptureStore::kindSpectrum
              && back.kindAt(1) == CaptureStore::kindTF
              && back.colourAt(0) == cap.colourAt(0) && back.offsetAt(1) == 3.0
              && back.history[0].magDb[1] == -20.0);
    // Frame toan NaN bi chan; Inf bi doi NaN khong luu xuong.
    TFFrame allNan; allNan.centerHz = {100.0, 1000.0};
    double nan = std::numeric_limits<double>::quiet_NaN();
    double inf = std::numeric_limits<double>::infinity();
    allNan.magDb = {nan, nan}; allNan.phaseDeg = {nan, nan};
    allNan.coherence = {nan, nan}; allNan.valid = true;
    size_t before = cap.history.size();
    check(juce::String::fromUTF8("Capture toàn NaN bị chặn"),
          !cap.addToHistory(allNan, "[TF] trong", CaptureStore::kindTF)
              && cap.history.size() == before);
    TFFrame withInf = allNan; withInf.magDb = {-3.0, inf};
    withInf.phaseDeg = {180.0, inf}; withInf.coherence = {0.9, inf};
    check(juce::String::fromUTF8("Capture Inf đổi thành khoảng trống NaN"),
          cap.addToHistory(withInf, "[TF] inf", CaptureStore::kindTF)
              && std::isnan(cap.history.back().magDb[1])
              && std::isnan(cap.history.back().phaseDeg[1])
              && std::isnan(cap.history.back().coherence[1]));
    cap.eraseHistory((int)cap.history.size() - 1);
    // Phase -180 goi thanh +180; coherence >1 thanh khoang trong;
    // validate chuoi toan NaN / phase -180 bi chan.
    TFFrame edge; edge.centerHz = {100.0, 1000.0};
    edge.magDb = {-3.0, -3.0}; edge.phaseDeg = {-180.0, 540.0};
    edge.coherence = {1.5, 0.9}; edge.valid = true;
    check(juce::String::fromUTF8("Capture Phase (-180,180], Coh ngoai dai thanh NaN"),
          cap.addToHistory(edge, "[TF] edge", CaptureStore::kindTF)
              && cap.history.back().phaseDeg[0] == 180.0
              && cap.history.back().phaseDeg[1] == 180.0
              && std::isnan(cap.history.back().coherence[0]));
    cap.eraseHistory((int)cap.history.size() - 1);
    // Legacy settings: phase 720/Mag 60/Coh 1.5/inf migrate duoc,
    // validate khong lam hong ca settings.
    {
        auto* lo = new juce::DynamicObject();
        lo->setProperty("captureHistorySize", 1);
        lo->setProperty("histMag0", "60,-3,inf,");
        lo->setProperty("histHz0", "100,1000,10000,");
        lo->setProperty("histPhase0", "720,-180,0,");
        lo->setProperty("histCoh0", "1.5,0.9,inf,");
        lo->setProperty("histMeta0", "legacy");
        lo->setProperty("histVisible0", true);
        lo->setProperty("histKind0", CaptureStore::kindTF);
        lo->setProperty("histColour0", 0);
        lo->setProperty("histOffset0", 0.0);
        CaptureStore legacy; legacy.readFrom(juce::var(lo));
        juce::String lerr;
        check(juce::String::fromUTF8("Capture legacy 720/Mag60/Coh1.5/inf migrate, khong hong settings"),
              CaptureStore::validateFrameStrings("60,-3,inf,", "100,1000,10000,",
                  "720,-180,0,", "1.5,0.9,inf,", false, &lerr)
              && legacy.history.size() == 1
              && std::isnan(legacy.history[0].magDb[0])
              && legacy.history[0].phaseDeg[0] == 0.0
              && legacy.history[0].phaseDeg[1] == 180.0
              && std::isnan(legacy.history[0].coherence[0])
              && std::isnan(legacy.history[0].magDb[2]));
    }
    juce::String verr;
    check(juce::String::fromUTF8("Validate Capture toan NaN bi chan, -180 cu migrate"),
          !CaptureStore::validateFrameStrings("nan,nan,", "100,1000,",
              "0,0,", "0.9,0.9,", false, &verr)
          && CaptureStore::validateFrameStrings("-3,-3,", "100,1000,",
              "-180,0,", "0.9,0.9,", false, &verr) // -180 cu: migrate +180
          && CaptureStore::validateFrameStrings("-3,nan,", "100,1000,",
              "180,nan,", "0.9,nan,", false, &verr));
    // Xoa capture Spectrum khong dung capture TF con lai.
    back.eraseHistory(0);
    check(juce::String::fromUTF8("Xóa capture đúng loại, còn lại TF"),
          back.history.size() == 1 && back.kindAt(0) == CaptureStore::kindTF
              && back.indicesForView(false).empty());
    // Phien .szs v0630: round-trip giu ten/mau/loai/Phase/Coh pct;
    // file cu thieu DelayMs/Stamp van nap, file hong giu Data Bar cu.
    {
        CaptureStore szsBack;
        juce::String szsErr;
        cap.histDelayMs[1] = 5.46;
        cap.histMeta[1] = "TF;X\r\nY"; cap.histStamp[1] = "2026-12-28;16:30\r\n00";
        const auto szsText = cap.serializeSessionSzs();
        check(juce::String::fromUTF8("Phiên .szs v0630 round-trip Spectrum/TF"),
              szsText.startsWith("Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp")
              && szsBack.parseSessionSzs(szsText, &szsErr)
              && szsBack.history.size() == 2
              && szsBack.kindAt(0) == CaptureStore::kindSpectrum
              && szsBack.kindAt(1) == CaptureStore::kindTF
              && szsBack.colourAt(1) == cap.colourAt(1)
              && szsBack.history[1].phaseDeg[0] == 45.0
              && std::abs(szsBack.history[1].coherence[1] - 0.99) < 0.001
              && szsText.contains(";5.46;2026-12-28 16:30 00") && !szsText.contains("TF;X")
              && szsText.contains(";100,00;") && szsText.contains(";1000,00;")
              && szsText.contains("TF X Y #2;") && szsBack.histMeta[1] == "TF X Y"
              && std::abs(szsBack.histDelayMs[1] - 5.46) < 0.001
              && szsBack.histStamp[1] == "2026-12-28 16:30 00"
              && std::isnan(szsBack.histDelayMs[0])
              && szsBack.histStamp[0].isEmpty());
        const juce::String oldSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\n"
            "Cu #1;100,0;-3,00;2;45,00;90,0;1\r\n"
            "Cu #1;1000,0;0,00;2;0,00;99,0;1\r\n";
        check(juce::String::fromUTF8("Phiên .szs cũ thiếu Delay/Stamp vẫn nạp"),
              szsBack.parseSessionSzs(oldSzs, &szsErr)
              && szsBack.history.size() == 1
              && szsBack.histMeta[0] == "Cu"
              && szsBack.kindAt(0) == CaptureStore::kindTF
              && std::isnan(szsBack.histDelayMs[0])
              && szsBack.histStamp[0].isEmpty());
        const juce::String oldSpecSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp\r\n"
            "SpecCu #1;100,0;-30,00;0;0,00;0,0;;\r\n"
            "SpecCu #1;1000,0;-20,00;0;0,00;0,0;;\r\n";
        check(juce::String::fromUTF8("Phiên .szs Spectrum cũ Phase/Coh 0 TfMag trống giữ Spectrum"),
              szsBack.parseSessionSzs(oldSpecSzs, &szsErr)
              && szsBack.history.size() == 1
              && szsBack.kindAt(0) == CaptureStore::kindSpectrum);
        const juce::String noTfColSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct\r\n"
            "TfCu #1;100,0;-3,00;2;45,00;90,0\r\n"
            "TfCu #1;1000,0;0,00;2;0,00;99,0\r\n";
        check(juce::String::fromUTF8("Phiên .szs thiếu cột TfMag có Phase nhận TF"),
              szsBack.parseSessionSzs(noTfColSzs, &szsErr)
              && szsBack.history.size() == 1
              && szsBack.kindAt(0) == CaptureStore::kindTF);
        check(juce::String::fromUTF8("Phiên .szs hỏng giữ nguyên Data Bar"),
              !szsBack.parseSessionSzs("khong phai phien", &szsErr)
              && szsBack.history.size() == 1
              && szsBack.histMeta[0] == "TfCu"
              && szsErr.contains("1"));
        const juce::String mixedSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp\r\n"
            "Good #1;20,00;-3,00;2;45,00;90,0;1;999;2026-12-29 19:00:00\r\n"
            "Good #1;20,00;-3,00;2;45,00;90,0;1;999;2026-12-29 19:00:00\r\n"
            "Good #1;NaN;-3,00;2;45,00;90,0;1;;\r\n"
            "Good #1;100,00;Infinity;2;0,00;99,0;1;;\r\n"
            "dong hong khong co dau cham phay\r\n"
            "Good #1;1000,00;0,00;2;0,00;99,0;1;999;2026-12-29 19:00:00\r\n";
        check(juce::String::fromUTF8("Phiên .szs đếm skipped, DelayMs ngoài -100..100 thành NaN"),
              szsBack.parseSessionSzs(mixedSzs, &szsErr)
              && szsBack.history.size() == 1
              && szsBack.history[0].centerHz.size() == 2
              && szsBack.history[0].centerHz[0] == 20.0
              && szsBack.history[0].centerHz[1] == 1000.0
              && std::isnan(szsBack.histDelayMs[0])
              && szsErr.contains("4") && szsErr.contains("1"));
    }
    // Sweep dai 5000 diem + khoang trong NaN + offset/an: .szs khong cat.
    {
        CaptureStore big;
        TFFrame sweep;
        for (int i = 0; i < 5000; ++i) {
            sweep.centerHz.push_back(20.0 * std::pow(1000.0, i / 4999.0));
            sweep.magDb.push_back(i == 2500 ? nan : -3.0);
            sweep.phaseDeg.push_back(i == 2501 ? nan : 10.0);
            sweep.coherence.push_back(0.95);
        }
        sweep.valid = true;
        big.addToHistory(sweep, "[TF] Sweep dai", CaptureStore::kindTF,
                         2, 5.46, "2026-12-29 21:00:00");
        big.setOffset(0, 2.5); big.setVisible(0, false);
        CaptureStore bigBack; juce::String bigErr;
        const auto bigText = big.serializeSessionSzs();
        check(juce::String::fromUTF8("Sweep 5000 điểm .szs không cắt, giữ NaN/offset/ẩn"),
              bigBack.parseSessionSzs(bigText, &bigErr)
              && bigBack.history.size() == 1
              && bigBack.history[0].centerHz.size() == 5000
              && std::isnan(bigBack.history[0].magDb[2500])
              && std::isnan(bigBack.history[0].phaseDeg[2501])
              && bigBack.offsetAt(0) == 2.5 && !bigBack.histVisible[0]
              && bigErr.isEmpty());
        // Atomic + read-back + .bak ban cu.
        auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-selftest-"
                + juce::String(juce::Time::currentTimeMillis()) + ".szs");
        juce::String saveErr;
        const bool saved1 = big.saveSessionSzsAtomic(file, &saveErr);
        big.setOffset(0, 3.5);
        const bool saved2 = big.saveSessionSzsAtomic(file, &saveErr);
        CaptureStore fileBack;
        const bool loaded = fileBack.loadSessionSzsFile(file, &saveErr);
        auto bak = file.getSiblingFile(file.getFileName() + ".bak");
        check(juce::String::fromUTF8("Lưu Phiên atomic/read-back/.bak, nạp lại đúng"),
              saved1 && saved2 && loaded && bak.existsAsFile()
              && fileBack.history.size() == 1
              && fileBack.history[0].centerHz.size() == 5000
              && fileBack.offsetAt(0) == 3.5);
        file.deleteFile(); bak.deleteFile();
        // .trf them trace, sai loai giu nguyen; CSV round-trip + skipped.
        CaptureStore trf;
        juce::String trfErr;
        check(juce::String::fromUTF8("Trace .trf nạp thêm, .srf sai loại giữ nguyên"),
              trf.parseTraceFile(big.serializeTraceFile(0),
                                 CaptureStore::kindTF, &trfErr)
              && trf.history.size() == 1
              && trf.history[0].centerHz.size() == 5000
              && !trf.parseTraceFile(big.serializeTraceFile(0),
                                     CaptureStore::kindSpectrum, &trfErr)
              && trf.history.size() == 1);
        CaptureStore csvBack; juce::String csvErr;
        check(juce::String::fromUTF8("CSV trace round-trip giữ điểm/NaN"),
              csvBack.parseTraceCsv(big.serializeTraceCsv(0),
                                    CaptureStore::kindTF, &csvErr)
              && csvBack.history.size() == 1
              && csvBack.history[0].centerHz.size() == 5000
              && std::isnan(csvBack.history[0].magDb[2500]));
    }
    // BOM, so chat 1.2.3, Phase rieng, Delay khong Stamp, trace 1 diem.
    {
        CaptureStore odd; juce::String oddErr;
        juce::String bomText = juce::String::charToString((juce::juce_wchar)0xFEFF)
            + "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp\r\n"
            + "Odd #1;100,00;-3,00;2;45,00;;1;7,25;\r\n"
            + "Odd #1;1.2.3;-3,00;2;0,00;90,0;1;;\r\n"
            + "Odd #1;1000,00;0,00;2;;99,0;1;;\r\n";
        check(juce::String::fromUTF8(".szs BOM/số chặt/Phase riêng/Delay không Stamp"),
              odd.parseSessionSzs(bomText, &oddErr)
              && odd.history.size() == 1
              && odd.history[0].centerHz.size() == 2
              && odd.history[0].phaseDeg[0] == 45.0
              && std::isnan(odd.history[0].coherence[0])
              && std::isnan(odd.history[0].phaseDeg[1])
              && std::abs(odd.histDelayMs[0] - 7.25) < 0.001
              && oddErr.contains("1"));
        CaptureStore one; TFFrame single;
        single.centerHz = {1000.0}; single.magDb = {-3.0};
        single.phaseDeg = {0.0}; single.coherence = {0.9}; single.valid = true;
        one.addToHistory(single, "[TF] Mot diem", CaptureStore::kindTF);
        CaptureStore oneBack; juce::String oneErr;
        check(juce::String::fromUTF8("Trace 1 điểm .szs mở lại"),
              oneBack.parseSessionSzs(one.serializeSessionSzs(), &oneErr)
              && oneBack.history.size() == 1
              && oneBack.history[0].centerHz.size() == 1);
    }
    // Settings: historySize tran + trace hong dem skipped.
    {
        auto* so = new juce::DynamicObject();
        so->setProperty("captureHistorySize", 1e20);
        so->setProperty("histMag0", "-3,0,");
        so->setProperty("histHz0", "100,1000,");
        so->setProperty("histPhase0", "0,0,");
        so->setProperty("histCoh0", "0.9,0.9,");
        so->setProperty("histMag1", "nan,nan,");
        so->setProperty("histHz1", "100,1000,");
        so->setProperty("histPhase1", "0,0,");
        so->setProperty("histCoh1", "0.9,0.9,");
        CaptureStore settings; settings.readFrom(juce::var(so));
        check(juce::String::fromUTF8("Settings Capture tràn số/trace hỏng đếm skipped"),
              settings.history.size() == 1 && settings.lastReadSkipped >= 1);
    }
    // Vong F: phien rong, .bak khoi phuc khi mat file chinh, UTF-16,
    // import nguyen tu/tran/kind, settings delay chuoi.
    {
        CaptureStore empty; juce::String eErr;
        CaptureStore emptyBack = cap;
        check(juce::String::fromUTF8("Phiên rỗng header nạp thành Data Bar rỗng"),
              emptyBack.parseSessionSzs(empty.serializeSessionSzs(), &eErr)
              && emptyBack.history.empty() && eErr.isEmpty());
        auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-f-"
                + juce::String(juce::Time::currentTimeMillis()));
        auto file = dir.getChildFile("phien.szs");
        juce::String fErr;
        const bool saved = cap.saveSessionSzsAtomic(file, &fErr);
        const bool savedAgain = cap.saveSessionSzsAtomic(file, &fErr);
        auto bak = file.getSiblingFile(file.getFileName() + ".bak");
        const bool bakOk = bak.existsAsFile();
        file.deleteFile();
        CaptureStore recovered;
        const bool recOk = recovered.loadSessionSzsFile(file, &fErr);
        check(juce::String::fromUTF8("Lưu durable tạo thư mục/.bak, mất file chính khôi phục .bak"),
              saved && savedAgain && bakOk && recOk
              && recovered.history.size() == cap.history.size()
              && fErr.contains(".bak"));
        // UTF-16LE BOM nhu PowerShell 5.1 Out-File.
        juce::MemoryBlock u16;
        const auto text = cap.serializeSessionSzs();
        u16.append("\xff\xfe", 2);
        for (auto c : text) {
            const auto unit = (juce::uint16)c;
            const unsigned char lo = (unsigned char)(unit & 0xff);
            const unsigned char hi = (unsigned char)(unit >> 8);
            u16.append(&lo, 1); u16.append(&hi, 1);
        }
        auto u16File = dir.getChildFile("phien-utf16.szs");
        CaptureStore u16Back;
        check(juce::String::fromUTF8("Phiên UTF-16LE BOM nạp được"),
              u16File.replaceWithData(u16.getData(), u16.getSize())
              && u16Back.loadSessionSzsFile(u16File, &fErr)
              && u16Back.history.size() == cap.history.size());
        u16File.deleteFile(); bak.deleteFile(); dir.deleteRecursively();
    }
    {
        CaptureStore imp; juce::String iErr;
        const auto twoTraces = cap.serializeSessionSzs(); // 2 trace
        check(juce::String::fromUTF8(".trf nhiều trace/kind sai bị chặn giữ nguyên"),
              !imp.parseTraceFile(twoTraces, CaptureStore::kindTF, &iErr)
              && imp.history.empty()
              && !imp.parseTraceCsv("# x\nHz,Magnitude_dB,Phase_deg,Coherence\n100,-3,0,0.9\n",
                                    7, &iErr)
              && imp.history.empty());
        TFFrame tooHigh; tooHigh.centerHz = {100.0, 200000.0};
        tooHigh.magDb = {-3.0, -3.0}; tooHigh.phaseDeg = {0.0, 0.0};
        tooHigh.coherence = {0.9, 0.9}; tooHigh.valid = true;
        check(juce::String::fromUTF8("Capture Hz trên 100000 bị chặn"),
              !imp.addToHistory(tooHigh, "cao", CaptureStore::kindTF));
        auto* so = new juce::DynamicObject();
        so->setProperty("captureHistorySize", 1);
        so->setProperty("histMag0", "-3,0,");
        so->setProperty("histHz0", "100,1000,");
        so->setProperty("histPhase0", "0,0,");
        so->setProperty("histCoh0", "0.9,0.9,");
        so->setProperty("histOffset0", "abc");
        so->setProperty("histDelayMs0", "abc");
        CaptureStore st; st.readFrom(juce::var(so));
        check(juce::String::fromUTF8("Settings offset/delay chuỗi không thành 0 giả"),
              st.history.size() == 1 && st.offsetAt(0) == 0.0
              && std::isnan(st.histDelayMs[0]) && st.lastReadSkipped >= 2);
        CaptureStore offOnly; juce::String oErr;
        const juce::String offText =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp;OffsetDb\r\n"
            "Off #1;100,00;-3,00;2;45,00;90,0;1;;;2,50\r\n"
            "Off #1;1000,00;0,00;2;0,00;99,0;1;;;2,50\r\n";
        check(juce::String::fromUTF8(".szs OffsetDb không Visible vẫn giữ offset"),
              offOnly.parseSessionSzs(offText, &oErr)
              && offOnly.history.size() == 1 && offOnly.offsetAt(0) == 2.5
              && offOnly.histVisible[0]);
    }

    // Vong G: CSV >32 khoi khong gop, CSV ';' thap phan phay,
    // settings Hz>100k/sessionTraces/visible chuoi, ten dieu khien,
    // metadata dong sau, kind sai, UTF-16 surrogate.
    {
        juce::String many;
        for (int i = 0; i < 33; ++i)
            many += "# T" + juce::String(i)
                + "\nHz,Magnitude_dB,Phase_deg,Coherence\n100,-3,0,0.9\n"
                + (i == 32 ? "200,-3,0,0.9\n" : "");
        CaptureStore csvMany; juce::String mErr;
        check(juce::String::fromUTF8("CSV 33 khối bỏ khối thừa, không gộp khối cuối"),
              csvMany.parseTraceCsv(many, CaptureStore::kindTF, &mErr)
              && csvMany.history.size() == 32
              && csvMany.history.back().centerHz.size() == 1
              && mErr.isNotEmpty());
        CaptureStore csvSemi; juce::String sErr;
        check(juce::String::fromUTF8("CSV Excel vi-VN ';' thập phân phẩy nạp được"),
              csvSemi.parseTraceCsv(
                  "# Semi\nHz;Magnitude_dB;Phase_deg;Coherence\n"
                  "100,00;-3,50;45,00;0,90\n1000,00;0,00;0,00;0,99\n",
                  CaptureStore::kindTF, &sErr)
              && csvSemi.history.size() == 1
              && csvSemi.history[0].magDb[0] == -3.5
              && csvSemi.history[0].phaseDeg[0] == 45.0);
        auto* go = new juce::DynamicObject();
        go->setProperty("sessionTraces", 2);
        go->setProperty("histMag0", "-3,0,");
        go->setProperty("histHz0", "100,200000,");
        go->setProperty("histPhase0", "0,0,");
        go->setProperty("histCoh0", "0.9,0.9,");
        go->setProperty("histMag1", "-3,0,");
        go->setProperty("histHz1", "100,1000,");
        go->setProperty("histPhase1", "0,0,");
        go->setProperty("histCoh1", "0.9,0.9,");
        go->setProperty("histVisible1", "false");
        CaptureStore gst; gst.readFrom(juce::var(go));
        check(juce::String::fromUTF8("Settings Hz>100k bỏ, sessionTraces dự phòng, visible chuỗi"),
              gst.history.size() == 1 && !gst.histVisible[0]
              && gst.lastReadSkipped >= 1);
        CaptureStore ctrl; TFFrame cf;
        cf.centerHz = {100.0, 1000.0}; cf.magDb = {-3.0, -3.0};
        cf.phaseDeg = {0.0, 0.0}; cf.coherence = {0.9, 0.9}; cf.valid = true;
        juce::String ctrlName = "A";
        ctrlName += juce::String::charToString((juce::juce_wchar)1);
        ctrlName += "B";
        ctrl.addToHistory(cf, ctrlName, CaptureStore::kindTF);
        check(juce::String::fromUTF8("Tên ký tự điều khiển sạch khi ghi .szs, kind sai bị chặn"),
              !ctrl.serializeSessionSzs().containsChar((juce::juce_wchar)1)
              && !ctrl.addToHistory(cf, "x", 7));
        CaptureStore meta; juce::String metaErr;
        const juce::String metaText =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp;OffsetDb;Visible\r\n"
            "Meta #1;100,00;-3,00;x;45,00;90,0;0;999;;hong;1\r\n"
            "Meta #1;1000,00;0,00;3;0,00;99,0;0;7,25;;2,50;0\r\n";
        check(juce::String::fromUTF8(".szs metadata dòng đầu hỏng thử dòng sau, TfMag 0 là Spectrum"),
              meta.parseSessionSzs(metaText, &metaErr)
              && meta.history.size() == 1
              && meta.kindAt(0) == CaptureStore::kindSpectrum
              && meta.colourAt(0) == 3
              && std::abs(meta.histDelayMs[0] - 7.25) < 0.001
              && meta.offsetAt(0) == 2.5 && !meta.histVisible[0]);
        // UTF-16 cap surrogate (emoji trong ten) + surrogate le bi chan.
        auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-g-"
                + juce::String(juce::Time::currentTimeMillis()));
        dir.createDirectory();
        juce::String emojiText = cap.serializeSessionSzs();
        CaptureStore emojiStore; juce::String emojiErr;
        const juce::String emojiSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\n"
            + juce::String::charToString((juce::juce_wchar)0x1F600)
            + " #1;100,00;-3,00;2;45,00;90,0;1\r\n";
        juce::MemoryBlock u16b; u16b.append("\xff\xfe", 2);
        for (auto c : emojiSzs) {
            if ((unsigned int)c > 0xFFFF) {
                const unsigned int v = (unsigned int)c - 0x10000;
                const unsigned int hiU = 0xD800 + (v >> 10);
                const unsigned int loU = 0xDC00 + (v & 0x3FF);
                const unsigned char b1 = (unsigned char)(hiU & 0xff);
                const unsigned char b2 = (unsigned char)(hiU >> 8);
                const unsigned char b3 = (unsigned char)(loU & 0xff);
                const unsigned char b4 = (unsigned char)(loU >> 8);
                u16b.append(&b1, 1); u16b.append(&b2, 1);
                u16b.append(&b3, 1); u16b.append(&b4, 1);
            } else {
                const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
                const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
                u16b.append(&lo, 1); u16b.append(&hi, 1);
            }
        }
        auto emojiFile = dir.getChildFile("emoji.szs");
        const bool emojiOk = emojiFile.replaceWithData(u16b.getData(), u16b.getSize())
            && emojiStore.loadSessionSzsFile(emojiFile, &emojiErr)
            && emojiStore.history.size() == 1
            && emojiStore.histMeta[0].containsChar((juce::juce_wchar)0x1F600);
        juce::MemoryBlock lone; lone.append("\xff\xfe\x00\xd8", 4);
        auto loneFile = dir.getChildFile("lone.szs");
        CaptureStore loneStore = cap;
        const bool loneRejected = loneFile.replaceWithData(lone.getData(), lone.getSize())
            && !loneStore.loadSessionSzsFile(loneFile, &emojiErr)
            && loneStore.history.size() == cap.history.size();
        check(juce::String::fromUTF8("UTF-16 ghép surrogate, surrogate lẻ bị chặn giữ Data Bar"),
              emojiOk && loneRejected);
        dir.deleteRecursively();
    }
    return allOk;
}

} // namespace mn
