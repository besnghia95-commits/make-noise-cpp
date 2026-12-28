#include "CaptureStore.h"
#include <cmath>

namespace mn {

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
    histMeta.resize(history.size()); histVisible.resize(history.size());
    histKind.resize(history.size()); histColour.resize(history.size());
    histOffset.resize(history.size());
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
void CaptureStore::addToHistory(const TFFrame& frame, const juce::String& frameMeta,
                                int kind, int colourIndex) {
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
    while ((int)history.size() > maxHistory) eraseHistory(0);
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
    hasCapture = false;
}

juce::String CaptureStore::joinCsv(const std::vector<double>& values, int decimals) {
    juce::String out;
    for (double v : values) out += juce::String(v, decimals) + ",";
    return out;
}

std::vector<double> CaptureStore::splitCsv(const juce::String& text) {
    std::vector<double> out;
    for (auto& t : juce::StringArray::fromTokens(text, ",", ""))
        if (t.isNotEmpty()) out.push_back(t.getDoubleValue());
    return out;
}

static bool parseStrict(const juce::String& text, std::vector<double>& out) {
    out.clear();
    if (text.isEmpty()) return true;
    if (!text.endsWithChar(',')) return false;
    auto tokens = juce::StringArray::fromTokens(text, ",", "");
    // Chuỗi kết thúc bằng dấu phẩy cho token rỗng cuối; bỏ token đó.
    if (!tokens.isEmpty() && tokens[tokens.size() - 1].isEmpty()) tokens.remove(tokens.size() - 1);
    if (tokens.isEmpty() || tokens.size() > 512) return false;
    for (auto& t : tokens) {
        auto s = t.trim();
        if (s.isEmpty() || s.containsOnly("0123456789+-.eE") == false) return false;
        double v = s.getDoubleValue();
        if (!std::isfinite(v)) return false;
        out.push_back(v);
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
    for (size_t i = 0; i < m.size(); ++i) {
        if (m[i] < -200.0 || m[i] > 50.0) return fail(juce::String::fromUTF8("Magnitude Capture ngoài khoảng -200..50 dB"));
        if (h[i] <= 0.0 || h[i] > 100000.0) return fail(juce::String::fromUTF8("Tần số Capture ngoài khoảng 0..100000 Hz"));
        if (i > 0 && h[i] <= h[i - 1]) return fail(juce::String::fromUTF8("Tần số Capture không tăng dần"));
        if (p[i] < -360.0 || p[i] > 360.0) return fail(juce::String::fromUTF8("Phase Capture ngoài khoảng -360..360 độ"));
        if (c[i] < 0.0 || c[i] > 1.0) return fail(juce::String::fromUTF8("Coherence Capture ngoài khoảng 0..1"));
    }
    return true;
}

void CaptureStore::writeTo(juce::DynamicObject& obj) const {
    for (int i = 0; i < 4; ++i) {
        obj.setProperty("captureMeta" + juce::String(i), meta[i]);
        obj.setProperty("captureMag" + juce::String(i), joinCsv(perEngine[i].magDb, 2));
        obj.setProperty("captureHz" + juce::String(i), joinCsv(perEngine[i].centerHz, 1));
        obj.setProperty("capturePhase" + juce::String(i), joinCsv(perEngine[i].phaseDeg, 1));
        obj.setProperty("captureCoh" + juce::String(i), joinCsv(perEngine[i].coherence, 3));
    }
    obj.setProperty("sessionTraces", (int)history.size());
    obj.setProperty("captureHistorySize", (int)history.size());
    for (size_t h = 0; h < history.size() && h < (size_t)maxHistory; ++h) {
        obj.setProperty("histMag" + juce::String((int)h), joinCsv(history[h].magDb, 2));
        obj.setProperty("histHz" + juce::String((int)h), joinCsv(history[h].centerHz, 1));
        obj.setProperty("histPhase" + juce::String((int)h), joinCsv(history[h].phaseDeg, 1));
        obj.setProperty("histCoh" + juce::String((int)h), joinCsv(history[h].coherence, 3));
        obj.setProperty("histMeta" + juce::String((int)h),
                        h < histMeta.size() ? histMeta[h] : juce::String());
        obj.setProperty("histVisible" + juce::String((int)h),
                        h < histVisible.size() ? histVisible[h] : true);
        obj.setProperty("histKind" + juce::String((int)h), kindAt((int)h));
        obj.setProperty("histColour" + juce::String((int)h), colourAt((int)h));
        obj.setProperty("histOffset" + juce::String((int)h), offsetAt((int)h));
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
    fr.valid = !fr.magDb.empty() && fr.centerHz.size() == fr.magDb.size()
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
    }
    syncParallel();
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
    // Xoa capture Spectrum khong dung capture TF con lai.
    back.eraseHistory(0);
    check(juce::String::fromUTF8("Xóa capture đúng loại, còn lại TF"),
          back.history.size() == 1 && back.kindAt(0) == CaptureStore::kindTF
              && back.indicesForView(false).empty());
    return allOk;
}

} // namespace mn
