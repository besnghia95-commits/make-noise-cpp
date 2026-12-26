#include "Stage9.h"
#include "Stage6.h"
#include <algorithm>
#include <cmath>
namespace mn {
static double clampd(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}
// Tach dong thanh token so; tra false neu dong khong phai dong so
// (header/chu thich/rong) de noi goi bo qua hoac bao loi tuy ngu canh.
static bool numericTokens(const juce::String& line, std::vector<double>& out) {
    out.clear();
    auto t = line.trim();
    if (t.isEmpty() || t.startsWith("#") || t.startsWith("//")) return false;
    t = t.replaceCharacter(';', ',').replaceCharacter('\t', ',')
         .replaceCharacter(' ', ',');
    for (auto& tok : juce::StringArray::fromTokens(t, ",", "")) {
        auto s = tok.trim();
        if (s.isEmpty()) continue;
        // Token phai la so thuan (cho phep dau, cham, e/E).
        if (!s.containsOnly("0123456789+-.eE")) return false;
        out.push_back(s.getDoubleValue());
    }
    return !out.empty();
}
bool parseCurveCsv(const juce::String& text, Curve& out, juce::String& error) {
    out.clear();
    for (auto& line : juce::StringArray::fromLines(text)) {
        std::vector<double> v;
        if (!numericTokens(line, v)) continue; // header/chu thich
        if (v.size() < 2) {
            error = juce::String::fromUTF8("Dòng thiếu cột Hz,dB: ") + line.trim();
            return false;
        }
        if (v[0] < 5 || v[0] > 48000 || v[1] < -60 || v[1] > 60
            || !std::isfinite(v[0]) || !std::isfinite(v[1])) {
            error = juce::String::fromUTF8("Điểm ngoài khoảng Hz 5-48000/dB -60..60: ")
                  + line.trim();
            return false;
        }
        out.push_back({v[0], v[1]});
    }
    std::sort(out.begin(), out.end(),
              [](const CurvePoint& a, const CurvePoint& b) { return a.hz < b.hz; });
    Curve dedup;
    for (auto& p : out) {
        if (!dedup.empty() && std::abs(dedup.back().hz - p.hz) < 1e-9)
            dedup.back() = p; // trung Hz: diem sau thang
        else dedup.push_back(p);
    }
    out = dedup;
    if (out.size() < 2) {
        error = juce::String::fromUTF8("Cần ít nhất 2 điểm Hz,dB hợp lệ");
        return false;
    }
    return true;
}
double curveDbAt(const Curve& curve, double hz) {
    if (curve.empty() || hz <= 0) return 0;
    if (hz <= curve.front().hz) return curve.front().db;
    if (hz >= curve.back().hz) return curve.back().db;
    size_t i = 1;
    while (i < curve.size() && curve[i].hz < hz) ++i;
    double x0 = std::log2(curve[i - 1].hz), x1 = std::log2(curve[i].hz);
    double t = (x1 > x0) ? (std::log2(hz) - x0) / (x1 - x0) : 0;
    return curve[i - 1].db + t * (curve[i].db - curve[i - 1].db);
}
void applyMicCorrection(SpectrumFrame& frame, const Curve& curve) {
    if (curve.empty()) return;
    for (size_t i = 0; i < frame.bandDb.size() && i < frame.centerHz.size(); ++i) {
        double c = curveDbAt(curve, frame.centerHz[i]);
        frame.bandDb[i] += c;
        if (i < frame.peakDb.size()) frame.peakDb[i] += c;
    }
}
void applyMicCorrection(TFFrame& frame, const Curve& curve) {
    if (curve.empty()) return;
    for (size_t i = 0; i < frame.magDb.size() && i < frame.centerHz.size(); ++i)
        frame.magDb[i] += curveDbAt(curve, frame.centerHz[i]);
}
double houseTargetDb(double hz, double houseDb, double cornerHz) {
    if (hz <= 0 || cornerHz <= 0) return 0;
    if (hz <= cornerHz) return houseDb;
    double top = cornerHz * 4.0; // tap 2 octave
    if (hz >= top) return 0;
    double t = std::log2(hz / cornerHz) / std::log2(top / cornerHz);
    return houseDb * (1.0 - t);
}
std::vector<double> unwrapPhaseDeg(const TFFrame& frame) {
    std::vector<double> out = frame.phaseDeg;
    double offset = 0;
    for (size_t i = 1; i < out.size(); ++i) {
        double d = frame.phaseDeg[i] - frame.phaseDeg[i - 1];
        while (d > 180.0) { offset -= 360.0; d -= 360.0; }
        while (d < -180.0) { offset += 360.0; d += 360.0; }
        out[i] = frame.phaseDeg[i] + offset;
    }
    return out;
}
std::vector<double> groupDelayMs(const TFFrame& frame) {
    size_t n = frame.centerHz.size();
    std::vector<double> out(n, 0.0);
    if (n < 2 || frame.phaseDeg.size() < n) return out;
    auto ph = unwrapPhaseDeg(frame); // do
    const double deg2rad = juce::MathConstants<double>::pi / 180.0;
    for (size_t i = 0; i < n; ++i) {
        size_t a = i == 0 ? 0 : i - 1;
        size_t b = i + 1 < n ? i + 1 : n - 1;
        double domega = 2.0 * juce::MathConstants<double>::pi
                      * (frame.centerHz[b] - frame.centerHz[a]);
        if (std::abs(domega) < 1e-9) { out[i] = 0; continue; }
        double gdSec = -(ph[b] - ph[a]) * deg2rad / domega;
        out[i] = clampd(gdSec * 1000.0, -100.0, 100.0);
    }
    return out;
}
std::vector<bool> coherenceBlankMask(const TFFrame& frame, double threshold) {
    std::vector<bool> out(frame.centerHz.size(), false);
    if (threshold <= 0) return out;
    for (size_t i = 0; i < out.size() && i < frame.coherence.size(); ++i)
        out[i] = frame.coherence[i] < threshold;
    return out;
}
MtwResult mtwSpectrum(const std::vector<double>& ir, double sampleRate,
                      int zeroIndex, double startMs, double lenMs) {
    MtwResult r; r.startMs = startMs; r.lenMs = lenMs;
    if (ir.empty() || sampleRate <= 0 || lenMs <= 0) return r;
    int start = zeroIndex + (int)std::lround(startMs * sampleRate / 1000.0);
    int len = juce::jmax(16, (int)std::lround(lenMs * sampleRate / 1000.0));
    // Mau trong cua so + trong so raised-cosine mep 10%.
    std::vector<double> x((size_t)len, 0.0), w((size_t)len, 1.0);
    int edge = juce::jmax(1, len / 10);
    for (int i = 0; i < len; ++i) {
        int idx = start + i;
        x[(size_t)i] = (idx >= 0 && idx < (int)ir.size()) ? ir[(size_t)idx] : 0.0;
        if (i < edge)
            w[(size_t)i] = 0.5 - 0.5 * std::cos(juce::MathConstants<double>::pi * i / edge);
        else if (i >= len - edge)
            w[(size_t)i] = 0.5 - 0.5 * std::cos(
                juce::MathConstants<double>::pi * (len - 1 - i) / edge);
    }
    // Chuan hoa: delta bien do 1 tai t=0 (trong so ~1 o giua cua so khi
    // start<=0) cho |X|=1. Chia cho trong so tai mau t=0 de dung ca khi
    // t=0 nam o mep cua so.
    int zeroPos = zeroIndex - start;
    double w0 = (zeroPos >= 0 && zeroPos < len) ? w[(size_t)zeroPos] : 1.0;
    if (w0 < 0.05) w0 = 0.05;
    for (double hz = 25.0; hz <= 16000.0; hz *= std::pow(2.0, 1.0 / 6.0)) {
        double re = 0, im = 0;
        double step = -2.0 * juce::MathConstants<double>::pi * hz / sampleRate;
        for (int i = 0; i < len; ++i) {
            int t = start + i - zeroIndex; // thoi gian so voi t=0
            double a = step * t;
            re += x[(size_t)i] * w[(size_t)i] * std::cos(a);
            im += x[(size_t)i] * w[(size_t)i] * std::sin(a);
        }
        double mag = std::sqrt(re * re + im * im) / w0;
        r.hz.push_back(hz);
        r.magDb.push_back(20.0 * std::log10(std::max(1e-9, mag)));
    }
    r.valid = !r.hz.empty();
    return r;
}
bool parseTraceCsv(const juce::String& text, TFFrame& out, juce::String& error) {
    out = TFFrame{};
    int colHz = 0, colMag = 1, colPhase = 2, colCoh = 3;
    bool headerSeen = false, hasPhase = true, hasCoh = true;
    struct Row { double hz, mag, phase, coh; };
    std::vector<Row> rows;
    for (auto& line : juce::StringArray::fromLines(text)) {
        auto t = line.trim();
        if (t.isEmpty() || t.startsWith("#")) continue;
        std::vector<double> v;
        if (!numericTokens(line, v)) {
            // Header: map cot theo ten.
            auto low = t.toLowerCase().replaceCharacter(';', ',')
                           .replaceCharacter('\t', ',');
            auto cols = juce::StringArray::fromTokens(low, ",", "");
            colHz = colMag = colPhase = colCoh = -1;
            for (int i = 0; i < cols.size(); ++i) {
                auto c = cols[i].trim();
                if (c.contains("hz") || c.contains("freq")) colHz = i;
                else if (c.contains("coh")) colCoh = i;
                else if (c.contains("phase")) colPhase = i;
                else if (c.contains("mag") || c.contains("db")) colMag = i;
            }
            if (colHz < 0 || colMag < 0) {
                error = juce::String::fromUTF8(
                    "Header CSV thiếu cột Hz/Magnitude: ") + t;
                return false;
            }
            hasPhase = colPhase >= 0; hasCoh = colCoh >= 0;
            headerSeen = true;
            continue;
        }
        int need = juce::jmax(colHz, colMag) + 1;
        if ((int)v.size() < need) {
            error = juce::String::fromUTF8("Dòng thiếu cột Hz/Magnitude: ") + t;
            return false;
        }
        Row row{v[(size_t)colHz], v[(size_t)colMag], 0.0, 0.0};
        if (!headerSeen) { hasPhase = v.size() > 2; hasCoh = v.size() > 3; }
        if (hasPhase && colPhase >= 0 && colPhase < (int)v.size())
            row.phase = v[(size_t)colPhase];
        if (hasCoh && colCoh >= 0 && colCoh < (int)v.size())
            row.coh = clampd(v[(size_t)colCoh], 0.0, 1.0);
        if (row.hz < 5 || row.hz > 48000 || row.mag < -120 || row.mag > 60
            || !std::isfinite(row.hz) || !std::isfinite(row.mag)) {
            error = juce::String::fromUTF8("Điểm trace ngoài khoảng: ") + t;
            return false;
        }
        row.phase = clampd(row.phase, -720.0, 720.0);
        rows.push_back(row);
    }
    std::sort(rows.begin(), rows.end(),
              [](const Row& a, const Row& b) { return a.hz < b.hz; });
    for (auto& row : rows) {
        if (!out.centerHz.empty() && row.hz <= out.centerHz.back()) continue;
        out.centerHz.push_back(row.hz);
        out.magDb.push_back(row.mag);
        out.phaseDeg.push_back(row.phase);
        out.coherence.push_back(row.coh);
    }
    if (out.centerHz.size() < 4) {
        error = juce::String::fromUTF8("Trace CSV cần ít nhất 4 điểm hợp lệ");
        out = TFFrame{};
        return false;
    }
    out.valid = true;
    return true;
}
double DelayTracker::update(double estimateMs, double coherence, double dtSec) {
    if (coherence < 0.5 || !std::isfinite(estimateMs)) return trackedMs; // giu
    dtSec = clampd(dtSec, 0.01, 10.0);
    if (!locked) {
        trackedMs = estimateMs; prevEst_ = estimateMs;
        locked = true; rejectStreak = 0;
        return trackedMs;
    }
    if (std::abs(estimateMs - trackedMs) > 2.0) {
        if (++rejectStreak < 3) return trackedMs; // nhay don le: giu
        trackedMs = estimateMs; prevEst_ = estimateMs; rejectStreak = 0;
        return trackedMs; // nhay ben 3 mau: khoa lai
    }
    rejectStreak = 0;
    double instDrift = (estimateMs - prevEst_) / dtSec * 60.0; // ms/phut
    driftMsPerMin += 0.1 * (instDrift - driftMsPerMin);
    prevEst_ = estimateMs;
    double alpha = dtSec / (dtSec + 2.0); // tau lam muot 2s
    trackedMs += alpha * (estimateMs - trackedMs);
    return trackedMs;
}
std::vector<float> resampleAudio(const std::vector<float>& in,
                                 double srcRate, double dstRate) {
    if (in.empty() || srcRate <= 0 || dstRate <= 0) return {};
    if (std::abs(srcRate - dstRate) < 0.5) return in;
    std::vector<float> src = in;
    if (dstRate < srcRate) { // loc trung binh chong alias co ban
        int width = juce::jmax(1, (int)std::lround(srcRate / dstRate));
        if (width > 1) {
            std::vector<float> f(src.size());
            double acc = 0;
            for (size_t i = 0; i < src.size(); ++i) {
                acc += src[i];
                if (i >= (size_t)width) acc -= src[i - (size_t)width];
                f[i] = (float)(acc / std::min<size_t>(i + 1, (size_t)width));
            }
            src = f;
        }
    }
    size_t outLen = (size_t)std::llround((double)in.size() * dstRate / srcRate);
    std::vector<float> out(outLen);
    double ratio = srcRate / dstRate;
    for (size_t i = 0; i < outLen; ++i) {
        double pos = i * ratio;
        size_t j = (size_t)pos;
        double frac = pos - (double)j;
        float a = src[std::min(j, src.size() - 1)];
        float b = src[std::min(j + 1, src.size() - 1)];
        out[i] = (float)(a + (b - a) * frac);
    }
    return out;
}
LogoGeometry logoGeometry() {
    LogoGeometry g;
    // Net V: hai canh xuong day V o giua-duoi.
    g.vStroke = {{0.08, 0.08}, {0.50, 0.78}, {0.92, 0.08}};
    // Song bien: sin 1.5 chu ky duoi chan V.
    for (int i = 0; i <= 48; ++i) {
        double x = 0.06 + 0.88 * i / 48.0;
        double y = 0.88 + 0.055 * std::sin((x - 0.06) / 0.88
                     * 3.0 * juce::MathConstants<double>::pi);
        g.wave.push_back({x, y});
    }
    return g;
}
bool stage9SelfTest(juce::String& log) {
    bool ok = true;
    auto chk = [&](bool c, const char* name) {
        log += juce::String(c ? "PASS stage9 " : "FAIL stage9 ") + name + "\n";
        ok = ok && c;
    };
    // Mic Correction: parse header/; + noi suy log + ap Spectrum/TF.
    Curve mic; juce::String err;
    bool pOk = parseCurveCsv("Hz;dB\n20;-3\n1000;0\n10000;2\n", mic, err);
    chk(pOk && mic.size() == 3, "mic correction parse CSV header/dau cham phay");
    chk(std::abs(curveDbAt(mic, 20) + 3) < 0.01
        && std::abs(curveDbAt(mic, 1000)) < 0.01
        && std::abs(curveDbAt(mic, 100000) - 2) < 0.01,
        "mic correction noi suy/kep dau");
    SpectrumFrame sf; sf.valid = true;
    sf.centerHz = {20, 1000, 10000}; sf.bandDb = {-30, -30, -30};
    sf.peakDb = {-20, -20, -20};
    applyMicCorrection(sf, mic);
    TFFrame tfc; tfc.valid = true;
    tfc.centerHz = {20, 10000}; tfc.magDb = {0, 0};
    tfc.phaseDeg = {10, -20}; tfc.coherence = {0.9, 0.9};
    applyMicCorrection(tfc, mic);
    chk(std::abs(sf.bandDb[0] + 33) < 0.01 && std::abs(sf.peakDb[2] + 18) < 0.01
        && std::abs(tfc.magDb[0] + 3) < 0.01 && std::abs(tfc.magDb[1] - 2) < 0.01,
        "mic correction ap Spectrum+TF magnitude");
    Curve bad;
    chk(!parseCurveCsv("1000,0\n", bad, err)
        && !parseCurveCsv("1000,99\n2000,0\n", bad, err),
        "mic correction tu choi thieu diem/qua khoang");
    // House tuy bien + Target CSV qua Auto PEQ custom.
    chk(std::abs(houseTargetDb(50, 4.5, 80) - 4.5) < 0.01
        && std::abs(houseTargetDb(160, 4.5, 80) - 2.25) < 0.01
        && houseTargetDb(1000, 4.5, 80) == 0,
        "house tuy bien +4.5dB duoi 80Hz tap ve 0 o 320Hz");
    Curve target;
    parseCurveCsv("hz,db\n25,3\n100,3\n1000,0\n16000,-2\n", target, err);
    TFFrame flat; flat.valid = true;
    for (double hz = 25; hz <= 16000; hz *= std::pow(2.0, 1.0 / 6.0)) {
        flat.centerHz.push_back(hz); flat.magDb.push_back(0);
        flat.phaseDeg.push_back(0); flat.coherence.push_back(0.95);
    }
    auto peqCsv = runAutoPeqCustom({{"Import", flat}},
        [&](double hz) { return curveDbAt(target, hz); }, "Target CSV mau");
    log += "GOLDEN stage9 target-csv points="
         + juce::String((int)peqCsv.points.size()) + " rms "
         + juce::String(peqCsv.rmsBefore, 2) + "->"
         + juce::String(peqCsv.rmsAfter, 2) + "\n";
    chk(peqCsv.valid && peqCsv.targetName == "Target CSV mau"
        && peqCsv.rmsAfter < peqCsv.rmsBefore,
        "target CSV Auto PEQ giam sai so, ten target dung");
    auto peqHouse = runAutoPeqCustom({{"Import", flat}},
        [](double hz) { return houseTargetDb(hz, 4.5, 80); },
        "House +4.5dB <80Hz");
    chk(peqHouse.valid && peqHouse.rmsAfter < peqHouse.rmsBefore,
        "house tuy bien Auto PEQ giam sai so");
    // Unwrap + Group Delay: tre du 2ms (sau bu Find Delay) -> GD ~2ms.
    // Gioi han vat ly: buoc phase giua dai Oct >180 do thi unwrap alias,
    // nen GD chi dung khi tre du nho; golden lay dai 100-1000Hz.
    TFFrame delay; delay.valid = true;
    for (double hz = 25; hz <= 16000; hz *= std::pow(2.0, 1.0 / 6.0)) {
        double ph = std::fmod(-360.0 * 0.002 * hz + 180.0, 360.0);
        if (ph < 0) ph += 360.0;
        delay.centerHz.push_back(hz); delay.magDb.push_back(0);
        delay.phaseDeg.push_back(ph - 180.0); delay.coherence.push_back(0.95);
    }
    auto unw = unwrapPhaseDeg(delay);
    bool noJump = true;
    for (size_t i = 1; i < unw.size(); ++i)
        if (std::abs(unw[i] - unw[i - 1]) > 180.0) noJump = false;
    auto gd = groupDelayMs(delay);
    double gdSum = 0; int gdN = 0;
    for (size_t i = 0; i < gd.size(); ++i)
        if (delay.centerHz[i] >= 100 && delay.centerHz[i] <= 1000) {
            gdSum += gd[i]; ++gdN;
        }
    double gdMean = gdN ? gdSum / gdN : 0;
    log += "GOLDEN stage9 group-delay tre du 2ms do duoc "
         + juce::String(gdMean, 2) + "ms\n";
    chk(noJump && unw.back() < unw.front() - 360.0,
        "phase unwrap bo nhay +-180");
    chk(std::abs(gdMean - 2.0) < 0.4, "group delay tre du 2ms dung");
    // Coherence blanking.
    TFFrame coh; coh.valid = true;
    coh.centerHz = {100, 200, 400, 800};
    coh.magDb = {0, 0, 0, 0}; coh.phaseDeg = {0, 0, 0, 0};
    coh.coherence = {0.95, 0.4, 0.8, 0.2};
    auto mask = coherenceBlankMask(coh, 0.5);
    chk(mask.size() == 4 && !mask[0] && mask[1] && !mask[2] && mask[3]
        && coherenceBlankMask(coh, 0)[1] == false,
        "coherence blanking nguong 50% an dung diem, tat thi hien het");
    // MTW: delta + echo 5ms bien do 0.5. Cua so hep tru echo -> phang
    // ~0dB; cua so rong gom echo -> gon song lon hon.
    std::vector<double> ir(4800, 0.0);
    ir[480] = 1.0; ir[480 + 240] = 0.5; // echo +5ms
    auto narrow = mtwSpectrum(ir, 48000, 480, -1.0, 3.0);
    auto wide = mtwSpectrum(ir, 48000, 480, -1.0, 12.0);
    auto ripple = [](const MtwResult& m) {
        double lo = 1e9, hi = -1e9;
        for (size_t i = 0; i < m.hz.size(); ++i)
            if (m.hz[i] >= 100 && m.hz[i] <= 8000) {
                lo = std::min(lo, m.magDb[i]); hi = std::max(hi, m.magDb[i]);
            }
        return hi - lo;
    };
    log += "GOLDEN stage9 MTW gon hep=" + juce::String(ripple(narrow), 2)
         + "dB rong=" + juce::String(ripple(wide), 2) + "dB\n";
    chk(narrow.valid && ripple(narrow) < 1.0 && ripple(wide) > 4.0,
        "MTW cua so hep loai echo phang, cua so rong thay gon echo");
    // Import CSV trace: header day du + thieu coh + tu choi rac.
    TFFrame imp;
    bool impOk = parseTraceCsv(
        "Frequency,Magnitude,Phase,Coherence\n"
        "100,3,10,0.9\n1000,0,0,0.95\n10000,-2,-30,0.8\n20000,-4,-60,0.7\n",
        imp, err);
    chk(impOk && imp.valid && imp.centerHz.size() == 4
        && std::abs(imp.magDb[0] - 3) < 0.01
        && std::abs(imp.coherence[1] - 0.95) < 0.01,
        "import CSV trace header Hz/Mag/Phase/Coh");
    TFFrame imp2;
    chk(parseTraceCsv("100,3\n1000,0\n10000,-2\n20000,-4\n", imp2, err)
        && imp2.coherence[0] == 0.0,
        "import CSV thieu Coherence dat 0 khong bia");
    TFFrame impBad;
    chk(!parseTraceCsv("abc,def\n1,2\n", impBad, err)
        && !parseTraceCsv("100,3\n1000,0\n", impBad, err),
        "import CSV tu choi header rac/thieu diem");
    // Delay Tracking: khoa, giu khi coh thap/nhay don, bam troi cham,
    // khoa lai khi nhay ben 3 mau.
    DelayTracker tr;
    double v = tr.update(5.0, 0.95, 1.0);
    bool lockOk = tr.locked && std::abs(v - 5.0) < 0.01;
    v = tr.update(9.0, 0.3, 1.0); // coh thap: giu
    lockOk = lockOk && std::abs(v - 5.0) < 0.01;
    v = tr.update(9.0, 0.95, 1.0); // nhay don: giu
    lockOk = lockOk && std::abs(v - 5.0) < 0.01;
    for (int i = 0; i < 10; ++i) v = tr.update(5.0 + 0.05 * (i + 1), 0.95, 1.0);
    bool driftOk = v > 5.2 && v < 5.6 && tr.driftMsPerMin > 0;
    tr.update(9.0, 0.95, 1.0); tr.update(9.0, 0.95, 1.0);
    v = tr.update(9.0, 0.95, 1.0); // ben 3 mau: khoa lai
    chk(lockOk, "delay tracking khoa + giu coh thap/nhay don le");
    chk(driftOk, "delay tracking bam troi cham + drift duong");
    chk(std::abs(v - 9.0) < 0.01, "delay tracking khoa lai khi nhay ben");
    // WAV resample: sine 1kHz 44.1k -> 48k giu tan so/RMS; 96k -> 48k.
    std::vector<float> sine44(44100);
    for (int i = 0; i < 44100; ++i)
        sine44[(size_t)i] = 0.5f * (float)std::sin(
            2.0 * juce::MathConstants<double>::pi * 1000.0 * i / 44100.0);
    auto up = resampleAudio(sine44, 44100, 48000);
    int crossings = 0; double e = 0;
    for (size_t i = 1; i < up.size(); ++i) {
        if ((up[i - 1] < 0) != (up[i] < 0)) ++crossings;
        e += (double)up[i] * up[i];
    }
    double rmsUp = up.empty() ? 0 : std::sqrt(e / up.size());
    chk(up.size() == 48000 && crossings >= 1990 && crossings <= 2010
        && std::abs(rmsUp - 0.5 / std::sqrt(2.0)) < 0.02,
        "WAV resample 44.1k->48k giu 1kHz/RMS");
    std::vector<float> sine96(96000);
    for (int i = 0; i < 96000; ++i)
        sine96[(size_t)i] = 0.5f * (float)std::sin(
            2.0 * juce::MathConstants<double>::pi * 1000.0 * i / 96000.0);
    auto down = resampleAudio(sine96, 96000, 48000);
    chk(down.size() == 48000 && resampleAudio(sine44, 48000, 48000).size() == 44100,
        "WAV resample 96k->48k, cung rate giu nguyen");
    // Logo hinh hoc.
    auto logo = logoGeometry();
    bool logoOk = logo.vStroke.size() == 3 && logo.wave.size() == 49;
    for (auto& p : logo.wave)
        logoOk = logoOk && p.first >= 0 && p.first <= 1
              && p.second >= 0 && p.second <= 1;
    chk(logoOk && logo.vStroke[1].second > logo.vStroke[0].second,
        "logo V song bien hinh hoc chuan hoa");
    log += ok ? "SELFTEST PASS stage9 mtw/mic-correction/target/group-delay/"
                "unwrap/delay-tracking/blanking/import-csv/wav-resample/logo\n"
              : "SELFTEST FAIL stage9\n";
    return ok;
}
} // namespace mn
