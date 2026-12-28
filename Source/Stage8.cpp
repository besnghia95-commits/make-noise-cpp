#include "Stage8.h"
#include <tuple>
#include "Stage7.h" // speedOfSound: c = 331.3 + 0.606*T
#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>
#include <limits>

namespace mn {
namespace {
using Cpx = std::complex<double>;
const double PI = 3.14159265358979323846;
juce::String U(const char* s) { return juce::String::fromUTF8(s); }
double wrapDeg(double d) {
    if (!std::isfinite(d)) return 0.0; // khong lap vo han voi Inf/1e308
    double w = std::fmod(d + 180.0, 360.0);
    if (w <= 0.0) w += 360.0;
    return w - 180.0;
}
bool finiteIn(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}
// Vet chi dung duoc khi MOI diem huu han + trong dai vat ly va
// centerHz tang nghiem ngat. Mot diem NaN/Inf/coherence>1/mag cuc
// doan lam hong ca vet: khong noi suy qua diem hong de tao delay gia.
bool traceUsable(const AlignTrace& t) {
    const auto& f = t.frame;
    const size_t n = f.centerHz.size();
    if (!f.valid || n < 4 || f.magDb.size() != n
        || f.phaseDeg.size() != n || f.coherence.size() != n
        || !finiteIn(f.delayMs, -1000.0, 1000.0))
        return false;
    for (size_t k = 0; k < n; ++k) {
        if (!finiteIn(f.centerHz[k], 1.0, 100000.0)
            || !finiteIn(f.magDb[k], -240.0, 240.0)
            || !finiteIn(f.phaseDeg[k], -36000.0, 36000.0)
            || !finiteIn(f.coherence[k], 0.0, 1.0))
            return false;
        if (k > 0 && !(f.centerHz[k] > f.centerHz[k - 1])) return false;
    }
    return true;
}
// Cau hinh hong (NaN/Inf/ngoai dai) khong duoc sinh valid/delay/Copy.
bool configUsable(const AlignConfig& c) {
    const bool slopeOk = c.slopeDbOct == 12 || c.slopeDbOct == 18
        || c.slopeDbOct == 24 || c.slopeDbOct == 36 || c.slopeDbOct == 48;
    return slopeOk
        && finiteIn(c.fLow, 5.0, 5000.0)
        && finiteIn(c.fHigh, c.fLow * 1.01, 20000.0)
        && finiteIn(c.tempC, -40.0, 60.0)
        && finiteIn(c.delayScanMs, 0.01, 50.0)
        && finiteIn(c.bandLowHz, 20.0, 20000.0)
        && finiteIn(c.bandHighHz, 20.0, 20000.0);
}
double sanePreviewDelay(double d, double fallback) {
    return std::isfinite(d) ? juce::jlimit(-100.0, 100.0, d) : fallback;
}
bool finiteVecIn(const std::vector<double>& v, double lo, double hi) {
    for (double x : v) if (!finiteIn(x, lo, hi)) return false;
    return true;
}
bool sameTraceContent(const AlignTrace& a, const AlignTrace& b) {
    const auto& x = a.frame; const auto& y = b.frame;
    if (!traceUsable(a) || !traceUsable(b)
        || x.centerHz.size() != y.centerHz.size())
        return false;
    for (size_t k = 0; k < x.centerHz.size(); ++k)
        if (std::abs(x.centerHz[k] - y.centerHz[k]) > 1e-6
            || std::abs(x.magDb[k] - y.magDb[k]) > 1e-9
            || std::abs(x.phaseDeg[k] - y.phaseDeg[k]) > 1e-9
            || std::abs(x.coherence[k] - y.coherence[k]) > 1e-9)
            return false;
    return true;
}
// Noi suy phuc theo log-tan so; ngoai dai tra false.
bool interpTrace(const TFFrame& f, double hz, Cpx& out, double& coh) {
    const size_t n = f.centerHz.size();
    if (n < 2 || f.magDb.size() != n || f.phaseDeg.size() != n
        || f.coherence.size() != n || !std::isfinite(hz)
        || hz < f.centerHz.front() || hz > f.centerHz.back()) return false;
    size_t i = 1;
    while (i < n - 1 && f.centerHz[i] < hz) ++i;
    const double f0 = f.centerHz[i - 1], f1 = f.centerHz[i];
    const double t = (f1 > f0) ? std::log(hz / f0) / std::log(f1 / f0) : 0.0;
    auto cpxAt = [&](size_t k) {
        const double mag = std::pow(10.0, f.magDb[k] / 20.0);
        const double ph = f.phaseDeg[k] * PI / 180.0;
        return Cpx(mag * std::cos(ph), mag * std::sin(ph));
    };
    if (!finiteIn(t, 0.0, 1.0)) return false;
    out = cpxAt(i - 1) * (1.0 - t) + cpxAt(i) * t;
    coh = f.coherence[i - 1] * (1.0 - t) + f.coherence[i] * t;
    return std::isfinite(out.real()) && std::isfinite(out.imag())
        && finiteIn(coh, 0.0, 1.0);
}
struct BandPoint { double hz; Cpx full, sub; double weight; double coh = 0; };
// Diem trong dai lo..hi (luoi log 61 diem), trong so sqrt(Coh1*Coh2).
std::vector<BandPoint> bandPointsRange(const AlignPosition& pos, double lo, double hi) {
    std::vector<BandPoint> pts;
    if (!finiteIn(lo, 1.0, 100000.0) || !finiteIn(hi, lo * 1.001, 100000.0))
        return pts;
    for (int i = 0; i <= 60; ++i) {
        const double hz = lo * std::pow(hi / lo, i / 60.0);
        Cpx f, s; double cf = 0, cs = 0;
        if (!interpTrace(pos.full.frame, hz, f, cf)) continue;
        if (!interpTrace(pos.sub.frame, hz, s, cs)) continue;
        const double w = std::sqrt(std::max(0.0, cf) * std::max(0.0, cs));
        if (!finiteIn(w, 0.3, 1.0)) continue; // Coherence thap/hong
        if (!std::isfinite(std::abs(f)) || !std::isfinite(std::abs(s)))
            continue;
        pts.push_back({hz, f, s, w, w});
    }
    return pts;
}
// Diem vung giao fc/sqrt2..fc*sqrt2 (che do Full-Sub tu tim diem giao).
std::vector<BandPoint> bandPoints(const AlignPosition& pos, double fc) {
    return bandPointsRange(pos, fc / std::sqrt(2.0), fc * std::sqrt(2.0));
}
// Diem cong huong: 10log10( sum w|F+S.e|^2 / sum w(|F|^2+|S|^2) ).
// Bang nhau + dong pha -> +3.01 dB; nguoc pha -> am sau.
double resonanceScore(const std::vector<BandPoint>& pts, double delayMs, bool invert) {
    if (!finiteIn(delayMs, -100.0, 100.0)) return -60.0;
    double num = 0, den = 0;
    for (auto& p : pts) {
        const double ph = -2.0 * PI * p.hz * delayMs / 1000.0;
        const Cpx rot = (invert ? -1.0 : 1.0) * Cpx(std::cos(ph), std::sin(ph));
        const Cpx tot = p.full + p.sub * rot;
        num += p.weight * std::norm(tot);
        den += p.weight * (std::norm(p.full) + std::norm(p.sub));
    }
    if (!std::isfinite(num) || !std::isfinite(den) || den <= 0) return -60.0;
    const double sc = 10.0 * std::log10(std::max(1e-12, num / den));
    return finiteIn(sc, -240.0, 240.0) ? sc : -60.0;
}
struct DelayChoice { double delayMs = 0; bool invert = false; double score = -60; };
// Quet delay + dao cuc, uu tien delay NHO (v0617): trong cac ung vien
// kem diem tot nhat khong qua 0.05 dB, chon |delay| nho nhat
// (hoa thi khong dao cuc truoc, roi diem cao hon).
DelayChoice scanDelay(const std::vector<std::vector<BandPoint>>& posPts,
                      double scanMs) {
    if (!finiteIn(scanMs, 0.01, 50.0)) return DelayChoice{}; // score -60
    auto totalScore = [&](double d, bool inv) {
        double s = 0, wsum = 0;
        for (auto& pts : posPts) {
            if (pts.empty()) continue;
            double w = 0; for (auto& p : pts) w += p.weight;
            s += resonanceScore(pts, d, inv) * w; wsum += w;
        }
        const double v = wsum > 0 ? s / wsum : -60.0;
        return finiteIn(v, -240.0, 240.0) ? v : -60.0;
    };
    double best = -1e9;
    for (int inv = 0; inv < 2; ++inv)
        for (double d = -scanMs; d <= scanMs + 1e-9; d += 0.01)
            best = std::max(best, totalScore(d, inv == 1));
    DelayChoice choice; choice.score = best;
    double bestAbs = 1e9;
    for (int inv = 0; inv < 2; ++inv)
        for (double d = -scanMs; d <= scanMs + 1e-9; d += 0.01) {
            const double s = totalScore(d, inv == 1);
            if (s < best - 0.05) continue;
            const double a = std::abs(d);
            const bool better = a < bestAbs - 1e-9
                || (std::abs(a - bestAbs) <= 1e-9 && choice.invert && inv == 0)
                || (std::abs(a - bestAbs) <= 1e-9 && choice.invert == (inv == 1)
                    && s > choice.score);
            if (better) { bestAbs = a; choice.delayMs = d; choice.invert = inv == 1; choice.score = s; }
        }
    return choice;
}
double findCrossover(const AlignPosition& pos, const AlignConfig& cfg,
                     bool& crossing) {
    crossing = false;
    if (!finiteIn(cfg.fLow, 1.0, 100000.0)
        || !finiteIn(cfg.fHigh, cfg.fLow * 1.001, 100000.0)) return 0;
    double prevHz = 0, prevDiff = 0; bool havePrev = false;
    double nearestHz = 0, nearestAbs = 1e9;
    for (int i = 0; i <= 200; ++i) {
        const double hz = cfg.fLow * std::pow(cfg.fHigh / cfg.fLow, i / 200.0);
        Cpx f, s; double cf = 0, cs = 0;
        if (!interpTrace(pos.full.frame, hz, f, cf)) continue;
        if (!interpTrace(pos.sub.frame, hz, s, cs)) continue;
        if (!finiteIn(cf, 0.5, 1.0) || !finiteIn(cs, 0.5, 1.0)
            || !std::isfinite(std::abs(f)) || !std::isfinite(std::abs(s)))
            { havePrev = false; continue; }
        const double diff = 20.0 * std::log10(std::max(1e-12, std::abs(f)))
                          - 20.0 * std::log10(std::max(1e-12, std::abs(s)));
        if (std::abs(diff) < nearestAbs) { nearestAbs = std::abs(diff); nearestHz = hz; }
        if (havePrev && ((prevDiff < 0 && diff >= 0) || (prevDiff > 0 && diff <= 0))) {
            const double t = std::abs(prevDiff) / (std::abs(prevDiff) + std::abs(diff));
            crossing = true;
            return prevHz * std::pow(hz / prevHz, t);
        }
        prevHz = hz; prevDiff = diff; havePrev = true;
    }
    return nearestHz;
}
void fillRecommendation(AlignResult& r, const DelayChoice& ch,
                        const AlignConfig& cfg) {
    if (!finiteIn(ch.delayMs, -50.0, 50.0) || !finiteIn(ch.score, -240.0, 240.0)
        || !configUsable(cfg)) {
        r.addedDelaySubMs = 0; r.delayMs = 0; r.delayMetres = 0;
        r.speakerToDelay.clear(); r.scoreAfterDb = -60.0; return;
    }
    r.addedDelaySubMs = ch.delayMs;
    r.invertSub = ch.invert;
    r.scoreAfterDb = ch.score;
    if (std::abs(ch.delayMs) < 0.02) {
        r.speakerToDelay = U("Không cần delay thêm");
        r.delayMs = 0;
    } else if (ch.delayMs > 0) {
        r.speakerToDelay = cfg.trace2Name.isNotEmpty() ? cfg.trace2Name : U("Sub");
        r.delayMs = ch.delayMs;
    } else {
        // Delay am them vao vet 2 = delay vet 1 mot luong duong tuong duong.
        r.speakerToDelay = cfg.trace1Name.isNotEmpty() ? cfg.trace1Name : U("Full");
        r.delayMs = -ch.delayMs;
    }
    r.delayMetres = delayMsToMetres(r.delayMs, cfg.tempC);
}
struct BandMetrics {
    double phaseBeforeDeg = 0, phaseAfterDeg = 0;
    double matchBeforePct = 0, matchAfterPct = 0;
    double sumGainDb = 0, confidencePct = 0;
};
// Metrics trong dai cho mot trang thai delay/cuc tinh cu the.
// Match % = 100 x (1 - lech pha trung binh trong so / 180).
// Do tin cay % = 100 x [trung binh sqrt(Coh1*Coh2) tren diem dung]
//                 x [so diem dung / 61 diem luoi dai].
BandMetrics bandMetrics(const std::vector<BandPoint>& pts, double delayMs,
                        bool invert) {
    BandMetrics m;
    if (!finiteIn(delayMs, -100.0, 100.0)) return m;
    double wSum = 0, phB = 0, phA = 0, cohGeoSum = 0, sumGain = 0;
    for (auto& pt : pts) {
        const double d0 = std::abs(wrapDeg(
            (std::arg(pt.sub) - std::arg(pt.full)) * 180.0 / PI));
        const double rotDeg = (invert ? 180.0 : 0.0)
                            - 360.0 * pt.hz * delayMs / 1000.0;
        const double d1 = std::abs(wrapDeg(
            (std::arg(pt.sub) - std::arg(pt.full)) * 180.0 / PI + rotDeg));
        const double ph = -2.0 * PI * pt.hz * delayMs / 1000.0;
        const Cpx tot = pt.full + pt.sub * (invert ? -1.0 : 1.0)
                      * Cpx(std::cos(ph), std::sin(ph));
        const double stronger = std::max(std::abs(pt.full), std::abs(pt.sub));
        wSum += pt.weight; phB += pt.weight * d0; phA += pt.weight * d1;
        cohGeoSum += pt.weight; // weight = sqrt(coh1*coh2)
        sumGain += pt.weight * 20.0 * std::log10(
            std::max(1e-12, std::abs(tot)) / std::max(1e-12, stronger));
    }
    if (wSum > 0 && !pts.empty() && std::isfinite(phB) && std::isfinite(phA)
        && std::isfinite(sumGain) && std::isfinite(cohGeoSum)) {
        m.phaseBeforeDeg = phB / wSum; m.phaseAfterDeg = phA / wSum;
        m.matchBeforePct = juce::jlimit(0.0, 100.0,
            100.0 * (1.0 - m.phaseBeforeDeg / 180.0));
        m.matchAfterPct = juce::jlimit(0.0, 100.0,
            100.0 * (1.0 - m.phaseAfterDeg / 180.0));
        const double coverage = juce::jlimit(0.0, 1.0,
            (double)pts.size() / 61.0);
        m.confidencePct = juce::jlimit(0.0, 100.0,
            100.0 * (cohGeoSum / (double)pts.size()) * coverage);
        m.sumGainDb = sumGain / wSum;
    }
    return m;
}
} // namespace

double delayMsToMetres(double ms, double tempC) {
    if (!finiteIn(ms, -1000.0, 1000.0) || !finiteIn(tempC, -40.0, 60.0))
        return 0.0;
    const double m = ms / 1000.0 * speedOfSound(tempC);
    return std::isfinite(m) ? m : 0.0;
}
double metresToDelayMs(double metres, double tempC) {
    if (!finiteIn(metres, -1000.0, 1000.0) || !finiteIn(tempC, -40.0, 60.0))
        return 0.0;
    const double c = speedOfSound(tempC);
    const double ms = c > 0 ? metres / c * 1000.0 : 0.0;
    return std::isfinite(ms) ? ms : 0.0;
}

AlignResult analyzeAlignment(const AlignPosition& pos, const AlignConfig& cfg,
                             double previewDelayMs, bool previewInvert,
                             bool usePreview) {
    AlignResult r;
    if (!configUsable(cfg)) {
        r.error = U("Cấu hình Giao Thoa không hợp lệ (số không hữu hạn/ngoài dải), không tạo delay");
        return r;
    }
    if (!pos.hasFull || !traceUsable(pos.full) || !pos.hasSub || !traceUsable(pos.sub)) {
        r.error = U("Chưa đủ lượt đo Full và Sub (cần trace TF còn Phase/Coherence)");
        return r;
    }
    bool crossing = false;
    double fc = 0;
    if (cfg.customBand) {
        const double lo = juce::jlimit(20.0, 19000.0, std::min(cfg.bandLowHz, cfg.bandHighHz));
        const double hi = juce::jlimit(lo * 1.05, 20000.0, std::max(cfg.bandLowHz, cfg.bandHighHz));
        r.bandLowHz = lo; r.bandHighHz = hi;
        fc = std::sqrt(lo * hi); // tam hinh hoc cua dai da chon
        // Diem giao that trong dai neu co (chi de hien thi).
        AlignConfig bandCfg = cfg; bandCfg.fLow = lo; bandCfg.fHigh = hi;
        bool cr = false; const double crossHz = findCrossover(pos, bandCfg, cr);
        if (cr && crossHz > 0) { fc = crossHz; crossing = true; }
    } else {
        fc = findCrossover(pos, cfg, crossing);
        if (fc <= 0) {
            r.error = U("Không có vùng Coherence ≥50% chung của Full/Sub trong dải giao thoa");
            return r;
        }
        r.bandLowHz = fc / std::sqrt(2.0); r.bandHighHz = fc * std::sqrt(2.0);
    }
    r.crossoverHz = fc; r.crossingFound = crossing;
    Cpx f, s; double cf = 0, cs = 0;
    interpTrace(pos.full.frame, fc, f, cf);
    interpTrace(pos.sub.frame, fc, s, cs);
    r.cohFull = cf; r.cohSub = cs;
    r.phaseDiffDeg = wrapDeg((std::arg(s) - std::arg(f)) * 180.0 / PI);
    r.gainTrimSubDb = juce::jlimit(-6.0, 6.0,
        20.0 * std::log10(std::max(1e-12, std::abs(f)))
        - 20.0 * std::log10(std::max(1e-12, std::abs(s))));
    auto pts = cfg.customBand ? bandPointsRange(pos, r.bandLowHz, r.bandHighHz)
                              : bandPoints(pos, fc);
    if (pts.size() < 5) {
        r.error = cfg.customBand
            ? U("Dải đã chọn Coherence quá thấp hoặc ngoài vùng đo của hai vết, chọn dải khác/đo lại")
            : U("Vùng giao Coherence quá thấp, đo lại gần hơn/ít ồn hơn");
        return r;
    }
    r.scoreBeforeDb = resonanceScore(pts, 0.0, false);
    const DelayChoice ch = scanDelay({pts}, cfg.delayScanMs);
    fillRecommendation(r, ch, cfg);
    // Preview NaN/Inf khong duoc lam hong the/Copy/bao cao: roi ve
    // delay toi uu da chot; preview huu han cuc doan bi kep +-100ms.
    const bool previewOk = usePreview && std::isfinite(previewDelayMs);
    const double afterDelay = previewOk
        ? sanePreviewDelay(previewDelayMs, ch.delayMs) : ch.delayMs;
    const bool afterInvert = previewOk ? previewInvert : ch.invert;
    auto totalDbAt = [&](double hz, double d, bool inv) {
        if (!finiteIn(d, -100.0, 100.0)) return -120.0;
        Cpx ff, ss; double a = 0, b = 0;
        if (!interpTrace(pos.full.frame, hz, ff, a)
            || !interpTrace(pos.sub.frame, hz, ss, b)) return -120.0;
        const double ph = -2.0 * PI * hz * d / 1000.0;
        const Cpx tot = ff + ss * (inv ? -1.0 : 1.0) * Cpx(std::cos(ph), std::sin(ph));
        const double db = 20.0 * std::log10(std::max(1e-12, std::abs(tot)));
        return finiteIn(db, -240.0, 240.0) ? db : -120.0;
    };
    r.totalAtFcBeforeDb = totalDbAt(fc, 0.0, false);
    r.totalAtFcAfterDb = totalDbAt(fc, afterDelay, afterInvert);
    if (pos.hasTotal && traceUsable(pos.total)) {
        Cpx t; double ct = 0;
        if (interpTrace(pos.total.frame, fc, t, ct)) {
            r.hasMeasuredTotal = true;
            r.measuredTotalAtFcDb = 20.0 * std::log10(std::max(1e-12, std::abs(t)));
        }
    }
    // The/Copy/bao cao dung delay TOI UU; slider chi la xem truoc.
    // Kiem chung dung delay DA CHOT (toi uu), doc lap slider hien tai.
    {
        const auto opt = bandMetrics(pts, ch.delayMs, ch.invert);
        const auto prv = bandMetrics(pts, afterDelay, afterInvert);
        r.phaseBeforeDeg = opt.phaseBeforeDeg;
        r.phaseAfterDeg = opt.phaseAfterDeg;
        r.matchBeforePct = opt.matchBeforePct;
        r.matchAfterPct = opt.matchAfterPct;
        r.sumGainDb = opt.sumGainDb;
        r.optimalPhaseAfterDeg = opt.phaseAfterDeg;
        r.optimalMatchAfterPct = opt.matchAfterPct;
        r.optimalSumGainDb = opt.sumGainDb;
        r.previewDelayMs = afterDelay; r.previewInvert = afterInvert;
        r.previewPhaseAfterDeg = prv.phaseAfterDeg;
        r.previewMatchAfterPct = prv.matchAfterPct;
        r.previewSumGainDb = prv.sumGainDb;
        r.confidencePct = opt.confidencePct;
        r.verifyDelayMs = ch.delayMs; r.verifyInvert = ch.invert;
        if (pos.hasTotal && traceUsable(pos.total)) {
            double ss = 0, mean = 0; int n = 0;
            for (auto& pt : pts) {
                Cpx t; double ct = 0;
                if (!interpTrace(pos.total.frame, pt.hz, t, ct) || ct < 0.3) continue;
                const double diff = 20.0 * std::log10(std::max(1e-12, std::abs(t)))
                                  - totalDbAt(pt.hz, ch.delayMs, ch.invert);
                if (!finiteIn(diff, -480.0, 480.0)) continue;
                ss += diff * diff; mean += diff; ++n;
            }
            if (n >= 5) {
                r.hasMeasuredTotal = true;
                r.verifyRmsDb = std::sqrt(ss / n);
                r.verifyMeanDb = mean / n;
                r.verifyPass = r.verifyRmsDb <= 1.5 && std::abs(r.verifyMeanDb) <= 1.0;
            }
        }
    }
    // Luoi ve bao tron 20-20000 Hz de keo chon dai bat ky tren do thi,
    // khong khoa trong vung giao 40-250 Hz.
    const double gridLo = 20.0, gridHi = 20000.0;
    for (int i = 0; i <= 160; ++i) {
        const double hz = gridLo * std::pow(gridHi / gridLo, i / 160.0);
        Cpx ff, ss; double a = 0, b = 0;
        if (!interpTrace(pos.full.frame, hz, ff, a)
            || !interpTrace(pos.sub.frame, hz, ss, b)) continue;
        r.gridHz.push_back(hz);
        r.fullDb.push_back(20.0 * std::log10(std::max(1e-12, std::abs(ff))));
        r.subDb.push_back(20.0 * std::log10(std::max(1e-12, std::abs(ss))));
        r.totalBeforeDb.push_back(totalDbAt(hz, 0.0, false));
        r.totalAfterDb.push_back(totalDbAt(hz, afterDelay, afterInvert));
        const double dDeg = wrapDeg((std::arg(ss) - std::arg(ff)) * 180.0 / PI);
        r.phaseDiffGridDeg.push_back(dDeg);
        r.phaseBeforeGridDeg.push_back(dDeg);
        r.phaseAfterGridDeg.push_back(wrapDeg(dDeg
            + (afterInvert ? 180.0 : 0.0) - 360.0 * hz * afterDelay / 1000.0));
    }
    if (!crossing && !cfg.customBand)
        r.warnings.add(U("Full/Sub chưa giao nhau trong dải, điểm hiển thị là điểm gần nhất — cân gain hoặc đổi điểm cắt"));
    if (cfg.customBand && r.bandHighHz > 400.0)
        r.warnings.add(U("Dải đã chọn kéo lên vùng cao: chỉ nên căn nơi hai loa cùng phát và Coherence cao, quanh điểm cắt"));
    if (std::abs(r.phaseDiffDeg) > 90.0 && !ch.invert)
        r.warnings.add(U("Lệch pha tại điểm giao >90°, kiểm tra cực tính/delay trước khi nhập DSP"));
    if (cf < 0.7 || cs < 0.7)
        r.warnings.add(U("Coherence tại điểm giao chưa cao, kết quả chỉ tham khảo, đo lại"));
    // Cong cuoi: bat ky so hong nao con sot deu huy valid + delay,
    // khong de the/Copy/bao cao hien delay gia.
    const bool scalarsOk = finiteIn(r.crossoverHz, 1.0, 100000.0)
        && finiteIn(r.bandLowHz, 1.0, 100000.0)
        && finiteIn(r.bandHighHz, r.bandLowHz, 100000.0)
        && finiteIn(r.phaseDiffDeg, -180.0, 180.0)
        && finiteIn(r.cohFull, 0.0, 1.0) && finiteIn(r.cohSub, 0.0, 1.0)
        && finiteIn(r.addedDelaySubMs, -cfg.delayScanMs, cfg.delayScanMs)
        && finiteIn(r.delayMs, 0.0, cfg.delayScanMs)
        && finiteIn(r.delayMetres, 0.0, 20.0)
        && finiteIn(r.gainTrimSubDb, -6.0, 6.0)
        && finiteIn(r.scoreBeforeDb, -240.0, 240.0)
        && finiteIn(r.scoreAfterDb, -240.0, 240.0)
        && finiteIn(r.phaseBeforeDeg, 0.0, 180.0)
        && finiteIn(r.phaseAfterDeg, 0.0, 180.0)
        && finiteIn(r.matchBeforePct, 0.0, 100.0)
        && finiteIn(r.matchAfterPct, 0.0, 100.0)
        && finiteIn(r.confidencePct, 0.0, 100.0)
        && finiteIn(r.sumGainDb, -240.0, 240.0)
        && finiteIn(r.previewDelayMs, -100.0, 100.0)
        && finiteIn(r.previewPhaseAfterDeg, 0.0, 180.0)
        && finiteIn(r.previewMatchAfterPct, 0.0, 100.0)
        && finiteIn(r.previewSumGainDb, -240.0, 240.0)
        && finiteIn(r.verifyDelayMs, -cfg.delayScanMs, cfg.delayScanMs)
        && r.speakerToDelay.isNotEmpty()
        && r.gridHz.size() == r.fullDb.size()
        && r.gridHz.size() == r.subDb.size()
        && r.gridHz.size() == r.totalBeforeDb.size()
        && r.gridHz.size() == r.totalAfterDb.size()
        && r.gridHz.size() == r.phaseDiffGridDeg.size()
        && finiteVecIn(r.gridHz, 1.0, 100000.0)
        && finiteVecIn(r.fullDb, -240.0, 240.0)
        && finiteVecIn(r.subDb, -240.0, 240.0)
        && finiteVecIn(r.totalBeforeDb, -240.0, 240.0)
        && finiteVecIn(r.totalAfterDb, -240.0, 240.0)
        && finiteVecIn(r.phaseDiffGridDeg, -180.0, 180.0)
        && finiteVecIn(r.phaseBeforeGridDeg, -180.0, 180.0)
        && finiteVecIn(r.phaseAfterGridDeg, -180.0, 180.0);
    if (!scalarsOk) {
        AlignResult bad;
        bad.error = U("Dữ liệu đo/cấu hình không hợp lệ, không tạo delay để nhập DSP");
        return bad;
    }
    r.valid = true;
    return r;
}

AlignSessionResult analyzeAlignSession(const std::vector<AlignPosition>& positions,
                                       const AlignConfig& cfg) {
    AlignSessionResult out;
    if (!configUsable(cfg)) {
        out.error = U("Cấu hình Giao Thoa không hợp lệ, không tạo delay chung");
        return out;
    }
    std::vector<std::vector<BandPoint>> allPts;
    std::vector<int> usedIdx;
    for (size_t i = 0; i < positions.size() && i < 4; ++i) {
        AlignResult r = analyzeAlignment(positions[i], cfg, 0, false, false);
        out.perPosition.push_back(r);
        if (r.valid) {
            allPts.push_back(cfg.customBand
                ? bandPointsRange(positions[i], r.bandLowHz, r.bandHighHz)
                : bandPoints(positions[i], r.crossoverHz));
            usedIdx.push_back((int)i);
        }
    }
    out.positionsUsed = (int)usedIdx.size();
    if (usedIdx.empty()) {
        out.error = U("Chưa vị trí mic nào đủ Full/Sub để phân tích");
        return out;
    }
    // Delay chung: quet tong diem 4 vi tri, uu tien delay nho (v0617+v0619).
    const DelayChoice ch = scanDelay(allPts, cfg.delayScanMs);
    AlignResult cons = out.perPosition[(size_t)usedIdx[0]];
    double fcSum = 0, beforeSum = 0;
    for (int idx : usedIdx) {
        fcSum += out.perPosition[(size_t)idx].crossoverHz;
        beforeSum += out.perPosition[(size_t)idx].scoreBeforeDb;
    }
    cons.crossoverHz = fcSum / usedIdx.size();
    cons.scoreBeforeDb = beforeSum / usedIdx.size();
    fillRecommendation(cons, ch, cfg);
    // Metrics chung tinh lai tren moi vi tri o delay chung da chot,
    // khong lay metrics cua rieng vi tri dau tien.
    {
        std::vector<BandPoint> flat;
        for (auto& pts : allPts) flat.insert(flat.end(), pts.begin(), pts.end());
        const auto m = bandMetrics(flat, ch.delayMs, ch.invert);
        cons.phaseBeforeDeg = m.phaseBeforeDeg;
        cons.phaseAfterDeg = cons.optimalPhaseAfterDeg = m.phaseAfterDeg;
        cons.matchBeforePct = m.matchBeforePct;
        cons.matchAfterPct = cons.optimalMatchAfterPct = m.matchAfterPct;
        cons.sumGainDb = cons.optimalSumGainDb = m.sumGainDb;
        {
            double cohGeoSum = 0;
            for (auto& pt : flat) cohGeoSum += pt.weight;
            const double cohGeoAvg = flat.empty() ? 0.0
                : cohGeoSum / (double)flat.size();
            const double coverage = juce::jlimit(0.0, 1.0,
                (double)flat.size() / (61.0 * (double)usedIdx.size()));
            cons.confidencePct = juce::jlimit(0.0, 100.0,
                100.0 * cohGeoAvg * coverage);
        }
        cons.previewDelayMs = ch.delayMs; cons.previewInvert = ch.invert;
        cons.previewPhaseAfterDeg = m.phaseAfterDeg;
        cons.previewMatchAfterPct = m.matchAfterPct;
        cons.previewSumGainDb = m.sumGainDb;
        cons.verifyDelayMs = ch.delayMs; cons.verifyInvert = ch.invert;
        double ss = 0, mean = 0; int n = 0;
        for (size_t k = 0; k < usedIdx.size(); ++k) {
            const auto& pos = positions[(size_t)usedIdx[k]];
            if (!pos.hasTotal || !traceUsable(pos.total)) continue;
            for (auto& pt : allPts[k]) {
                Cpx t; double ct = 0;
                if (!interpTrace(pos.total.frame, pt.hz, t, ct) || ct < 0.3)
                    continue;
                const double ph = -2.0 * PI * pt.hz * ch.delayMs / 1000.0;
                const Cpx tot = pt.full + pt.sub * (ch.invert ? -1.0 : 1.0)
                              * Cpx(std::cos(ph), std::sin(ph));
                const double diff = 20.0 * std::log10(std::max(1e-12, std::abs(t)))
                    - 20.0 * std::log10(std::max(1e-12, std::abs(tot)));
                if (!finiteIn(diff, -480.0, 480.0)) continue;
                ss += diff * diff; mean += diff; ++n;
            }
        }
        if (n >= 5) {
            cons.hasMeasuredTotal = true;
            cons.verifyRmsDb = std::sqrt(ss / n);
            cons.verifyMeanDb = mean / n;
            cons.verifyPass = cons.verifyRmsDb <= 1.5
                           && std::abs(cons.verifyMeanDb) <= 1.0;
        }
    }
    cons.warnings.clear();
    for (size_t k = 0; k < usedIdx.size(); ++k) {
        const double before = resonanceScore(allPts[k], 0.0, false);
        const double after = resonanceScore(allPts[k], ch.delayMs, ch.invert);
        if (after < before - 0.3)
            cons.warnings.add(U("Vị trí ") + juce::String(usedIdx[k] + 1)
                + U(" xấu đi với delay chung (") + juce::String(before, 2)
                + " -> " + juce::String(after, 2)
                + U(" dB), cân nhắc vị trí mic/delay riêng"));
    }
    if (!finiteIn(cons.addedDelaySubMs, -cfg.delayScanMs, cfg.delayScanMs)
        || !finiteIn(cons.delayMs, 0.0, cfg.delayScanMs)
        || !finiteIn(cons.delayMetres, 0.0, 20.0)
        || !finiteIn(cons.crossoverHz, 1.0, 100000.0)
        || !finiteIn(cons.matchAfterPct, 0.0, 100.0)
        || !finiteIn(cons.confidencePct, 0.0, 100.0)
        || cons.speakerToDelay.isEmpty()) {
        AlignSessionResult bad;
        bad.perPosition = out.perPosition;
        bad.error = U("Dữ liệu đo/cấu hình không hợp lệ, không tạo delay chung");
        return bad;
    }
    cons.valid = true;
    out.consensus = cons;
    out.valid = true;
    return out;
}

// --- Predicted Sum / Smart Sum ---
namespace {
struct SmartMetrics {
    double matchPct = 0, rmsDeg = 180, meanDeg = 180;
    double sumGainDb = 0, confidencePct = 0;
};
SmartMetrics smartMetrics(const std::vector<BandPoint>& pts, double delayMs,
                          bool invert, int positionsUsed) {
    SmartMetrics m;
    if (!finiteIn(delayMs, -12.0, 12.0)) return m;
    double wSum = 0, matchW = 0, mean = 0, sq = 0, sumGain = 0, cohSum = 0;
    for (auto& pt : pts) {
        const double ms = std::abs(pt.sub), mf = std::abs(pt.full);
        const double interaction = 2.0 * ms * mf
            / std::max(1e-18, ms * ms + mf * mf);
        const double coh = juce::jlimit(0.0, 1.0, pt.coh);
        const double w = interaction * (0.05 + 0.95 * coh);
        const double dDeg = std::abs(wrapDeg(
            (std::arg(pt.sub) - std::arg(pt.full)) * 180.0 / PI
            + (invert ? 180.0 : 0.0) - 360.0 * pt.hz * delayMs / 1000.0));
        const double ph = -2.0 * PI * pt.hz * delayMs / 1000.0;
        const Cpx tot = pt.full + pt.sub * (invert ? -1.0 : 1.0)
                      * Cpx(std::cos(ph), std::sin(ph));
        const double stronger = std::max(ms, mf);
        wSum += w;
        if (dDeg <= 30.0) matchW += w;
        mean += w * dDeg; sq += w * dDeg * dDeg;
        sumGain += w * 20.0 * std::log10(
            std::max(1e-12, std::abs(tot)) / std::max(1e-12, stronger));
        cohSum += coh;
    }
    if (wSum > 0 && !pts.empty() && std::isfinite(matchW)
        && std::isfinite(mean) && std::isfinite(sq)
        && std::isfinite(sumGain) && std::isfinite(cohSum)) {
        m.matchPct = 100.0 * matchW / wSum;
        m.meanDeg = mean / wSum;
        m.rmsDeg = std::sqrt(sq / wSum);
        m.sumGainDb = sumGain / wSum;
        const double coverage = juce::jlimit(0.0, 1.0,
            (double)pts.size() / (61.0 * std::max(1, positionsUsed)));
        m.confidencePct = juce::jlimit(0.0, 100.0,
            100.0 * (cohSum / (double)pts.size()) * coverage);
    }
    return m;
}
SmartSumCandidate smartCandidate(const std::vector<BandPoint>& pts,
                                 const AlignConfig& cfg, bool invert,
                                 int positionsUsed) {
    SmartSumCandidate best;
    if (!configUsable(cfg) || pts.empty()) return best;
    // Quet delay tuong doi 0-12 ms: addedDelaySubMs duong = delay
    // vet 2, am = delay vet 1; phat delay nho trong diem (module rieng).
    for (double d = -12.0; d <= 12.0 + 1e-9; d += 0.01) {
        const auto m = smartMetrics(pts, d, invert, positionsUsed);
        const double score = m.rmsDeg + 1.6 * std::abs(d)
                           - 0.08 * m.matchPct;
        if (!finiteIn(score, -100.0, 300.0)
            || !finiteIn(m.matchPct, 0.0, 100.0)
            || !finiteIn(m.rmsDeg, 0.0, 180.0)
            || !finiteIn(m.meanDeg, 0.0, 180.0)
            || !finiteIn(m.sumGainDb, -240.0, 240.0)
            || !finiteIn(m.confidencePct, 0.0, 100.0)) continue;
        if (!best.valid || score < best.score - 1e-9) {
            best.valid = true; best.invertSub = invert;
            best.addedDelaySubMs = d; best.score = score;
            best.matchPct = m.matchPct; best.rmsPhaseDeg = m.rmsDeg;
            best.meanPhaseDeg = m.meanDeg; best.sumGainDb = m.sumGainDb;
            best.confidencePct = m.confidencePct;
        }
    }
    if (!best.valid) return best;
    if (std::abs(best.addedDelaySubMs) < 0.02) {
        best.speakerToDelay = U("Không cần delay thêm");
        best.delayMs = 0;
    } else if (best.addedDelaySubMs > 0) {
        best.speakerToDelay = cfg.trace2Name.isNotEmpty() ? cfg.trace2Name : U("Sub");
        best.delayMs = best.addedDelaySubMs;
    } else {
        best.speakerToDelay = cfg.trace1Name.isNotEmpty() ? cfg.trace1Name : U("Full");
        best.delayMs = -best.addedDelaySubMs;
    }
    best.delayMetres = delayMsToMetres(best.delayMs, cfg.tempC);
    if (!finiteIn(best.delayMs, 0.0, 12.0)
        || !finiteIn(best.delayMetres, 0.0, 5.0)
        || best.speakerToDelay.isEmpty())
        return SmartSumCandidate{};
    return best;
}
} // namespace

SmartSumResult analyzeSmartSum(const std::vector<AlignPosition>& positions,
                               const AlignConfig& cfg,
                               double previewDelayMs, bool previewInvert) {
    SmartSumResult out;
    out.previewDelayMs = std::isfinite(previewDelayMs)
        ? juce::jlimit(-12.0, 12.0, previewDelayMs) : 0.0;
    out.previewInvert = std::isfinite(previewDelayMs) ? previewInvert : false;
    previewDelayMs = out.previewDelayMs;
    previewInvert = out.previewInvert;
    out.verdictText = U("CHƯA ĐỦ DỮ LIỆU TIN CẬY");
    if (!configUsable(cfg)) {
        out.error = U("Cấu hình Smart Sum không hợp lệ (số không hữu hạn/ngoài dải), không tạo A/B/Copy");
        return out;
    }
    std::vector<int> used;
    // Toi da 4 mic phan biet: quet het dau vao, bo trung ca hai vet
    // truoc khi dem gioi han 4 de chon/tinh/the/bao cao nhat quan.
    for (size_t i = 0; i < positions.size(); ++i) {
        if (!positions[i].hasFull || !traceUsable(positions[i].full)
            || !positions[i].hasSub || !traceUsable(positions[i].sub))
            continue;
        bool duplicate = false;
        for (int j : used)
            if (sameTraceContent(positions[i].full, positions[(size_t)j].full)
                && sameTraceContent(positions[i].sub, positions[(size_t)j].sub))
                duplicate = true;
        if (duplicate) { ++out.duplicatesIgnored; continue; }
        if (used.size() >= 4) { ++out.overLimitIgnored; continue; }
        used.push_back((int)i);
        out.positionNames.add(positions[i].name.isNotEmpty()
            ? positions[i].name : U("Vị trí ") + juce::String((int)i + 1));
    }
    if (used.empty()) {
        out.error = U("Predicted/Smart Sum chưa đủ hai vết TF (Full/Sub hoặc Vết 1/Vết 2)");
        return out;
    }
    out.positionsUsed = (int)used.size();
    out.positionIndices = used;
    // Vung giao tu nhan: quet luoi log, diem dung duoc khi hai vet
    // lech magnitude <=12 dB, muc manh hon khong thap hon dinh quet
    // -24 dB (san tranh vung qua yeu/noise bang nhau) va Coherence
    // hinh hoc >=50%; lay doan lien tuc quanh diem gan nhau nhat.
    double bandLo = 0, bandHi = 0, crossHz = 0;
    {
        struct Scan { double hz, diff, coh, levelDb; bool ok; };
        std::vector<Scan> scan;
        double peakDb = -1e9;
        for (int i = 0; i <= 240; ++i) {
            const double hz = 20.0 * std::pow(1000.0, i / 240.0);
            double diffSum = 0, cohSum = 0, levelSum = 0; int n = 0;
            for (int idx : used) {
                Cpx f, s; double cf = 0, cs = 0;
                if (!interpTrace(positions[(size_t)idx].full.frame, hz, f, cf)
                    || !interpTrace(positions[(size_t)idx].sub.frame, hz, s, cs))
                    continue;
                const double fDb = 20.0 * std::log10(std::max(1e-12, std::abs(f)));
                const double sDb = 20.0 * std::log10(std::max(1e-12, std::abs(s)));
                diffSum += std::abs(fDb - sDb);
                levelSum += std::max(fDb, sDb);
                cohSum += std::sqrt(std::max(0.0, cf) * std::max(0.0, cs));
                ++n;
            }
            Scan sc{hz, n ? diffSum / n : 1e9, n ? cohSum / n : 0.0,
                    n ? levelSum / n : -120.0, n > 0};
            if (sc.ok) peakDb = std::max(peakDb, sc.levelDb);
            scan.push_back(sc);
        }
        if (peakDb <= -1e8) {
            out.error = U("Hai vết không chồng dải đo để tính Predicted Sum");
            return out;
        }
        out.autoBandPeakDb = peakDb;
        out.autoBandFloorDb = peakDb - 24.0;
        double bestDiff = 1e9; int bestIdx = -1;
        for (size_t i = 0; i < scan.size(); ++i) {
            const auto& sc = scan[i];
            if (sc.ok && sc.levelDb >= out.autoBandFloorDb
                && sc.diff < bestDiff) {
                bestDiff = sc.diff; bestIdx = (int)i;
            }
        }
        if (bestIdx < 0) { // chi de xem quanh dinh, khong khuyen nghi
            for (size_t i = 0; i < scan.size(); ++i)
                if (scan[i].ok && (bestIdx < 0
                    || scan[i].levelDb > scan[(size_t)bestIdx].levelDb))
                    bestIdx = (int)i;
        }
        crossHz = scan[(size_t)bestIdx].hz;
        auto usable = [&](const Scan& sc) {
            return sc.ok && sc.diff <= 12.0 && sc.coh >= 0.5
                && sc.levelDb >= out.autoBandFloorDb;
        };
        int lo = bestIdx, hi = bestIdx;
        while (lo > 0 && usable(scan[(size_t)lo - 1])) --lo;
        while (hi + 1 < (int)scan.size() && usable(scan[(size_t)hi + 1])) ++hi;
        if (hi > lo + 4 && scan[(size_t)hi].hz / scan[(size_t)lo].hz >= 1.15) {
            bandLo = scan[(size_t)lo].hz; bandHi = scan[(size_t)hi].hz;
            out.bandReliable = true;
        } else {
            // Khong du doan lien tuc dat magnitude<=12dB, tren san
            // dinh-24dB va sqrt(Coh1*Coh2)>=50%: chi hien dai quanh diem giao de
            // xem, phan quyet chua du tin cay, khong khuyen nghi.
            bandLo = crossHz / 1.6; bandHi = crossHz * 1.6;
            out.bandReliable = false;
        }
    }
    out.autoBand = !cfg.customBand;
    if (cfg.customBand) {
        bandLo = juce::jlimit(20.0, 19000.0,
                              std::min(cfg.bandLowHz, cfg.bandHighHz));
        bandHi = juce::jlimit(bandLo * 1.05, 20000.0,
                              std::max(cfg.bandLowHz, cfg.bandHighHz));
    }
    out.bandLowHz = bandLo; out.bandHighHz = bandHi;
    out.crossoverHz = juce::jlimit(bandLo, bandHi, crossHz);
    // Dinh nghia thong nhat: diem dung khi sqrt(Coh1*Coh2) >= 50%
    // tren luoi 61 diem/vi tri. Do phu = diem dung/(61*vi tri dung),
    // Coherence trung binh tinh tren toan luoi (ke diem bi loai).
    std::vector<BandPoint> flat;
    double cohAllSum = 0; int gridTotal = 0;
    for (int idx : used) {
        for (int i = 0; i <= 60; ++i) {
            const double hz = bandLo * std::pow(bandHi / bandLo, i / 60.0);
            Cpx f, s; double cf = 0, cs = 0;
            if (!interpTrace(positions[(size_t)idx].full.frame, hz, f, cf)
                || !interpTrace(positions[(size_t)idx].sub.frame, hz, s, cs))
                continue;
            const double geo = std::sqrt(std::max(0.0, cf)
                                       * std::max(0.0, cs));
            cohAllSum += geo; ++gridTotal;
            if (geo < 0.5) continue;
            flat.push_back({hz, f, s, geo, geo});
        }
    }
    out.meanCoherencePct = gridTotal
        ? 100.0 * cohAllSum / (double)gridTotal : 0.0;
    out.coveragePct = gridTotal
        ? 100.0 * (double)flat.size() / (double)gridTotal : 0.0;
    if (cfg.customBand)
        out.bandReliable = out.meanCoherencePct >= 50.0
                        && out.coveragePct >= 50.0;

    // Duong ve gop dung tap mic phan biet `used` (toi da 4, da bo
    // trung/vuot gioi han) va cung trong so nhu smartMetrics:
    // interaction magnitude x (0.05+0.95*sqrt(Coh1*Coh2)). Tong la
    // trung binh cong suat co trong so, DeltaPhase la trung binh
    // |DeltaPhase| co trong so; mot mic cho ket qua y het truoc.
    auto buildCurves = [&](bool includeCandidates) {
        out.gridHz.clear(); out.predictedCurrentDb.clear();
        out.predictedPreviewDb.clear(); out.predictedADb.clear();
        out.predictedBDb.clear(); out.deltaPhaseDeg.clear();
        for (int i = 0; i <= 160; ++i) {
            const double hz = 20.0 * std::pow(1000.0, i / 160.0);
            double wSum = 0, curPow = 0, prevPow = 0, aPow = 0, bPow = 0;
            double deltaSum = 0;
            for (int idx : used) {
                const auto& pos = positions[(size_t)idx];
                Cpx f, s; double cf = 0, cs = 0;
                if (!interpTrace(pos.full.frame, hz, f, cf)
                    || !interpTrace(pos.sub.frame, hz, s, cs)) continue;
                const double mf = std::abs(f), ms = std::abs(s);
                if (!std::isfinite(mf) || !std::isfinite(ms)
                    || (mf <= 1e-12 && ms <= 1e-12)) continue;
                const double interaction = 2.0 * mf * ms
                    / std::max(1e-18, mf * mf + ms * ms);
                const double geo = std::sqrt(std::max(0.0, cf)
                                           * std::max(0.0, cs));
                const double w = interaction
                    * (0.05 + 0.95 * juce::jlimit(0.0, 1.0, geo));
                if (!finiteIn(w, 1e-12, 1.0)) continue;
                auto totalPow = [&](double d, bool inv) {
                    const double ph = -2.0 * PI * hz * d / 1000.0;
                    const Cpx tot = f + s * (inv ? -1.0 : 1.0)
                                  * Cpx(std::cos(ph), std::sin(ph));
                    return std::norm(tot);
                };
                wSum += w;
                curPow += w * totalPow(0.0, false);
                prevPow += w * totalPow(previewDelayMs, previewInvert);
                if (includeCandidates) {
                    aPow += w * totalPow(out.keepPolarity.addedDelaySubMs, false);
                    bPow += w * totalPow(out.invertSub.addedDelaySubMs, true);
                }
                deltaSum += w * std::abs(wrapDeg(
                    (std::arg(s) - std::arg(f)) * 180.0 / PI));
            }
            if (!std::isfinite(wSum) || wSum <= 0
                || !std::isfinite(curPow) || !std::isfinite(prevPow)
                || !std::isfinite(deltaSum)) continue;
            if (includeCandidates
                && (!std::isfinite(aPow) || !std::isfinite(bPow))) continue;
            auto toDb = [&](double powSum) {
                return 10.0 * std::log10(std::max(1e-24, powSum / wSum));
            };
            out.gridHz.push_back(hz);
            out.predictedCurrentDb.push_back(toDb(curPow));
            out.predictedPreviewDb.push_back(toDb(prevPow));
            if (includeCandidates) {
                out.predictedADb.push_back(toDb(aPow));
                out.predictedBDb.push_back(toDb(bPow));
            }
            out.deltaPhaseDeg.push_back(deltaSum / wSum);
        }
    };
    out.confidencePct = out.meanCoherencePct * out.coveragePct / 100.0;
    if (flat.size() < 5) {
        out.verdict = SmartSumVerdict::InsufficientData;
        out.verdictText = U("CHƯA ĐỦ DỮ LIỆU TIN CẬY");
        out.error = U("Vùng giao Coherence quá thấp cho Predicted/Smart Sum, đo lại hoặc chọn dải khác");
        // Chi ve Tong hien tai/xem truoc slider + DeltaPhase da mic
        // de chan doan. KHONG tao candidate, duong A/B, khuyen nghi
        // hay delay gia khi thieu diem tin cay.
        buildCurves(false);
        out.valid = !out.gridHz.empty();
        return out;
    }
    const auto cur = smartMetrics(flat, 0.0, false, out.positionsUsed);
    out.currentMatchPct = cur.matchPct;
    out.currentRmsPhaseDeg = cur.rmsDeg;
    out.currentMeanPhaseDeg = cur.meanDeg;
    out.currentSumGainDb = cur.sumGainDb;
    out.recommendValid = out.bandReliable
        && out.meanCoherencePct >= 50.0 && out.coveragePct >= 50.0
        && out.confidencePct >= 35.0;
    if (out.recommendValid) {
        out.keepPolarity = smartCandidate(flat, cfg, false, out.positionsUsed);
        out.invertSub = smartCandidate(flat, cfg, true, out.positionsUsed);
        out.keepPolarity.confidencePct = out.confidencePct;
        out.invertSub.confidencePct = out.confidencePct;
        out.candidatesValid = out.keepPolarity.valid && out.invertSub.valid;
        out.recommendInvert = out.candidatesValid
            && out.invertSub.score < out.keepPolarity.score;
        if (!out.candidatesValid) {
            out.keepPolarity = SmartSumCandidate{};
            out.invertSub = SmartSumCandidate{};
            out.recommendValid = false;
            out.error = U("Smart Sum chưa tìm được phương án A/B");
        }
    }
    // Phan quyet trang thai hien tai (module rieng, ghi ro nguong):
    // thuan khi Match>=75% va DeltaPhase tai diem giao <=45 do;
    // nghich khi DeltaPhase tai giao >=120 do hoac tong triet sau;
    // con lai giao thoa mot phan; Coherence thap = chua du tin cay.
    {
        // DeltaPhase/Tong tai diem giao gop cung tap mic phan biet va
        // trong so nhu duong ve/loi tinh, khong chi mic dau tien.
        double deltaFc = 180, totalFc = -120, weakerFc = -120;
        double wSum = 0, deltaSum = 0, totalPow = 0, weakerPow = 0;
        for (int idx : used) {
            const auto& pos = positions[(size_t)idx];
            Cpx f, s; double cf = 0, cs = 0;
            if (!interpTrace(pos.full.frame, out.crossoverHz, f, cf)
                || !interpTrace(pos.sub.frame, out.crossoverHz, s, cs))
                continue;
            const double mf = std::abs(f), ms = std::abs(s);
            const double interaction = 2.0 * mf * ms
                / std::max(1e-18, mf * mf + ms * ms);
            const double geo = std::sqrt(std::max(0.0, cf)
                                       * std::max(0.0, cs));
            const double w = interaction
                * (0.05 + 0.95 * juce::jlimit(0.0, 1.0, geo));
            if (!finiteIn(w, 1e-12, 1.0)
                || !std::isfinite(std::abs(f)) || !std::isfinite(std::abs(s)))
                continue;
            wSum += w;
            deltaSum += w * std::abs(wrapDeg(
                (std::arg(s) - std::arg(f)) * 180.0 / PI));
            totalPow += w * std::norm(f + s);
            weakerPow += w * std::min(std::norm(f), std::norm(s));
        }
        if (wSum > 0) {
            deltaFc = deltaSum / wSum;
            totalFc = 10.0 * std::log10(std::max(1e-24, totalPow / wSum));
            weakerFc = 10.0 * std::log10(std::max(1e-24, weakerPow / wSum));
        }
        if (!out.recommendValid) {
            out.verdict = SmartSumVerdict::InsufficientData;
            out.verdictText = U("CHƯA ĐỦ DỮ LIỆU TIN CẬY");
        } else if (out.currentMatchPct >= 75.0 && deltaFc <= 45.0) {
            out.verdict = SmartSumVerdict::InPhase;
            out.verdictText = U("THUẬN PHASE");
        } else if (deltaFc >= 120.0 || totalFc <= weakerFc - 8.0) {
            out.verdict = SmartSumVerdict::OutOfPhase;
            out.verdictText = U("NGHỊCH PHASE / TRIỆT TIÊU");
        } else {
            out.verdict = SmartSumVerdict::Partial;
            out.verdictText = U("GIAO THOA MỘT PHẦN");
        }
    }
    // Duong Tong hien tai/xem truoc/A/B + DeltaPhase gop da mic.
    // A/B chi duoc tao/ve khi candidatesValid; neu khong du tin cay
    // hai mang A/B rong va candidate invalid, khong delay gia.
    buildCurves(out.candidatesValid);
    out.valid = !out.gridHz.empty();
    if (!out.valid && out.error.isEmpty())
        out.error = U("Predicted/Smart Sum chưa có dữ liệu chồng dải để vẽ Tổng dự đoán");
    return out;
}

namespace {
bool candidateReliable(const SmartSumCandidate& c, bool expectInvert) {
    if (!c.valid || c.invertSub != expectInvert
        || c.speakerToDelay.isEmpty()
        || !finiteIn(c.addedDelaySubMs, -12.0, 12.0)
        || !finiteIn(c.delayMs, 0.0, 12.0)
        || !finiteIn(c.delayMetres, 0.0, 5.0)
        || !finiteIn(c.matchPct, 0.0, 100.0)
        || !finiteIn(c.rmsPhaseDeg, 0.0, 180.0)
        || !finiteIn(c.meanPhaseDeg, 0.0, 180.0)
        || !finiteIn(c.sumGainDb, -80.0, 10.0)
        || !finiteIn(c.confidencePct, 0.0, 100.0)
        || !finiteIn(c.score, -100.0, 300.0))
        return false;
    // delayMs phai khop dau/gia tri addedDelaySubMs (kep 0 khi <0,02).
    const double expectMs = std::abs(c.addedDelaySubMs) < 0.02
        ? 0.0 : std::abs(c.addedDelaySubMs);
    if (std::abs(c.delayMs - expectMs) > 0.011) return false;
    // Met/ms phai hop van toc am nhiet do hop ly (325-362 m/s).
    if (c.delayMs >= 0.02) {
        const double ratio = c.delayMetres / c.delayMs; // m moi ms
        if (!finiteIn(ratio, 0.30, 0.38)) return false;
    } else if (c.delayMetres > 0.01) return false;
    return true;
}
} // namespace
bool smartSumReliable(const SmartSumResult& r) {
    return r.valid && r.candidatesValid && r.recommendValid && r.bandReliable
        && finiteIn(r.bandLowHz, 20.0, 20000.0)
        && finiteIn(r.bandHighHz, r.bandLowHz * 1.001, 20000.0)
        && finiteIn(r.crossoverHz, r.bandLowHz, r.bandHighHz)
        && finiteIn(r.currentMatchPct, 0.0, 100.0)
        && finiteIn(r.currentRmsPhaseDeg, 0.0, 180.0)
        && finiteIn(r.currentMeanPhaseDeg, 0.0, 180.0)
        && finiteIn(r.currentSumGainDb, -80.0, 10.0)
        && finiteIn(r.meanCoherencePct, 50.0, 100.0)
        && finiteIn(r.coveragePct, 50.0, 100.0)
        && finiteIn(r.confidencePct, 35.0, 100.0)
        && r.positionsUsed >= 1 && r.positionsUsed <= 4
        && finiteIn(r.previewDelayMs, -12.0, 12.0)
        && !r.gridHz.empty()
        && r.predictedCurrentDb.size() == r.gridHz.size()
        && r.predictedPreviewDb.size() == r.gridHz.size()
        && r.predictedADb.size() == r.gridHz.size()
        && r.predictedBDb.size() == r.gridHz.size()
        && r.deltaPhaseDeg.size() == r.gridHz.size()
        && finiteVecIn(r.gridHz, 1.0, 100000.0)
        && finiteVecIn(r.predictedCurrentDb, -240.0, 240.0)
        && finiteVecIn(r.predictedPreviewDb, -240.0, 240.0)
        && finiteVecIn(r.predictedADb, -240.0, 240.0)
        && finiteVecIn(r.predictedBDb, -240.0, 240.0)
        && finiteVecIn(r.deltaPhaseDeg, 0.0, 180.0)
        && candidateReliable(r.keepPolarity, false)
        && candidateReliable(r.invertSub, true);
}
juce::String smartSumCopyText(const SmartSumResult& r, bool invert) {
    const auto& c = invert ? r.invertSub : r.keepPolarity;
    if (!smartSumReliable(r) || !candidateReliable(c, invert)) return {};
    return U("Smart Sum ") + (invert ? "B" : "A")
        + U(" delay ") + c.speakerToDelay + " "
        + juce::String(c.delayMs, 2) + " ms = "
        + juce::String(c.delayMetres, 3) + " m"
        + (c.invertSub ? U(", đảo cực vết 2") : U(", giữ cực tính"))
        + U(" (vùng giao ") + juce::String(r.bandLowHz, 0) + "-"
        + juce::String(r.bandHighHz, 0) + U(" Hz, Match ")
        + juce::String(c.matchPct, 0) + U("%, SUM ")
        + (c.sumGainDb >= 0 ? "+" : "")
        + juce::String(c.sumGainDb, 1) + " dB)";
}

namespace {
// Butterworth analog bac n tai s=jx (x=f/fc): H=1/prod(jx-p_k),
// p_k = exp(j*pi*(2k+n-1)/(2n)), k=1..n (nua mat phang trai).
Cpx butterworthLP(double x, int order) {
    Cpx den(1.0, 0.0);
    for (int k = 1; k <= order; ++k) {
        const double ang = PI * (2.0 * k + order - 1.0) / (2.0 * order);
        den *= Cpx(0.0, x) - Cpx(std::cos(ang), std::sin(ang));
    }
    return 1.0 / den;
}
Cpx xoverComplex(double hz, double fc, int slopeDbOct, bool highPass) {
    const int order = std::max(1, slopeDbOct / 6);
    const double x = hz / fc;
    // Linkwitz-Riley bac chan = Butterworth bac n/2 binh phuong;
    // 18 dB/oct la Butterworth bac 3.
    const bool lr = (order % 2 == 0);
    auto lp = [&](double xx) {
        if (lr) { const Cpx b = butterworthLP(xx, order / 2); return b * b; }
        return butterworthLP(xx, order);
    };
    if (!highPass) return lp(x);
    // HP: thay s -> 1/s, tuc jx -> 1/(jx) = -j/x; dung dang tuong duong
    // qua doi xung: H_HP(jx) = conj(H_LP(1/x)) voi he so thuc.
    return std::conj(lp(1.0 / x));
}
} // namespace

void crossoverResponse(double hz, double fcHz, int slopeDbOct, bool highPass,
                       double& magDb, double& phaseDeg) {
    const bool slopeOk = slopeDbOct == 12 || slopeDbOct == 18
        || slopeDbOct == 24 || slopeDbOct == 36 || slopeDbOct == 48;
    if (!finiteIn(hz, 1.0, 100000.0) || !finiteIn(fcHz, 1.0, 100000.0)
        || !slopeOk) { magDb = -120.0; phaseDeg = 0.0; return; }
    const Cpx h = xoverComplex(hz, fcHz, slopeDbOct, highPass);
    magDb = 20.0 * std::log10(std::max(1e-12, std::abs(h)));
    phaseDeg = wrapDeg(std::arg(h) * 180.0 / PI);
    if (!finiteIn(magDb, -240.0, 240.0)) magDb = -120.0;
    if (!finiteIn(phaseDeg, -180.0, 180.0)) phaseDeg = 0.0;
}

XoverResult autoCrossover(const AlignPosition& pos, const AlignConfig& cfg) {
    XoverResult best;
    if (!configUsable(cfg)) {
        best.error = U("Cấu hình Auto X-over không hợp lệ, không tạo delay");
        return best;
    }
    if (!pos.hasFull || !traceUsable(pos.full) || !pos.hasSub || !traceUsable(pos.sub)) {
        best.error = U("Auto X-over cần lượt đo Full và Sub trước");
        return best;
    }
    const int slopes[5] = {12, 18, 24, 36, 48};
    double bestCost = 1e18;
    for (double fc = 60.0; fc <= 160.0; fc += 5.0) {
        // Luoi vung giao fc/2..2fc lay mau Full/Sub tho (chua loc).
        struct Raw { double hz; Cpx full, sub; double w; };
        std::vector<Raw> raw;
        for (int i = 0; i <= 24; ++i) {
            const double hz = fc / 2.0 * std::pow(4.0, i / 24.0);
            Cpx f, s; double cf = 0, cs = 0;
            if (!interpTrace(pos.full.frame, hz, f, cf)) continue;
            if (!interpTrace(pos.sub.frame, hz, s, cs)) continue;
            const double w = std::sqrt(std::max(0.0, cf) * std::max(0.0, cs));
            if (!finiteIn(w, 0.3, 1.0)
                || !std::isfinite(std::abs(f)) || !std::isfinite(std::abs(s)))
                continue;
            raw.push_back({hz, f, s, w});
        }
        if (raw.size() < 8) continue;
        for (int slope : slopes) {
            // Quet delay tho cho tung ung vien loc.
            double bestDelay = 0, bestFlat = 1e18; bool bestInv = false;
            for (int inv = 0; inv < 2; ++inv)
                for (double d = -10.0; d <= 10.0; d += 0.05) {
                    std::vector<double> totDb;
                    for (auto& p : raw) {
                        const double ph = -2.0 * PI * p.hz * d / 1000.0;
                        const Cpx tot = p.full * xoverComplex(p.hz, fc, slope, true)
                            + p.sub * xoverComplex(p.hz, fc, slope, false)
                              * (inv ? -1.0 : 1.0) * Cpx(std::cos(ph), std::sin(ph));
                        const double db = 20.0 * std::log10(std::max(1e-12, std::abs(tot)));
                        totDb.push_back(finiteIn(db, -240.0, 240.0) ? db : -120.0);
                    }
                    std::vector<double> sorted = totDb;
                    std::sort(sorted.begin(), sorted.end());
                    const double med = sorted[sorted.size() / 2];
                    double ss = 0;
                    for (size_t i = 0; i < totDb.size(); ++i)
                        ss += raw[i].w * (totDb[i] - med) * (totDb[i] - med);
                    const double flat = std::sqrt(ss / (double)totDb.size());
                    // Uu tien delay nho + slope 24 quen thuoc khi hoa.
                    const double cost = flat + 0.01 * std::abs(d)
                        + (slope == 24 ? 0.0 : 0.02)
                        + 0.05 * std::abs(std::log2(fc / 100.0));
                    if (finiteIn(cost, 0.0, 480.0) && cost < bestFlat)
                        { bestFlat = cost; bestDelay = d; bestInv = inv == 1; }
                }
            if (bestFlat < bestCost) {
                bestCost = bestFlat;
                best.valid = true;
                best.fcHz = fc; best.slopeDbOct = slope;
                best.filterName = (slope == 18 ? "Butterworth " : "Linkwitz-Riley ")
                    + juce::String(slope) + " dB/oct";
                best.addedDelaySubMs = bestDelay;
                best.invertSub = bestInv;
                best.flatRmsDb = bestFlat;
                best.scoreDb = -bestFlat;
            }
        }
    }
    if (best.valid && (!finiteIn(best.fcHz, 60.0, 160.0)
        || !finiteIn(best.addedDelaySubMs, -10.0, 10.0)
        || !finiteIn(best.flatRmsDb, 0.0, 480.0)
        || !finiteIn(best.scoreDb, -480.0, 0.0))) {
        XoverResult bad;
        bad.error = U("Dữ liệu Auto X-over không hợp lệ, không tạo delay");
        return bad;
    }
    if (!best.valid)
        best.error = U("Không đủ Coherence vùng 60-160 Hz để gợi ý X-over");
    return best;
}

// --- Chong hu ---
namespace {
// Bien dt chat: dt khong huu han/<=0 la khung loi, bo qua han (khong
// xac nhan, khong gia han, khong lam gia). dt lon la khoang trong that:
// van lam gia/xoa dau theo thoi gian troi (kep 10s de tranh tran so),
// nhung khong duoc cong don thoi gian ben qua khoang trong do.
constexpr double kFbEps = 1e-9;
// Muc band dBFS vat ly: cong suat dai <= tong RMS^2, mau clip vuot
// 1.0 cung chi vai dB. +240dB la du lieu hong, khong phai hu that:
// loai o/muc vuot +12dB thay vi bao do gia.
constexpr double kFbMaxLevelDb = 12.0;
// Muc finite vuot +12 (clip/cal lech) kep ve +12 van bao do, khong
// mat bao; chi muc vo ly >+60dB moi coi hong (+240 khong bao gia).
constexpr double kFbAbsurdLevelDb = 60.0;
constexpr size_t kFbMaxCandidates = 32;
bool fbLevelOk(double db) { return finiteIn(db, -240.0, kFbMaxLevelDb); }
bool fbDtValid(double dtSec) { return std::isfinite(dtSec) && dtSec > 0.0; }
double fbAgeDt(double dtSec) { return std::min(dtSec, 10.0); }
} // namespace
void FeedbackDetector::reset() {
    candidates_.clear(); confirmed_.clear(); hasPrevMedian_ = false;
}
void FeedbackDetector::tick(double dtSec) {
    if (!fbDtValid(dtSec)) return;
    // Trang thai noi bo hong (hz/muc NaN-Inf-ngoai dai) bi loai ngay,
    // khong de log2(hz hong) lam sai gan/hold.
    candidates_.erase(std::remove_if(candidates_.begin(), candidates_.end(),
        [](const Candidate& c) {
            return !finiteIn(c.hz, 10.0, 24000.0) || !fbLevelOk(c.levelDb)
                || !finiteIn(c.prominenceDb, 0.0, 360.0)
                || !finiteIn(c.sustainedSec, 0.0, 3600.0)
                || !finiteIn(c.sinceSeenSec, 0.0, 3600.0); }),
        candidates_.end());
    confirmed_.erase(std::remove_if(confirmed_.begin(), confirmed_.end(),
        [](const FeedbackMark& m) {
            return !finiteIn(m.hz, 10.0, 24000.0) || !fbLevelOk(m.levelDb)
                || !finiteIn(m.sinceSeenSec, 0.0, 3600.0); }),
        confirmed_.end());
    const double dt = fbAgeDt(dtSec);
    for (auto& c : candidates_) {
        c.sinceSeenSec += dt;
        if (c.sinceSeenSec > kFeedbackGapSec + kFbEps) {
            c.sustainedSec = 0.0; c.seenPrevFrame = false;
        }
    }
    candidates_.erase(std::remove_if(candidates_.begin(), candidates_.end(),
        [](const Candidate& c) { return c.sinceSeenSec > 1.0 + kFbEps; }),
        candidates_.end());
    for (auto& m : confirmed_) { m.ageSec += dt; m.sinceSeenSec += dt; }
    confirmed_.erase(std::remove_if(confirmed_.begin(), confirmed_.end(),
        [](const FeedbackMark& m) {
            return m.sinceSeenSec > kFeedbackHoldSec + kFbEps; }),
        confirmed_.end());
}
void FeedbackDetector::update(const SpectrumFrame& frame, double dtSec) {
    if (!fbDtValid(dtSec)) return; // dt=0/am/NaN/Inf: khong doi trang thai
    const double dt = fbAgeDt(dtSec);
    if (!frame.valid || frame.bandDb.size() < 7
        || frame.bandDb.size() != frame.centerHz.size()
        || frame.bandDb.size() > 4096) { tick(dtSec); return; }
    // Sanitize centerHz/bandDb theo tung o: o NaN/Inf/<=0/ngoai dai
    // vat ly (10-24000Hz) hoac khong tang nghiem ngat bi BO, khong
    // lam hong ca khung va khong lam gia dau oan. Chi khi con <7 o
    // sach moi coi la khung loi (tick).
    std::vector<double> cleanHz, cleanDb;
    std::vector<int> cleanEnd; // o goc dau/cuoi (trung gop)
    // Nguong gan trung theo buoc o that: luoi min 0,01 octave thi
    // o ke nhau 0,01 la o that, khong duoc gop; khung 0,04 thi
    // ban lech 0,3% la gan trung.
    double mergeTolOct = 0.01;
    {
        std::vector<double> rawSteps;
        for (size_t i = 1; i < frame.centerHz.size(); ++i) {
            const double h0 = frame.centerHz[i - 1], h1 = frame.centerHz[i];
            if (finiteIn(h0, 10.0, 24000.0) && finiteIn(h1, 10.0, 24000.0)
                && h1 > h0)
                rawSteps.push_back(std::log2(h1 / h0));
        }
        if (!rawSteps.empty()) {
            std::sort(rawSteps.begin(), rawSteps.end());
            mergeTolOct = std::min(0.01,
                                   0.4 * rawSteps[rawSteps.size() / 2]);
        }
    }
    for (size_t i = 0; i < frame.bandDb.size(); ++i) {
        const double hz = frame.centerHz[i];
        double db = frame.bandDb[i];
        if (!finiteIn(hz, 10.0, 24000.0)
            || !finiteIn(db, -240.0, kFbAbsurdLevelDb))
            continue;
        // Giu muc THO (<=+60) cho hinh dang/prominence: kep +12
        // truoc se san phang dinh +30 vai +20 thanh bang nhau va
        // mat bao. Muc bao ra moi kep +12 o Peak/candidate/mark.
        // centerHz trung/gan trung (<0,01 octave, duoi nua buoc
        // 1/48): gop mot o giu muc cao nhat, ke ca ban gan trung
        // thap hon mot chut; hz giam that thi bo.
        if (!cleanHz.empty()
            && std::abs(std::log2(hz / cleanHz.back())) < mergeTolOct) {
            cleanDb.back() = std::max(cleanDb.back(), db);
            if ((int)i == cleanEnd.back() + 1) cleanEnd.back() = (int)i;
            continue;
        }
        if (!cleanHz.empty() && !(hz > cleanHz.back())) continue;
        cleanHz.push_back(hz); cleanDb.push_back(db);
        cleanEnd.push_back((int)i);
    }
    // Hai o sach chi la lang gieng that khi lien tiep o goc va gan
    // nhau (khung detector 1/12 Oct: buoc ~0,083). Qua lo (o hong bi
    // bo) khong gom plateau, khong suy prominence/noi suy Hz.
    // Buoc o dien hinh (trung vi khoang cach log): adjacent theo
    // KHOANG CACH Hz that, khong theo chi so goc -- ban trung gop
    // lam chi so lech, cong thuc chi so cu danh gia sai lang gieng
    // ke ban trung. Lo mot o = khoang cach ~2 buoc, bi cat.
    double stepOct = 1.0 / 12.0;
    if (cleanHz.size() >= 3) {
        std::vector<double> steps;
        for (size_t i = 1; i < cleanHz.size(); ++i)
            steps.push_back(std::log2(cleanHz[i] / cleanHz[i - 1]));
        std::sort(steps.begin(), steps.end());
        stepOct = steps[steps.size() / 2];
    }
    auto adjacent = [&](int a, int b) {
        const double d = std::log2(cleanHz[(size_t)b] / cleanHz[(size_t)a]);
        const double expect = stepOct * (b - a);
        return d >= 0.4 * expect && d <= 1.25 * expect;
    };
    // Prominence khong suy qua o thieu: lang gieng phai lien tiep
    // o goc (adjacent), lo du lieu cat cua dinh don.
    if (cleanDb.size() < 7) { tick(dtSec); return; }
    std::vector<double> sorted = cleanDb;
    std::sort(sorted.begin(), sorted.end());
    const double median = sorted[sorted.size() / 2];
    const double medianDrop = hasPrevMedian_ ? prevMedianDb_ - median : 0.0;
    struct Peak { double hz, level, prominence; int idx; };
    std::vector<Peak> rawPeaks;
    const int n = (int)cleanDb.size();
    // Cao nguyen (plateau) CHUOI: run o ke nhau muc gan bang nhau
    // (lech <=0,25dB/o, tong lech <=0,5dB) va >=-18dB la MOT dinh
    // vat ly du run dai hon 1/6 octave. Gom ca run, Hz la trung
    // binh nhan cua run, prominence do voi o NGOAI run. Khong gom
    // thi hai dau run thanh hai dau, o giua khong qua cua hep.
    std::vector<bool> inPlateau((size_t)n, false);
    for (int i = 0; i < n;) {
        if (cleanDb[(size_t)i] < -21.0) { ++i; continue; }
        int j = i;
        double lo = cleanDb[(size_t)i], hi = cleanDb[(size_t)i];
        while (j + 1 < n && cleanDb[(size_t)j + 1] >= -21.0
               && adjacent(j, j + 1)
               && std::abs(cleanDb[(size_t)j + 1] - cleanDb[(size_t)j]) <= 0.25
               && std::max(hi, cleanDb[(size_t)j + 1])
                      - std::min(lo, cleanDb[(size_t)j + 1]) <= 0.5) {
            ++j;
            lo = std::min(lo, cleanDb[(size_t)j]);
            hi = std::max(hi, cleanDb[(size_t)j]);
        }
        if (j > i) {
            // Tam plateau theo trong so cong suat (o cao hon keo Hz
            // ve phia no), khong chi trung binh nhan mu.
            double logSum = 0.0, wSum = 0.0;
            for (int k = i; k <= j; ++k) {
                const double w = std::pow(10.0, cleanDb[(size_t)k] / 10.0);
                logSum += w * std::log2(cleanHz[(size_t)k]); wSum += w;
            }
            // Phai tut ca HAI phia run: mep doc cua tieng rong (mot
            // phia thap, mot phia van do) khong phai dinh hep, du
            // trung binh lang gieng lam prominence du 7dB.
            double leftSum = 0.0, rightSum = 0.0; int leftCnt = 0, rightCnt = 0;
            for (int k = i - 2; k < i; ++k)
                if (k >= 0 && adjacent(k, i)) { leftSum += cleanDb[(size_t)k]; ++leftCnt; }
            for (int k = j + 1; k <= j + 2; ++k)
                if (k < n && adjacent(j, k)) { rightSum += cleanDb[(size_t)k]; ++rightCnt; }
            const double prominence = (leftCnt >= 2 && rightCnt >= 2)
                ? hi - std::max(leftSum / leftCnt, rightSum / rightCnt) : 0.0;
            // Nguong xet hi (run co o duoi -18 van la plateau neu
            // dinh dat -18); run phang rong >0,5 octave la tieng
            // rong, khong phai dinh hep du mep tut doc.
            const double spanOct = std::log2(cleanHz[(size_t)j]
                                             / cleanHz[(size_t)i]);
            if (feedbackIsRed(hi) && spanOct <= 0.5
                && prominence >= 7.0 && hi - median >= 10.0) {
                // Chi plateau DUOC NHAN moi chan vong dinh don; plateau
                // bi loai (prominence thieu) khong duoc nuot dinh that
                // nam trong run khoi vong kiem tra don.
                for (int k = i; k <= j; ++k) inPlateau[(size_t)k] = true;
                rawPeaks.push_back({std::pow(2.0, logSum / wSum),
                                    std::min(hi, kFbMaxLevelDb),
                                    prominence, (i + j) / 2});
            }
        }
        i = j + 1;
    }
    for (int i = 2; i < n - 2; ++i) {
        if (inPlateau[(size_t)i]) continue;
        const double level = cleanDb[(size_t)i];
        // O dinh co the duoi -18 nhung dinh noi suy giua o dat -18:
        // cho qua cua so [level+3] roi xet nguong tren muc noi suy.
        if (level < -21.0) continue;
        if (!adjacent(i - 2, i) || !adjacent(i, i + 2))
            continue;
        const double leftAvg = (cleanDb[(size_t)i - 2] + cleanDb[(size_t)i - 1]) / 2.0;
        const double rightAvg = (cleanDb[(size_t)i + 1] + cleanDb[(size_t)i + 2]) / 2.0;
        // Prominence theo phia CAO hon: bin do tren mep doc tieng
        // rong khong thanh dinh chi vi phia thap keo trung binh xuong.
        const double prominence = level - std::max(leftAvg, rightAvg);
        // Dinh hep: cao hon lang gieng >=7dB va cao hon nen chung >=10dB.
        // Tieng rong du >=-18dB cung khong qua duoc cua nay.
        if (prominence >= 4.0 && level - median >= 7.0
            && level >= cleanDb[(size_t)i - 1]
            && level >= cleanDb[(size_t)i + 1]) {
            // Noi suy parabol tren log-freq tu 3 o quanh dinh: Hz
            // that nam giua hai tam o thi dau/notch phai theo do,
            // khong nhay theo tam o. Dinh kep trong khoang lang
            // gieng, muc noi suy kep [level, level+3] va tran vat ly.
            const double x0 = std::log2(cleanHz[(size_t)i - 1]);
            const double x1 = std::log2(cleanHz[(size_t)i]);
            const double x2 = std::log2(cleanHz[(size_t)i + 1]);
            const double y0 = cleanDb[(size_t)i - 1], y2 = cleanDb[(size_t)i + 1];
            const double den = (x0 - x1) * (x0 - x2) * (x1 - x2);
            double vx = x1, vy = level;
            // Lang gieng qua lo du lieu: khong noi suy vao lo, giu
            // Hz o that.
            if (adjacent(i - 1, i) && adjacent(i, i + 1)
                && std::abs(den) > 1e-12) {
                const double a = (x2 * (level - y0) + x1 * (y0 - y2)
                                  + x0 * (y2 - level)) / den;
                const double b = (x2 * x2 * (y0 - level)
                                  + x1 * x1 * (y2 - y0)
                                  + x0 * x0 * (level - y2)) / den;
                if (a < -1e-9) {
                    vx = std::min(x2, std::max(x0, -b / (2.0 * a)));
                    const double c = level - a * x1 * x1 - b * x1;
                    vy = a * vx * vx + b * vx + c;
                }
            }
            vy = std::min(level + 3.0, std::max(level, vy));
            // Nguong -18/prominence/nen xet tren muc NOI SUY vy,
            // khong lech giua o tam va dinh that giua hai o.
            const double promVy = vy - std::max(leftAvg, rightAvg);
            if (!feedbackIsRed(vy) || promVy < 7.0
                || vy - median < 10.0) continue;
            rawPeaks.push_back({std::pow(2.0, vx),
                                std::min(vy, kFbMaxLevelDb), promVy, i});
        }
    }
    // Dinh khop ung vien da ben lau duoc uu tien truoc tran 64/8:
    // sap xac nhan ma bi 8 dinh moi prominence cao chen mat thi
    // mat ben oan. Trong cung muc ben, prominence cao truoc.
    auto sustainedNear = [&](double hz) {
        double best = -1.0;
        for (auto& c : candidates_)
            if (std::abs(std::log2(hz / c.hz)) < kFeedbackMatchOct)
                best = std::max(best, c.sustainedSec);
        return best;
    };
    std::sort(rawPeaks.begin(), rawPeaks.end(),
              [&](const Peak& a, const Peak& b) {
                  const double sa = sustainedNear(a.hz);
                  const double sb = sustainedNear(b.hz);
                  if (sa != sb) return sa > sb;
                  return a.prominence > b.prominence; });
    if (rawPeaks.size() > 64) rawPeaks.resize(64); // tran cung dinh tho
    // Gom cum: cac o dinh trong 1/6 octave la MOT dinh vat ly (cao
    // nguyen/plateau), chi giu o noi nhat. Khong de mot dinh cong don
    // thoi gian ben nhieu lan trong cung mot khung.
    std::vector<Peak> peaks;
    for (auto& p : rawPeaks) {
        bool clustered = false;
        for (auto& q : peaks)
            if (std::abs(std::log2(p.hz / q.hz)) < kFeedbackMatchOct) {
                clustered = true; break;
            }
        if (!clustered) peaks.push_back(p);
        if (peaks.size() >= 8) break;
    }
    // Lam gia ung vien truoc khi gan: khoang trong >0.12s cat dut
    // thoi gian ben, ke ca khi dinh van xuat hien o khung nay.
    for (auto& c : candidates_) {
        c.sinceSeenSec += dt;
        if (c.sinceSeenSec > kFeedbackGapSec + kFbEps) {
            c.sustainedSec = 0.0; c.seenPrevFrame = false;
        }
    }
    // Gan dinh<->ung vien MOT-MOT TOI UU (khong tham lam): toi da
    // so cap ghep truoc, tong khoang cach nho nhat sau. Tham lam
    // gan nhat truoc co the cuop ung vien duy nhat cua dinh khac,
    // lam dau/ung vien do het han oan du van con dinh that.
    // Min-cost max-flow nho (<=8 dinh, ung vien/dau it): tang dan
    // tung cap theo duong ngan nhat (SPFA) cho toi da cap + chi
    // phi toi thieu cho so cap do.
    auto optimalPairs = [](const std::vector<double>& aHz,
                           const std::vector<double>& bHz) {
        // Tran cung: ung vien phinh (dt nho, dinh xoay nhanh) khong
        // duoc lam flow/DP treo hay tran chi so. Chi ghep 32x32 dau
        // (dinh da <=8, dau <=8, ung vien da cat o duoi).
        const int A = std::min((int)aHz.size(), 32);
        const int B = std::min((int)bHz.size(), 32);
        std::vector<int> aToB(aHz.size(), -1);
        if (A == 0 || B == 0) return aToB;
        // Node: 0=source, 1..A, A+1..A+B, A+B+1=sink
        const int N = A + B + 2, SRC = 0, SNK = N - 1;
        struct Edge { int to, rev, cap; double cost; };
        std::vector<std::vector<Edge>> g((size_t)N);
        auto addEdge = [&](int u, int v, double cost) {
            g[(size_t)u].push_back({v, (int)g[(size_t)v].size(), 1, cost});
            g[(size_t)v].push_back({u, (int)g[(size_t)u].size() - 1, 0, -cost});
        };
        for (int i = 0; i < A; ++i) addEdge(SRC, 1 + i, 0.0);
        for (int j = 0; j < B; ++j) addEdge(1 + A + j, SNK, 0.0);
        for (int i = 0; i < A; ++i)
            for (int j = 0; j < B; ++j) {
                if (!finiteIn(aHz[(size_t)i], 10.0, 24000.0)
                    || !finiteIn(bHz[(size_t)j], 10.0, 24000.0)) continue;
                const double d = std::abs(std::log2(aHz[(size_t)i] / bHz[(size_t)j]));
                if (d < kFeedbackMatchOct) addEdge(1 + i, 1 + A + j, d);
            }
        const double INF = 1e100;
        for (;;) {
            std::vector<double> dist((size_t)N, INF);
            std::vector<int> prevNode((size_t)N, -1), prevEdge((size_t)N, -1);
            std::vector<bool> inQ((size_t)N, false);
            dist[SRC] = 0.0;
            std::vector<int> q{ SRC }; inQ[SRC] = true;
            while (!q.empty()) {
                const int u = q.front(); q.erase(q.begin());
                inQ[(size_t)u] = false;
                for (int ei = 0; ei < (int)g[(size_t)u].size(); ++ei) {
                    const Edge& e = g[(size_t)u][(size_t)ei];
                    if (e.cap > 0 && dist[(size_t)u] + e.cost < dist[(size_t)e.to] - 1e-12) {
                        dist[(size_t)e.to] = dist[(size_t)u] + e.cost;
                        prevNode[(size_t)e.to] = u;
                        prevEdge[(size_t)e.to] = ei;
                        if (!inQ[(size_t)e.to]) { q.push_back(e.to); inQ[(size_t)e.to] = true; }
                    }
                }
            }
            if (dist[SNK] >= INF / 2) break; // het cap ghep duoc
            for (int v = SNK; v != SRC; v = prevNode[(size_t)v]) {
                Edge& e = g[(size_t)prevNode[(size_t)v]][(size_t)prevEdge[(size_t)v]];
                e.cap -= 1;
                g[(size_t)v][(size_t)e.rev].cap += 1;
            }
        }
        for (int i = 0; i < A; ++i)
            for (auto& e : g[(size_t)(1 + i)])
                if (e.to > A && e.to < SNK && e.cap == 0
                    && g[(size_t)e.to][(size_t)e.rev].cap == 1)
                    aToB[(size_t)i] = e.to - 1 - A;
        return aToB;
    };
    if (candidates_.size() > kFbMaxCandidates) {
        std::sort(candidates_.begin(), candidates_.end(),
            [](const Candidate& a, const Candidate& b) {
                // Ung vien sap xac nhan (ben lau) khong bi cat boi
                // ung vien moi prominence cao.
                if (a.sustainedSec != b.sustainedSec)
                    return a.sustainedSec > b.sustainedSec;
                if ((a.sinceSeenSec == 0.0) != (b.sinceSeenSec == 0.0))
                    return a.sinceSeenSec == 0.0;
                return a.prominenceDb > b.prominenceDb; });
        candidates_.resize(kFbMaxCandidates);
    }
    std::vector<double> peakHz, candHz;
    for (auto& p : peaks) peakHz.push_back(p.hz);
    for (auto& c : candidates_) candHz.push_back(c.hz);
    const std::vector<int> peakToCand = optimalPairs(peakHz, candHz);
    for (size_t i = 0; i < peaks.size(); ++i) {
        const Peak& p = peaks[i];
        size_t ci;
        if (peakToCand[i] >= 0) {
            ci = (size_t)peakToCand[i];
        } else {
            candidates_.push_back({p.hz, p.level, p.prominence,
                                   0.0, 0.0, p.level, false});
            ci = candidates_.size() - 1;
        }
        Candidate& match = candidates_[ci];
        // Ring-out: nen chung sut nhanh ma dinh sut cham hon han.
        if (medianDrop >= 8.0 && (match.levelDb - p.level) <= medianDrop - 6.0)
            match.ringOut = true;
        match.hz = p.hz; match.levelDb = p.level;
        match.prominenceDb = p.prominence;
        // Khung dau tien chi danh dau thay dinh; tu khung ke tiep moi
        // cong dt (dt<=0.12s vi khoang trong lon hon da cat o tren),
        // nen 0.6s la thoi gian ben that, khong som mot khung.
        if (match.seenPrevFrame) match.sustainedSec += dt;
        match.seenPrevFrame = true;
        match.sinceSeenSec = 0.0;
    }
    for (auto& c : candidates_) if (c.sinceSeenSec > 0.0) c.seenPrevFrame = false;
    candidates_.erase(std::remove_if(candidates_.begin(), candidates_.end(),
        [](const Candidate& c) { return c.sinceSeenSec > 1.0 + kFbEps; }),
        candidates_.end());
    // Tran cung SAU khi them ung vien moi: dinh xoay nhanh khong
    // phinh danh sach qua 32. Giu ung vien dang thay/da ben lau/
    // prominence cao, bo ung vien cu yeu truoc.
    if (candidates_.size() > kFbMaxCandidates) {
        std::stable_sort(candidates_.begin(), candidates_.end(),
            [](const Candidate& a, const Candidate& b) {
                if (a.sustainedSec != b.sustainedSec)
                    return a.sustainedSec > b.sustainedSec;
                const bool aSeen = a.sinceSeenSec == 0.0;
                const bool bSeen = b.sinceSeenSec == 0.0;
                if (aSeen != bSeen) return aSeen;
                return a.prominenceDb > b.prominenceDb;
            });
        candidates_.resize(kFbMaxCandidates);
    }
    prevMedianDb_ = median; hasPrevMedian_ = true;
    // Lam gia + XOA dau het hold TRUOC khi gia han: dinh xuat hien lai
    // sau khoang trong >3s khong duoc hoi sinh dau da het han, phai
    // ben lai du 0.6s moi xac nhan lai.
    for (auto& m : confirmed_) { m.ageSec += dt; m.sinceSeenSec += dt; }
    confirmed_.erase(std::remove_if(confirmed_.begin(), confirmed_.end(),
        [](const FeedbackMark& m) {
            return m.sinceSeenSec > kFeedbackHoldSec + kFbEps; }),
        confirmed_.end());
    // Gia han/cap nhat dau: CHI ung vien dinh hep >=-18dB da ben du
    // 0.6s (vong xac nhan duoi). Dinh hep THOANG QUA (1 vai khung),
    // duoi -18dB hay tieng rong deu khong doi Hz/muc/notch, khong gia
    // han; dau giu nguyen roi tat dung sau 3s.
    std::vector<double> markHz;
    std::vector<bool> markClaimed(confirmed_.size(), false);
    // Xac nhan hu khi dinh ben >=0.6s, toi da 8 notch. Ung vien<->dau
    // mot-mot; ung vien nam trong vung dau da bi ung vien khac chiem
    // khung nay thi khong tao dau trung.
    std::vector<double> confCandHz;
    std::vector<size_t> confCandIdx;
    for (size_t i = 0; i < candidates_.size(); ++i) {
        const Candidate& c = candidates_[i];
        if (c.sustainedSec < kFeedbackSustainSec - kFbEps
            || c.sinceSeenSec > 0.0 || !feedbackIsRed(c.levelDb)) continue;
        confCandHz.push_back(c.hz); confCandIdx.push_back(i);
    }
    if (confCandIdx.size() > 16) {
        std::vector<size_t> ord(confCandIdx.size());
        for (size_t i = 0; i < ord.size(); ++i) ord[i] = i;
        std::sort(ord.begin(), ord.end(), [&](size_t a, size_t b) {
            const auto& ca = candidates_[confCandIdx[a]];
            const auto& cb = candidates_[confCandIdx[b]];
            if (ca.sustainedSec != cb.sustainedSec)
                return ca.sustainedSec > cb.sustainedSec;
            return ca.prominenceDb > cb.prominenceDb; });
        std::vector<double> hz2; std::vector<size_t> idx2;
        for (size_t i = 0; i < 16; ++i) {
            hz2.push_back(confCandHz[ord[i]]); idx2.push_back(confCandIdx[ord[i]]); }
        confCandHz = hz2; confCandIdx = idx2;
    }
    markHz.clear();
    for (auto& m : confirmed_) markHz.push_back(m.hz);
    const std::vector<int> candToMark = optimalPairs(confCandHz, markHz);
    for (size_t k = 0; k < confCandIdx.size(); ++k) {
        const Candidate& c = candidates_[confCandIdx[k]];
        FeedbackMark* mark = nullptr;
        if (candToMark[k] >= 0) {
            if (markClaimed[(size_t)candToMark[k]]) continue;
            mark = &confirmed_[(size_t)candToMark[k]];
            markClaimed[(size_t)candToMark[k]] = true;
        } else {
            bool nearExisting = false;
            for (auto& m : confirmed_)
                if (std::abs(std::log2(c.hz / m.hz)) < kFeedbackMatchOct) {
                    nearExisting = true; break;
                }
            if (nearExisting || confirmed_.size() >= 8) continue;
            confirmed_.push_back(FeedbackMark());
            markClaimed.push_back(true);
            mark = &confirmed_.back();
            mark->ageSec = 0.0;
        }
        mark->hz = c.hz; mark->levelDb = c.levelDb;
        mark->prominenceDb = c.prominenceDb;
        mark->notchGainDb = -juce::jlimit(3.0, 12.0, c.prominenceDb * 0.7);
        mark->notchQ = juce::jlimit(8.0, 30.0, 4.0 + c.prominenceDb);
        mark->sinceSeenSec = 0.0;
        mark->redAlert = feedbackIsRed(mark->levelDb);
        mark->ringOut = mark->ringOut || c.ringOut;
        mark->confidence = juce::jlimit(0.0, 1.0,
            0.4 + c.prominenceDb / 40.0 + (c.ringOut ? 0.3 : 0.0)
            + std::min(0.2, c.sustainedSec / 10.0));
    }
}

// --- Preset / bao cao ---
namespace {
juce::String csvOf(const std::vector<double>& v, int dec) {
    juce::String s;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) s += ",";
        s += juce::String(v[i], dec);
    }
    return s;
}
std::vector<double> parseCsv(const juce::String& s) {
    std::vector<double> out;
    if (s.isEmpty()) return out;
    for (auto& tok : juce::StringArray::fromTokens(s, ",", ""))
        out.push_back(tok.getDoubleValue());
    return out;
}
void writeTrace(juce::String& out, const juce::String& key, const AlignTrace& t, bool has) {
    has = has && traceUsable(t); // khong ghi vet hong thanh preset dung duoc
    out += key + "Has=" + (has ? "1" : "0") + "\n";
    if (!has) return;
    out += key + "Name=" + t.name.replace("\n", " ") + "\n";
    out += key + "Hz=" + csvOf(t.frame.centerHz, 3) + "\n";
    out += key + "Mag=" + csvOf(t.frame.magDb, 3) + "\n";
    out += key + "Phase=" + csvOf(t.frame.phaseDeg, 3) + "\n";
    out += key + "Coh=" + csvOf(t.frame.coherence, 4) + "\n";
}
bool readTrace(const juce::StringPairArray& kv, const juce::String& key,
               AlignTrace& t, bool& has) {
    has = kv.getValue(key + "Has", "0") == "1";
    if (!has) return true;
    t.name = kv.getValue(key + "Name", key);
    t.frame.centerHz = parseCsv(kv.getValue(key + "Hz", ""));
    t.frame.magDb = parseCsv(kv.getValue(key + "Mag", ""));
    t.frame.phaseDeg = parseCsv(kv.getValue(key + "Phase", ""));
    t.frame.coherence = parseCsv(kv.getValue(key + "Coh", ""));
    t.frame.valid = true; // tam de traceUsable kiem toan bo noi dung
    t.frame.valid = traceUsable(t);
    has = t.frame.valid;
    return t.frame.valid;
}
} // namespace

juce::String alignSessionSerialize(const std::vector<AlignPosition>& positions,
                                   const AlignConfig& cfgIn) {
    const AlignConfig cfg = configUsable(cfgIn) ? cfgIn : AlignConfig{};
    juce::String out = "MakeNoise GiaoThoa preset v1\n";
    out += "fLow=" + juce::String(cfg.fLow, 2) + "\n";
    out += "fHigh=" + juce::String(cfg.fHigh, 2) + "\n";
    out += "tempC=" + juce::String(cfg.tempC, 2) + "\n";
    out += "slope=" + juce::String(cfg.slopeDbOct) + "\n";
    out += "customBand=" + juce::String(cfg.customBand ? 1 : 0) + "\n";
    out += "bandLow=" + juce::String(cfg.bandLowHz, 2) + "\n";
    out += "bandHigh=" + juce::String(cfg.bandHighHz, 2) + "\n";
    const size_t count = std::min<size_t>(positions.size(), 4);
    out += "positions=" + juce::String((int)count) + "\n";
    for (size_t i = 0; i < count; ++i) {
        const juce::String p = "pos" + juce::String((int)i) + "_";
        out += p + "name=" + positions[i].name.replace("\n", " ") + "\n";
        writeTrace(out, p + "full", positions[i].full, positions[i].hasFull);
        writeTrace(out, p + "sub", positions[i].sub, positions[i].hasSub);
        writeTrace(out, p + "total", positions[i].total, positions[i].hasTotal);
    }
    return out;
}
bool alignSessionParse(const juce::String& text,
                       std::vector<AlignPosition>& positions, AlignConfig& cfg) {
    if (!text.startsWith("MakeNoise GiaoThoa preset")) return false;
    juce::StringPairArray kv;
    for (auto& line : juce::StringArray::fromLines(text)) {
        const int eq = line.indexOfChar('=');
        if (eq > 0) kv.set(line.substring(0, eq), line.substring(eq + 1));
    }
    cfg.fLow = juce::jlimit(20.0, 500.0, kv.getValue("fLow", "40").getDoubleValue());
    cfg.fHigh = juce::jlimit(cfg.fLow + 10.0, 1000.0, kv.getValue("fHigh", "250").getDoubleValue());
    cfg.tempC = juce::jlimit(-10.0, 50.0, kv.getValue("tempC", "25").getDoubleValue());
    cfg.slopeDbOct = kv.getValue("slope", "24").getIntValue();
    cfg.customBand = kv.getValue("customBand", "0") == "1";
    cfg.bandLowHz = juce::jlimit(20.0, 19000.0, kv.getValue("bandLow", "80").getDoubleValue());
    cfg.bandHighHz = juce::jlimit(cfg.bandLowHz * 1.05, 20000.0,
                                  kv.getValue("bandHigh", "160").getDoubleValue());
    if (!configUsable(cfg)) cfg = AlignConfig{};
    const int count = juce::jlimit(0, 4, kv.getValue("positions", "0").getIntValue());
    std::vector<AlignPosition> parsed;
    for (int i = 0; i < count; ++i) {
        const juce::String p = "pos" + juce::String(i) + "_";
        AlignPosition pos;
        pos.name = kv.getValue(p + "name", U("Vị trí ") + juce::String(i + 1));
        if (!readTrace(kv, p + "full", pos.full, pos.hasFull)) return false;
        if (!readTrace(kv, p + "sub", pos.sub, pos.hasSub)) return false;
        if (!readTrace(kv, p + "total", pos.total, pos.hasTotal)) return false;
        parsed.push_back(pos);
    }
    positions = parsed;
    return true;
}
juce::String feedbackNotchCsv(const std::vector<FeedbackMark>& marks) {
    juce::String out = "hz,level_dbfs,prominence_db,notch_gain_db,notch_q,ring_out,confidence\n";
    for (auto& m : marks) {
        // Chi xuat dau do con trong hold; dau cu/duoi -18 khong vao CSV.
        if (!m.redAlert || !feedbackIsRed(m.levelDb)
            || !finiteIn(m.sinceSeenSec, 0.0, kFeedbackHoldSec + 1e-9)
            || !finiteIn(m.hz, 1.0, 100000.0)
            || !finiteIn(m.levelDb, -240.0, 240.0)
            || !finiteIn(m.prominenceDb, 0.0, 240.0)
            || !finiteIn(m.notchGainDb, -24.0, 0.0)
            || !finiteIn(m.notchQ, 0.1, 100.0)
            || !finiteIn(m.confidence, 0.0, 1.0)) continue;
        out += juce::String(m.hz, 1) + "," + juce::String(m.levelDb, 1) + ","
             + juce::String(m.prominenceDb, 1) + "," + juce::String(m.notchGainDb, 1)
             + "," + juce::String(m.notchQ, 1) + "," + (m.ringOut ? "1" : "0")
             + "," + juce::String(m.confidence, 2) + "\n";
    }
    return out;
}
juce::String alignReport(const AlignSessionResult& r, const AlignConfig& cfg,
                         const XoverResult* xover,
                         const std::vector<FeedbackMark>& marks,
                         const SmartSumResult* smartSum) {
    juce::String out = U("MAKE NOISE — BÁO CÁO GIAO THOA SUB–FULL\n");
    out += U("Chỉ đề xuất nhập tay DSP. Không tự mute/ghi DSP/cắt audio. Đo lại Tổng sau khi nhập.\n");
    const double repTempC = finiteIn(cfg.tempC, -40.0, 60.0) ? cfg.tempC : 25.0;
    out += U("Nhiệt độ ") + juce::String(repTempC, 1) + U("°C, vận tốc âm ")
         + juce::String(speedOfSound(repTempC), 2) + " m/s\n";
    auto appendSmartSumReport = [&]() {
        if (!smartSum) return;
        out += U("PREDICTED SUM / SMART SUM (C++):\n");
        if (!smartSum->valid || !smartSumReliable(*smartSum)) {
            out += U("- A/B bị chặn: không tạo/hiện phương án, đường A/B, Copy, áp ảo, khuyến nghị hay delay để nhập DSP khi thiếu dữ liệu/Coherence yếu/vùng giao không tin cậy.\n");
            if (smartSum->error.isNotEmpty())
                out += U("- Lý do: ") + smartSum->error + "\n";
            out += U("- Vị trí mic dùng: ")
                 + juce::String(smartSum->positionsUsed) + "/4";
            if (!smartSum->positionNames.isEmpty())
                out += " (" + smartSum->positionNames.joinIntoString(", ") + ")";
            auto pct = [](double v) {
                return finiteIn(v, 0.0, 100.0) ? v : 0.0;
            };
            out += U("; Coherence hình học trung bình ")
                 + juce::String(pct(smartSum->meanCoherencePct), 0)
                 + U("%, độ phủ điểm ≥50% ")
                 + juce::String(pct(smartSum->coveragePct), 0)
                 + U("%, độ tin cậy ")
                 + juce::String(pct(smartSum->confidencePct), 0)
                 + U("% (cần ≥50%/≥50%/≥35% và vùng giao tin cậy). Đo lại gần hơn/ít ồn hơn hoặc chọn dải khác.\n");
            return;
        }
        auto candLine = [&](const juce::String& name,
                            const SmartSumCandidate& c) {
            return U("- Smart Sum ") + name + ": delay " + c.speakerToDelay
                 + " " + juce::String(c.delayMs, 2) + " ms = "
                 + juce::String(c.delayMetres, 3) + " m, "
                 + (c.invertSub ? U("đảo cực vết 2") : U("giữ cực tính"))
                 + U(", Match ") + juce::String(c.matchPct, 0)
                 + U("%, RMS ΔPhase ") + juce::String(c.rmsPhaseDeg, 0)
                 + U("°, SUM dự đoán ")
                 + (c.sumGainDb >= 0 ? "+" : "")
                 + juce::String(c.sumGainDb, 1)
                 + U(" dB, độ tin cậy ")
                 + juce::String(c.confidencePct, 0) + "%\n";
        };
        out += U("- Vùng giao ") + juce::String(smartSum->bandLowHz, 0)
             + "-" + juce::String(smartSum->bandHighHz, 0) + " Hz ("
             + (smartSum->autoBand
                    ? U("tự nhận theo magnitude + Coherence")
                    : U("dải chọn tay"))
             + U("), điểm giao ") + juce::String(smartSum->crossoverHz, 0)
             + U(" Hz, phán quyết hiện tại: ") + smartSum->verdictText
             + U(", Match ") + juce::String(smartSum->currentMatchPct, 0)
             + U("%, RMS ΔPhase ")
             + juce::String(smartSum->currentRmsPhaseDeg, 0)
             + U("°, SUM hiện tại ")
             + (smartSum->currentSumGainDb >= 0 ? "+" : "")
             + juce::String(smartSum->currentSumGainDb, 1) + " dB\n";
        out += U("- Vị trí mic dùng: ")
             + juce::String(smartSum->positionsUsed) + "/4 ("
             + smartSum->positionNames.joinIntoString(", ") + ")"
             + (smartSum->duplicatesIgnored
                    ? U(", bỏ ") + juce::String(smartSum->duplicatesIgnored)
                      + U(" vị trí trùng nội dung") : juce::String())
             + (smartSum->overLimitIgnored
                    ? U(", bỏ ") + juce::String(smartSum->overLimitIgnored)
                      + U(" vị trí vượt tối đa 4 mic") : juce::String())
             + U("; Coherence hình học trung bình ")
             + juce::String(smartSum->meanCoherencePct, 0)
             + U("%, độ phủ điểm ≥50% ")
             + juce::String(smartSum->coveragePct, 0)
             + U("%, độ tin cậy ")
             + juce::String(smartSum->confidencePct, 0) + "%\n";
        if (smartSum->autoBand)
            out += U("- Sàn magnitude vùng tự nhận: đỉnh quét ")
                 + juce::String(smartSum->autoBandPeakDb, 1)
                 + U(" dB, chỉ xét điểm mạnh hơn ≥ ")
                 + juce::String(smartSum->autoBandFloorDb, 1)
                 + U(" dB (đỉnh −24 dB), tránh vùng quá yếu.\n");
        out += candLine(U("A (giữ cực)"), smartSum->keepPolarity);
        out += candLine(U("B (đảo cực vết 2)"), smartSum->invertSub);
        out += U("- Khuyến nghị: phương án ")
             + (smartSum->recommendInvert ? "B" : "A")
             + U(" (quét delay 0-12 ms, ưu tiên tổng delay nhỏ; "
                 "Match = % điểm ΔPhase ≤30°). Chỉ nhập tay DSP, đo lại Tổng.\n");
    };
    if (!r.valid) {
        out += U("Chưa phân tích được: ") + r.error + "\n";
        appendSmartSumReport();
        return out;
    }
    for (size_t i = 0; i < r.perPosition.size(); ++i) {
        auto& p = r.perPosition[i];
        out += U("Vị trí ") + juce::String((int)i + 1) + ": ";
        if (!p.valid || !finiteIn(p.crossoverHz, 1.0, 100000.0)
            || !finiteIn(p.phaseDiffDeg, -180.0, 180.0)
            || !finiteIn(p.cohFull, 0.0, 1.0) || !finiteIn(p.cohSub, 0.0, 1.0)
            || !finiteIn(p.scoreBeforeDb, -240.0, 240.0)
            || !finiteIn(p.scoreAfterDb, -240.0, 240.0)) {
            out += (p.error.isNotEmpty() ? p.error
                    : U("Dữ liệu không hợp lệ, không tạo delay")) + "\n";
            continue;
        }
        out += U("giao ") + juce::String(p.crossoverHz, 1) + " Hz"
             + (p.crossingFound ? "" : U(" (gần nhất, chưa giao)"))
             + U(", lệch pha ") + juce::String(p.phaseDiffDeg, 0) + U("°, Coherence Full/Sub ")
             + juce::String(p.cohFull * 100, 0) + "%/" + juce::String(p.cohSub * 100, 0)
             + U("%, điểm cộng hưởng ") + juce::String(p.scoreBeforeDb, 2)
             + " -> " + juce::String(p.scoreAfterDb, 2) + " dB";
        if (p.hasMeasuredTotal && finiteIn(p.measuredTotalAtFcDb, -240.0, 240.0)
            && finiteIn(p.totalAtFcBeforeDb, -240.0, 240.0))
            out += U(", Tổng đo thật tại điểm giao ") + juce::String(p.measuredTotalAtFcDb, 1)
                 + U(" dB (dự đoán trước ") + juce::String(p.totalAtFcBeforeDb, 1) + " dB)";
        out += "\n";
    }
    auto& c = r.consensus;
    if (!finiteIn(c.delayMs, 0.0, 50.0) || !finiteIn(c.delayMetres, 0.0, 20.0)
        || !finiteIn(c.addedDelaySubMs, -50.0, 50.0)
        || !finiteIn(c.bandLowHz, 1.0, 100000.0)
        || !finiteIn(c.bandHighHz, c.bandLowHz, 100000.0)
        || !finiteIn(c.phaseBeforeDeg, 0.0, 180.0)
        || !finiteIn(c.phaseAfterDeg, 0.0, 180.0)
        || !finiteIn(c.matchBeforePct, 0.0, 100.0)
        || !finiteIn(c.matchAfterPct, 0.0, 100.0)
        || !finiteIn(c.confidencePct, 0.0, 100.0)
        || !finiteIn(c.sumGainDb, -240.0, 240.0)
        || !finiteIn(c.gainTrimSubDb, -6.0, 6.0)
        || c.speakerToDelay.isEmpty()) {
        out += U("ĐỀ XUẤT CHUNG BỊ CHẶN: dữ liệu không hợp lệ, không hiện delay để nhập DSP.\n");
        appendSmartSumReport();
        return out;
    }
    out += U("ĐỀ XUẤT CHUNG (") + juce::String(r.positionsUsed) + U(" vị trí mic, ưu tiên delay nhỏ):\n");
    out += U("- Delay ") + c.speakerToDelay + " " + juce::String(c.delayMs, 2)
         + " ms = " + juce::String(c.delayMetres, 3) + " m\n";
    out += U("- Đảo cực Sub: ") + (c.invertSub ? U("CÓ") : U("không")) + "\n";
    out += U("- Cân gain Sub tại điểm giao: ") + juce::String(c.gainTrimSubDb, 1) + " dB\n";
    out += U("- Dải đã tính: ") + juce::String(c.bandLowHz, 0) + "-"
         + juce::String(c.bandHighHz, 0) + U(" Hz, lệch pha ")
         + juce::String(c.phaseBeforeDeg, 0) + U("° -> ") + juce::String(c.phaseAfterDeg, 0)
         + U("°, Match ") + juce::String(c.matchBeforePct, 0) + "% -> "
         + juce::String(c.matchAfterPct, 0) + U("%, độ tin cậy ")
         + juce::String(c.confidencePct, 0) + U("%, SUM dự đoán ")
         + (c.sumGainDb >= 0 ? "+" : "") + juce::String(c.sumGainDb, 1)
         + U(" dB so với vết mạnh hơn\n");
    out += U("- Định nghĩa: Match % = 100×(1 − lệch pha trung bình trọng số/180); "
             "độ tin cậy % = 100×[trung bình sqrt(Coh1×Coh2) trên điểm dùng]"
             "×[điểm dùng/(61×số vị trí dùng)]. Metrics trên là ở delay tối ưu đã chốt, "
             "không phải slider xem trước.\n");
    if (c.hasMeasuredTotal && finiteIn(c.verifyDelayMs, -50.0, 50.0)
        && finiteIn(c.verifyRmsDb, 0.0, 480.0)
        && finiteIn(c.verifyMeanDb, -480.0, 480.0))
        out += U("- Kiểm chứng sau nhập DSP (delay đã chốt ")
             + juce::String(c.verifyDelayMs, 2) + U(" ms thêm vào vết 2")
             + (c.verifyInvert ? U(", đảo cực vết 2") : U(", giữ cực tính"))
             + U("): Tổng thật lệch dự đoán RMS ")
             + juce::String(c.verifyRmsDb, 2) + U(" dB, trung bình ")
             + juce::String(c.verifyMeanDb, 2) + U(" dB -> ")
             + (c.verifyPass ? U("ĐẠT") : U("CHƯA ĐẠT, kiểm tra delay/cực tính/gain rồi đo lại"))
             + "\n";
    for (auto& w : c.warnings) out += U("- Cảnh báo: ") + w + "\n";
    if (xover && xover->valid && finiteIn(xover->fcHz, 60.0, 160.0)
        && finiteIn(xover->addedDelaySubMs, -10.0, 10.0)
        && finiteIn(xover->flatRmsDb, 0.0, 480.0)) {
        out += U("AUTO X-OVER: điểm cắt ") + juce::String(xover->fcHz, 0) + " Hz, "
             + xover->filterName + U(" (Full thông cao, Sub thông thấp), delay thêm Sub ")
             + juce::String(xover->addedDelaySubMs, 2) + " ms"
             + (xover->invertSub ? U(", đảo cực Sub") : "")
             + U(", phẳng RMS vùng giao ") + juce::String(xover->flatRmsDb, 2) + " dB\n";
        out += U("Định nghĩa slope/Q của DSP thật có thể khác mô hình, đo lại sau khi nhập.\n");
    }
    appendSmartSumReport();
    if (!marks.empty()) {
        out += U("CHỐNG HÚ (notch đề xuất nhập tay, không tự cắt):\n");
        out += feedbackNotchCsv(marks);
    }
    return out;
}


bool sameAlignTraceContent(const AlignTrace& a, const AlignTrace& b) {
    return sameTraceContent(a, b);
}
AlignTrace averageAlignTraces(const std::vector<AlignTrace>& traces,
                              const juce::String& name) {
    AlignTrace out; out.name = name;
    std::vector<const AlignTrace*> usable;
    double lo = 20.0, hi = 20000.0;
    for (auto& t : traces) {
        if (!traceUsable(t)) continue;
        bool duplicate = false;
        for (auto* u : usable) if (sameTraceContent(t, *u)) { duplicate = true; break; }
        if (duplicate) continue; // vet trung noi dung chi tinh mot lan
        if (usable.size() >= 4) continue; // AVG toi da 4 vet phan biet
        usable.push_back(&t);
        lo = std::max(lo, t.frame.centerHz.front());
        hi = std::min(hi, t.frame.centerHz.back());
    }
    if (usable.size() < 2 || hi <= lo * 1.1) return out;
    out.frame.valid = true;
    for (int i = 0; i <= 120; ++i) {
        const double hz = lo * std::pow(hi / lo, i / 120.0);
        Cpx sum(0.0, 0.0); double wSum = 0, cohSum = 0;
        for (auto* t : usable) {
            Cpx v; double coh = 0;
            if (!interpTrace(t->frame, hz, v, coh)) continue;
            const double w = std::max(0.05, coh);
            sum += v * w; wSum += w; cohSum += coh;
        }
        if (!std::isfinite(wSum) || wSum <= 0 || !std::isfinite(cohSum))
            continue;
        const Cpx avg = sum / wSum;
        const double avgDb = 20.0 * std::log10(std::max(1e-12, std::abs(avg)));
        const double avgCoh = cohSum / (double)usable.size();
        if (!finiteIn(avgDb, -240.0, 240.0) || !finiteIn(avgCoh, 0.0, 1.0))
            continue;
        out.frame.centerHz.push_back(hz);
        out.frame.magDb.push_back(avgDb);
        out.frame.phaseDeg.push_back(wrapDeg(std::arg(avg) * 180.0 / PI));
        out.frame.coherence.push_back(avgCoh);
    }
    out.frame.valid = traceUsable(out);
    if (!out.frame.valid) out.frame = TFFrame{};
    return out;
}

// --- Selftest golden ---
namespace {
TFFrame synthTrace(const std::function<double(double)>& magFn,
                   const std::function<double(double)>& phaseFn) {
    TFFrame f; f.valid = true;
    for (int i = 0; i <= 60; ++i) {
        const double hz = 20.0 * std::pow(1000.0, i / 60.0);
        f.centerHz.push_back(hz);
        f.magDb.push_back(magFn(hz));
        f.phaseDeg.push_back(wrapDeg(phaseFn(hz)));
        f.coherence.push_back(0.95);
    }
    return f;
}
} // namespace

// ---- X-over mo phong v0634: port SzXover (Optimize2) ----
namespace {
std::vector<double> xoverCoeffs(int code,int& order,int& family){
 family=code/100; int slope=code%100; order=slope/6;
 if(family==1||family==0){ int n=(family==0)?order/2:order;
  if(n<=1) return {1.0,1.0};
  if(n==2) return {1.0,1.41421356,1.0};
  if(n==3) return {1.0,2.0,2.0,1.0};
  if(n==4) return {1.0,2.61312593,3.41421356,2.61312593,1.0};
  return {1.0,5.1258309,13.13707118,21.84615097,25.68835593,21.84615097,13.13707118,5.1258309,1.0}; }
 if(order<=2) return {1.0,1.36165482,0.61803461};
 if(order==3) return {1.0,1.75566916,1.23294968,0.36077529};
 return {1.0,2.11390484,1.91511157,0.89963636,0.19017457};
}
double wrapDeg(double d){ while(d>180.0)d-=360.0; while(d<=-180.0)d+=360.0; return d; }
struct CandRow{ double f,a1,a2,dphase,w; };
bool evalCand(const std::vector<std::vector<XoverSimRow>>& data,
 double fcT,double fcS,int codeT,int codeS,
 int curT,double curFcT,int curS,double curFcS,XoverSimOption& out){
 const double pi=3.14159265358979323846;
 double fcRef=std::sqrt(fcT*fcS), lo=fcRef/1.41421356, hi=fcRef*1.41421356;
 int nSet=(int)data.size();
 std::vector<std::vector<CandRow>> sets(nSet);
 double cohSum=0,protect=0; int cohCnt=0;
 for(int si=0;si<nSet;si++){
  double topHi=0,topHiW=0,subLo=0,subLoW=0,tAt=0,sAt=0; int nAt=0;
  for(auto&r:data[si]){
   if(r.f>=180&&r.f<=250){ topHi+=std::pow(10.0,r.topMag/10.0); topHiW+=1; }
   if(r.f>=40&&r.f<=55){ subLo+=std::pow(10.0,r.subMag/10.0); subLoW+=1; }
   if(std::abs(std::log2(r.f/fcRef))<0.25){ tAt+=r.topMag; sAt+=r.subMag; nAt++; }
   if(r.f<lo||r.f>hi) continue;
   auto hf=xoverFilterResponse(r.f,fcT,codeT,true);
   auto lf=xoverFilterResponse(r.f,fcS,codeS,false);
   auto ch=xoverFilterResponse(r.f,curFcT,curT,true);
   auto cl=xoverFilterResponse(r.f,curFcS,curS,false);
   double coh=std::min(r.topCoh,r.subCoh);
   double a1=std::pow(10.0,(r.topMag-ch.first+hf.first)/20.0);
   double a2=std::pow(10.0,(r.subMag-cl.first+lf.first)/20.0);
   sets[si].push_back({r.f,a1,a2,
    wrapDeg((r.topPhase-ch.second+hf.second)-(r.subPhase-cl.second+lf.second)),
    std::max(coh,1.0)/100.0});
   cohSum+=coh; cohCnt++;
  }
  if(nAt>0&&topHiW>0){ double rel=tAt/nAt-10.0*std::log10(topHi/topHiW);
   if(rel<-12) protect+=(-12-rel)*((codeT%100)<=12?0.10:0.03)/nSet; }
  if(nAt>0&&subLoW>0){ double rel=sAt/nAt-10.0*std::log10(subLo/subLoW);
   if(rel<-12) protect+=(-12-rel)*0.03/nSet; }
 }
 for(auto&s:sets) if(s.size()<3) return false;
 if(cohCnt==0) return false;
 double cohAvg=cohSum/cohCnt;
 struct DelayRes{ double delay; int spk; bool flip; double score,rms,eq,worst; };
 std::vector<DelayRes> delays;
 std::vector<std::tuple<int,bool,double>> combos;
 for(int spk=0;spk<=1;spk++)for(int fl=0;fl<=1;fl++)for(int di=0;di<=50;di++)
  combos.push_back({spk,fl!=0,di*0.2});
 for(int pass=0;pass<=1;pass++){
  for(auto&combo:combos){
   int spk=std::get<0>(combo); bool flip=std::get<1>(combo); double delay=std::get<2>(combo);
   double rmsSum=0,worst=0,phaseNum=0,phaseDen=0;
   for(int si=0;si<nSet;si++){
    double wSum=0,mean=0;
    std::vector<double> sums(sets[si].size()),ws(sets[si].size());
    for(size_t r=0;r<sets[si].size();r++){
     auto&row=sets[si][r];
     double dd=row.dphase+(spk==0?-360.0*row.f*delay/1000.0:360.0*row.f*delay/1000.0)+(flip?180.0:0.0);
     double cosd=std::cos(dd*pi/180.0);
     double amp2=row.a1*row.a1+row.a2*row.a2+2.0*row.a1*row.a2*cosd;
     if(amp2<1e-24)amp2=1e-24;
     sums[r]=10.0*std::log10(amp2); ws[r]=row.w; wSum+=row.w; mean+=row.w*sums[r];
     phaseNum+=row.w*(1.0-cosd)/2.0; phaseDen+=row.w;
    }
    mean/=std::max(wSum,1e-9); double var=0;
    for(size_t r=0;r<sets[si].size();r++){ double d=sums[r]-mean; var+=ws[r]*d*d; }
    double rms=std::sqrt(var/std::max(wSum,1e-9));
    rmsSum+=rms; worst=std::max(worst,rms);
   }
   double rmsAvg=rmsSum/nSet;
   double eq=phaseDen>0?std::acos(std::max(-1.0,std::min(1.0,
     1.0-2.0*std::max(0.0,std::min(1.0,phaseNum/phaseDen)))))*180.0/pi:180.0;
   double score=rmsAvg+0.02*eq+0.15*std::abs(std::log2(fcRef/100.0))
     +0.05*std::abs(std::log2(fcT/fcS))+std::max(0.0,80.0-cohAvg)*0.01+protect;
   delays.push_back({delay,spk,flip,score,rmsAvg,eq,worst});
  }
  if(pass==0){
   combos.clear();
   for(int spk=0;spk<=1;spk++)for(int fl=0;fl<=1;fl++){
    double bd=0,bs=1e18;
    for(auto&d:delays) if(d.spk==spk&&d.flip==(fl!=0)&&d.score<bs){bs=d.score;bd=d.delay;}
    for(int k=-9;k<=9;k++){ double nd=std::round((bd+k*0.02)*100.0)/100.0;
     if(nd>=0&&nd<=10) combos.push_back({spk,fl!=0,nd}); }
   }
  }
 }
 double best=1e18; for(auto&d:delays) best=std::min(best,d.score);
 const DelayRes* chosen=nullptr;
 for(auto&d:delays) if(d.score<=best+0.01){
  if(!chosen||d.delay<chosen->delay-1e-9
     ||(std::abs(d.delay-chosen->delay)<1e-9&&!d.flip&&chosen->flip)) chosen=&d; }
 if(!chosen) return false;
 out.fcTop=fcT; out.fcSub=fcS; out.codeTop=codeT; out.codeSub=codeS;
 out.delayMs=chosen->delay; out.speaker=chosen->spk; out.flip=chosen->flip;
 out.score=chosen->score; out.rmsDb=chosen->rms; out.eqDeg=chosen->eq;
 out.coh=cohAvg; out.worstRms=chosen->worst;
 return true;
}
} // namespace
std::pair<double,double> xoverFilterResponse(double f,double fc,int code,bool highPass){
 if(code<=0||fc<=0||!std::isfinite(f)||f<=0) return {0.0,0.0};
 int order=0,family=0; auto c=xoverCoeffs(code,order,family);
 double x=f/fc,dr=0,di=0,pr=1,pi2=0;
 for(size_t k=0;k<c.size();k++){
  double ck=(highPass&&family==2)?c[c.size()-1-k]:c[k];
  dr+=ck*pr; di+=ck*pi2;
  double nr=-pi2*x,ni=pr*x; pr=nr; pi2=ni;
 }
 if(family==0){ double dr2=dr*dr-di*di,di2=2*dr*di; dr=dr2; di=di2; }
 double nr,ni;
 if(highPass){ double ar=(family==2?1.0:c.back()),ai=0;
  for(int k=0;k<order;k++){ double t=-ai*x; ai=ar*x; ar=t; } nr=ar; ni=ai; }
 else { nr=(family==0?1.0:c[0]); ni=0; }
 double den=std::max(dr*dr+di*di,1e-18);
 double hr=(nr*dr+ni*di)/den, hi=(ni*dr-nr*di)/den;
 double amp=std::max(std::sqrt(hr*hr+hi*hi),1e-9);
 return {20.0*std::log10(amp),std::atan2(hi,hr)*180.0/3.14159265358979323846};
}
std::vector<XoverSimOption> xoverOptimize(
 const std::vector<std::vector<XoverSimRow>>& datasets,
 int curTop,double curFcTop,int curSub,double curFcSub){
 std::vector<XoverSimOption> cands;
 if(datasets.empty()) return cands;
 const int codes[]={12,24,48,112,118,124,148,212,218,224};
 for(int fc=50;fc<=200;fc+=5) for(int code:codes){
  XoverSimOption o;
  if(evalCand(datasets,fc,fc,code,code,curTop,curFcTop,curSub,curFcSub,o))
   cands.push_back(o);
 }
 auto byScore=[](const XoverSimOption&a,const XoverSimOption&b){return a.score<b.score;};
 std::sort(cands.begin(),cands.end(),byScore);
 std::vector<XoverSimOption> refined=cands;
 size_t take=std::min<size_t>(5,cands.size());
 for(size_t i=0;i<take;i++){
  auto b0=cands[i];
  for(int dT:{-10,-5,0,5,10})for(int dS:{-10,-5,0,5,10}){
   if(dT==0&&dS==0)continue;
   double fcT=std::max(40.0,std::min(220.0,b0.fcTop+dT));
   double fcS=std::max(40.0,std::min(220.0,b0.fcSub+dS));
   XoverSimOption o;
   if(evalCand(datasets,fcT,fcS,b0.codeTop,b0.codeSub,curTop,curFcTop,curSub,curFcSub,o))
    refined.push_back(o);
  }
  for(int codeT:codes)for(int codeS:codes){
   if(codeT==b0.codeTop&&codeS==b0.codeSub)continue;
   if(std::abs((codeT%100)-(b0.codeTop%100))>12)continue;
   if(std::abs((codeS%100)-(b0.codeSub%100))>12)continue;
   if(codeT/100!=b0.codeTop/100&&codeS/100!=b0.codeSub/100)continue;
   XoverSimOption o;
   if(evalCand(datasets,b0.fcTop,b0.fcSub,codeT,codeS,curTop,curFcTop,curSub,curFcSub,o))
    refined.push_back(o);
  }
 }
 std::sort(refined.begin(),refined.end(),byScore);
 std::vector<XoverSimOption> picked;
 for(auto&c:refined){
  bool near=false;
  for(auto&q:picked) if(std::abs(c.fcTop-q.fcTop)<10&&std::abs(c.fcSub-q.fcSub)<10
     &&c.codeTop==q.codeTop&&c.codeSub==q.codeSub) near=true;
  if(!near)picked.push_back(c);
  if(picked.size()>=5)break;
 }
 if(picked.size()<5) for(auto&c:refined){
  bool dup=false; for(auto&q:picked) if(&c==&q)dup=true;
  if(!dup)picked.push_back(c);
  if(picked.size()>=5)break;
 }
 return picked;
}


std::vector<Xover3Option> xoverOptimize3(const std::vector<Xover3Row>& rows){
 std::vector<Xover3Option> cand;
 int n=(int)rows.size(); if(n<10) return cand;
 const double pi=3.14159265358979323846;
 const double fcLows[]={60,70,80,90,100,110,120,130,140,150,160};
 const double fcHighs[]={1000,1250,1600,2000,2500,3150,4000};
 const int codes[]={12,24,48};
 std::vector<double> ampS(n),ampM(n),ampT(n),phS(n),phM(n),phT(n),wt(n),fr(n);
 for(int i=0;i<n;i++){ fr[i]=rows[i].f;
  wt[i]=std::max(0.02,std::min(rows[i].subC,std::min(rows[i].midC,rows[i].topC))/100.0); }
 auto fill=[&](double fcL,double fcH,int cL,int cH){
  for(int i=0;i<n;i++){ double f=fr[i]; auto&r=rows[i];
   auto ls=xoverFilterResponse(f,fcL,cL,false);
   auto hm=xoverFilterResponse(f,fcL,cL,true);
   auto lm=xoverFilterResponse(f,fcH,cH,false);
   auto ht=xoverFilterResponse(f,fcH,cH,true);
   ampS[i]=std::pow(10.0,(r.subM+ls.first)/20.0); phS[i]=(r.subP+ls.second)*pi/180.0;
   ampM[i]=std::pow(10.0,(r.midM+hm.first+lm.first)/20.0);
   phM[i]=(r.midP+hm.second+lm.second)*pi/180.0;
   ampT[i]=std::pow(10.0,(r.topM+ht.first)/20.0); phT[i]=(r.topP+ht.second)*pi/180.0; } };
 auto score3=[&](double dM,double dT,bool fm,bool ft){
  double sw=0,sm=0; std::vector<double> db(n);
  for(int i=0;i<n;i++){
   double aM=phM[i]-2*pi*fr[i]*dM/1000.0+(fm?pi:0);
   double aT=phT[i]-2*pi*fr[i]*dT/1000.0+(ft?pi:0);
   double re=ampS[i]*std::cos(phS[i])+ampM[i]*std::cos(aM)+ampT[i]*std::cos(aT);
   double im=ampS[i]*std::sin(phS[i])+ampM[i]*std::sin(aM)+ampT[i]*std::sin(aT);
   db[i]=20*std::log10(std::max(1e-9,std::sqrt(re*re+im*im)));
   sw+=wt[i]; sm+=wt[i]*db[i]; }
  double mean=sm/sw,acc=0;
  for(int i=0;i<n;i++){ double d=db[i]-mean; acc+=wt[i]*d*d; }
  return std::sqrt(acc/sw); };
 for(double fcL:fcLows)for(double fcH:fcHighs)for(int cL:codes)for(int cH:codes){
  fill(fcL,fcH,cL,cH);
  for(int fm=0;fm<2;fm++)for(int ft=0;ft<2;ft++)
  for(double dM=0;dM<=4.001;dM+=1.0)for(double dT=0;dT<=4.001;dT+=1.0){
   double rms=score3(dM,dT,fm!=0,ft!=0);
   cand.push_back({fcL,fcH,cL,cH,dM,dT,fm!=0,ft!=0,rms,rms+0.02*(dM+dT)});
  }
 }
 std::sort(cand.begin(),cand.end(),
  [](const Xover3Option&a,const Xover3Option&b){return a.score<b.score;});
 if(!cand.empty()){
  auto&b=cand[0]; fill(b.fcLow,b.fcHigh,b.codeLow,b.codeHigh);
  double bestR=b.rmsDb,bestDM=b.delayMidMs,bestDT=b.delayTopMs;
  for(double dM=std::max(0.0,b.delayMidMs-0.9);dM<=b.delayMidMs+0.901;dM+=0.1)
  for(double dT=std::max(0.0,b.delayTopMs-0.9);dT<=b.delayTopMs+0.901;dT+=0.1){
   double rms=score3(dM,dT,b.flipMid,b.flipTop);
   if(rms<bestR){bestR=rms;bestDM=dM;bestDT=dT;} }
  b.delayMidMs=bestDM; b.delayTopMs=bestDT; b.rmsDb=bestR;
  b.score=bestR+0.02*(bestDM+bestDT);
 }
 if(cand.size()>5)cand.resize(5);
 return cand;
}
double xoverManualRms(const std::vector<XoverSimRow>& rows,
 int codeTop,double fcTop,int codeSub,double fcSub,
 int curTop,double curFcTop,int curSub,double curFcSub,
 double delayMs,int speaker,bool flip){
 double fcRef=std::sqrt(std::max(1.0,fcTop)*std::max(1.0,fcSub));
 double lo=fcRef/1.41421356,hi=fcRef*1.41421356;
 double sw=0,sm=0; std::vector<std::pair<double,double>> dbw;
 const double pi=3.14159265358979323846;
 for(auto&r:rows){
  if(r.f<lo||r.f>hi)continue;
  auto hf=xoverFilterResponse(r.f,fcTop,codeTop,true);
  auto lf=xoverFilterResponse(r.f,fcSub,codeSub,false);
  auto ch=xoverFilterResponse(r.f,curFcTop,curTop,true);
  auto cl=xoverFilterResponse(r.f,curFcSub,curSub,false);
  double a1=std::pow(10.0,(r.topMag-ch.first+hf.first)/20.0);
  double a2=std::pow(10.0,(r.subMag-cl.first+lf.first)/20.0);
  double p1=(r.topPhase-ch.second+hf.second)*pi/180.0;
  double p2=(r.subPhase-cl.second+lf.second)*pi/180.0;
  if(speaker==0){ p1-=2*pi*r.f*delayMs/1000.0; if(flip)p1+=pi; }
  else { p2-=2*pi*r.f*delayMs/1000.0; if(flip)p2+=pi; }
  double re=a1*std::cos(p1)+a2*std::cos(p2);
  double im=a1*std::sin(p1)+a2*std::sin(p2);
  double db=20*std::log10(std::max(1e-9,std::sqrt(re*re+im*im)));
  double w=std::max(0.02,std::min(r.topCoh,r.subCoh)/100.0);
  dbw.push_back({db,w}); sw+=w; sm+=w*db;
 }
 if(dbw.size()<3||sw<=0)return -1.0;
 double mean=sm/sw,acc=0;
 for(auto&e:dbw){double d=e.first-mean;acc+=e.second*d*d;}
 return std::sqrt(acc/sw);
}

bool stage8SelfTest(juce::String& log) {
    bool ok = true;
    auto check = [&](bool cond, const juce::String& name) {
        log += (cond ? "PASS stage8 " : "FAIL stage8 ") + name + "\n";
        ok = ok && cond;
    };
    AlignConfig cfg;
    // Full thong cao tu nhien 100Hz, Sub thong thap 100Hz, Sub tre 3ms.
    auto fullMag = [](double hz) { return -12.0 * std::log2(std::max(1.0, 100.0 / hz)); };
    auto subMag = [](double hz) { return -12.0 * std::log2(std::max(1.0, hz / 100.0)); };
    AlignPosition pos; pos.name = U("Vị trí 1");
    pos.full = {"Full", synthTrace(fullMag, [](double) { return 0.0; })};
    pos.sub = {"Sub", synthTrace(subMag,
        [](double hz) { return -360.0 * hz * 0.003; })}; // tre 3ms
    pos.hasFull = pos.hasSub = true;
    auto r = analyzeAlignment(pos, cfg, 0, false, false);
    log += "GOLDEN giaothoa fc=" + juce::String(r.crossoverHz, 1)
         + "Hz phase=" + juce::String(r.phaseDiffDeg, 0)
         + " delay=" + r.speakerToDelay + " " + juce::String(r.delayMs, 2)
         + "ms score " + juce::String(r.scoreBeforeDb, 2) + "->"
         + juce::String(r.scoreAfterDb, 2) + "\n";
    check(r.valid && r.crossingFound && std::abs(r.crossoverHz - 100.0) < 8.0,
          U("điểm giao Full/Sub quanh 100Hz"));
    check(r.speakerToDelay == "Full" && std::abs(r.delayMs - 3.0) < 0.35 && !r.invertSub,
          U("Auto Phase: Sub trễ 3ms -> delay Full 3ms, ưu tiên delay nhỏ"));
    check(r.scoreAfterDb > r.scoreBeforeDb + 0.5 && r.scoreAfterDb > 1.5,
          U("điểm cộng hưởng vùng giao tăng sau delay tối ưu"));
    // Sub som 2.5ms -> delay Sub 2.5ms.
    AlignPosition pos2 = pos;
    pos2.sub = {"Sub", synthTrace(subMag,
        [](double hz) { return 360.0 * hz * 0.0025; })};
    auto r2 = analyzeAlignment(pos2, cfg, 0, false, false);
    check(r2.valid && r2.speakerToDelay == "Sub" && std::abs(r2.delayMs - 2.5) < 0.35,
          U("Auto Phase: Sub sớm 2.5ms -> delay Sub 2.5ms"));
    // Dao cuc: Sub nguoc pha -> goi y dao cuc, delay nho hon nua chu ky.
    AlignPosition pos3 = pos;
    pos3.sub = {"Sub", synthTrace(subMag, [](double) { return 180.0; })};
    auto r3 = analyzeAlignment(pos3, cfg, 0, false, false);
    check(r3.valid && r3.invertSub && r3.delayMs < 2.0,
          U("Auto Phase: ngược cực -> đảo cực Sub, không delay dài thay thế"));
    // 4 vi tri mic, delay chung quanh 3ms Full.
    std::vector<AlignPosition> session;
    const double lates[4] = {0.003, 0.0028, 0.0032, 0.003};
    for (int i = 0; i < 4; ++i) {
        AlignPosition p = pos;
        const double late = lates[i];
        p.name = U("Vị trí ") + juce::String(i + 1);
        p.sub = {"Sub", synthTrace(subMag,
            [late](double hz) { return -360.0 * hz * late; })};
        session.push_back(p);
    }
    auto sess = analyzeAlignSession(session, cfg);
    log += "GOLDEN session 4mic delay=" + sess.consensus.speakerToDelay + " "
         + juce::String(sess.consensus.delayMs, 2) + "ms\n";
    check(sess.valid && sess.positionsUsed == 4
          && sess.consensus.speakerToDelay == "Full"
          && std::abs(sess.consensus.delayMs - 3.0) < 0.4,
          U("4 vị trí mic: delay chung ưu tiên nhỏ"));
    // ms<->met theo nhiet do (v0625): 25C c=346.45, 3ms=1.039m.
    check(std::abs(delayMsToMetres(3.0, 25.0) - 1.039) < 0.005
          && std::abs(metresToDelayMs(delayMsToMetres(3.0, 25.0), 25.0) - 3.0) < 1e-6,
          U("Delay ms<->mét theo nhiệt độ"));
    // Auto X-over: Full/Sub tho phang, Sub tre 2ms -> fc trong 60-160,
    // slope hop le, delay bu quanh -2ms (delay Full).
    AlignPosition posX;
    posX.full = {"Full", synthTrace([](double) { return 0.0; },
                                    [](double) { return 0.0; })};
    posX.sub = {"Sub", synthTrace([](double) { return 0.0; },
        [](double hz) { return -360.0 * hz * 0.002; })};
    posX.hasFull = posX.hasSub = true;
    auto xo = autoCrossover(posX, cfg);
    log += "GOLDEN xover fc=" + juce::String(xo.fcHz, 0) + "Hz " + xo.filterName
         + " delaySub=" + juce::String(xo.addedDelaySubMs, 2)
         + "ms flat=" + juce::String(xo.flatRmsDb, 2) + "dB\n";
    check(xo.valid && xo.fcHz >= 60 && xo.fcHz <= 160
          && (xo.slopeDbOct == 12 || xo.slopeDbOct == 18 || xo.slopeDbOct == 24
              || xo.slopeDbOct == 36 || xo.slopeDbOct == 48)
          && std::abs(xo.addedDelaySubMs + 2.0) < 0.6,
          U("Auto X-over slope/điểm cắt + bù delay"));
    double magHp = 0, phHp = 0, magLp = 0, phLp = 0;
    crossoverResponse(100, 100, 24, true, magHp, phHp);
    crossoverResponse(100, 100, 24, false, magLp, phLp);
    check(std::abs(magHp + 6.02) < 0.3 && std::abs(magLp + 6.02) < 0.3,
          U("LR24 tại fc: Full/Sub cùng -6dB"));
    // Chong hu: dinh hep ben 0.7s -> notch; thoang qua 0.2s -> khong.
    auto specWithPeak = [](double peakDb, double baseDb) {
        SpectrumFrame f; f.valid = true;
        for (int i = 0; i <= 60; ++i) {
            const double hz = 20.0 * std::pow(1000.0, i / 60.0);
            f.centerHz.push_back(hz);
            f.bandDb.push_back(std::abs(std::log2(hz / 1000.0)) < 0.05 ? peakDb : baseDb);
            f.peakDb.push_back(f.bandDb.back());
        }
        return f;
    };
    FeedbackDetector det;
    for (int i = 0; i < 4; ++i) det.update(specWithPeak(-16, -50), 0.05); // 0.2s
    check(det.marks().empty(), U("chống hú: đỉnh thoáng qua chưa báo"));
    for (int i = 0; i < 12; ++i) det.update(specWithPeak(-16, -50), 0.05); // +0.6s
    log += "GOLDEN chonghu marks=" + juce::String((int)det.marks().size());
    if (!det.marks().empty())
        log += " hz=" + juce::String(det.marks()[0].hz, 0)
             + " notch=" + juce::String(det.marks()[0].notchGainDb, 1)
             + "dB Q=" + juce::String(det.marks()[0].notchQ, 0);
    log += "\n";
    check(det.marks().size() == 1 && std::abs(std::log2(det.marks()[0].hz / 1000.0)) < 0.1
          && det.marks()[0].notchGainDb <= -3.0 && det.marks()[0].notchQ >= 8.0,
          U("chống hú: đỉnh hẹp bền -> dấu Hz + notch đề xuất"));
    // Ring-out: nen sut 20dB, dinh chi sut 3dB.
    det.update(specWithPeak(-19 + 4, -70), 0.05); // dinh -15, van >=-18
    check(!det.marks().empty() && det.marks()[0].ringOut,
          U("chống hú: Ring-out khi nền sụt, đỉnh còn kéo dài"));
    // Hold 3s: mat dinh van giu dau/Hz, qua 3s moi tat.
    const double heldHz = det.marks().empty() ? 0.0 : det.marks()[0].hz;
    for (int i = 0; i < 59; ++i) det.update(specWithPeak(-70, -70), 0.05); // 2,95s
    check(det.marks().size() == 1 && det.marks()[0].hz == heldHz
              && det.marks()[0].redAlert,
          U("chống hú: mất đỉnh vẫn giữ đỏ + Hz trong 3s"));
    for (int i = 0; i < 3; ++i) det.update(specWithPeak(-70, -70), 0.05); // >3s
    check(det.marks().empty(), U("chống hú: quá 3s hết đỉnh thì tắt dấu đỏ"));
    // Nhac rong: dinh khong hep (lang gieng cung cao) -> khong bao.
    FeedbackDetector det2;
    SpectrumFrame broad; broad.valid = true;
    for (int i = 0; i <= 60; ++i) {
        const double hz = 20.0 * std::pow(1000.0, i / 60.0);
        broad.centerHz.push_back(hz);
        broad.bandDb.push_back(-12.0 - 6.0 * std::abs(std::log2(hz / 1000.0)));
        broad.peakDb.push_back(broad.bandDb.back());
    }
    for (int i = 0; i < 30; ++i) det2.update(broad, 0.05);
    check(det2.marks().empty(), U("chống hú: đỉnh rộng của nhạc không báo nhầm"));

    // Nhieu dinh hep ben cung luc + dinh ngat quang khong cong don.
    auto specWithPeaks = [](std::vector<double> peakHz) {
        SpectrumFrame f; f.valid = true;
        for (int i = 0; i <= 120; ++i) {
            const double hz = 20.0 * std::pow(1000.0, i / 120.0);
            double db = -55.0;
            for (double ph : peakHz)
                if (std::abs(std::log2(hz / ph)) < 0.03) db = -16.0;
            f.centerHz.push_back(hz); f.bandDb.push_back(db); f.peakDb.push_back(db);
        }
        return f;
    };
    FeedbackDetector detMulti;
    for (int i = 0; i < 11; ++i) detMulti.update(specWithPeaks({630.0, 2500.0}), 0.05);
    check(detMulti.marks().empty(), U("chống hú: 0,5s chưa đủ bền 0,6s"));
    for (int i = 0; i < 3; ++i) detMulti.update(specWithPeaks({630.0, 2500.0}), 0.05);
    check(detMulti.marks().size() == 2, U("chống hú: nhiều đỉnh bền cùng báo"));
    for (int i = 0; i < 59; ++i) detMulti.update(specWithPeaks({}), 0.05);
    check(detMulti.marks().size() == 2,
          U("chống hú: nhiều dấu cùng giữ Hz trong 3s"));
    for (int i = 0; i < 3; ++i) detMulti.update(specWithPeaks({}), 0.05);
    check(detMulti.marks().empty(), U("chống hú: nhiều dấu quá 3s thì tắt"));
    FeedbackDetector detBurst;
    for (int burst = 0; burst < 4; ++burst) {
        for (int i = 0; i < 4; ++i) detBurst.update(specWithPeaks({1000.0}), 0.05);
        for (int i = 0; i < 4; ++i) detBurst.update(specWithPeaks({}), 0.05);
    }
    check(detBurst.marks().empty(), U("chống hú: đỉnh ngắn lặp lại không cộng dồn"));
    // Bien nguong do Nguyen chot: -18,1 khong do; dung -18 va -17,9 do.
    for (double lvl : {-18.1, -18.0, -17.9}) {
        FeedbackDetector detEdge;
        for (int i = 0; i < 16; ++i) detEdge.update(specWithPeak(lvl, -50), 0.05);
        if (lvl < -18.0)
            check(detEdge.marks().empty(),
                  U("chống hú: -18,1 dB dưới ngưỡng, không báo đỏ giả"));
        else
            check(detEdge.marks().size() == 1 && detEdge.marks()[0].redAlert
                      && std::abs(detEdge.marks()[0].levelDb - lvl) < 1e-9,
                  lvl == -18.0 ? U("chống hú: đúng -18 dB báo đỏ")
                               : U("chống hú: -17,9 dB báo đỏ"));
        if (lvl == -18.0) {
            const double edgeHz = detEdge.marks()[0].hz;
            for (int i = 0; i < 59; ++i)
                detEdge.update(specWithPeak(-18.1, -50), 0.05); // 2,95s
            check(detEdge.marks().size() == 1
                      && detEdge.marks()[0].hz == edgeHz
                      && detEdge.marks()[0].levelDb == -18.0,
                  U("chống hú: tụt dưới -18 dB vẫn giữ đỏ + Hz 3s"));
            // Dinh moi phai ben lai du 0.6s moi cap nhat muc/hold;
            // mot khung thoang qua khong nhay notch (test rieng duoi).
            for (int i = 0; i < 14; ++i)
                detEdge.update(specWithPeak(-17.0, -50), 0.05);
            check(detEdge.marks().size() == 1
                      && detEdge.marks()[0].levelDb == -17.0
                      && detEdge.marks()[0].sinceSeenSec == 0.0,
                  U("chống hú: đỉnh bền mới cập nhật mức + tính lại hold 3s"));
            for (int i = 0; i < 59; ++i)
                detEdge.update(specWithPeak(-70, -50), 0.05);
            check(detEdge.marks().size() == 1,
                  U("chống hú: hold tính lại từ đỉnh mới, chưa tắt sớm"));
            for (int i = 0; i < 3; ++i)
                detEdge.update(specWithPeak(-70, -50), 0.05);
            check(detEdge.marks().empty(),
                  U("chống hú: quá 3s từ đỉnh mới thì tắt"));
        }
    }
    // Electro KHONG DAT: duoi -18/tieng rong khong gia han, mot dinh
    // mot dau, bien dt chat.
    {
        // Dinh hep tut xuong -18,1 van con do noi: khong cap nhat
        // Hz/muc, khong gia han, tat dung sau hold 3s.
        FeedbackDetector d;
        for (int i = 0; i < 16; ++i) d.update(specWithPeak(-16, -50), 0.05);
        const double hz0 = d.marks().empty() ? 0.0 : d.marks()[0].hz;
        for (int i = 0; i < 59; ++i) d.update(specWithPeak(-18.1, -50), 0.05);
        check(d.marks().size() == 1 && d.marks()[0].hz == hz0
                  && d.marks()[0].levelDb == -16.0,
              U("chống hú: đỉnh -18,1 dB không cập nhật/gia hạn dấu"));
        for (int i = 0; i < 2; ++i) d.update(specWithPeak(-18.1, -50), 0.05);
        check(d.marks().empty(),
              U("chống hú: đỉnh dưới -18 dB giữ dấu tối đa 3s rồi tắt"));
        // Tieng rong -12 dB (bang gan dau >=-18, khong dinh hep):
        // khong giu dau vo han.
        FeedbackDetector dBroad;
        for (int i = 0; i < 16; ++i) dBroad.update(specWithPeak(-16, -50), 0.05);
        SpectrumFrame loud; loud.valid = true;
        for (int i = 0; i <= 60; ++i) {
            loud.centerHz.push_back(20.0 * std::pow(1000.0, i / 60.0));
            loud.bandDb.push_back(-12.0);
            loud.peakDb.push_back(-12.0);
        }
        for (int i = 0; i < 60; ++i) dBroad.update(loud, 0.05); // dung 3,0s
        check(dBroad.marks().size() == 1
                  && dBroad.marks()[0].levelDb == -16.0,
              U("chống hú: tiếng rộng không cập nhật mức, giữ đúng 3s"));
        dBroad.update(loud, 0.05);
        check(dBroad.marks().empty(),
              U("chống hú: tiếng rộng >=-18 dB không giữ dấu vô hạn"));
        // Dinh hep THOANG QUA lech Hz/muc manh hon: khong nhay
        // Hz/notch, khong gia han dau da xac nhan.
        {
            auto specPeakAt = [](double peakHz, double peakDb) {
                SpectrumFrame f; f.valid = true;
                for (int i = 0; i <= 120; ++i) {
                    const double hz = 20.0 * std::pow(1000.0, i / 120.0);
                    const double db =
                        std::abs(std::log2(hz / peakHz)) < 0.03 ? peakDb : -55.0;
                    f.centerHz.push_back(hz);
                    f.bandDb.push_back(db); f.peakDb.push_back(db);
                }
                return f;
            };
            FeedbackDetector dTr;
            for (int i = 0; i < 16; ++i) dTr.update(specPeakAt(1000, -16), 0.05);
            const double hz0 = dTr.marks().empty() ? 0.0 : dTr.marks()[0].hz;
            const double notch0 =
                dTr.marks().empty() ? 0.0 : dTr.marks()[0].notchGainDb;
            for (int i = 0; i < 20; ++i) dTr.update(specPeakAt(1000, -70), 0.05);
            for (int i = 0; i < 3; ++i) dTr.update(specPeakAt(1100, -10), 0.05);
            check(dTr.marks().size() == 1 && dTr.marks()[0].hz == hz0
                      && dTr.marks()[0].levelDb == -16.0
                      && dTr.marks()[0].notchGainDb == notch0
                      && dTr.marks()[0].sinceSeenSec > 1.0,
                  U("chống hú: đỉnh thoáng qua không nhảy Hz/notch, không gia hạn"));
            for (int i = 0; i < 40; ++i) dTr.update(specPeakAt(1000, -70), 0.05);
            check(dTr.marks().empty(),
                  U("chống hú: sau đỉnh thoáng qua dấu vẫn tắt đúng hold 3s"));
        }
        // Mot dinh nam giua hai dau: chi dau gan nhat duoc cap nhat.
        FeedbackDetector dTwo;
        for (int i = 0; i < 16; ++i)
            dTwo.update(specWithPeaks({630.0, 750.0}), 0.05);
        const bool twoMarks = dTwo.marks().size() == 2;
        const double hzA = twoMarks ? dTwo.marks()[0].hz : 0.0;
        const double hzB = twoMarks ? dTwo.marks()[1].hz : 0.0;
        for (int i = 0; i < 60; ++i)
            dTwo.update(specWithPeaks({700.0}), 0.05); // 3,0s
        int changed = 0;
        if (twoMarks) {
            if (dTwo.marks().size() > 0 && dTwo.marks()[0].hz != hzA) ++changed;
            if (dTwo.marks().size() > 1 && dTwo.marks()[1].hz != hzB) ++changed;
        }
        check(twoMarks && dTwo.marks().size() == 2 && changed == 1,
              U("chống hú: một đỉnh chỉ cập nhật một dấu gần nhất"));
        dTwo.update(specWithPeaks({700.0}), 0.05);
        check(dTwo.marks().size() == 1,
              U("chống hú: dấu không được đỉnh gia hạn tắt sau 3s"));
        // Cao nguyen hai o dinh ke nhau la mot dinh: khong cong don
        // thoi gian ben hai lan moi khung.
        SpectrumFrame plateau; plateau.valid = true;
        for (int i = 0; i <= 100; ++i) {
            const double hz = 100.0 * std::pow(2.0, i * 0.04);
            const double db = (i == 83 || i == 84) ? -16.0 : -50.0;
            plateau.centerHz.push_back(hz);
            plateau.bandDb.push_back(db); plateau.peakDb.push_back(db);
        }
        FeedbackDetector dPlat;
        for (int i = 0; i < 8; ++i) dPlat.update(plateau, 0.05); // ben 0,35s
        check(dPlat.marks().empty(),
              U("chống hú: cao nguyên hai ô không cộng dồn bền gấp đôi"));
        for (int i = 0; i < 5; ++i) dPlat.update(plateau, 0.05); // ben 0,6s
        check(dPlat.marks().size() == 1,
              U("chống hú: cao nguyên bền đủ 0,6s chỉ một dấu"));
        // Bien dt: 0/am/NaN/Inf bo qua; khung cach 0,2s khong cong
        // don ben; dt lon khong xac nhan ngay, khong hoi sinh dau.
        FeedbackDetector dDt;
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        for (double badDt : {0.0, -0.05, nan, inf})
            for (int i = 0; i < 30; ++i)
                dDt.update(specWithPeak(-16, -50), badDt);
        check(dDt.marks().empty(),
              U("chống hú: dt 0/âm/NaN/Inf không xác nhận dấu"));
        for (int i = 0; i < 12; ++i) dDt.update(specWithPeak(-16, -50), 0.05);
        check(dDt.marks().empty(),
              U("chống hú: bền 0,55s chưa xác nhận"));
        dDt.update(specWithPeak(-16, -50), 0.05); // ben dung 0,6s
        check(dDt.marks().size() == 1,
              U("chống hú: bền đúng 0,6s xác nhận"));
        dDt.tick(nan); dDt.tick(0.0); dDt.tick(-1.0);
        check(dDt.marks().size() == 1,
              U("chống hú: tick dt lỗi không làm già dấu"));
        dDt.tick(3.0);
        check(dDt.marks().size() == 1,
              U("chống hú: tick đúng 3,0s vẫn giữ dấu"));
        dDt.tick(0.05);
        check(dDt.marks().empty(),
              U("chống hú: tick quá 3s tắt dấu"));
        FeedbackDetector dGap;
        for (int i = 0; i < 10; ++i) dGap.update(specWithPeak(-16, -50), 0.2);
        check(dGap.marks().empty(),
              U("chống hú: khung cách 0,2s không cộng dồn bền"));
        FeedbackDetector dJump;
        for (int i = 0; i < 16; ++i) dJump.update(specWithPeak(-16, -50), 0.05);
        dJump.update(specWithPeak(-16, -50), 10.0);
        check(dJump.marks().empty(),
              U("chống hú: dt lớn không hồi sinh dấu đã hết hold"));
    }
    // Electro: gan toi uu (khong tham lam), plateau chuoi dai,
    // sanitize centerHz tung o.
    {
        auto specExact = [](std::vector<double> peakOct) {
            SpectrumFrame f; f.valid = true;
            for (int i = -100; i <= 100; ++i) {
                const double oct = i * 0.01;
                const double hz = 1000.0 * std::pow(2.0, oct);
                double db = -55.0;
                for (double po : peakOct)
                    if (std::abs(oct - po) < 1e-9) db = -16.0;
                f.centerHz.push_back(hz);
                f.bandDb.push_back(db); f.peakDb.push_back(db);
            }
            return f;
        };
        // Ung vien X=-0,01 Y=+0,16; dinh moi P1=+0,01 (gan X nhat
        // nhung chi P1 toi duoc Y), P2=-0,16 (chi toi duoc X).
        // Tham lam: P1 cuop X, P2 tao dau thu ba, Y het han oan.
        // Toi uu: P2->X, P1->Y, van dung 2 dau o Hz moi.
        FeedbackDetector dOpt;
        for (int i = 0; i < 14; ++i) dOpt.update(specExact({-0.01, 0.16}), 0.05);
        const bool optTwo = dOpt.marks().size() == 2;
        for (int i = 0; i < 14; ++i) dOpt.update(specExact({0.01, -0.16}), 0.05);
        bool optHz = dOpt.marks().size() == 2;
        if (optHz) {
            const double h0 = std::log2(dOpt.marks()[0].hz / 1000.0);
            const double h1 = std::log2(dOpt.marks()[1].hz / 1000.0);
            optHz = (std::abs(h0 - 0.01) < 0.005 && std::abs(h1 + 0.16) < 0.005)
                 || (std::abs(h1 - 0.01) < 0.005 && std::abs(h0 + 0.16) < 0.005);
        }
        check(optTwo && optHz,
              U("chống hú: gán tối ưu không cướp ứng viên, dấu không hết hạn oan"));
        // Plateau chuoi 9 o (span 0,32 octave > 1/6): mot dau duy
        // nhat o tam run, ben du 0,6s moi bao.
        SpectrumFrame plat9; plat9.valid = true;
        for (int i = 0; i <= 100; ++i) {
            const double hz = 100.0 * std::pow(2.0, i * 0.04);
            const double db = (i >= 80 && i <= 88) ? -16.0 : -50.0;
            plat9.centerHz.push_back(hz);
            plat9.bandDb.push_back(db); plat9.peakDb.push_back(db);
        }
        FeedbackDetector dPlat9;
        for (int i = 0; i < 8; ++i) dPlat9.update(plat9, 0.05);
        check(dPlat9.marks().empty(),
              U("chống hú: plateau chuỗi dài không cộng dồn bền"));
        for (int i = 0; i < 5; ++i) dPlat9.update(plat9, 0.05);
        const double platCenter = 100.0 * std::pow(2.0, 84 * 0.04);
        check(dPlat9.marks().size() == 1
                  && std::abs(std::log2(dPlat9.marks()[0].hz / platCenter)) < 0.02,
              U("chống hú: plateau chuỗi dài gom một dấu ở tâm"));
        // Mep doc tieng rong: nua phai do -12dB, nua trai -50dB.
        // Bin do o mep khong tut ca hai phia -> khong dinh/dau gia.
        SpectrumFrame slope; slope.valid = true;
        for (int i = 0; i <= 100; ++i) {
            const double hz = 100.0 * std::pow(2.0, i * 0.04);
            const double db = i >= 50 ? -12.0 : -50.0;
            slope.centerHz.push_back(hz);
            slope.bandDb.push_back(db); slope.peakDb.push_back(db);
        }
        FeedbackDetector dSlope;
        for (int i = 0; i < 30; ++i) dSlope.update(slope, 0.05);
        check(dSlope.marks().empty(),
              U("chống hú: mép dốc tiếng rộng không thành đỉnh đỏ"));
        // Ung vien phinh: dinh xoay nhanh dt nho khong treo/tran,
        // dau van <=8.
        FeedbackDetector dMany;
        for (int i = 0; i < 400; ++i) {
            SpectrumFrame f = specWithPeak(-16, -50);
            const double shift = std::pow(2.0, (i % 40) * 0.2);
            for (auto& hz : f.centerHz) hz *= shift;
            dMany.update(f, 0.001);
        }
        check(dMany.marks().size() <= 8,
              U("chống hú: ứng viên phình có trần, dấu không quá 8"));
        // centerHz hong tung o (NaN/0/Inf/trung/ngoai dai) + bandDb
        // NaN: bo o hong, dinh sach van xac nhan; o dinh centerHz
        // NaN khong tao dau gia.
        SpectrumFrame dirty = specWithPeak(-16, -50);
        dirty.centerHz[3] = std::numeric_limits<double>::quiet_NaN();
        dirty.centerHz[5] = 0.0;
        dirty.centerHz[7] = std::numeric_limits<double>::infinity();
        dirty.centerHz[9] = dirty.centerHz[8]; // trung, khong tang
        dirty.centerHz[11] = 999999.0;         // ngoai dai
        dirty.bandDb[13] = std::numeric_limits<double>::quiet_NaN();
        FeedbackDetector dDirty;
        for (int i = 0; i < 16; ++i) dDirty.update(dirty, 0.05);
        check(dDirty.marks().size() == 1
                  && std::abs(std::log2(dDirty.marks()[0].hz / 1000.0)) < 0.1,
              U("chống hú: sanitize centerHz từng ô, đỉnh sạch vẫn báo"));
        SpectrumFrame badPeak = specWithPeak(-70, -50);
        badPeak.centerHz[30] = std::numeric_limits<double>::quiet_NaN();
        badPeak.bandDb[30] = -10.0; badPeak.peakDb[30] = -10.0;
        FeedbackDetector dBad;
        for (int i = 0; i < 20; ++i) dBad.update(badPeak, 0.05);
        check(dBad.marks().empty(),
              U("chống hú: đỉnh centerHz NaN không tạo dấu giả"));
    }
    // Electro: noi suy Hz, plateau qua lo/loai chan dinh, tran ung
    // vien, muc +240dB hong.
    {
        auto frameAt = [](const std::vector<std::pair<double,double>>& pts) {
            SpectrumFrame f; f.valid = true;
            for (int i = 0; i <= 100; ++i) {
                const double hz = 100.0 * std::pow(2.0, i * 0.04);
                double db = -50.0;
                for (auto& pt : pts)
                    if (std::abs(std::log2(hz / pt.first)) < 1e-9) db = pt.second;
                f.centerHz.push_back(hz);
                f.bandDb.push_back(db); f.peakDb.push_back(db);
            }
            return f;
        };
        const double hzC = 100.0 * std::pow(2.0, 84 * 0.04);
        const double hzL = 100.0 * std::pow(2.0, 83 * 0.04);
        const double hzR = 100.0 * std::pow(2.0, 85 * 0.04);
        // Dinh lech phai (lang gieng phai cao hon trai): Hz noi suy
        // nam giua tam o dinh va o phai, khong dung tam o.
        FeedbackDetector dInterp;
        auto fInterp = frameAt({{hzL, -30.0}, {hzC, -16.0}, {hzR, -20.0}});
        for (int i = 0; i < 16; ++i) dInterp.update(fInterp, 0.05);
        check(dInterp.marks().size() == 1
                  && dInterp.marks()[0].hz > hzC
                  && dInterp.marks()[0].hz < hzR
                  && dInterp.marks()[0].levelDb >= -16.0
                  && dInterp.marks()[0].levelDb <= -13.0,
              U("chống hú: nội suy Hz giữa các tâm ô, không nhảy tâm ô"));
        // Plateau qua lo: hai o do cach nhau mot o hong (NaN) khong
        // gom thanh plateau tam o hong; dau nam o o that.
        SpectrumFrame fHole = frameAt({{hzL, -16.0}, {hzR, -16.0}});
        fHole.centerHz[84] = std::numeric_limits<double>::quiet_NaN();
        FeedbackDetector dHole;
        for (int i = 0; i < 16; ++i) dHole.update(fHole, 0.05);
        check(dHole.marks().empty(),
              U("chống hú: plateau/prominence không nối qua lỗ dữ liệu"));
        // Plateau bi loai khong chan dinh don: run do ke tieng rong
        // mot phia bi loai, nhung dinh hep that o canh van bao.
        const double hzP = 100.0 * std::pow(2.0, 60 * 0.04);
        auto fBlock = frameAt({{hzP, -10.0},
            {100.0 * std::pow(2.0, 83 * 0.04), -16.0},
            {100.0 * std::pow(2.0, 84 * 0.04), -16.0},
            {100.0 * std::pow(2.0, 85 * 0.04), -12.0},
            {100.0 * std::pow(2.0, 86 * 0.04), -12.0},
            {100.0 * std::pow(2.0, 87 * 0.04), -12.0}});
        FeedbackDetector dBlock;
        for (int i = 0; i < 16; ++i) dBlock.update(fBlock, 0.05);
        bool blockOk = false;
        for (auto& m : dBlock.marks())
            if (std::abs(std::log2(m.hz / hzP)) < 0.05) blockOk = true;
        check(blockOk,
              U("chống hú: plateau bị loại không chặn đỉnh hẹp thật"));
        // Muc +240 vo ly: khong bao gia. Muc +13 clip/cal lech:
        // kep +12 van bao do, khong mat bao vi vuot tran.
        {
            FeedbackDetector dBadLvl;
            auto fBad = frameAt({{hzC, 240.0}});
            for (int i = 0; i < 20; ++i) dBadLvl.update(fBad, 0.05);
            check(dBadLvl.marks().empty(),
                  U("chống hú: mức +240 vô lý không báo đỏ giả"));
            FeedbackDetector dOver;
            auto fOver = frameAt({{hzC, 13.0}});
            for (int i = 0; i < 16; ++i) dOver.update(fOver, 0.05);
            check(dOver.marks().size() == 1
                      && dOver.marks()[0].levelDb <= 12.0,
                  U("chống hú: mức +13 kẹp trần vẫn báo đỏ"));
        }
        // centerHz trung: ban trung thu hai mang dinh -16 van bao.
        {
            auto fDup = frameAt({});
            fDup.centerHz.insert(fDup.centerHz.begin() + 85, hzC);
            fDup.bandDb.insert(fDup.bandDb.begin() + 85, -16.0);
            fDup.peakDb.insert(fDup.peakDb.begin() + 85, -16.0);
            FeedbackDetector dDup;
            for (int i = 0; i < 16; ++i) dDup.update(fDup, 0.05);
            check(dDup.marks().size() == 1,
                  U("chống hú: centerHz trùng gộp giữ đỉnh cao nhất"));
        }
        // Prominence qua o thieu: lang gieng ke dinh bi NaN thi
        // khong suy prominence qua lo de bao.
        {
            auto fGap = frameAt({{hzC, -16.0}});
            fGap.centerHz[83] = std::numeric_limits<double>::quiet_NaN();
            FeedbackDetector dGap;
            for (int i = 0; i < 20; ++i) dGap.update(fGap, 0.05);
            check(dGap.marks().empty(),
                  U("chống hú: prominence không suy qua ô thiếu"));
        }
        // Nguong noi suy: o tam -18,4, lang gieng -19/-30, dinh
        // noi suy dat >=-18 thi bao; tam -19 lang gieng thap thi khong.
        {
            FeedbackDetector dThr;
            auto fThr = frameAt({{hzL, -19.0}, {hzC, -18.4}, {hzR, -30.0}});
            for (int i = 0; i < 16; ++i) dThr.update(fThr, 0.05);
            check(dThr.marks().size() == 1
                      && dThr.marks()[0].levelDb >= -18.0,
                  U("chống hú: ngưỡng -18 xét trên mức nội suy"));
        }
        // Kep +12 khong san phang dinh-vai: dinh +30 vai +20/+19
        // van bao (prominence theo muc tho), muc bao ra kep 12.
        {
            FeedbackDetector dShape;
            auto fShape = frameAt({{hzL, 20.0}, {hzC, 30.0}, {hzR, 19.0}});
            for (int i = 0; i < 16; ++i) dShape.update(fShape, 0.05);
            check(dShape.marks().size() == 1
                      && dShape.marks()[0].levelDb <= 12.0,
                  U("chống hú: kẹp +12 không san phẳng đỉnh-vai"));
            // centerHz gan trung (lech 0,3%) mang dinh van bao,
            // lang gieng ke ban trung van la lang gieng that.
            auto fNear = frameAt({});
            fNear.centerHz.insert(fNear.centerHz.begin() + 85, hzC * 1.003);
            fNear.bandDb.insert(fNear.bandDb.begin() + 85, -16.0);
            fNear.peakDb.insert(fNear.peakDb.begin() + 85, -16.0);
            FeedbackDetector dNear;
            for (int i = 0; i < 16; ++i) dNear.update(fNear, 0.05);
            check(dNear.marks().size() == 1,
                  U("chống hú: centerHz gần trùng gộp, kề vẫn báo"));
            // Plateau nguong: o -18,2/-18,0/-18,2 la mot dinh.
            FeedbackDetector dPlatThr;
            auto fPlatThr = frameAt({{hzL, -18.2}, {hzC, -18.0},
                                     {hzR, -18.2}});
            for (int i = 0; i < 16; ++i) dPlatThr.update(fPlatThr, 0.05);
            check(dPlatThr.marks().size() == 1,
                  U("chống hú: plateau ngưỡng -18,2/-18/-18,2 vẫn báo"));
            // Plateau phang rong 1 octave tut doc hai mep: tieng
            // rong, khong bao do gia.
            SpectrumFrame fWide; fWide.valid = true;
            for (int i = 0; i <= 100; ++i) {
                const double hz = 100.0 * std::pow(2.0, i * 0.04);
                const double db = (i >= 60 && i <= 85) ? -12.0 : -50.0;
                fWide.centerHz.push_back(hz);
                fWide.bandDb.push_back(db); fWide.peakDb.push_back(db);
            }
            FeedbackDetector dWide;
            for (int i = 0; i < 20; ++i) dWide.update(fWide, 0.05);
            check(dWide.marks().empty(),
                  U("chống hú: plateau phẳng rộng 1 octave không báo giả"));
            // Ung vien sap xac nhan khong bi 8 dinh moi chen mat:
            // ben 0,55s roi khung co 9 dinh (dinh ben yeu hon).
            FeedbackDetector dSustain;
            auto fOne = frameAt({{hzC, -17.0}});
            for (int i = 0; i < 12; ++i) dSustain.update(fOne, 0.05);
            std::vector<std::pair<double,double>> many{{hzC, -17.0}};
            for (int k = 0; k < 8; ++k)
                many.push_back({100.0 * std::pow(2.0, (10 + k * 8) * 0.04),
                                -10.0});
            auto fMany = frameAt(many);
            for (int i = 0; i < 4; ++i) dSustain.update(fMany, 0.05);
            bool sustainOk = false;
            for (auto& m : dSustain.marks())
                if (std::abs(std::log2(m.hz / hzC)) < 0.1) sustainOk = true;
            check(sustainOk,
                  U("chống hú: ứng viên sắp xác nhận không bị đỉnh mới cắt"));
        }
        FeedbackDetector dClip;
        auto fClip = frameAt({{hzC, 0.0}});
        for (int i = 0; i < 16; ++i) dClip.update(fClip, 0.05);
        check(dClip.marks().size() == 1 && dClip.marks()[0].levelDb <= 12.0,
              U("chống hú: đỉnh 0dB clip vẫn báo, mức trong trần"));
        // Tran ung vien: dinh xoay nhanh nhieu vi tri roi dinh ben
        // that van xac nhan, dau khong qua 8.
        FeedbackDetector dCap;
        for (int i = 0; i < 300; ++i) {
            const double hz = 100.0 * std::pow(2.0, (i % 50) * 0.13);
            dCap.update(frameAt({{hz, -16.0}}), 0.001);
        }
        check(dCap.marks().size() <= 8,
              U("chống hú: ứng viên có trần cứng, dấu không quá 8"));
        for (int i = 0; i < 16; ++i) dCap.update(fInterp, 0.05);
        bool capOk = false;
        for (auto& m : dCap.marks())
            if (std::abs(std::log2(m.hz / hzC)) < 0.1) capOk = true;
        check(capOk,
              U("chống hú: sau ứng viên phình đỉnh bền thật vẫn báo"));
    }
    // Preset vong tron + bao cao/export.
    auto preset = alignSessionSerialize(session, cfg);
    std::vector<AlignPosition> loaded; AlignConfig cfg2;
    check(alignSessionParse(preset, loaded, cfg2) && loaded.size() == 4
          && loaded[0].hasFull && loaded[0].hasSub
          && preset.startsWith("MakeNoise GiaoThoa preset"),
          U("preset Giao Thoa lưu/nạp 4 vị trí"));
    auto rep = alignReport(sess, cfg, &xo, det.marks());
    check(rep.contains(U("nhập tay DSP")) && rep.contains("AUTO X-OVER")
          && feedbackNotchCsv(det.marks()).startsWith("hz,"),
          U("báo cáo + CSV notch, ghi rõ nhập tay DSP"));

    // Auto Align nhu clip: dai chon tay 500-2000Hz, hai vet bat ky,
    // vet 2 tre 0.28ms -> delay vet 1 0.28ms, Match/SUM tang.
    {
        AlignConfig bcfg; bcfg.customBand = true;
        bcfg.bandLowHz = 500; bcfg.bandHighHz = 2000;
        bcfg.trace1Name = "TF1"; bcfg.trace2Name = "TF2";
        AlignPosition bp;
        bp.full = {"TF1", synthTrace([](double) { return 0.0; },
                                     [](double) { return 0.0; })};
        bp.sub = {"TF2", synthTrace([](double) { return 0.0; },
            [](double hz) { return -360.0 * hz * 0.00028; })};
        bp.hasFull = bp.hasSub = true;
        auto br = analyzeAlignment(bp, bcfg, 0, false, false);
        log += "GOLDEN autoalign band500-2000 delay=" + br.speakerToDelay + " "
             + juce::String(br.delayMs, 2) + "ms phase "
             + juce::String(br.phaseBeforeDeg, 0) + "->" + juce::String(br.phaseAfterDeg, 0)
             + " match " + juce::String(br.matchBeforePct, 0) + "->"
             + juce::String(br.matchAfterPct, 0) + " conf "
             + juce::String(br.confidencePct, 0) + " sum+"
             + juce::String(br.sumGainDb, 1) + "dB\n";
        check(br.valid && br.speakerToDelay == "TF1"
              && std::abs(br.delayMs - 0.28) < 0.08 && !br.invertSub,
              U("Auto Align dải chọn tay: TF2 trễ 0,28ms -> delay TF1"));
        check(br.phaseAfterDeg < br.phaseBeforeDeg
              && br.matchAfterPct > br.matchBeforePct && br.matchAfterPct > 90.0
              && br.confidencePct > 50.0 && br.sumGainDb > 4.0,
              U("thẻ kết quả: lệch pha giảm, Match/độ tin cậy/SUM +dB"));
        check(br.phaseBeforeGridDeg.size() == br.gridHz.size()
              && br.phaseAfterGridDeg.size() == br.gridHz.size()
              && !br.gridHz.empty() && br.gridHz.front() <= 20.01
              && br.gridHz.back() >= 19999.0,
              U("lưới đồ thị bao 20-20000Hz, chồng Phase trước/sau"));
        check(std::abs(br.confidencePct - 95.0) < 1.0,
              U("độ tin cậy đúng định nghĩa: Coh hình học TB x độ phủ dải"));
        {
            // Slider xem truoc sai xa: metrics toi uu giu nguyen,
            // metrics xem truoc tach rieng va xau hon ro.
            auto pv = analyzeAlignment(bp, bcfg, 5.0, true, true);
            check(pv.valid && pv.optimalMatchAfterPct > 90.0
                  && pv.previewMatchAfterPct < pv.optimalMatchAfterPct - 20.0
                  && std::abs(pv.matchAfterPct - pv.optimalMatchAfterPct) < 1e-9
                  && std::abs(pv.previewDelayMs - 5.0) < 1e-9 && pv.previewInvert,
                  U("thẻ tách delay tối ưu khỏi Match slider xem trước"));
            AlignConfig fullCfg = bcfg;
            fullCfg.bandLowHz = 20; fullCfg.bandHighHz = 20000;
            auto fullBand = analyzeAlignment(bp, fullCfg, 0, false, false);
            check(fullBand.valid && fullBand.bandLowHz <= 20.01
                  && fullBand.bandHighHz >= 19999.0,
                  U("dải chọn tay bao trọn 20-20000Hz"));
        }
        // Kiem chung: Tong that = tong dung sau delay -> DAT;
        // Tong that lech 3dB -> CHUA DAT.
        AlignPosition vp = bp;
        vp.total = {"Tong", synthTrace(
            [](double hz) {
                const double ph = -2.0 * PI * hz * 0.00028;
                // Sau khi delay TF1 0.28ms hai vet dong pha: tong +6.02dB
                (void)ph; return 6.02;
            },
            [](double hz) { return -360.0 * hz * 0.00028; })};
        vp.hasTotal = true;
        // Slider co tinh de sai xa: kiem chung van dung delay da chot
        // (toi uu -0,28ms) nen van DAT, doc lap slider.
        auto vr = analyzeAlignment(vp, bcfg, 5.0, true, true);
        check(vr.valid && vr.hasMeasuredTotal && vr.verifyPass
              && vr.verifyRmsDb < 0.5
              && std::abs(vr.verifyDelayMs - vr.addedDelaySubMs) < 1e-9
              && vr.verifyInvert == vr.invertSub,
              U("kiểm chứng độc lập slider, theo delay đã chốt -> ĐẠT"));
        vp.total.frame.magDb.assign(vp.total.frame.magDb.size(), 9.02);
        auto vr2 = analyzeAlignment(vp, bcfg, -0.28, false, true);
        check(vr2.valid && vr2.hasMeasuredTotal && !vr2.verifyPass
              && vr2.verifyRmsDb > 1.5,
              U("kiểm chứng: Tổng thật lệch 3dB -> CHƯA ĐẠT"));
        // AVG: hai vet 0dB pha 0 va 90 do -> AVG -3dB pha 45 do.
        AlignTrace a1{"A", synthTrace([](double) { return 0.0; },
                                      [](double) { return 0.0; })};
        AlignTrace a2{"B", synthTrace([](double) { return 0.0; },
                                      [](double) { return 90.0; })};
        auto avg = averageAlignTraces({a1, a2}, "AVG");
        bool avgOk = avg.frame.valid && !avg.frame.magDb.empty();
        if (avgOk) {
            const size_t mid = avg.frame.magDb.size() / 2;
            avgOk = std::abs(avg.frame.magDb[mid] + 3.01) < 0.3
                 && std::abs(avg.frame.phaseDeg[mid] - 45.0) < 3.0;
        }
        check(avgOk, U("Tạo đường AVG: trung bình phức hai vết"));
        check(!averageAlignTraces({a1}, "AVG").frame.valid,
              U("AVG cần ít nhất 2 vết phân biệt"));
        check(!averageAlignTraces({a1, a1}, "AVG").frame.valid,
              U("AVG chống trùng: cùng một vết hai lần bị từ chối"));
        {
            auto avgDup = averageAlignTraces({a1, a2, a2}, "AVG");
            bool dupOk = avgDup.frame.valid && !avgDup.frame.magDb.empty();
            if (dupOk) {
                const size_t mid = avgDup.frame.magDb.size() / 2;
                dupOk = std::abs(avgDup.frame.magDb[mid] + 3.01) < 0.3
                     && std::abs(avgDup.frame.phaseDeg[mid] - 45.0) < 3.0;
            }
            check(dupOk, U("AVG vết trùng chỉ tính một lần"));
        }
    }
    // Predicted/Smart Sum golden: Sub tre 3,20 ms -> A delay Full
    // 3,20 ms giu cuc, Match cao, SUM tang; dao cuc -> B thang.
    {
        AlignPosition sp = pos;
        sp.sub = {"Sub", synthTrace(subMag,
            [](double hz) { return -360.0 * hz * 0.0032; })};
        auto sm = analyzeSmartSum({sp}, cfg);
        log += "GOLDEN smartsum A delay=" + sm.keepPolarity.speakerToDelay
             + " " + juce::String(sm.keepPolarity.delayMs, 2)
             + "ms match=" + juce::String(sm.keepPolarity.matchPct, 0)
             + " rms=" + juce::String(sm.keepPolarity.rmsPhaseDeg, 0)
             + " sum=" + juce::String(sm.keepPolarity.sumGainDb, 1)
             + " band=" + juce::String(sm.bandLowHz, 0) + "-"
             + juce::String(sm.bandHighHz, 0) + " verdict="
             + sm.verdictText + "\n";
        check(sm.valid && sm.autoBand && sm.bandLowHz < 100.0
              && sm.bandHighHz > 100.0,
              U("Smart Sum tự nhận vùng giao magnitude+Coherence"));
        check(sm.keepPolarity.speakerToDelay == "Full"
              && std::abs(sm.keepPolarity.delayMs - 3.20) < 0.12
              && !sm.keepPolarity.invertSub
              && sm.keepPolarity.matchPct > 80.0
              && sm.keepPolarity.rmsPhaseDeg < 30.0
              && sm.keepPolarity.sumGainDb > 3.0,
              U("Smart Sum A bù đúng delay 3,20ms, giữ cực"));
        check(sm.gridHz.size() == sm.predictedADb.size()
              && sm.gridHz.size() == sm.predictedBDb.size()
              && sm.gridHz.size() == sm.deltaPhaseDeg.size()
              && !sm.gridHz.empty(),
              U("Predicted Sum: đường Tổng dự đoán A/B + ΔPhase"));
        // Tong phuc: tai diem giao hai vet bang nhau dong pha sau A
        // -> tong du doan hon vet manh hon khoang +6 dB.
        double bestGain = -99;
        for (size_t i = 0; i < sm.gridHz.size(); ++i)
            if (std::abs(std::log2(sm.gridHz[i] / 100.0)) < 0.1)
                bestGain = std::max(bestGain, sm.predictedADb[i]);
        check(bestGain > 4.0,
              U("Predicted Sum khớp tổng phức tại điểm giao"));
        // Nghich cuc: B dao cuc delay nho thang A, phan quyet nghich.
        AlignPosition ip = pos;
        ip.sub = {"Sub", synthTrace(subMag, [](double) { return 180.0; })};
        auto im = analyzeSmartSum({ip}, cfg);
        check(im.valid && im.recommendInvert && im.invertSub.invertSub
              && im.invertSub.delayMs < 1.0
              && im.invertSub.matchPct > im.keepPolarity.matchPct
              && im.verdict == SmartSumVerdict::OutOfPhase,
              U("Smart Sum B đảo cực thắng, phán nghịch phase"));
        // Thuan phase san: phan quyet thuan, A delay gan 0.
        AlignPosition tp = pos;
        tp.sub = {"Sub", synthTrace(subMag, [](double) { return 0.0; })};
        auto tm = analyzeSmartSum({tp}, cfg);
        check(tm.valid && tm.verdict == SmartSumVerdict::InPhase
              && tm.keepPolarity.delayMs < 0.5
              && tm.currentMatchPct > 80.0,
              U("Smart Sum phán thuận phase, không delay thừa"));
        // Giao thoa mot phan: lech 90 do.
        AlignPosition pp = pos;
        pp.sub = {"Sub", synthTrace(subMag, [](double) { return 90.0; })};
        auto pm = analyzeSmartSum({pp}, cfg);
        check(pm.valid && pm.verdict == SmartSumVerdict::Partial,
              U("Smart Sum phán giao thoa một phần ở lệch 90°"));
        // Du lieu mau demo Giao Thoa: Full/Sub cat tan quanh 100Hz,
        // Sub tre 0,28ms -> vung giao tu nhan chat quanh giao diem,
        // the co du so Coherence/do phu/tin cay de doi chieu anh.
        {
            AlignPosition dp;
            dp.full = {"Full mau", synthTrace(
                [](double hz) { return -10.0 * std::log10(
                    1.0 + std::pow(100.0 / hz, 4.0)); },
                [](double) { return 0.0; })};
            dp.sub = {"Sub mau", synthTrace(
                [](double hz) { return -10.0 * std::log10(
                    1.0 + std::pow(hz / 100.0, 4.0)); },
                [](double hz) { return -360.0 * hz * 0.00028; })};
            dp.hasFull = dp.hasSub = true;
            auto dm = analyzeSmartSum({dp}, cfg);
            log += "GOLDEN demo band=" + juce::String(dm.bandLowHz, 0)
                 + "-" + juce::String(dm.bandHighHz, 0)
                 + "Hz coh=" + juce::String(dm.meanCoherencePct, 0)
                 + "% cover=" + juce::String(dm.coveragePct, 0)
                 + "% conf=" + juce::String(dm.confidencePct, 0)
                 + "% A delay=" + dm.keepPolarity.speakerToDelay + " "
                 + juce::String(dm.keepPolarity.delayMs, 2) + "ms\n";
            check(dm.valid && dm.autoBand && dm.bandReliable
                  && dm.bandLowHz >= 30.0 && dm.bandLowHz < 100.0
                  && dm.bandHighHz > 100.0 && dm.bandHighHz <= 320.0
                  && dm.meanCoherencePct >= 50.0
                  && dm.coveragePct >= 50.0 && dm.confidencePct >= 35.0
                  && smartSumReliable(dm)
                  && std::abs(dm.keepPolarity.delayMs - 0.28) < 0.12,
                  U("demo mẫu: vùng giao chặt quanh 100Hz, đủ số/ngưỡng tin cậy"));
            // Delay yeu: Coherence 20% -> tin cay Auto Align <35%,
            // giao dien khong chot/Copy/ap ao delay nay.
            AlignPosition weak = dp;
            weak.full.frame.coherence.assign(
                weak.full.frame.coherence.size(), 0.2);
            weak.sub.frame.coherence.assign(
                weak.sub.frame.coherence.size(), 0.2);
            auto wr = analyzeAlignment(weak, cfg, 0, false, false);
            check(wr.confidencePct < 35.0,
                  U("delay yếu Coherence 20%: tin cậy <35%, chặn chốt/Copy/áp ảo"));
        }
        // Dai chon tay duoc ton trong.
        AlignConfig mcfg; mcfg.customBand = true;
        mcfg.bandLowHz = 500; mcfg.bandHighHz = 2000;
        AlignPosition mp;
        mp.full = {"TF1", synthTrace([](double) { return 0.0; },
                                     [](double) { return 0.0; })};
        mp.sub = {"TF2", synthTrace([](double) { return 0.0; },
            [](double hz) { return -360.0 * hz * 0.00028; })};
        mp.hasFull = mp.hasSub = true;
        auto mm = analyzeSmartSum({mp}, mcfg);
        check(mm.valid && !mm.autoBand
              && std::abs(mm.bandLowHz - 500.0) < 1.0
              && std::abs(mm.bandHighHz - 2000.0) < 1.0,
              U("Smart Sum tôn trọng dải chọn tay"));
        auto srep = alignReport(sess, cfg, &xo, det.marks(), &sm);
        check(srep.contains("PREDICTED SUM / SMART SUM")
              && srep.contains(U("Smart Sum A"))
              && srep.contains(U("Smart Sum B"))
              && srep.contains(U("Vị trí mic dùng: 1/4"))
              && srep.contains(U("Coherence hình học trung bình")),
              U("báo cáo xuất có thẻ Smart Sum A/B, mic và Coherence"));
        // Copy A/B doc lap slider/ap dung ao: chu lay tu candidate.
        auto copyA = smartSumCopyText(sm, false);
        auto copyB = smartSumCopyText(sm, true);
        check(copyA.contains(U("Smart Sum A delay Full"))
              && copyA.contains(" ms = ") && copyA.contains(" m")
              && copyA.contains(U("giữ cực tính"))
              && copyB.contains(U("Smart Sum B delay"))
              && copyB.contains(U("đảo cực vết 2"))
              && copyA != copyB,
              U("Copy A/B đúng vết/ms/mét/cực, độc lập slider"));
        // Duong A/B/current/DeltaPhase doc lap va khac nhau that.
        bool abDiff = false;
        for (size_t i = 0; i < sm.gridHz.size(); ++i)
            if (std::abs(sm.predictedADb[i] - sm.predictedBDb[i]) > 1.0)
                abDiff = true;
        check(abDiff && sm.predictedCurrentDb.size() == sm.gridHz.size(),
              U("Tổng hiện tại/A/B/ΔPhase vẽ độc lập"));
        // Coherence thap: chua du tin cay, khong khuyen nghi.
        AlignPosition lp = sp;
        lp.full.frame.coherence.assign(
            lp.full.frame.coherence.size(), 0.2);
        lp.sub.frame.coherence.assign(
            lp.sub.frame.coherence.size(), 0.2);
        auto lm = analyzeSmartSum({lp}, cfg);
        check(lm.verdict == SmartSumVerdict::InsufficientData
              && !lm.recommendValid && lm.meanCoherencePct < 50.0
              && !smartSumReliable(lm)
              && smartSumCopyText(lm, false).isEmpty()
              && smartSumCopyText(lm, true).isEmpty(),
              U("Coherence thấp: chặn Copy A/B, không khuyến nghị"));
        {
            auto lowRep = alignReport(sess, cfg, &xo, det.marks(), &lm);
            check(lowRep.contains(U("A/B bị chặn: không tạo/hiện phương án"))
                  && !lowRep.contains(U("- Smart Sum A (giữ cực): delay")),
                  U("báo cáo Coherence thấp không xuất delay A/B để nhập DSP"));
        }
        // San magnitude: vung 20-60Hz hai vet bang nhau nhung -60dB,
        // vung giao that quanh 500Hz muc 0dB. Tu nhan phai bo vung yeu.
        {
            AlignPosition wp;
            wp.full = {"Full", synthTrace(
                [](double hz) { return hz < 80.0 ? -60.0
                    : -12.0 * std::log2(std::max(1.0, 500.0 / hz)); },
                [](double) { return 0.0; })};
            wp.sub = {"Sub", synthTrace(
                [](double hz) { return hz < 80.0 ? -60.0
                    : -12.0 * std::log2(std::max(1.0, hz / 500.0)); },
                [](double) { return 0.0; })};
            wp.hasFull = wp.hasSub = true;
            auto wm = analyzeSmartSum({wp}, cfg);
            check(wm.valid && wm.bandLowHz > 80.0
                  && wm.crossoverHz > 250.0 && wm.crossoverHz < 1000.0
                  && std::abs(wm.autoBandFloorDb
                              - (wm.autoBandPeakDb - 24.0)) < 1e-9,
                  U("vùng giao tự nhận có sàn magnitude đỉnh-24dB, bỏ vùng quá yếu"));
        }
        // Toi da 4 mic phan biet + chong trung: trung o dau khong
        // chiem slot, van lay du 4 phan biet ke tiep, vuot 4 bi bo.
        AlignPosition extra = tp;
        extra.name = U("Vị trí 6");
        extra.sub = {"Sub", synthTrace(subMag,
            [](double) { return 45.0; })};
        auto dup = analyzeSmartSum({sp, sp, tp, pp, ip, mp, extra}, cfg);
        check(dup.positionsUsed == 4 && dup.duplicatesIgnored == 1
              && dup.overLimitIgnored == 2
              && dup.positionNames.size() == dup.positionsUsed,
              U("Smart Sum tối đa 4 mic phân biệt, chống trùng/vượt giới hạn"));
        // Thieu du lieu/Coherence yeu/vung giao khong tin cay:
        // khong tao candidate, duong A/B, khuyen nghi hay delay gia.
        {
            auto empty = analyzeSmartSum({}, cfg);
            auto emptyRep = alignReport(sess, cfg, &xo, det.marks(), &empty);
            check(!empty.valid && !empty.candidatesValid
                  && !empty.keepPolarity.valid && !empty.invertSub.valid
                  && empty.predictedADb.empty() && empty.predictedBDb.empty()
                  && !empty.recommendValid
                  && smartSumCopyText(empty, false).isEmpty()
                  && smartSumCopyText(empty, true).isEmpty()
                  && emptyRep.contains(U("A/B bị chặn: không tạo/hiện phương án"))
                  && !emptyRep.contains(U("- Smart Sum A (giữ cực): delay"))
                  && !emptyRep.contains(U("- Khuyến nghị: phương án")),
                  U("thiếu dữ liệu: chặn A/B, Copy và báo cáo không delay giả"));
            check(!lm.candidatesValid && !lm.keepPolarity.valid
                  && !lm.invertSub.valid && lm.predictedADb.empty()
                  && lm.predictedBDb.empty()
                  && lm.predictedCurrentDb.size() == lm.gridHz.size()
                  && lm.predictedPreviewDb.size() == lm.gridHz.size()
                  && lm.deltaPhaseDeg.size() == lm.gridHz.size()
                  && !lm.gridHz.empty(),
                  U("Coherence yếu: không đường A/B giả, chỉ Tổng hiện tại/xem trước/ΔPhase"));
            AlignPosition far = tp;
            far.full = {"Full", synthTrace(
                [](double) { return 0.0; }, [](double) { return 0.0; })};
            far.sub = {"Sub", synthTrace(
                [](double) { return -60.0; },
                [](double) { return 0.0; })};
            auto farM = analyzeSmartSum({far}, cfg);
            auto farRep = alignReport(sess, cfg, &xo, det.marks(), &farM);
            check(farM.valid && !farM.bandReliable && !farM.candidatesValid
                  && !farM.keepPolarity.valid && !farM.invertSub.valid
                  && farM.predictedADb.empty() && farM.predictedBDb.empty()
                  && !farM.recommendValid
                  && smartSumCopyText(farM, false).isEmpty()
                  && farRep.contains(U("A/B bị chặn: không tạo/hiện phương án"))
                  && !farRep.contains(U("- Smart Sum B (đảo cực vết 2): delay")),
                  U("vùng giao không tin cậy: chặn tạo/hiện A/B dù Coherence cao"));
        }
        // Duong ve da mic: cung tap phan biet/trong so nhu loi tinh.
        // Trung khong doi duong, mic phan biet thu 5 khong doi duong,
        // gop nhieu mic khac mic dau va xem truoc theo slider.
        {
            auto two = analyzeSmartSum({sp, tp}, cfg, 3.20, false);
            auto twoDup = analyzeSmartSum({sp, sp, tp}, cfg, 3.20, false);
            auto four = analyzeSmartSum({sp, tp, pp, ip}, cfg, 1.25, true);
            auto fourExtra = analyzeSmartSum({sp, tp, pp, ip, extra}, cfg, 1.25, true);
            auto sameCurves = [](const SmartSumResult& a,
                                 const SmartSumResult& b) {
                if (a.gridHz.size() != b.gridHz.size()) return false;
                for (size_t i = 0; i < a.gridHz.size(); ++i)
                    if (std::abs(a.predictedCurrentDb[i] - b.predictedCurrentDb[i]) > 1e-9
                        || std::abs(a.predictedPreviewDb[i] - b.predictedPreviewDb[i]) > 1e-9
                        || std::abs(a.deltaPhaseDeg[i] - b.deltaPhaseDeg[i]) > 1e-9
                        || a.predictedADb.size() != b.predictedADb.size()
                        || a.predictedBDb.size() != b.predictedBDb.size()
                        || (!a.predictedADb.empty()
                            && (std::abs(a.predictedADb[i] - b.predictedADb[i]) > 1e-9
                                || std::abs(a.predictedBDb[i] - b.predictedBDb[i]) > 1e-9)))
                        return false;
                return true;
            };
            bool multiDiff = false, previewDiff = false;
            for (size_t i = 0; i < two.gridHz.size() && i < sm.gridHz.size(); ++i) {
                if (std::abs(two.predictedCurrentDb[i] - sm.predictedCurrentDb[i]) > 0.05
                    || std::abs(two.deltaPhaseDeg[i] - sm.deltaPhaseDeg[i]) > 1.0)
                    multiDiff = true;
                if (std::abs(two.predictedPreviewDb[i] - two.predictedCurrentDb[i]) > 0.05)
                    previewDiff = true;
            }
            check(two.candidatesValid && two.positionsUsed == 2
                  && two.positionIndices.size() == 2
                  && twoDup.positionsUsed == 2 && twoDup.duplicatesIgnored == 1
                  && sameCurves(two, twoDup),
                  U("đường Tổng/xem trước/A/B/ΔPhase đa mic chống trùng"));
            check(four.positionsUsed == 4 && four.positionIndices.size() == 4
                  && fourExtra.positionsUsed == 4
                  && fourExtra.overLimitIgnored == 1
                  && sameCurves(four, fourExtra)
                  && four.predictedCurrentDb.size() == four.gridHz.size()
                  && four.predictedPreviewDb.size() == four.gridHz.size()
                  && four.predictedADb.size() == four.gridHz.size()
                  && four.predictedBDb.size() == four.gridHz.size()
                  && four.deltaPhaseDeg.size() == four.gridHz.size(),
                  U("đường vẽ tối đa 4 mic phân biệt, mic thứ 5 không tham gia"));
            check(multiDiff && previewDiff,
                  U("Tổng hiện tại/xem trước/ΔPhase gộp đa mic, không chỉ mic đầu"));
        }
        AlignTrace a1{"A", synthTrace([](double) { return 0.0; },
                                      [](double) { return 0.0; })};
        AlignTrace a2{"B", synthTrace([](double) { return 0.0; },
                                      [](double) { return 90.0; })};
        check(sameAlignTraceContent(a1, a1)
              && !sameAlignTraceContent(a1, a2),
              U("AVG nhận diện vết trùng nội dung khi tick chọn"));
        {
            // AVG chi lay 4 vet phan biet dau: vet thu 5 pha 180
            // khong duoc keo AVG lech khoi trung binh 0/90/0/90.
            AlignTrace a3{"C", synthTrace([](double) { return 0.0; },
                                          [](double) { return 0.0; })};
            // a3 trung a1 nen dung mag khac de phan biet noi dung.
            a3.frame.magDb.assign(a3.frame.magDb.size(), 0.01);
            AlignTrace a4{"D", synthTrace([](double) { return 0.02; },
                                          [](double) { return 90.0; })};
            AlignTrace a5{"E", synthTrace([](double) { return 0.03; },
                                          [](double) { return 180.0; })};
            auto avg4 = averageAlignTraces({a1, a2, a3, a4, a5}, "AVG");
            bool avg4Ok = avg4.frame.valid && !avg4.frame.phaseDeg.empty();
            if (avg4Ok) {
                const size_t mid = avg4.frame.phaseDeg.size() / 2;
                avg4Ok = std::abs(avg4.frame.phaseDeg[mid] - 45.0) < 5.0;
            }
            check(avg4Ok, U("AVG tối đa 4 vết phân biệt, vết thứ 5 bị bỏ"));
        }
    }

    // Du lieu hong NaN/Inf/coherence>1/center khong tang/mag cuc doan:
    // valid=false hoac candidate/Copy rong, khong delay gia, khong crash.
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        auto allFinite = [](const std::vector<double>& v) {
            for (double x : v) if (!std::isfinite(x)) return false;
            return true;
        };
        auto corruptedOk = [&](const AlignPosition& bad,
                               const juce::String& name) {
            auto br = analyzeAlignment(bad, cfg, 0, false, false);
            auto bm = analyzeSmartSum({bad}, cfg);
            auto bx = autoCrossover(bad, cfg);
            auto bs = analyzeAlignSession({bad}, cfg);
            auto brep = alignReport(bs, cfg, &bx, det.marks(), &bm);
            check(!br.valid && !bm.candidatesValid
                  && !bm.keepPolarity.valid && !bm.invertSub.valid
                  && bm.predictedADb.empty() && bm.predictedBDb.empty()
                  && !smartSumReliable(bm)
                  && smartSumCopyText(bm, false).isEmpty()
                  && smartSumCopyText(bm, true).isEmpty()
                  && !bx.valid && !bs.valid
                  && !brep.contains(U("ĐỀ XUẤT CHUNG ("))
                  && !brep.contains(U("- Smart Sum A (giữ cực): delay")),
                  name);
        };
        AlignPosition bad = pos; bad.sub.frame.magDb[30] = nan;
        corruptedOk(bad, U("NaN magnitude: chặn valid/A/B/Copy/X-over/báo cáo"));
        bad = pos; bad.full.frame.phaseDeg[10] = inf;
        corruptedOk(bad, U("Inf phase: chặn valid/A/B/Copy/X-over/báo cáo"));
        bad = pos; bad.sub.frame.coherence[25] = 1.5;
        corruptedOk(bad, U("Coherence >1: chặn valid/A/B/Copy"));
        bad = pos; bad.sub.frame.coherence[25] = nan;
        corruptedOk(bad, U("NaN Coherence: chặn valid/A/B/Copy"));
        bad = pos; bad.sub.frame.centerHz[20] = bad.sub.frame.centerHz[19];
        corruptedOk(bad, U("centerHz không tăng nghiêm ngặt: chặn valid/A/B/Copy"));
        bad = pos; bad.full.frame.centerHz[5] = nan;
        corruptedOk(bad, U("NaN centerHz: chặn valid/A/B/Copy"));
        bad = pos; bad.sub.frame.magDb[30] = 1000.0;
        corruptedOk(bad, U("magnitude cực trị +1000dB: chặn valid/A/B/Copy"));
        bad = pos; bad.sub.frame.magDb[30] = -1000.0;
        corruptedOk(bad, U("magnitude cực trị -1000dB: chặn valid/A/B/Copy"));
        bad = pos; bad.sub.frame.phaseDeg[30] = 1e308;
        corruptedOk(bad, U("phase cực trị 1e308: chặn, không treo/crash"));
        // AVG voi vet hong: chi con 1 vet dung duoc -> invalid rong.
        AlignTrace goodAvg{"A", synthTrace([](double) { return 0.0; },
                                          [](double) { return 0.0; })};
        AlignTrace badAvg = goodAvg; badAvg.name = "B";
        badAvg.frame.magDb[10] = nan;
        auto avgBad = averageAlignTraces({goodAvg, badAvg}, "AVG");
        check(!avgBad.frame.valid && avgBad.frame.centerHz.empty(),
              U("AVG vết NaN: invalid, không đường trung bình giả"));
        // Cau hinh hong: khong valid/delay/Copy o ca ba loi tinh.
        std::vector<AlignConfig> badCfgs;
        AlignConfig bc1 = cfg; bc1.tempC = nan; badCfgs.push_back(bc1);
        AlignConfig bc2 = cfg; bc2.delayScanMs = inf; badCfgs.push_back(bc2);
        AlignConfig bc3 = cfg; bc3.fLow = nan; badCfgs.push_back(bc3);
        AlignConfig bc4 = cfg; bc4.customBand = true; bc4.bandHighHz = inf;
        badCfgs.push_back(bc4);
        AlignConfig bc5 = cfg; bc5.slopeDbOct = 13; badCfgs.push_back(bc5);
        bool cfgOk = true;
        for (auto& bcfg : badCfgs) {
            auto bm = analyzeSmartSum({pos}, bcfg);
            cfgOk = cfgOk && !analyzeAlignment(pos, bcfg, 0, false, false).valid
                && !bm.candidatesValid && !bm.keepPolarity.valid
                && smartSumCopyText(bm, false).isEmpty()
                && smartSumCopyText(bm, true).isEmpty()
                && !autoCrossover(pos, bcfg).valid
                && !analyzeAlignSession({pos}, bcfg).valid;
        }
        check(cfgOk, U("config NaN/Inf/slope sai: không valid/delay/Copy"));
        // Preview NaN/Inf: roi ve trang thai an toan, metrics/duong huu han,
        // delay toi uu tu du lieu tot khong bi lam hong.
        auto pvBad = analyzeAlignment(pos, cfg, nan, true, true);
        check(pvBad.valid && std::isfinite(pvBad.previewDelayMs)
              && std::isfinite(pvBad.previewMatchAfterPct)
              && std::abs(pvBad.delayMs - r.delayMs) < 1e-9
              && allFinite(pvBad.totalAfterDb)
              && allFinite(pvBad.phaseAfterGridDeg),
              U("preview NaN: metrics/đường hữu hạn, delay tối ưu giữ nguyên"));
        auto smPv = analyzeSmartSum({pos}, cfg, inf, true);
        check(smPv.candidatesValid && std::isfinite(smPv.previewDelayMs)
              && allFinite(smPv.predictedPreviewDb)
              && smartSumCopyText(smPv, false).isNotEmpty(),
              U("preview Smart Sum Inf: đường xem trước hữu hạn"));
        // Khoa Copy ca hai candidate: sua hong bat ky truong nao cung chan.
        auto goodSm = analyzeSmartSum({pos}, cfg);
        check(smartSumReliable(goodSm)
              && smartSumCopyText(goodSm, false).isNotEmpty()
              && smartSumCopyText(goodSm, true).isNotEmpty(),
              U("Smart Sum tốt: reliable, Copy A/B mở"));
        bool tamperOk = true;
        auto t1 = goodSm; t1.keepPolarity.delayMs = nan;
        tamperOk = tamperOk && !smartSumReliable(t1)
            && smartSumCopyText(t1, false).isEmpty()
            && smartSumCopyText(t1, true).isEmpty();
        auto t2 = goodSm; t2.invertSub.matchPct = 101.0;
        tamperOk = tamperOk && !smartSumReliable(t2)
            && smartSumCopyText(t2, true).isEmpty();
        auto t3 = goodSm; t3.keepPolarity.addedDelaySubMs = 99.0;
        tamperOk = tamperOk && !smartSumReliable(t3)
            && smartSumCopyText(t3, false).isEmpty();
        auto t4 = goodSm; t4.invertSub.delayMetres = inf;
        tamperOk = tamperOk && !smartSumReliable(t4)
            && smartSumCopyText(t4, true).isEmpty();
        auto t5 = goodSm; t5.bandLowHz = nan;
        tamperOk = tamperOk && !smartSumReliable(t5)
            && smartSumCopyText(t5, false).isEmpty();
        auto t6 = goodSm;
        if (!t6.predictedADb.empty()) t6.predictedADb[0] = nan;
        tamperOk = tamperOk && !smartSumReliable(t6)
            && smartSumCopyText(t6, false).isEmpty();
        check(tamperOk,
              U("candidate/band/đường A NaN-ngoài dải: khóa reliable + Copy cả A/B"));
        // Bao cao voi consensus/X-over bi sua hong: khong in delay.
        auto fakeSess = sess; fakeSess.consensus.delayMs = nan;
        auto fakeRep = alignReport(fakeSess, cfg, &xo, det.marks(), &goodSm);
        auto fakeXo = xo; fakeXo.addedDelaySubMs = inf;
        auto fakeRep2 = alignReport(sess, cfg, &fakeXo, det.marks(), &goodSm);
        check(fakeRep.contains(U("ĐỀ XUẤT CHUNG BỊ CHẶN"))
              && !fakeRep.contains(U("ĐỀ XUẤT CHUNG ("))
              && !fakeRep2.contains(U("AUTO X-OVER: điểm cắt")),
              U("báo cáo consensus/X-over NaN-Inf: không hiện delay giả"));
        double xMag = 0, xPh = 0;
        crossoverResponse(nan, 100, 24, true, xMag, xPh);
        check(std::isfinite(delayMsToMetres(nan, 25.0))
              && std::isfinite(metresToDelayMs(inf, nan))
              && std::isfinite(xMag) && std::isfinite(xPh),
              U("đổi ms/mét + crossoverResponse NaN/Inf: kết quả hữu hạn"));
    }
    log += juce::String(ok ? "SELFTEST PASS" : "SELFTEST FAIL")
         + " stage8 giaothoa/autophase/4mic/xover/chonghu/preset/export/autoalign-band/match/verify/avg/predicted-smart-sum\n";
    return ok;
}
} // namespace mn
