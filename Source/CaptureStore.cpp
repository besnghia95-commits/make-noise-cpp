#include "CaptureStore.h"
#include <cmath>
#include <limits>

namespace mn {

static bool validDelayMs(double v) {
    return std::isfinite(v) && v >= -100.0 && v <= 100.0;
}
static double delayOrNan(double v) {
    return validDelayMs(v) ? v
        : std::numeric_limits<double>::quiet_NaN();
}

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
    TFFrame frame = frameIn;
    if (frame.centerHz.empty()
        || frame.magDb.size() != frame.centerHz.size()
        || frame.phaseDeg.size() != frame.centerHz.size()
        || frame.coherence.size() != frame.centerHz.size())
        return false;
    bool anyMag = false;
    for (size_t i = 0; i < frame.centerHz.size(); ++i) {
        if (!std::isfinite(frame.centerHz[i]) || frame.centerHz[i] <= 0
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
    histMeta.push_back(frameMeta);
    histVisible.push_back(true);
    histKind.push_back(kind == kindSpectrum ? kindSpectrum : kindTF);
    histColour.push_back(((colourIndex % numColours) + numColours) % numColours);
    histOffset.push_back(0.0);
    histDelayMs.push_back(delayOrNan(delayMs));
    histStamp.push_back(stamp);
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
            { double v = t.trim().equalsIgnoreCase("nan")
                ? std::numeric_limits<double>::quiet_NaN()
                : t.getDoubleValue();
              // "inf"/so tran trong settings cu -> NaN, khong lan Inf.
              out.push_back(std::isfinite(v) ? v
                  : std::numeric_limits<double>::quiet_NaN()); }
    return out;
}

static bool parseStrict(const juce::String& text, std::vector<double>& out) {
    out.clear();
    if (text.isEmpty()) return true;
    if (!text.endsWithChar(',')) return false;
    auto tokens = juce::StringArray::fromTokens(text, ",", "");
    // Chuỗi kết thúc bằng dấu phẩy cho token rỗng cuối; bỏ token đó.
    if (!tokens.isEmpty() && tokens[tokens.size() - 1].isEmpty()) tokens.remove(tokens.size() - 1);
    if (tokens.isEmpty() || tokens.size() > 8192) return false;
    for (auto& t : tokens) {
        auto s = t.trim();
        // Legacy settings: nan/inf/1e999 -> khoang trong NaN khi
        // nap (frameFrom), validate khong duoc lam hong ca settings.
        if (s.equalsIgnoreCase("nan") || s.equalsIgnoreCase("inf")
            || s.equalsIgnoreCase("+inf") || s.equalsIgnoreCase("-inf")) {
            out.push_back(std::numeric_limits<double>::quiet_NaN());
            continue;
        }
        if (s.isEmpty() || s.containsOnly("0123456789+-.eE") == false) return false;
        double v = s.getDoubleValue();
        out.push_back(std::isfinite(v) ? v
            : std::numeric_limits<double>::quiet_NaN());
    }
    return true;
}

bool CaptureStore::validateFrameStrings(const juce::String& mag, const juce::String& hz,
                                        const juce::String& phase, const juce::String& coh,
                                        bool allowEmpty, juce::String* error) {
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
        obj.setProperty("captureMeta" + juce::String(i), meta[i]);
        obj.setProperty("captureMag" + juce::String(i), joinCsv(perEngine[i].magDb, 2));
        obj.setProperty("captureHz" + juce::String(i), joinCsv(perEngine[i].centerHz, 2));
        obj.setProperty("capturePhase" + juce::String(i), joinCsv(perEngine[i].phaseDeg, 1));
        obj.setProperty("captureCoh" + juce::String(i), joinCsv(perEngine[i].coherence, 3));
    }
    obj.setProperty("sessionTraces", (int)history.size());
    obj.setProperty("captureHistorySize", (int)history.size());
    for (size_t h = 0; h < history.size() && h < (size_t)maxHistory; ++h) {
        obj.setProperty("histMag" + juce::String((int)h), joinCsv(history[h].magDb, 2));
        obj.setProperty("histHz" + juce::String((int)h), joinCsv(history[h].centerHz, 2));
        obj.setProperty("histPhase" + juce::String((int)h), joinCsv(history[h].phaseDeg, 1));
        obj.setProperty("histCoh" + juce::String((int)h), joinCsv(history[h].coherence, 3));
        obj.setProperty("histMeta" + juce::String((int)h),
                        h < histMeta.size() ? histMeta[h] : juce::String());
        obj.setProperty("histVisible" + juce::String((int)h),
                        h < histVisible.size() ? histVisible[h] : true);
        obj.setProperty("histKind" + juce::String((int)h), kindAt((int)h));
        obj.setProperty("histColour" + juce::String((int)h), colourAt((int)h));
        obj.setProperty("histOffset" + juce::String((int)h), offsetAt((int)h));
        obj.setProperty("histDelayMs" + juce::String((int)h),
                        h < histDelayMs.size() && validDelayMs(histDelayMs[h])
                            ? juce::var(histDelayMs[h]) : juce::var());
        obj.setProperty("histStamp" + juce::String((int)h),
                        h < histStamp.size() ? histStamp[h] : juce::String());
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
    for (int i = 0; i < 4; ++i) {
        meta[i] = root.getProperty("captureMeta" + juce::String(i), "").toString();
        perEngine[i] = frameFrom(root, "captureMag" + juce::String(i), "captureHz" + juce::String(i),
                                 "capturePhase" + juce::String(i), "captureCoh" + juce::String(i));
        hasCapture = hasCapture || perEngine[i].valid;
    }
    int n = juce::jlimit(0, maxHistory, (int)root.getProperty("captureHistorySize", 0));
    for (int h = 0; h < n; ++h) {
        auto fr = frameFrom(root, "histMag" + juce::String(h), "histHz" + juce::String(h),
                            "histPhase" + juce::String(h), "histCoh" + juce::String(h));
        if (!fr.valid) continue;
        history.push_back(fr);
        histMeta.push_back(root.getProperty("histMeta" + juce::String(h), "").toString());
        histVisible.push_back((bool)root.getProperty("histVisible" + juce::String(h), true));
        // Settings cu chua co loai/mau/offset: mac dinh TF (capture cu deu TF).
        histKind.push_back((int)root.getProperty("histKind" + juce::String(h), kindTF)
                                   == kindSpectrum ? kindSpectrum : kindTF);
        histColour.push_back(juce::jlimit(0, numColours - 1,
            (int)root.getProperty("histColour" + juce::String(h), h % numColours)));
        double off = (double)root.getProperty("histOffset" + juce::String(h), 0.0);
        histOffset.push_back(std::isfinite(off) ? juce::jlimit(-60.0, 60.0, off) : 0.0);
        const auto delayVar = root.getProperty("histDelayMs" + juce::String(h), juce::var());
        const double delayVal = delayVar.isVoid() ? std::numeric_limits<double>::quiet_NaN()
                                                  : (double)delayVar;
        histDelayMs.push_back(delayOrNan(delayVal));
        histStamp.push_back(root.getProperty("histStamp" + juce::String(h), "").toString());
    }
    syncParallel();
}

static juce::String szsNumber(double value, int decimals) {
    if (!std::isfinite(value)) return {};
    // PowerShell v0630 ghi Hz/Level/Phase/Coherence theo vi-VN (dau phay).
    return juce::String(value, decimals).replaceCharacter('.', ',');
}

static bool parseSzsNumber(const juce::String& text, double& value) {
    const auto s = text.trim().replaceCharacter(',', '.');
    if (s.isEmpty() || !s.containsOnly("0123456789+-.eE")) return false;
    value = s.getDoubleValue();
    return std::isfinite(value);
}

static juce::String cleanSzsField(juce::String s, bool commaToo) {
    s = s.replaceCharacter(';', ' ').replaceCharacter('\r', ' ')
            .replaceCharacter('\n', ' ').replaceCharacter('\t', ' ');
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
        if (n < 2) continue;
        juce::String name = h < histMeta.size() ? histMeta[h] : juce::String();
        if (name.isEmpty()) name = kindLabel(kindAt((int)h)) + " Capture";
        name = cleanSzsField(name, true);
        juce::String stamp = h < histStamp.size() ? histStamp[h] : juce::String();
        stamp = cleanSzsField(stamp, false);
        for (size_t i = 0; i < n; ++i) {
            if (!std::isfinite(fr.centerHz[i]) || fr.centerHz[i] <= 0
                || !std::isfinite(fr.magDb[i]))
                continue;
            const bool isTf = kindAt((int)h) == kindTF;
            const bool hasPhase = isTf && i < fr.phaseDeg.size()
                && std::isfinite(fr.phaseDeg[i]);
            const bool hasCoh = isTf && i < fr.coherence.size()
                && std::isfinite(fr.coherence[i]);
            out += name + " #" + juce::String((int)h + 1) + ";"
                + szsNumber(fr.centerHz[i], 2) + ";"
                + szsNumber(fr.magDb[i], 2) + ";"
                + juce::String(colourAt((int)h)) + ";"
                + (hasPhase ? szsNumber(fr.phaseDeg[i], 2) : juce::String()) + ";"
                + (hasCoh ? szsNumber(fr.coherence[i] * 100.0, 1)
                          : juce::String()) + ";"
                + (kindAt((int)h) == kindTF ? "1" : "") + ";"
                + (h < histDelayMs.size() && validDelayMs(histDelayMs[h])
                       ? juce::String(histDelayMs[h], 2) : juce::String())
                + ";" + stamp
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
        juce::String stamp;
    };
    std::vector<Group> groups;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    int skippedLines = 0;
    int skippedDelay = 0;
    if (error != nullptr) *error = juce::String();

    for (const auto& line : juce::StringArray::fromLines(text)) {
        if (line.trim().isEmpty()
            || line.trim().startsWith("Trace;FrequencyHz;"))
            continue; // dong trong/header khong tinh skipped
        auto parts = juce::StringArray::fromTokens(line, ";", "");
        if (parts.size() < 3) { ++skippedLines; continue; }
        double hz = 0.0, db = 0.0;
        if (!parseSzsNumber(parts[1], hz) || !parseSzsNumber(parts[2], db)
            || hz <= 0.0 || hz > 100000.0 || db < -200.0 || db > 50.0) {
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
            if (parts.size() >= 4) {
                const int colour = parts[3].trim().getIntValue();
                if (parts[3].trim().isNotEmpty())
                    group->colour = ((colour % numColours) + numColours)
                                    % numColours;
            }
        }
        if (!group->frame.centerHz.empty()
            && hz <= group->frame.centerHz.back()) {
            ++skippedLines; continue;
        }
        group->frame.centerHz.push_back(hz);
        group->frame.magDb.push_back(db);
        double phase = nan, coh = nan;
        if (parts.size() >= 6 && parseSzsNumber(parts[4], phase)
            && parseSzsNumber(parts[5], coh)) {
            double wrapped = std::fmod(phase + 180.0, 360.0);
            if (wrapped <= 0.0) wrapped += 360.0;
            phase = wrapped - 180.0;
            coh = coh / 100.0;
            if (coh < 0.0 || coh > 1.0) coh = nan;
            group->hasPhase = true;
        } else {
            phase = nan;
            coh = nan;
        }
        group->frame.phaseDeg.push_back(phase);
        group->frame.coherence.push_back(coh);
        if (parts.size() >= 7) {
            group->hasTfColumn = true;
            if (parts[6].trim() == "1") group->tf = true;
        }
        // v0630: meta lay tu dong dau co Stamp; file cu thieu 2 cot -> rong.
        if (group->stamp.isEmpty() && parts.size() >= 9
            && parts[8].trim().isNotEmpty()) {
            double metaDelay = 0.0;
            if (parts[7].trim().isNotEmpty()) {
                if (parseSzsNumber(parts[7], metaDelay)
                    && validDelayMs(metaDelay))
                    group->delayMs = metaDelay;
                else
                    ++skippedDelay; // Delay ngoai -100..100 ms -> NaN
            }
            group->stamp = parts[8].trim();
        }
    }

    std::vector<Group> valid;
    for (auto& group : groups)
        if (group.frame.centerHz.size() >= 2) {
            group.frame.valid = true;
            valid.push_back(std::move(group));
        } else {
            skippedLines += (int)group.frame.centerHz.size();
        }
    if (valid.empty()) {
        if (error != nullptr) {
            *error = juce::String::fromUTF8(
                "File Phiên không có trace hợp lệ - giữ nguyên Data Bar");
            if (skippedLines > 0 || skippedDelay > 0)
                *error += juce::String::fromUTF8(" (đã bỏ qua ")
                    + juce::String(skippedLines)
                    + juce::String::fromUTF8(" dòng hỏng, ")
                    + juce::String(skippedDelay)
                    + juce::String::fromUTF8(" DelayMs ngoài -100..100 ms)");
        }
        return false;
    }

    history.clear(); histMeta.clear(); histVisible.clear();
    histKind.clear(); histColour.clear(); histOffset.clear();
    histDelayMs.clear(); histStamp.clear();
    for (auto& group : valid) {
        history.push_back(std::move(group.frame));
        histMeta.push_back(group.name);
        histVisible.push_back(true);
        histKind.push_back(group.hasTfColumn
            ? (group.tf ? kindTF : kindSpectrum)
            : (group.hasPhase ? kindTF : kindSpectrum));
        histColour.push_back(group.colour);
        histOffset.push_back(0.0);
        histDelayMs.push_back(group.delayMs);
        histStamp.push_back(group.stamp);
    }
    hasCapture = true;
    syncParallel();
    if (error != nullptr && (skippedLines > 0 || skippedDelay > 0))
        *error = juce::String::fromUTF8("Đã bỏ qua ")
            + juce::String(skippedLines)
            + juce::String::fromUTF8(" dòng hỏng, ")
            + juce::String(skippedDelay)
            + juce::String::fromUTF8(" DelayMs ngoài -100..100 ms");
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
    return allOk;
}

} // namespace mn
