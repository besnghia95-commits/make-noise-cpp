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
struct BandPoint { double hz; Cpx full, sub; double weight; };
// Diem vung giao fc/sqrt2..fc*sqrt2, trong so sqrt(CohFull*CohSub).
std::vector<BandPoint> bandPoints(const AlignPosition& pos, double fc) {
    std::vector<BandPoint> pts;
    for (int i = 0; i <= 40; ++i) {
        const double hz = fc / std::sqrt(2.0) * std::pow(2.0, i / 40.0);
        Cpx f, s; double cf = 0, cs = 0;
        if (!interpTrace(pos.full.frame, hz, f, cf)) continue;
        if (!interpTrace(pos.sub.frame, hz, s, cs)) continue;
        const double w = std::sqrt(std::max(0.0, cf) * std::max(0.0, cs));
        if (w < 0.3) continue; // Coherence qua thap: khong tin diem nay
        pts.push_back({hz, f, s, w});
    }
    return pts;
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
        r.speakerToDelay = "Sub";
        r.delayMs = ch.delayMs;
    } else {
        // Delay am them vao Sub = delay Full mot luong duong tuong duong.
        r.speakerToDelay = "Full";
        r.delayMs = -ch.delayMs;
    }
    r.delayMetres = delayMsToMetres(r.delayMs, cfg.tempC);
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
    const double fc = findCrossover(pos, cfg, crossing);
    if (fc <= 0) {
        r.error = U("Không có vùng Coherence ≥50% chung của Full/Sub trong dải giao thoa");
        return r;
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
    auto pts = bandPoints(pos, fc);
    if (pts.size() < 5) {
        r.error = U("Vùng giao Coherence quá thấp, đo lại gần hơn/ít ồn hơn");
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
    for (int i = 0; i <= 80; ++i) {
        const double hz = cfg.fLow * std::pow(cfg.fHigh / cfg.fLow, i / 80.0);
        Cpx ff, ss; double a = 0, b = 0;
        if (!interpTrace(pos.full.frame, hz, ff, a)
            || !interpTrace(pos.sub.frame, hz, ss, b)) continue;
        r.gridHz.push_back(hz);
        r.fullDb.push_back(20.0 * std::log10(std::max(1e-12, std::abs(ff))));
        r.subDb.push_back(20.0 * std::log10(std::max(1e-12, std::abs(ss))));
        r.totalBeforeDb.push_back(totalDbAt(hz, 0.0, false));
        r.totalAfterDb.push_back(totalDbAt(hz, afterDelay, afterInvert));
        r.phaseDiffGridDeg.push_back(wrapDeg((std::arg(ss) - std::arg(ff)) * 180.0 / PI));
    }
    if (!crossing)
        r.warnings.add(U("Full/Sub chưa giao nhau trong dải, điểm hiển thị là điểm gần nhất — cân gain hoặc đổi điểm cắt"));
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
            allPts.push_back(bandPoints(positions[i], r.crossoverHz));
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
    for (auto& c : candidates_) c.sinceSeenSec += dtSec;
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
        match->sustainedSec += dtSec;
        match->sinceSeenSec = 0.0;
    }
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
                         const std::vector<FeedbackMark>& marks) {
    juce::String out = U("MAKE NOISE — BÁO CÁO GIAO THOA SUB–FULL\n");
    out += U("Chỉ đề xuất nhập tay DSP. Không tự mute/ghi DSP/cắt audio. Đo lại Tổng sau khi nhập.\n");
    out += U("Nhiệt độ ") + juce::String(cfg.tempC, 1) + U("°C, vận tốc âm ")
         + juce::String(speedOfSound(cfg.tempC), 2) + " m/s\n";
    if (!r.valid) { out += U("Chưa phân tích được: ") + r.error + "\n"; return out; }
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
    for (auto& w : c.warnings) out += U("- Cảnh báo: ") + w + "\n";
    if (xover && xover->valid) {
        out += U("AUTO X-OVER: điểm cắt ") + juce::String(xover->fcHz, 0) + " Hz, "
             + xover->filterName + U(" (Full thông cao, Sub thông thấp), delay thêm Sub ")
             + juce::String(xover->addedDelaySubMs, 2) + " ms"
             + (xover->invertSub ? U(", đảo cực Sub") : "")
             + U(", phẳng RMS vùng giao ") + juce::String(xover->flatRmsDb, 2) + " dB\n";
        out += U("Định nghĩa slope/Q của DSP thật có thể khác mô hình, đo lại sau khi nhập.\n");
    }
    if (!marks.empty()) {
        out += U("CHỐNG HÚ (notch đề xuất nhập tay, không tự cắt):\n");
        out += feedbackNotchCsv(marks);
    }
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
    // Preset vong tron + bao cao/export.
    auto preset = alignSessionSerialize(session, cfg);
    std::vector<AlignPosition> loaded; AlignConfig cfg2;
    check(alignSessionParse(preset, loaded, cfg2) && loaded.size() == 4
          && loaded[0].hasFull && loaded[0].hasSub,
          U("preset Giao Thoa lưu/nạp 4 vị trí"));
    auto rep = alignReport(sess, cfg, &xo, det.marks());
    check(rep.contains(U("nhập tay DSP")) && rep.contains("AUTO X-OVER")
          && feedbackNotchCsv(det.marks()).startsWith("hz,"),
          U("báo cáo + CSV notch, ghi rõ nhập tay DSP"));
    log += juce::String(ok ? "SELFTEST PASS" : "SELFTEST FAIL")
         + " stage8 giaothoa/autophase/4mic/xover/chonghu/preset/export\n";
    return ok;
}
} // namespace mn
