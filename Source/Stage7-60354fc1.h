#pragma once
#include <JuceHeader.h>
#include <vector>
// Giai doan 7: SubMap 2D/3D. MO HINH DIEM NGUON (point source) don gian:
// moi sub la nguon diem dang huong, ap suat p = sum pol*10^(gain/20)
// * exp(-j*k*r - j*2*pi*f*delay)/r, k=2*pi*f/c, c=331.3+0.606*T.
// Khong mo phong thung loa/huong tinh that/phong/phan xa/mat dat/gio.
// Ket qua chi DE XUAT nhap tay DSP, bat buoc kiem chung lai bang TF
// (Find Delay/Phase/Coherence) tren he sub that sau khi nhap.
namespace mn {
// layout: 0 End-Fired, 1 Cardioid, 2 Ngang, 3 Chong, 4 Tu do (keo tha)
struct SubUnit {
    double x = 0, y = 0, z = 0.5;      // met; y duong huong ve khang gia
    double delayMs = 0, gainDb = 0;
    int polarity = 1;                  // +1 / -1
    int stack = 0;                     // 0 = L, 1 = R
};
struct StackCtl {
    double delayMs = 0, gainDb = 0;
    int polarity = 1;
};
struct SubMapConfig {
    std::vector<SubUnit> subs;         // 2..16 (LR 8/chong)
    StackCtl stack[2];                 // dieu khien rieng stack L / R
    int layout = 2;
    double spacing = 1.0;              // met
    double freq = 63.0;                // Hz mo phong
    double tempC = 25.0;               // do C -> van toc am
    double audWidth = 20.0, audDepth = 15.0, audDist = 8.0; // vung khang gia
    double earZ = 1.6;
    bool anim=false; double micX=0, fc=100; bool wallOn=false; double wallDist=2;
};
struct SubMapMetrics {
    double pctWithin3 = 0;   // % diem khang gia trong +-3 dB quanh trung vi
    double stdDb = 0;        // do lech chuan muc trong vung khang gia
    double medianDb = 0;
    double rearDb = 0;       // muc sau san khau (y=-10m) so trung vi khang gia
    double coherenceCenter = 0; double micDb=0; // muc tai mic (micX, audDist, earZ) // |sum|/sum|.| tai tam khang gia, 0..1
};
// Kiem cfg dung mien subMapParse (layout/spacing/freq/temp/audience/
// micX/fc/wall/stack/sub polarity+stack, moi so huu han). Ham tinh
// toan duoi day tu kiem: cfg invalid cho NaN/metrics NaN/vector rong/
// chuoi rong hoac bao loi ro, khong kep thanh so gia.
bool subMapConfigValid(const SubMapConfig& cfg, juce::String* error = nullptr);
double speedOfSound(double tempC); // tempC NaN/inf -> NaN
// Dung bo cuc 2..16 sub. Tu do (4): giu toa do hien co, chi doi so luong.
// layout/count/spacing ngoai mien hoac NaN: giu nguyen cfg, khong kep.
void applySubLayout(SubMapConfig& cfg, int layout, int count, double spacing);
// Arc delay: diem tham chieu = tam vung khang gia (0, audDist+audDepth/2, earZ).
// Mat song muc tieu: song cau hoi tu dong pha tai diem tham chieu, tuc
// thoi gian toi d_i/c + delay_i bang nhau moi sub. Sub GAN diem dich hon
// (thuong sub giua) nhan delay LON hon: delay_i = (d_max - d_i)/c >= 0,
// sub xa nhat delay 0. (Cong thuc cu (d_i-d_giua)/c nguoc dau, lam lech them.)
void applyArcDelay(SubMapConfig& cfg);
// Muc tuong doi dB tai mot diem (mo hinh diem nguon o tren).
double subPressureDb(const SubMapConfig& cfg, double x, double y, double z);
SubMapMetrics subAudienceMetrics(const SubMapConfig& cfg, int nx = 21, int ny = 15);
// Heatmap nx*ny, x trong [-15,15], y trong [-12, audDist+audDepth+5].
std::vector<double> subHeatmap(const SubMapConfig& cfg, int nx, int ny,
                               double& x0, double& x1, double& y0, double& y1);
// Polar 72 goc ban kinh 15 m, 0 do = truoc (+y), dB so voi huong truoc.
std::vector<double> subPolarDb(const SubMapConfig& cfg);
// Auto-optimization: ha toa do delay/gain tung sub. objective:
// 0 phu deu khang gia, 1 giam sau san khau, 2 can bang. Khong lam xau
// diem tren luoi score 15x11 (metrics bao cao 21x15); stack khong toi
// uu. Objective la/cfg invalid: giu nguyen cfg, metrics NaN.
SubMapMetrics optimizeSubMap(SubMapConfig& cfg, int objective);
juce::String subMapSerialize(const SubMapConfig& cfg);       // preset luu/nap; cfg invalid -> chuoi rong
bool subMapParse(const juce::String& text, SubMapConfig& cfg); // thieu khoa/cat cut -> false, cfg giu nguyen
juce::String subMapExportCsv(const SubMapConfig& cfg);
juce::String subMapReport(const SubMapConfig& cfg, const SubMapMetrics& m);
bool stage7SelfTest(juce::String& log);
} // namespace mn
