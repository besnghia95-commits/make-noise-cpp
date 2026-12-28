#pragma once
#include <JuceHeader.h>
#include "SpectrumEngine.h"
#include "TFEngine.h"
#include <utility>
#include <vector>
// Giai doan 9: phan con thieu kiem chung duoc bang ma/CI sau ra soat 0-8.
// MTW, Mic Correction CSV, Target CSV/House tuy bien (qua Stage6 custom),
// Group Delay, Phase Unwrap, Delay Tracking, Coherence blanking,
// cursor TF day du (UI), Import CSV trace, logo V song bien (hinh hoc
// vector + icon exe), phim tat Auto PEQ/SubMap/Giao Thoa (UI),
// WAV resample, ten app/version khop, checklist test may that (bao cao).
// Setup/ky so/giay phep/khoa key: CHUA LAM, ghi ro trong bao cao, khong gia.
namespace mn {
// Duong cong Hz->dB (Mic Correction / Target CSV), noi suy log-Hz,
// kep hai dau theo diem gan nhat (khong ngoai suy).
struct CurvePoint { double hz = 1000, db = 0; };
using Curve = std::vector<CurvePoint>;
// CSV/TXT: cot hz,db (phan cach , ; tab hoac khoang trang), dong header
// chu bi bo qua, dong # la chu thich. Can >=2 diem, hz 5..48000,
// db -60..60, sap xep tang dan, trung hz thi lay diem sau.
bool parseCurveCsv(const juce::String& text, Curve& out, juce::String& error);
double curveDbAt(const Curve& curve, double hz); // curve rong -> 0
// Ap Mic Correction: cong duong cong vao Spectrum (band+peak) va TF Mag.
// Phase/Coherence khong doi (file hieu chuan mic thong dung chi magnitude).
void applyMicCorrection(SpectrumFrame& frame, const Curve& curve);
void applyMicCorrection(TFFrame& frame, const Curve& curve);
// House tuy bien: +houseDb duoi cornerHz, tap log ve 0 o cornerHz*4
// (2 octave), tren do 0. houseDb co the am (House tram thap).
double houseTargetDb(double hz, double houseDb, double cornerHz);
// Phase unwrap modulo: bo nhay +-360, diem NaN/Inf la khoang trong.
std::vector<double> unwrapPhaseDeg(const TFFrame& frame);
// Group Delay ms = -d(phi)/d(omega), phi unwrap, sai phan trung tam
// theo truc Hz that, kep +-100ms; thieu/NaN -> NaN (khoang trong).
std::vector<double> groupDelayMs(const TFFrame& frame);
// Mat na blanking theo KENH: channel 0=Mag (xet Hz/Mag), 1=Phase/
// GroupDelay (xet Hz/Phase); o trong kenh nay khong an kenh kia.
// Coherence < nguong/thieu/NaN chi blank khi threshold>0.
std::vector<bool> coherenceBlankMask(const TFFrame& frame, double threshold,
                                     int channel = 0);
// MTW (time window): cua so [startMs, startMs+lenMs] quanh IR, mep
// raised-cosine 10% moi ben, DFT truc tiep tai dai 1/6 oct 25Hz..16kHz.
// zeroIndex = chi so mau t=0 trong ir. Delta bien do 1 tai t=0 -> 0dB.
struct MtwResult {
    bool valid = false;
    std::vector<double> hz, magDb;
    double startMs = 0, lenMs = 0;
};
MtwResult mtwSpectrum(const std::vector<double>& ir, double sampleRate,
                      int zeroIndex, double startMs, double lenMs);
// Import CSV trace: header hz/frequency, mag/db/magnitude,
// phase, coherence/coh (khong phan biet hoa thuong); khong header thi
// thu tu hz,mag[,phase[,coh]]. Thieu phase -> 0, thieu coh -> 0
// (ghi ro o UI, khong bia Coherence). Can >=4 diem, hz tang dan sau sap xep.
bool parseTraceCsv(const juce::String& text, TFFrame& out, juce::String& error);
// Delay Tracking: bam uoc luong delay lien tuc, cong Coherence >=0.5,
// nhay >2ms bi giu (can 3 mau lien tiep moi khoa lai), lam muot tau 2s,
// drift ms/phut uoc luong EMA. Tra delay dang bam (ms).
struct DelayTracker {
    double trackedMs = 0, driftMsPerMin = 0;
    bool locked = false;
    int rejectStreak = 0;
    double update(double estimateMs, double coherence, double dtSec);
    void reset() { trackedMs = 0; driftMsPerMin = 0; locked = false;
                   rejectStreak = 0; prevEst_ = 0; }
private:
    double prevEst_ = 0;
};
// Resample WAV ve rate thiet bi: windowed-sinc Blackman cat
// 0,95*min(Nyquist nguon,dich) (chong alias khi ha rate). Rate/mau
// khong huu han hoac ty le >16x -> rong; mau NaN/Inf thay 0.
std::vector<float> resampleAudio(const std::vector<float>& in,
                                 double srcRate, double dstRate);
// Hinh hoc logo MAKE NOISE V song bien, toa do chuan hoa 0..1:
// net V + song sin duoi chan V. GraphPaint ve vector, icon exe dung
// Assets/MakeNoise-icon.png (logo da chot) qua CMake ICON_BIG/SMALL.
struct LogoGeometry {
    std::vector<std::pair<double, double>> vStroke; // (x,y) y huong xuong
    std::vector<std::pair<double, double>> wave;
};
LogoGeometry logoGeometry();
bool stage9SelfTest(juce::String& log);
} // namespace mn
