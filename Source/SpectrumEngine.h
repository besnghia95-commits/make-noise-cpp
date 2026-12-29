#pragma once
#include <vector>
#include <atomic>
#include <cstdint>
#include <string>
// Giai doan 2: Spectrum/RTA 1 engine. Pure std (golden test duoc tren Linux).
// Audio thread: push() chi ghi ring, khong cap phat/khoa. UI thread: compute().
namespace mn {
struct SpectrumFrame{
 std::vector<double> bandDb;      // dBFS dai Oct, bin chia trong so phan so tong<=1
 std::vector<double> peakDb;      // Peak hold tung dai
 std::vector<double> centerHz;
 double splDbRelative=-120;       // SPL A tu binPow 1 lan (chua calibrator); im lang=-120
 double rmsDbfs=-120, peakDbfs=-120;
 double band1kDb=-120, dominantHz=0; // tho, truoc weighting/mic-corr/smoothing: cong 1kHz calibrator
 bool valid=false;
};
class SpectrumEngine{
public:
 void prepare(int sampleRate);
 void push(const float* mono,int frames); // audio thread
 // updatePeakHold=false: khung phu (chong hu co dinh 1/12 Oct) khong
 // duoc reset/decay peak-hold cua khung hien thi Oct khac.
 SpectrumFrame compute(int bandsPerOctave,int fft=8192,bool updatePeakHold=true); // 3,6,12,24,48 ; UI thread
 void resetPeak();
 std::string goldenSelfTest(); // sine 1kHz -20dBFS peak
 int sampleRate() const {return sr;}
 static double aWeightDb(double hz); static double cWeightDb(double hz);
 // v0634 specWeight: 0=None/Z 1=A 2=C 3=InvA 4=InvC.
 // Inv = dao dau correction A/C tuong ung, khong bia du lieu.
 static double weightDb(int weight,double hz);
 static void applyWeight(SpectrumFrame& frame,int weight);
private:
 int sr=48000;
 static constexpr int fftSize=8192;
 static constexpr int ringSize=1<<16;
 std::vector<float> ring{std::vector<float>(ringSize,0.0f)};
 std::atomic<uint64_t> writePos{0};
 std::vector<double> peakHold; int peakBands=0;
 std::vector<double> peakHoldUntilSec; double lastPeakUpdateSec=-1;
};

// Chong hu v0651: dinh nho >=9dB, muc >=-55dB, ben >=0.6s,
// toi da 5 diem, Q16, notch theo nho.
struct SpectrumFeedbackPoint{ double hz=0,promDb=0,levelDb=0,notchDb=0,q=16; };
struct SpectrumFeedbackDetector{
 std::vector<SpectrumFeedbackPoint> update(const SpectrumFrame& fr,double dtSec);
 void reset(){ hold_.clear(); }
private:
 std::vector<std::pair<double,double>> hold_; // hz, giay ben
};
double spectrumFeedbackNotchDb(double promDb);
}
