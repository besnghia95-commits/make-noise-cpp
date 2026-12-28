#pragma once
#include <complex>
#include <string>
#include <vector>
// Live IR that tu TF phuc (P0 duoi Smaart): H(f)=Sxy/Sxx theo bin FFT,
// cua so tan so raised-cosine, trong so Coherence, zero-pad IFFT.
// Khac ban cu suy tu dai Oct 512 mau: day la IR truc tiep tu pho phuc
// trung binh cua TFEngine, dinh truc tiep + delay ms/m + cuc tinh.
namespace mn {
struct LiveIrResult {
    bool valid = false;
    std::vector<double> samples;   // cua so hien thi, chuan hoa dinh=1
    std::vector<double> envelopeDb;// bao hinh dB rel dinh toan cuc, cung luoi
    std::vector<double> logDb;     // 20log10(bien do bao hinh/dinh truc tiep)
    std::vector<double> etcDb;     // 10log10(nang luong IR lam muot 0,25ms/dinh)
    double startMs = -5.0;         // thoi gian mau dau
    double sampleRate = 48000.0;   // luoi mau sau zero-pad (sr * pad)
    double peakMs = 0, peakMeters = 0, peakDb = 0; // dinh truc tiep
    int polarity = 0;              // +1 cung cuc, -1 nguoc cuc
    double coherence = 0;          // trung binh co trong so 100Hz-10kHz
    double confidence = 0;         // 0..1: coherence + do noi dinh
    double reflectionMs = -1, reflectionDb = -120; // phan xa manh nhat sau dinh
    bool lowCoherence = false;     // coherence < 0.5: khong chot delay
    bool aliasSuspect = false;     // dinh gan nua chu ky FFT: co the alias
    double maxUnambiguousMs = 0;   // nua chu ky fftSize/sr (ms)
};
// H theo bin 0..fftSize/2 (fft luy thua 2, sr huu han). Coherence
// rong/thieu/NaN -> 0 va khong valid (khong tu coi coherence=1). Tim dinh trong nua
// chu ky fftSize/sr (ngoai do la alias), phan xa can prominence.
LiveIrResult computeLiveIr(const std::vector<std::complex<double>>& h,
                           const std::vector<double>& coherence,
                           double sampleRate, int fftSize);
// Tong hop H tu cac tap delay (golden/demo): (delayMs, bien do co dau).
std::vector<std::complex<double>> synthTransfer(
    const std::vector<std::pair<double,double>>& taps,
    double sampleRate, int fftSize, double noiseAmp = 0.0,
    unsigned seed = 12345);
// Tracking delay tu dinh IR: cong Coherence>=0.5, nhay >1ms (phan xa
// nhay dinh) can 3 mau lien tiep gan nhau moi khoa lai, lam muot tau 1s,
// drift ms/phut. Tra delay dang bam.
struct IrDelayTracker {
    double trackedMs = 0, driftMsPerMin = 0;
    bool locked = false;
    int rejectStreak = 0;
    double update(double estimateMs, double coherence, double dtSec);
    void reset() { trackedMs = 0; driftMsPerMin = 0; locked = false;
                   rejectStreak = 0; candMs_ = 0; prevEst_ = 0; }
private:
    double candMs_ = 0, prevEst_ = 0;
};
// Gia tri khung tren TF tai ms: mode 0=Lin %, 1=Log dB, 2=ETC dB.
// Ngoai cua so/ chua co IR tra NaN de readout ghi ro chua co du lieu.
double irTopValueAtMs(const LiveIrResult& ir,int mode,double ms);

// Sweep giai chap v0637: H=Y/X dieu hoa eps=max|X|^2*1e-6,
// FFT 1048576, IR qua IFFT lien hop, bands 1/48 Oct bu delay dinh.
struct SweepDeconvResult{
 bool valid=false; double peakMs=0; std::string note;
 std::vector<double> centerHz,magDb,phaseDeg,coherencePct,ir;
};
SweepDeconvResult sweepDeconv(const std::vector<float>& mea,
 const std::vector<float>& ref,int sampleRate=48000);
bool liveIrSelfTest(std::string& log);
} // namespace mn
