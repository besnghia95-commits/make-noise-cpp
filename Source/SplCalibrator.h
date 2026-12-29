#pragma once
#include <JuceHeader.h>
#include <cmath>
#include <functional>
#include <string>
// SPL calibrator wizard 94/114 dB (1 kHz). Logic thuan trong struct
// CalibratorSession (test duoc khong can thiet bi); hop thoai chi lay mau
// RMS dBFS tuong doi (chua cong Cal Offset) qua callback cua MainComponent.
// Chua chay wizard thanh cong thi SPL van la tuong doi, khong goi tuyet doi.
namespace mn {
struct CalibratorSession {
    double targetDb = 94.0;   // 94 hoac 114 dB SPL cua calibrator
    int channel = 0;          // kenh vao dang chon (0/1)
    double dtSec = 0.05;      // chu ky lay mau cua timer UI
    long count = 0, clipCount = 0, lowCount = 0, gateCount = 0;
    double energySum = 0, dbSum = 0, dbSqSum = 0;
    double minDb = 999, maxDb = -999;
    void reset(double target, int ch) {
        targetDb = target; channel = ch;
        count = clipCount = lowCount = gateCount = 0;
        energySum = dbSum = dbSqSum = 0; minDb = 999; maxDb = -999;
    }
    // rmsDbfs: muc tuong doi chua cong offset; peakDbfs de bat clip.
    // Tra false neu mau khong hop le (chua chay do / NaN / qua nho).
    // band1kDb/dominantHz tho tu frame dung kenh: cong 1 kHz cua calibrator.
    // Thieu thong tin cong (-120/0) thi khong tinh mau, khong doan.
    bool addSample(double rmsDbfs, double peakDbfs,
                   double band1kDb = -120.0, double dominantHz = 0.0) {
        if (!std::isfinite(rmsDbfs) || !std::isfinite(peakDbfs)
            || rmsDbfs <= -119.0 || rmsDbfs > 0.0 || peakDbfs > 3.0) return false;
        if (rmsDbfs < -90.0) { ++lowCount; return false; }
        if (!std::isfinite(band1kDb) || !std::isfinite(dominantHz)
            || dominantHz < 800.0 || dominantHz > 1250.0
            || band1kDb < rmsDbfs - 6.0) { ++gateCount; return false; }
        if (std::isfinite(peakDbfs) && peakDbfs >= -0.5) ++clipCount;
        ++count;
        energySum += std::pow(10.0, rmsDbfs / 10.0);
        dbSum += rmsDbfs; dbSqSum += rmsDbfs * rmsDbfs;
        minDb = std::min(minDb, rmsDbfs); maxDb = std::max(maxDb, rmsDbfs);
        return true;
    }
    double durationSec() const { return count * dtSec; }
    double measuredDb() const { // trung binh nang luong (Leq cua mau)
        return count ? 10.0 * std::log10(energySum / (double)count) : -120.0;
    }
    double stdDb() const {
        if (count < 2) return 0;
        double mean = dbSum / (double)count;
        double var = dbSqSum / (double)count - mean * mean;
        return std::sqrt(std::max(0.0, var));
    }
    double offsetDb() const { return targetDb - measuredDb(); }
    // Du dieu kien ap dung: >=3 giay mau, on dinh, khong clip, muc hop ly,
    // offset trong gioi han Cal Offset hien hanh cua app (-50..150).
    bool ready() const {
        return count >= 60 && durationSec() >= 3.0 && clipCount == 0
            && stdDb() <= 1.0 && measuredDb() >= -80.0 && measuredDb() <= -3.0
            && offsetDb() >= -50.0 && offsetDb() <= 150.0
            && (targetDb == 94.0 || targetDb == 114.0)
            && channel >= 0 && channel <= 7;
    }
    std::string verdict() const {
        if (count == 0 && gateCount > 0) return "khong thay tone 1 kHz cua calibrator (cong 1kHz): gan khit calibrator, tat tieng on khac";
        if (count == 0) return "chua co mau: mo thiet bi, bam Chay, gan calibrator vao mic";
        if (clipCount > 0) return "CLIP: giam gain mic roi do lai";
        if (durationSec() < 3.0) return "dang do, giu yen calibrator";
        if (stdDb() > 1.0) return "muc chua on dinh (lech >1 dB), kiem tra gan mic/tieng on";
        if (measuredDb() < -80.0) return "muc qua nho, tang gain hoac kiem tra kenh mic";
        if (measuredDb() > -3.0) return "muc qua lon gan clip, giam gain mic";
        if (!ready()) return "chua du dieu kien ap dung";
        return "dat: ap dung duoc";
    }
};
// Trang thai da hieu chuan theo tung kenh, luu file rieng
// spl-calibration.json (khong chen schema settings dem dung so truong).
enum class SplCalLoadStatus { missing, ok, partial, corrupt };
struct SplCalState {
    bool calibrated[8]{};
    double targetDb[8]{94,94,94,94,94,94,94,94};
    double offsetDb[8]{};
    juce::String dateIso[8];
    // Khoa thiet bi luc hieu chuan: backend|inputId|rate|kenh. Doi thiet bi/
    // backend/rate thi khoa khac -> khong con calibrated. Gain ngoai app
    // (nut gain soundcard) app khong doc duoc: doi gain phai hieu chuan lai.
    juce::String deviceKey[8];
    SplCalLoadStatus loadStatus = SplCalLoadStatus::missing;
    juce::String loadError;
    bool calibratedFor(int ch, const juce::String& key) const;
    void invalidate(int ch) { if (ch >= 0 && ch <= 7) calibrated[ch] = false; }
    static juce::File defaultFile();
    // Tra true chi khi file tot hoan toan (status ok). File mot
    // phan hong tra false, status partial, kenh tot van doc duoc
    // nhung caller phai bao nguoi dung; file hong status corrupt.
    bool load(const juce::File& f, juce::String* error = nullptr);
    bool save(const juce::File& f) const;
};
// Khoa ap dung: chi luu khi khoa thiet bi luc mo wizard (keyAtOpen) van
// dung nguyen luc bam Ap dung va kenh khong doi. Doi device/backend/rate/
// kenh sau khi do xong ma van luu thi offset se gan sai thiet bi moi.
inline bool calApplyAllowed(const juce::String& keyAtOpen,
                            const juce::String& keyNow,
                            int channelAtOpen, int channelNow) {
    return keyAtOpen.isNotEmpty() && keyNow == keyAtOpen
        && channelAtOpen >= 0 && channelAtOpen <= 7
        && channelNow == channelAtOpen;
}
// Gain mic ngoai app (nut gain soundcard/preamp) app khong doc duoc.
inline const char* splGainWarning() {
    return "CẢNH BÁO GAIN: giữ nguyên gain mic như lúc hiệu chuẩn; "
           "đổi gain mic/preamp thì SPL sai và phải hiệu chuẩn lại.";
}
// Mo wizard: sample tra RMS tuong doi cua kenh dang chon
// (<= -119 neu chua chay do). onApply(offsetDb, targetDb, channel) chi goi
// khi session ready + khoa con nguyen; tra false thi wizard khong dong,
// khong luu gi. lockOk kiem tra khoa thiet bi/kenh/engine dang chay:
// khoa vo giua chung thi mau da do bi xoa, bat do lai.
struct CalSample { double rmsDbfs = -120, peakDbfs = -120, band1kDb = -120, dominantHz = 0; };
// Kiem tham so wizard: kenh 0..7 va du sample/onApply/lockOk.
// Thieu khoa thiet bi thi khong mo wizard, khong ap offset mu.
inline bool splWizardArgsValid(int channel, bool hasSample,
                               bool hasOnApply, bool hasLockOk) {
    return channel >= 0 && channel <= 7 && hasSample && hasOnApply
        && hasLockOk;
}
bool showSplCalibratorWizard(juce::Component* parent, int channel,
                             std::function<CalSample()> sample,
                             std::function<bool(double, double, int)> onApply,
                             std::function<bool()> lockOk = nullptr);
bool splCalibratorSelfTest(juce::String& log);
} // namespace mn
