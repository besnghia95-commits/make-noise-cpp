#include "Stage8.h"
#include "Stage7.h" // speedOfSound: c = 331.3 + 0.606*T
#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>

namespace mn {
namespace {
using Cpx = std::complex<double>;
const double PI = 3.14159265358979323846;
juce::String U(const char* s) { return juce::String::fromUTF8(s); }
double wrapDeg(double d) {
    while (d > 180.0) d -= 360.0;
    while (d <= -180.0) d += 360.0;
    return d;
}
bool traceUsable(const AlignTrace& t) {
    return t.frame.valid && t.frame.centerHz.size() >= 4
        && t.frame.centerHz.size() == t.frame.magDb.size()
        && t.frame.centerHz.size() == t.frame.phaseDeg.size()
        && t.frame.centerHz.size() == t.frame.coherence.size();
}
bool sameTraceContent(const AlignTrace& a, const AlignTrace& b) {
    const auto& x = a.frame; const auto& y = b.frame;
    if (x.centerHz.size() != y.centerHz.size() || x.centerHz.empty())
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
    if (n < 2 || hz < f.centerHz.front() || hz > f.centerHz.back()) return false;
    size_t i = 1;
    while (i < n - 1 && f.centerHz[i] < hz) ++i;
    const double f0 = f.centerHz[i - 1], f1 = f.centerHz[i];
    const double t = (f1 > f0) ? std::log(hz / f0) / std::log(f1 / f0) : 0.0;
    auto cpxAt = [&](size_t k) {
        const double mag = std::pow(10.0, f.magDb[k] / 20.0);
        const double ph = f.phaseDeg[k] * PI / 180.0;
        return Cpx(mag * std::cos(ph), mag * std::sin(ph));
    };
    out = cpxAt(i - 1) * (1.0 - t) + cpxAt(i) * t;
    coh = f.coherence[i - 1] * (1.0 - t) + f.coherence[i] * t;
    return true;
}
struct BandPoint { double hz; Cpx full, sub; double weight; double coh = 0; };
// Diem trong dai lo..hi (luoi log 61 diem), trong so sqrt(Coh1*Coh2).
std::vector<BandPoint> bandPointsRange(const AlignPosition& pos, double lo, double hi) {
    std::vector<BandPoint> pts;
    if (lo <= 0 || hi <= lo) return pts;
    for (int i = 0; i <= 60; ++i) {
        const double hz = lo * std::pow(hi / lo, i / 60.0);
        Cpx f, s; double cf = 0, cs = 0;
        if (!interpTrace(pos.full.frame, hz, f, cf)) continue;
        if (!interpTrace(pos.sub.frame, hz, s, cs)) continue;
        const double w = std::sqrt(std::max(0.0, cf) * std::max(0.0, cs));
        if (w < 0.3) continue; // Coherence qua thap: khong tin diem nay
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
    double num = 0, den = 0;
    for (auto& p : pts) {
        const double ph = -2.0 * PI * p.hz * delayMs / 1000.0;
        const Cpx rot = (invert ? -1.0 : 1.0) * Cpx(std::cos(ph), std::sin(ph));
        const Cpx tot = p.full + p.sub * rot;
        num += p.weight * std::norm(tot);
        den += p.weight * (std::norm(p.full) + std::norm(p.sub));
    }
    if (den <= 0) return -60.0;
    return 10.0 * std::log10(std::max(1e-12, num / den));
}
struct DelayChoice { double delayMs = 0; bool invert = false; double score = -60; };
// Quet delay + dao cuc, uu tien delay NHO (v0617): trong cac ung vien
// kem diem tot nhat khong qua 0.05 dB, chon |delay| nho nhat
// (hoa thi khong dao cuc truoc, roi diem cao hon).
DelayChoice scanDelay(const std::vector<std::vector<BandPoint>>& posPts,
                      double scanMs) {
    auto totalScore = [&](double d, bool inv) {
        double s = 0, wsum = 0;
        for (auto& pts : posPts) {
            if (pts.empty()) continue;
            double w = 0; for (auto& p : pts) w += p.weight;
            s += resonanceScore(pts, d, inv) * w; wsum += w;
        }
        return wsum > 0 ? s / wsum : -60.0;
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
    double prevHz = 0, prevDiff = 0; bool havePrev = false;
    double nearestHz = 0, nearestAbs = 1e9;
    for (int i = 0; i <= 200; ++i) {
        const double hz = cfg.fLow * std::pow(cfg.fHigh / cfg.fLow, i / 200.0);
        Cpx f, s; double cf = 0, cs = 0;
        if (!interpTrace(pos.full.frame, hz, f, cf)) continue;
        if (!interpTrace(pos.sub.frame, hz, s, cs)) continue;
        if (cf < 0.5 || cs < 0.5) { havePrev = false; continue; }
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
    r.addedDelaySubMs = ch.delayMs;
    r.invertSub = ch.invert;
    r.scoreAfterDb = ch.score;
    if (std::abs(ch.delayMs) < 0.02) {
        r.speakerToDelay = U("Không cần delay thêm");
        r.delayMs = 0;
    } else if (ch.delayMs > 0) {
        r.speakerToDelay = cfg.trace2Name;
        r.delayMs = ch.delayMs;
    } else {
        // Delay am them vao vet 2 = delay vet 1 mot luong duong tuong duong.
        r.speakerToDelay = cfg.trace1Name;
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
    if (wSum > 0 && !pts.empty()) {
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
    return ms / 1000.0 * speedOfSound(tempC);
}
double metresToDelayMs(double metres, double tempC) {
    const double c = speedOfSound(tempC);
    return c > 0 ? metres / c * 1000.0 : 0.0;
}

AlignResult analyzeAlignment(const AlignPosition& pos, const AlignConfig& cfg,
                             double previewDelayMs, bool previewInvert,
                             bool usePreview) {
    AlignResult r;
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
    const double afterDelay = usePreview ? previewDelayMs : ch.delayMs;
    const bool afterInvert = usePreview ? previewInvert : ch.invert;
    auto totalDbAt = [&](double hz, double d, bool inv) {
        Cpx ff, ss; double a = 0, b = 0;
        if (!interpTrace(pos.full.frame, hz, ff, a)
            || !interpTrace(pos.sub.frame, hz, ss, b)) return -120.0;
        const double ph = -2.0 * PI * hz * d / 1000.0;
        const Cpx tot = ff + ss * (inv ? -1.0 : 1.0) * Cpx(std::cos(ph), std::sin(ph));
        return 20.0 * std::log10(std::max(1e-12, std::abs(tot)));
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
    r.valid = true;
    return r;
}

AlignSessionResult analyzeAlignSession(const std::vector<AlignPosition>& positions,
                                       const AlignConfig& cfg) {
    AlignSessionResult out;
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
    if (wSum > 0 && !pts.empty()) {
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
    // Quet delay tuong doi 0-12 ms: addedDelaySubMs duong = delay
    // vet 2, am = delay vet 1; phat delay nho trong diem (module rieng).
    for (double d = -12.0; d <= 12.0 + 1e-9; d += 0.01) {
        const auto m = smartMetrics(pts, d, invert, positionsUsed);
        const double score = m.rmsDeg + 1.6 * std::abs(d)
                           - 0.08 * m.matchPct;
        if (!best.valid || score < best.score - 1e-9) {
            best.valid = true; best.invertSub = invert;
            best.addedDelaySubMs = d; best.score = score;
            best.matchPct = m.matchPct; best.rmsPhaseDeg = m.rmsDeg;
            best.meanPhaseDeg = m.meanDeg; best.sumGainDb = m.sumGainDb;
            best.confidencePct = m.confidencePct;
        }
    }
    if (std::abs(best.addedDelaySubMs) < 0.02) {
        best.speakerToDelay = U("Không cần delay thêm");
        best.delayMs = 0;
    } else if (best.addedDelaySubMs > 0) {
        best.speakerToDelay = cfg.trace2Name;
        best.delayMs = best.addedDelaySubMs;
    } else {
        best.speakerToDelay = cfg.trace1Name;
        best.delayMs = -best.addedDelaySubMs;
    }
    best.delayMetres = delayMsToMetres(best.delayMs, cfg.tempC);
    return best;
}
} // namespace

SmartSumResult analyzeSmartSum(const std::vector<AlignPosition>& positions,
                               const AlignConfig& cfg,
                               double previewDelayMs, bool previewInvert) {
    SmartSumResult out;
    out.previewDelayMs = previewDelayMs;
    out.previewInvert = previewInvert;
    out.verdictText = U("CHƯA ĐỦ DỮ LIỆU TIN CẬY");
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
                if (mf <= 1e-12 && ms <= 1e-12) continue;
                const double interaction = 2.0 * mf * ms
                    / std::max(1e-18, mf * mf + ms * ms);
                const double geo = std::sqrt(std::max(0.0, cf)
                                           * std::max(0.0, cs));
                const double w = interaction
                    * (0.05 + 0.95 * juce::jlimit(0.0, 1.0, geo));
                if (w <= 0) continue;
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
            if (wSum <= 0) continue;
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
            if (w <= 0) continue;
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

bool smartSumReliable(const SmartSumResult& r) {
    return r.valid && r.candidatesValid && r.recommendValid && r.bandReliable
        && r.meanCoherencePct >= 50.0 && r.coveragePct >= 50.0
        && r.confidencePct >= 35.0;
}
juce::String smartSumCopyText(const SmartSumResult& r, bool invert) {
    const auto& c = invert ? r.invertSub : r.keepPolarity;
    if (!smartSumReliable(r) || !c.valid) return {};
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
    const Cpx h = xoverComplex(hz, fcHz, slopeDbOct, highPass);
    magDb = 20.0 * std::log10(std::max(1e-12, std::abs(h)));
    phaseDeg = wrapDeg(std::arg(h) * 180.0 / PI);
}

XoverResult autoCrossover(const AlignPosition& pos, const AlignConfig& cfg) {
    XoverResult best;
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
            if (w < 0.3) continue;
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
                        totDb.push_back(20.0 * std::log10(std::max(1e-12, std::abs(tot))));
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
                    if (cost < bestFlat) { bestFlat = cost; bestDelay = d; bestInv = inv == 1; }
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
    if (!best.valid)
        best.error = U("Không đủ Coherence vùng 60-160 Hz để gợi ý X-over");
    (void)cfg;
    return best;
}

// --- Chong hu ---
void FeedbackDetector::reset() {
    candidates_.clear(); confirmed_.clear(); hasPrevMedian_ = false;
}
void FeedbackDetector::tick(double dtSec) {
    for (auto& c : candidates_) c.sinceSeenSec += dtSec;
    candidates_.erase(std::remove_if(candidates_.begin(), candidates_.end(),
        [](const Candidate& c) { return c.sinceSeenSec > 1.0; }),
        candidates_.end());
    for (auto& m : confirmed_) { m.ageSec += dtSec; m.sinceSeenSec += dtSec; }
    confirmed_.erase(std::remove_if(confirmed_.begin(), confirmed_.end(),
        [](const FeedbackMark& m) { return m.sinceSeenSec > 6.0; }),
        confirmed_.end());
}
void FeedbackDetector::update(const SpectrumFrame& frame, double dtSec) {
    if (!frame.valid || frame.bandDb.size() < 7
        || frame.bandDb.size() != frame.centerHz.size()) { tick(dtSec); return; }
    std::vector<double> sorted = frame.bandDb;
    std::sort(sorted.begin(), sorted.end());
    const double median = sorted[sorted.size() / 2];
    const double medianDrop = hasPrevMedian_ ? prevMedianDb_ - median : 0.0;
    struct Peak { double hz, level, prominence; };
    std::vector<Peak> peaks;
    const int n = (int)frame.bandDb.size();
    for (int i = 2; i < n - 2; ++i) {
        const double level = frame.bandDb[(size_t)i];
        if (level < -70.0) continue;
        const double neigh = (frame.bandDb[(size_t)i - 2] + frame.bandDb[(size_t)i - 1]
                            + frame.bandDb[(size_t)i + 1] + frame.bandDb[(size_t)i + 2]) / 4.0;
        const double prominence = level - neigh;
        // Dinh hep: cao hon lang gieng >=7dB va cao hon nen chung >=10dB.
        if (prominence >= 7.0 && level - median >= 10.0
            && level >= frame.bandDb[(size_t)i - 1]
            && level >= frame.bandDb[(size_t)i + 1])
            peaks.push_back({frame.centerHz[(size_t)i], level, prominence});
    }
    std::sort(peaks.begin(), peaks.end(),
              [](const Peak& a, const Peak& b) { return a.prominence > b.prominence; });
    if (peaks.size() > 8) peaks.resize(8);
    for (auto& c : candidates_) {
        c.sinceSeenSec += dtSec;
        // Dinh ngat quang (hat/nhac ngan lap lai) khong duoc cong don:
        // mat dinh qua 0.12s thi tinh lai thoi gian ben tu dau.
        if (c.sinceSeenSec > 0.12) { c.sustainedSec = 0.0; c.seenPrevFrame = false; }
    }
    for (auto& p : peaks) {
        Candidate* match = nullptr;
        for (auto& c : candidates_)
            if (std::abs(std::log2(p.hz / c.hz)) < 1.0 / 6.0) { match = &c; break; }
        if (!match) {
            candidates_.push_back({p.hz, p.level, p.prominence, 0.0, 0.0, p.level, false});
            match = &candidates_.back();
        }
        // Ring-out: nen chung sut nhanh ma dinh sut cham hon han.
        if (medianDrop >= 8.0 && (match->levelDb - p.level) <= medianDrop - 6.0)
            match->ringOut = true;
        match->hz = p.hz; match->levelDb = p.level;
        match->prominenceDb = p.prominence;
        // Khung dau tien chi danh dau thay dinh; tu khung ke tiep moi
        // cong dt, nen 0.6s la thoi gian ben that, khong som mot khung.
        if (match->seenPrevFrame) match->sustainedSec += dtSec;
        match->seenPrevFrame = true;
        match->sinceSeenSec = 0.0;
    }
    for (auto& c : candidates_) if (c.sinceSeenSec > 0.0) c.seenPrevFrame = false;
    candidates_.erase(std::remove_if(candidates_.begin(), candidates_.end(),
        [](const Candidate& c) { return c.sinceSeenSec > 1.0; }),
        candidates_.end());
    prevMedianDb_ = median; hasPrevMedian_ = true;
    // Xac nhan hu khi dinh ben >=0.6s (v0628), toi da 8 notch.
    for (auto& m : confirmed_) { m.ageSec += dtSec; m.sinceSeenSec += dtSec; }
    for (auto& c : candidates_) {
        if (c.sustainedSec < 0.6 || c.sinceSeenSec > 0.0) continue; // chi khi dinh con thay khung nay
        FeedbackMark* mark = nullptr;
        for (auto& m : confirmed_)
            if (std::abs(std::log2(c.hz / m.hz)) < 1.0 / 6.0) { mark = &m; break; }
        if (!mark) {
            if (confirmed_.size() >= 8) continue;
            confirmed_.push_back(FeedbackMark());
            mark = &confirmed_.back();
            mark->ageSec = 0.0;
        }
        mark->hz = c.hz; mark->levelDb = c.levelDb;
        mark->prominenceDb = c.prominenceDb;
        mark->notchGainDb = -juce::jlimit(3.0, 12.0, c.prominenceDb * 0.7);
        mark->notchQ = juce::jlimit(8.0, 30.0, 4.0 + c.prominenceDb);
        mark->sinceSeenSec = 0.0;
        mark->ringOut = mark->ringOut || c.ringOut;
        mark->confidence = juce::jlimit(0.0, 1.0,
            0.4 + c.prominenceDb / 40.0 + (c.ringOut ? 0.3 : 0.0)
            + std::min(0.2, c.sustainedSec / 10.0));
    }
    confirmed_.erase(std::remove_if(confirmed_.begin(), confirmed_.end(),
        [](const FeedbackMark& m) { return m.sinceSeenSec > 6.0; }),
        confirmed_.end());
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
    const size_t n = t.frame.centerHz.size();
    t.frame.valid = n >= 4 && t.frame.magDb.size() == n
        && t.frame.phaseDeg.size() == n && t.frame.coherence.size() == n;
    has = t.frame.valid;
    return t.frame.valid;
}
} // namespace

juce::String alignSessionSerialize(const std::vector<AlignPosition>& positions,
                                   const AlignConfig& cfg) {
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
    for (auto& m : marks)
        out += juce::String(m.hz, 1) + "," + juce::String(m.levelDb, 1) + ","
             + juce::String(m.prominenceDb, 1) + "," + juce::String(m.notchGainDb, 1)
             + "," + juce::String(m.notchQ, 1) + "," + (m.ringOut ? "1" : "0")
             + "," + juce::String(m.confidence, 2) + "\n";
    return out;
}
juce::String alignReport(const AlignSessionResult& r, const AlignConfig& cfg,
                         const XoverResult* xover,
                         const std::vector<FeedbackMark>& marks,
                         const SmartSumResult* smartSum) {
    juce::String out = U("MAKE NOISE — BÁO CÁO GIAO THOA SUB–FULL\n");
    out += U("Chỉ đề xuất nhập tay DSP. Không tự mute/ghi DSP/cắt audio. Đo lại Tổng sau khi nhập.\n");
    out += U("Nhiệt độ ") + juce::String(cfg.tempC, 1) + U("°C, vận tốc âm ")
         + juce::String(speedOfSound(cfg.tempC), 2) + " m/s\n";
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
            out += U("; Coherence hình học trung bình ")
                 + juce::String(smartSum->meanCoherencePct, 0)
                 + U("%, độ phủ điểm ≥50% ")
                 + juce::String(smartSum->coveragePct, 0)
                 + U("%, độ tin cậy ")
                 + juce::String(smartSum->confidencePct, 0)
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
        if (!p.valid) { out += p.error + "\n"; continue; }
        out += U("giao ") + juce::String(p.crossoverHz, 1) + " Hz"
             + (p.crossingFound ? "" : U(" (gần nhất, chưa giao)"))
             + U(", lệch pha ") + juce::String(p.phaseDiffDeg, 0) + U("°, Coherence Full/Sub ")
             + juce::String(p.cohFull * 100, 0) + "%/" + juce::String(p.cohSub * 100, 0)
             + U("%, điểm cộng hưởng ") + juce::String(p.scoreBeforeDb, 2)
             + " -> " + juce::String(p.scoreAfterDb, 2) + " dB";
        if (p.hasMeasuredTotal)
            out += U(", Tổng đo thật tại điểm giao ") + juce::String(p.measuredTotalAtFcDb, 1)
                 + U(" dB (dự đoán trước ") + juce::String(p.totalAtFcBeforeDb, 1) + " dB)";
        out += "\n";
    }
    auto& c = r.consensus;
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
    if (c.hasMeasuredTotal)
        out += U("- Kiểm chứng sau nhập DSP (delay đã chốt ")
             + juce::String(c.verifyDelayMs, 2) + U(" ms thêm vào vết 2")
             + (c.verifyInvert ? U(", đảo cực vết 2") : U(", giữ cực tính"))
             + U("): Tổng thật lệch dự đoán RMS ")
             + juce::String(c.verifyRmsDb, 2) + U(" dB, trung bình ")
             + juce::String(c.verifyMeanDb, 2) + U(" dB -> ")
             + (c.verifyPass ? U("ĐẠT") : U("CHƯA ĐẠT, kiểm tra delay/cực tính/gain rồi đo lại"))
             + "\n";
    for (auto& w : c.warnings) out += U("- Cảnh báo: ") + w + "\n";
    if (xover && xover->valid) {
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
    auto sameTrace = [](const AlignTrace& a, const AlignTrace& b) {
        const auto& x = a.frame; const auto& y = b.frame;
        if (x.centerHz.size() != y.centerHz.size() || x.centerHz.empty())
            return false;
        const size_t n = x.centerHz.size();
        for (size_t k = 0; k < n; ++k) {
            if (std::abs(x.centerHz[k] - y.centerHz[k]) > 1e-6
                || std::abs(x.magDb[k] - y.magDb[k]) > 1e-9
                || std::abs(x.phaseDeg[k] - y.phaseDeg[k]) > 1e-9
                || std::abs(x.coherence[k] - y.coherence[k]) > 1e-9)
                return false;
        }
        return true;
    };
    for (auto& t : traces) {
        if (!traceUsable(t)) continue;
        bool duplicate = false;
        for (auto* u : usable) if (sameTrace(t, *u)) { duplicate = true; break; }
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
        if (wSum <= 0) continue;
        const Cpx avg = sum / wSum;
        out.frame.centerHz.push_back(hz);
        out.frame.magDb.push_back(20.0 * std::log10(std::max(1e-12, std::abs(avg))));
        out.frame.phaseDeg.push_back(wrapDeg(std::arg(avg) * 180.0 / PI));
        out.frame.coherence.push_back(cohSum / (double)usable.size());
    }
    out.frame.valid = out.frame.centerHz.size() >= 4;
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
    for (int i = 0; i < 4; ++i) det.update(specWithPeak(-25, -50), 0.05); // 0.2s
    check(det.marks().empty(), U("chống hú: đỉnh thoáng qua chưa báo"));
    for (int i = 0; i < 12; ++i) det.update(specWithPeak(-25, -50), 0.05); // +0.6s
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
    det.update(specWithPeak(-28, -70), 0.05);
    check(!det.marks().empty() && det.marks()[0].ringOut,
          U("chống hú: Ring-out khi nền sụt, đỉnh còn kéo dài"));
    // Mo dan sau 6s khong con dinh.
    for (int i = 0; i < 130; ++i) det.update(specWithPeak(-70, -70), 0.05);
    check(det.marks().empty(), U("chống hú: dấu mờ dần/xóa sau 6s hết hú"));
    // Nhac rong: dinh khong hep (lang gieng cung cao) -> khong bao.
    FeedbackDetector det2;
    SpectrumFrame broad; broad.valid = true;
    for (int i = 0; i <= 60; ++i) {
        const double hz = 20.0 * std::pow(1000.0, i / 60.0);
        broad.centerHz.push_back(hz);
        broad.bandDb.push_back(-30.0 - 6.0 * std::abs(std::log2(hz / 1000.0)));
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
                if (std::abs(std::log2(hz / ph)) < 0.03) db = -24.0;
            f.centerHz.push_back(hz); f.bandDb.push_back(db); f.peakDb.push_back(db);
        }
        return f;
    };
    FeedbackDetector detMulti;
    for (int i = 0; i < 11; ++i) detMulti.update(specWithPeaks({630.0, 2500.0}), 0.05);
    check(detMulti.marks().empty(), U("chống hú: 0,5s chưa đủ bền 0,6s"));
    for (int i = 0; i < 3; ++i) detMulti.update(specWithPeaks({630.0, 2500.0}), 0.05);
    check(detMulti.marks().size() == 2, U("chống hú: nhiều đỉnh bền cùng báo"));
    for (int i = 0; i < 130; ++i) detMulti.update(specWithPeaks({}), 0.05);
    check(detMulti.marks().empty(), U("chống hú: nhiều dấu hết hú thì xóa"));
    FeedbackDetector detBurst;
    for (int burst = 0; burst < 4; ++burst) {
        for (int i = 0; i < 4; ++i) detBurst.update(specWithPeaks({1000.0}), 0.05);
        for (int i = 0; i < 4; ++i) detBurst.update(specWithPeaks({}), 0.05);
    }
    check(detBurst.marks().empty(), U("chống hú: đỉnh ngắn lặp lại không cộng dồn"));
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
    log += juce::String(ok ? "SELFTEST PASS" : "SELFTEST FAIL")
         + " stage8 giaothoa/autophase/4mic/xover/chonghu/preset/export/autoalign-band/match/verify/avg/predicted-smart-sum\n";
    return ok;
}
} // namespace mn
