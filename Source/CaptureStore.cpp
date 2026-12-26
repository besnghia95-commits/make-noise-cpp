#include "CaptureStore.h"
#include <cmath>

namespace mn {

void CaptureStore::addToHistory(const TFFrame& frame, const juce::String& frameMeta) {
    history.push_back(frame);
    histMeta.push_back(frameMeta);
    histVisible.push_back(true);
    while ((int)history.size() > maxHistory) eraseHistory(0);
}

void CaptureStore::eraseHistory(int index) {
    if (index < 0 || index >= (int)history.size()) return;
    history.erase(history.begin() + index);
    if (index < (int)histMeta.size()) histMeta.erase(histMeta.begin() + index);
    if (index < (int)histVisible.size()) histVisible.erase(histVisible.begin() + index);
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
    }
}

} // namespace mn
