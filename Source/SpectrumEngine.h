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
 SpectrumFrame compute(int bandsPerOctave,int fft=8192); // 3,6,12,24,48 ; UI thread
 void resetPeak();
 std::string goldenSelfTest(); // sine 1kHz -20dBFS peak
 int sampleRate() const {return sr;}
 static double aWeightDb(double hz); static double cWeightDb(double hz);
private:
 int sr=48000;
 static constexpr int fftSize=8192;
 static constexpr int ringSize=1<<16;
 std::vector<float> ring{std::vector<float>(ringSize,0.0f)};
 std::atomic<uint64_t> writePos{0};
 std::vector<double> peakHold; int peakBands=0;
};
}
