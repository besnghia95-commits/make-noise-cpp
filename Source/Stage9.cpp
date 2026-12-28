#include "Stage9.h"
#include "Stage6.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
namespace mn {
static double clampd(double v, double lo, double hi) {
    if (!std::isfinite(v)) return lo; // NaN khong kep thanh hi
    return std::max(lo, std::min(hi, v));
}
// Tach dong thanh token so; tra false neu dong khong phai dong so
// (header/chu thich/rong) de noi goi bo qua hoac bao loi tuy ngu canh.
// Tach dong thanh token so; tra false neu dong khong phai dong so
// (header/chu thich/rong). Dong trong nhu so ma token hong/khong
// huu han (1e999, 1.2.3, nan, inf, +) thi malformed=true de noi goi
// bao loi thay vi bo qua im lang hay doc mot phan token.
static bool numericTokens(const juce::String& line, std::vector<double>& out,
                          bool* malformed = nullptr) {
    out.clear();
    if (malformed) *malformed = false;
    auto t = line.trim();
    if (t.isEmpty() || t.startsWith("#") || t.startsWith("//")) return false;
    t = t.replaceCharacter(';', ',').replaceCharacter('\t', ',')
         .replaceCharacter(' ', ',');
    for (auto& tok : juce::StringArray::fromTokens(t, ",", "")) {
        auto s = tok.trim();
        if (s.isEmpty()) continue;
        auto low = s.toLowerCase();
        bool looksNumeric = s[0] == '+' || s[0] == '-' || s[0] == '.'
            || (s[0] >= '0' && s[0] <= '9')
            || low.startsWith("nan") || low.startsWith("inf");
        if (!looksNumeric) return false; // header/chu
        // Parse strict toan token bang strtod: phai tieu thu het chuoi
        // va ket qua huu han (1e999 -> inf bi tu choi).
        auto utf8 = s.toRawUTF8();
        char* end = nullptr;
        double v = std::strtod(utf8, &end);
        if (end == utf8 || *end != '\0' || !std::isfinite(v)) {
            if (malformed) *malformed = true;
            out.clear();
            return false;
        }
        out.push_back(v);
    }
    return !out.empty();
}
bool parseCurveCsv(const juce::String& text, Curve& out, juce::String& error) {
    out.clear();
    for (auto& line : juce::StringArray::fromLines(text)) {
        std::vector<double> v; bool malformed = false;
        if (!numericTokens(line, v, &malformed)) {
            if (malformed) {
                error = juce::String::fromUTF8("Dòng số không hợp lệ/không hữu hạn: ")
                      + line.trim();
                out.clear();
                return false;
            }
            continue; // header/chu thich
        }
        if (v.size() < 2) {
            error = juce::String::fromUTF8("Dòng thiếu cột Hz,dB: ") + line.trim();
            out.clear(); return false;
        }
        if (v[0] < 5 || v[0] > 48000 || v[1] < -60 || v[1] > 60
            || !std::isfinite(v[0]) || !std::isfinite(v[1])) {
            error = juce::String::fromUTF8("Điểm ngoài khoảng Hz 5-48000/dB -60..60: ")
                  + line.trim();
            out.clear(); return false;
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
        out.clear(); return false;
    }
    return true;
}
double curveDbAt(const Curve& curve, double hz) {
    if (curve.empty() || !std::isfinite(hz) || hz <= 0) return 0;
    for (auto& p : curve)
        if (!std::isfinite(p.hz) || p.hz <= 0 || !std::isfinite(p.db))
            return 0;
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
        if (!std::isfinite(c)) continue;
        if (std::isfinite(frame.bandDb[i]) && frame.bandDb[i] > -119.999)
            frame.bandDb[i] += c; // sentinel im lang khong bi mic-corr nang len
        if (i < frame.peakDb.size() && std::isfinite(frame.peakDb[i])
            && frame.peakDb[i] > -119.999)
            frame.peakDb[i] += c;
    }
}
void applyMicCorrection(TFFrame& frame, const Curve& curve) {
    if (curve.empty()) return;
    for (size_t i = 0; i < frame.magDb.size() && i < frame.centerHz.size(); ++i) {
        double c = curveDbAt(curve, frame.centerHz[i]);
        if (std::isfinite(c) && std::isfinite(frame.magDb[i]))
            frame.magDb[i] += c;
    }
}
double houseTargetDb(double hz, double houseDb, double cornerHz) {
    if (!std::isfinite(hz) || !std::isfinite(houseDb)
        || !std::isfinite(cornerHz) || hz <= 0 || cornerHz <= 0) return 0;
    if (hz <= cornerHz) return houseDb;
    double top = cornerHz * 4.0; // tap 2 octave
    if (hz >= top) return 0;
    double t = std::log2(hz / cornerHz) / std::log2(top / cornerHz);
    return houseDb * (1.0 - t);
}
std::vector<double> unwrapPhaseDeg(const TFFrame& frame) {
    std::vector<double> out(frame.phaseDeg.size(),
                            std::numeric_limits<double>::quiet_NaN());
    // Modulo truc tiep thay vong while +-360: pha cuc lon (1e12 do)
    // khong treo vong lap; diem NaN/Inf la khoang trong (NaN), diem
    // huu han tiep theo noi delta modulo tu diem huu han truoc.
    bool havePrev = false;
    double prevRaw = 0, prevOut = 0;
    for (size_t i = 0; i < frame.phaseDeg.size(); ++i) {
        double raw = frame.phaseDeg[i];
        if (!std::isfinite(raw)) continue; // out[i] = NaN (gap)
        if (!havePrev) {
            out[i] = raw;
        } else {
            // Delta giu nguyen dau o bien +-180: buoc dung -180 do
            // (chuoi dang giam 1e12 -> -170 -> -180 -> -180) khong
            // duoc modulo thanh +180 lam dao chieu unwrap/group
            // delay. fmod(diff,360) roi chi keo ve khi vuot +-180
            // giu ca -180 lan +180, diff=+-540 cung ve dung dau.
            // diff tran Inf (hai pha cuc doi dau ~1e308) thi rut gon
            // tung pha truoc, khong de fmod(Inf)=NaN nuot diem sach.
            double diff = raw - prevRaw;
            if (!std::isfinite(diff))
                diff = std::fmod(raw, 360.0) - std::fmod(prevRaw, 360.0);
            double d = std::fmod(diff, 360.0);
            if (d > 180.0) d -= 360.0;
            else if (d < -180.0) d += 360.0;
            out[i] = prevOut + d;
        }
        if (!std::isfinite(out[i])) { out[i] = std::numeric_limits<double>::quiet_NaN(); continue; }
        prevRaw = raw; prevOut = out[i]; havePrev = true;
    }
    return out;
}
std::vector<double> groupDelayMs(const TFFrame& frame) {
    size_t n = frame.centerHz.size();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    std::vector<double> out(n, nan);
    if (n < 2 || frame.phaseDeg.size() < n) return out;
    auto ph = unwrapPhaseDeg(frame); // do, NaN o khoang trong
    const double deg2rad = juce::MathConstants<double>::pi / 180.0;
    for (size_t i = 0; i < n; ++i) {
        size_t a = i == 0 ? 0 : i - 1;
        size_t b = i + 1 < n ? i + 1 : n - 1;
        // Thieu/khong huu han o diem hoac hai dau sai phan, Hz khong
        // tang: NaN (khoang trong ve do thi), khong bia 0/kep 100ms.
        if (!std::isfinite(ph[a]) || !std::isfinite(ph[b])
            || !std::isfinite(ph[i])
            || !std::isfinite(frame.centerHz[a])
            || !std::isfinite(frame.centerHz[b])
            || frame.centerHz[b] <= frame.centerHz[a])
            continue;
        double domega = 2.0 * juce::MathConstants<double>::pi
                      * (frame.centerHz[b] - frame.centerHz[a]);
        double gdSec = -(ph[b] - ph[a]) * deg2rad / domega;
        if (std::isfinite(gdSec))
            out[i] = clampd(gdSec * 1000.0, -100.0, 100.0);
    }
    return out;
}
std::vector<bool> coherenceBlankMask(const TFFrame& frame, double threshold,
                                     int channel) {
    std::vector<bool> out(frame.centerHz.size(), false);
    for (size_t i = 0; i < out.size(); ++i) {
        // NaN/Inf o Hz/Mag/Phase/Coherence luon la khoang trong,
        // ke ca khi tat blanking (nguong 0): khong noi qua diem
        // hong. Nguong NaN: an het (khong xac minh duoc).
        // Chi Hz/Mag/Phase hong moi blank ke ca nguong 0: depth 1
        // / chua du trung binh coherence=NaN nhung song Mag/Phase
        // van phai thay. Coherence NaN/thieu chi blank khi nguong>0.
        bool bad = !std::isfinite(frame.centerHz[i])
            || frame.centerHz[i] <= 0
            || !std::isfinite(threshold)
            || (channel == 1
                ? (i >= frame.phaseDeg.size()
                   || !std::isfinite(frame.phaseDeg[i]))
                : (i >= frame.magDb.size()
                   || !std::isfinite(frame.magDb[i])));
        bool cohBad = threshold > 0
            && (i >= frame.coherence.size()
                || !std::isfinite(frame.coherence[i])
                || frame.coherence[i] < threshold);
        if (bad || cohBad)
            out[i] = true;
    }
    return out;
}
MtwResult mtwSpectrum(const std::vector<double>& ir, double sampleRate,
                      int zeroIndex, double startMs, double lenMs) {
    MtwResult r; r.startMs = startMs; r.lenMs = lenMs;
    if (ir.empty() || !std::isfinite(sampleRate) || sampleRate <= 0
        || sampleRate > 768000.0 || !std::isfinite(startMs)
        || !std::isfinite(lenMs) || lenMs <= 0 || lenMs > 10000.0
        || std::abs(startMs) > 10000.0)
        return r;
    int start = zeroIndex + (int)std::lround(startMs * sampleRate / 1000.0);
    int len = juce::jmax(16, (int)std::lround(lenMs * sampleRate / 1000.0));
    // Mau trong cua so + trong so raised-cosine mep 10%.
    std::vector<double> x((size_t)len, 0.0), w((size_t)len, 1.0);
    int edge = juce::jmax(1, len / 10);
    for (int i = 0; i < len; ++i) {
        int idx = start + i;
        double xv = (idx >= 0 && idx < (int)ir.size()) ? ir[(size_t)idx] : 0.0;
        if (!std::isfinite(xv)) return MtwResult{}; // IR hong: khong bia pho
        x[(size_t)i] = xv;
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
    const double nan = std::numeric_limits<double>::quiet_NaN();
    int colHz = 0, colMag = 1, colPhase = 2, colCoh = 3;
    bool headerSeen = false, hasPhase = true, hasCoh = true;
    struct Row { double hz, mag, phase, coh; };
    std::vector<Row> rows;
    for (auto& line : juce::StringArray::fromLines(text)) {
        auto t = line.trim();
        if (t.isEmpty() || t.startsWith("#")) continue;
        // Tach theo cot GIU o trong: export ghi NaN thanh o trong,
        // import lai "100,,10,0.9" phai la Mag=NaN Phase=10 Coh=0.9,
        // khong duoc don cot. Dong cach nhau bang khoang trang cu
        // (khong dau phay/tab/;) thi tach theo khoang trang.
        std::vector<juce::String> fields;
        bool delimited = t.containsChar(',') || t.containsChar(';')
                      || t.containsChar('	');
        if (delimited) {
            juce::String cur;
            for (int i = 0; i < t.length(); ++i) {
                juce::juce_wchar ch = t[i];
                if (ch == ',' || ch == ';' || ch == '	') {
                    fields.push_back(cur.trim()); cur.clear();
                } else cur += ch;
            }
            fields.push_back(cur.trim());
        } else {
            for (auto& tok : juce::StringArray::fromTokens(t, " ", ""))
                if (tok.trim().isNotEmpty()) fields.push_back(tok.trim());
        }
        // Header neu co o chu (khong phai nan/inf token so hong).
        bool isHeader = false, malformed = false;
        std::vector<double> v;
        for (auto& f : fields) {
            if (f.isEmpty()) { v.push_back(nan); continue; }
            auto low = f.toLowerCase();
            bool looksNumeric = f[0] == '+' || f[0] == '-' || f[0] == '.'
                || (f[0] >= '0' && f[0] <= '9')
                || low.startsWith("nan") || low.startsWith("inf");
            if (!looksNumeric) { isHeader = true; break; }
            auto utf8 = f.toRawUTF8(); char* end = nullptr;
            double val = std::strtod(utf8, &end);
            if (end == utf8 || *end != '\0' || !std::isfinite(val)) {
                malformed = true; break; // nan/inf/1e999 token: tu choi
            }
            v.push_back(val);
        }
        if (malformed) {
            error = juce::String::fromUTF8("Dòng số không hợp lệ/không hữu hạn: ") + t;
            out = TFFrame{};
            return false;
        }
        if (isHeader) {
            colHz = colMag = colPhase = colCoh = -1;
            for (int i = 0; i < (int)fields.size(); ++i) {
                auto c = fields[(size_t)i].toLowerCase();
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
        auto at = [&](int col) -> double {
            return col >= 0 && col < (int)v.size() ? v[(size_t)col] : nan;
        };
        Row row{at(colHz), at(colMag), nan, nan};
        if (!headerSeen) { hasPhase = v.size() > 2; hasCoh = v.size() > 3; }
        // Thieu cot Phase: phase=NaN khoang trong, khong bia 0 do
        // phang gia ve/luu Capture. Coherence thieu giu 0 (chu y:
        // Auto PEQ/Giao Thoa loai vung coh=0).
        if (hasPhase) row.phase = at(colPhase);
        if (hasCoh) {
            double c = at(colCoh);
            row.coh = std::isfinite(c) ? clampd(c, 0.0, 1.0) : nan;
        } else row.coh = 0.0;
        // Hz trong/hong = loi; Mag/Phase/Coh trong = NaN khoang trong.
        if (!std::isfinite(row.hz) || row.hz < 5 || row.hz > 48000
            || (std::isfinite(row.mag) && (row.mag < -120 || row.mag > 60))) {
            error = juce::String::fromUTF8("Điểm trace ngoài khoảng: ") + t;
            return false;
        }
        if (std::isfinite(row.phase)) {
            double w = std::fmod(row.phase + 180.0, 360.0);
            if (w <= 0) w += 360.0; row.phase = w - 180.0; // (-180,180]
        }
        rows.push_back(row);
    }
    std::sort(rows.begin(), rows.end(),
              [](const Row& a, const Row& b) { return a.hz < b.hz; });
    bool anyMag = false;
    for (auto& row : rows) {
        if (!out.centerHz.empty() && row.hz <= out.centerHz.back()) continue;
        out.centerHz.push_back(row.hz);
        out.magDb.push_back(row.mag);
        out.phaseDeg.push_back(row.phase);
        out.coherence.push_back(row.coh);
        if (std::isfinite(row.mag)) anyMag = true;
    }
    if (out.centerHz.size() < 4 || !anyMag) {
        error = juce::String::fromUTF8(
            "Trace CSV cần ít nhất 4 điểm và Magnitude hợp lệ");
        out = TFFrame{};
        return false;
    }
    out.valid = true;
    return true;
}
double DelayTracker::update(double estimateMs, double coherence, double dtSec) {
    if (!std::isfinite(coherence) || coherence < 0.5
        || !std::isfinite(estimateMs) || !std::isfinite(dtSec))
        return trackedMs; // giu (coherence NaN khong qua cong)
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
    // Guard rate/mau: rate khong huu han, ty le cuc doan (>16x) hay
    // dau ra qua lon -> rong (khong cap phat khung, khong lan NaN).
    // Mau NaN/Inf thay 0 truoc loc de khong contaminate ca chuoi.
    if (in.empty() || !std::isfinite(srcRate) || !std::isfinite(dstRate)
        || srcRate < 1000.0 || dstRate < 1000.0
        || srcRate > 768000.0 || dstRate > 768000.0)
        return {};
    double ratio = dstRate / srcRate;
    if (ratio < 1.0 / 16.0 || ratio > 16.0) return {};
    std::vector<double> src(in.size());
    for (size_t i = 0; i < in.size(); ++i)
        src[i] = std::isfinite(in[i]) ? (double)in[i] : 0.0;
    if (std::abs(srcRate - dstRate) < 0.5) {
        std::vector<float> same(src.size());
        for (size_t i = 0; i < src.size(); ++i) same[i] = (float)src[i];
        return same;
    }
    double outLenD = std::round((double)in.size() * ratio);
    if (!std::isfinite(outLenD) || outLenD < 1.0 || outLenD > 2.0e8)
        return {};
    size_t outLen = (size_t)outLenD;
    std::vector<float> out(outLen);
    // Windowed-sinc (Blackman) cat tai min(Nyquist nguon, Nyquist
    // dich)*0,95: ha rate co chong alias that (khong chi trung binh
    // truot), nang rate noi suy sinc. Ban kinh nhan 16/cutoff mau
    // nguon, kep 512 de ty le 16x van bi chan chi phi.
    const double cutoff = std::min(1.0, ratio) * 0.95;
    const double radius = std::min(512.0, std::ceil(16.0 / cutoff));
    const double pi = juce::MathConstants<double>::pi;
    for (size_t i = 0; i < outLen; ++i) {
        double pos = (double)i / ratio; // vi tri mau nguon
        long j0 = (long)std::ceil(pos - radius);
        long j1 = (long)std::floor(pos + radius);
        double acc = 0, wsum = 0;
        for (long j = j0; j <= j1; ++j) {
            if (j < 0 || j >= (long)src.size()) continue;
            double x = pos - (double)j;
            double sinc = std::abs(x) < 1e-12
                ? cutoff
                : std::sin(pi * cutoff * x) / (pi * x);
            double u = x / radius; // -1..1
            double win = 0.42 + 0.5 * std::cos(pi * u)
                       + 0.08 * std::cos(2.0 * pi * u); // Blackman
            double w = sinc * win;
            acc += src[(size_t)j] * w;
            wsum += w;
        }
        double v = wsum != 0.0 ? acc / wsum : 0.0;
        out[i] = std::isfinite(v) ? (float)v : 0.0f;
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
    // --- Guard huu han / strict CSV / alias (bo sung) ---
    {
        // Unwrap pha cuc lon + NaN gap: khong treo, gap la NaN.
        TFFrame big; big.valid = true;
        big.centerHz = {100, 200, 400, 800, 1600};
        big.magDb = {0, 0, 0, 0, 0};
        big.phaseDeg = {1.0e12, 1.0e12 - 170.0,
                        std::numeric_limits<double>::quiet_NaN(),
                        1.0e12 - 350.0, 1.0e12 - 530.0};
        big.coherence = {0.95, 0.95, 0.95, 0.95, 0.95};
        auto uw = unwrapPhaseDeg(big);
        chk(uw.size() == 5 && std::isnan(uw[2])
            && std::isfinite(uw[0]) && std::isfinite(uw[4])
            && std::abs((uw[1] - uw[0]) + 170.0) < 0.01
            && std::abs((uw[3] - uw[1]) + 180.0) < 0.01,
            "unwrap modulo pha cuc lon, NaN la khoang trong");
        auto gdv = groupDelayMs(big);
        chk(gdv.size() == 5 && std::isnan(gdv[1]) && std::isnan(gdv[2])
            && std::isnan(gdv[3]),
            "group delay NaN quanh khoang trong, khong bia 0/100");
        // Coherence thieu/NaN thi blank; tat nguong thi hien het.
        TFFrame miss; miss.valid = true;
        miss.centerHz = {100, 200, 400, 800};
        miss.magDb = {0, 0, 0, 0}; miss.phaseDeg = {0, 0, 0, 0};
        miss.coherence = {0.95,
                          std::numeric_limits<double>::quiet_NaN()};
        auto mm = coherenceBlankMask(miss, 0.5);
        chk(mm.size() == 4 && !mm[0] && mm[1] && mm[2] && mm[3]
            && !coherenceBlankMask(miss, 0)[1]
            && !coherenceBlankMask(miss, 0)[2],
            "coherence thieu/NaN chi blank khi nguong>0, song depth1 van hien");
        // Roundtrip export o trong NaN -> import dung cot.
        {
            TFFrame rt; juce::String rerr;
            bool okRt = parseTraceCsv(
                "Hz,Magnitude_dB,Phase_deg,Coherence\n"
                "100,,10,0.9\n200,-3,,0.8\n400,-2,20,\n800,-1,30,0.95\n",
                rt, rerr);
            chk(okRt && rt.centerHz.size() == 4
                && std::isnan(rt.magDb[0]) && rt.phaseDeg[0] == 10.0
                && rt.coherence[0] == 0.9 && std::isnan(rt.phaseDeg[1])
                && std::isnan(rt.coherence[2]),
                "CSV o trong NaN import dung cot, khong don cot");
            TFFrame rt3; juce::String rerr3;
            bool okH = parseTraceCsv(
                "Hz,Magnitude\n100,-3\n200,-2\n400,-1\n800,0\n",
                rt3, rerr3);
            chk(okH && !coherenceBlankMask(rt3, 0, 0)[0]
                && coherenceBlankMask(rt3, 0, 1)[0],
                "CSV thieu cot Phase: Mag van hien, Phase blank");
            TFFrame cross; cross.valid = true;
            cross.centerHz = {100, 200};
            cross.magDb = {-3, std::numeric_limits<double>::quiet_NaN()};
            cross.phaseDeg = {std::numeric_limits<double>::quiet_NaN(), 10}; cross.coherence = {0.9, 0.9};
            chk(!coherenceBlankMask(cross, 0, 0)[0]
                && coherenceBlankMask(cross, 0, 0)[1]
                && coherenceBlankMask(cross, 0, 1)[0]
                && !coherenceBlankMask(cross, 0, 1)[1],
                "blanking theo kenh: o trong khong an kenh kia");
            TFFrame rt2;
            chk(!parseTraceCsv("Hz,Magnitude_dB,Phase_deg,Coherence\n"
                    ",-3,10,0.9\n200,-3,0,0.8\n400,-2,20,0.7\n800,-1,30,0.95\n",
                    rt2, rerr),
                "CSV Hz trong bi chan");
        }
        // CSV strict: 1e999/nan/1.2.3 khong bi bo qua hay doc mot phan.
        Curve strictC; TFFrame strictT;
        chk(!parseCurveCsv("100,0\n1e999,0\n1000,0\n", strictC, err)
            && !parseCurveCsv("100,0\n1000,nan\n10000,0\n", strictC, err)
            && !parseCurveCsv("100,0\n1000,1.2.3\n10000,0\n", strictC, err)
            && !parseTraceCsv("100,0,0,0.9\n1000,inf,0,0.9\n"
                              "10000,0,0,0.9\n20000,0,0,0.9\n", strictT, err)
            && !parseTraceCsv("100,0,0,0.9\n1000,0,0,1e999\n"
                              "10000,0,0,0.9\n20000,0,0,0.9\n", strictT, err),
            "CSV strict tu choi 1e999/nan/inf/token hong");
        // Resample guard + chong alias: 30kHz o 96k ha ve 48k phai
        // bi loc (alias 18kHz yeu han), rate NaN/ty le cuc doan rong,
        // mau NaN khong lan.
        std::vector<float> hi96(96000);
        for (int i = 0; i < 96000; ++i)
            hi96[(size_t)i] = 0.5f * (float)std::sin(
                2.0 * juce::MathConstants<double>::pi * 30000.0 * i / 96000.0);
        auto downHi = resampleAudio(hi96, 96000, 48000);
        double eHi = 0;
        for (size_t i = 4800; i < downHi.size(); ++i)
            eHi += (double)downHi[i] * downHi[i];
        double rmsHi = downHi.size() > 4800
            ? std::sqrt(eHi / (downHi.size() - 4800)) : 1.0;
        std::vector<float> withNan = sine44;
        withNan[100] = std::numeric_limits<float>::quiet_NaN();
        auto nanOut = resampleAudio(withNan, 44100, 48000);
        bool nanFinite = !nanOut.empty();
        for (float v : nanOut) nanFinite = nanFinite && std::isfinite(v);
        chk(downHi.size() == 48000 && rmsHi < 0.02
            && resampleAudio(sine44,
                   std::numeric_limits<double>::quiet_NaN(), 48000).empty()
            && resampleAudio(sine44, 48000, 48000 * 32).empty()
            && nanFinite,
            "resample sinc chong alias 30k->48k, guard rate/NaN");
        // DelayTracker coherence NaN giu nguyen.
        DelayTracker ntr; ntr.update(5.0, 0.95, 1.0);
        double heldNan = ntr.update(9.0,
            std::numeric_limits<double>::quiet_NaN(), 1.0);
        chk(std::abs(heldNan - 5.0) < 0.01,
            "delay tracking coherence NaN khong qua cong");
    }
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
