#include "SplCalibrator.h"
namespace mn {
juce::File SplCalState::defaultFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Make Noise").getChildFile("spl-calibration.json");
}
bool SplCalState::load(const juce::File& f) {
    for(int i=0;i<8;++i){calibrated[i]=false;targetDb[i]=94;offsetDb[i]=0;dateIso[i]={};deviceKey[i]={};}
    if (!f.existsAsFile()) return false;
    auto v = juce::JSON::parse(f.loadFileAsString());
    auto* o = v.getDynamicObject();
    auto corrupt = [&] {
        // File hong: giu ban sao .corrupt.json, khong tin calibrated nao.
        f.copyFileTo(f.getSiblingFile("spl-calibration.corrupt.json"));
        for(int i=0;i<8;++i)calibrated[i]=false;
        return false;
    };
    if (o == nullptr) return corrupt();
    for (int i = 0; i < 8; ++i) {
        auto s = juce::String(i);
        bool has=o->hasProperty("calibrated" + s) && o->hasProperty("offsetDb" + s)
            && o->hasProperty("targetDb" + s);
        if (!has) { if (i < 2) return corrupt(); continue; } // file cu 2 kenh
        auto calibratedValue = o->getProperty("calibrated" + s);
        auto targetValue = o->getProperty("targetDb" + s);
        auto offsetValue = o->getProperty("offsetDb" + s);
        auto dateValue = o->getProperty("dateIso" + s);
        auto deviceValue = o->getProperty("deviceKey" + s);
        bool typesOk = calibratedValue.isBool()
            && (targetValue.isDouble() || targetValue.isInt())
            && (offsetValue.isDouble() || offsetValue.isInt())
            && (!o->hasProperty("dateIso" + s) || dateValue.isString())
            && (!o->hasProperty("deviceKey" + s) || deviceValue.isString());
        if (!typesOk) continue;
        calibrated[i] = (bool)calibratedValue;
        targetDb[i] = (double)targetValue;
        offsetDb[i] = (double)offsetValue;
        dateIso[i] = dateValue.toString();
        deviceKey[i] = deviceValue.toString();
        // Bien: target chi 94/114, offset huu han trong -50..150,
        // calibrated phai co khoa thiet bi + ngay; thieu la bo calibrated
        // (file ban cu chua co khoa thi hieu chuan lai, khong tu tin).
        if ((targetDb[i] != 94.0 && targetDb[i] != 114.0)
            || !std::isfinite(offsetDb[i])
            || offsetDb[i] < -50.0 || offsetDb[i] > 150.0) {
            calibrated[i] = false; targetDb[i] = 94; offsetDb[i] = 0;
            dateIso[i] = {}; deviceKey[i] = {};
        } else if (deviceKey[i].isEmpty() || dateIso[i].isEmpty()) {
            calibrated[i] = false;
        }
    }
    return true;
}
bool SplCalState::save(const juce::File& f) const {
    for (int i = 0; i < 8; ++i) {
        if ((targetDb[i] != 94.0 && targetDb[i] != 114.0)
            || !std::isfinite(offsetDb[i])
            || offsetDb[i] < -50.0 || offsetDb[i] > 150.0
            || (calibrated[i] && (dateIso[i].isEmpty() || deviceKey[i].isEmpty())))
            return false;
    }
    auto* o = new juce::DynamicObject();
    for (int i = 0; i < 8; ++i) {
        auto s = juce::String(i);
        o->setProperty("calibrated" + s, calibrated[i]);
        o->setProperty("targetDb" + s, targetDb[i]);
        o->setProperty("offsetDb" + s, offsetDb[i]);
        o->setProperty("dateIso" + s, dateIso[i]);
        o->setProperty("deviceKey" + s, deviceKey[i]);
    }
    f.getParentDirectory().createDirectory();
    auto tmp = f.getSiblingFile(f.getFileName() + ".tmp");
    if (!tmp.replaceWithText(juce::JSON::toString(juce::var(o)))) return false;
    // Kiem tra lai truoc khi thay file that.
    SplCalState back;
    if (!back.load(tmp)) { tmp.deleteFile(); return false; }
    for (int i = 0; i < 8; ++i) {
        if (back.calibrated[i] != calibrated[i]
            || back.targetDb[i] != targetDb[i]
            || std::abs(back.offsetDb[i] - offsetDb[i]) > 1e-9
            || back.dateIso[i] != dateIso[i]
            || back.deviceKey[i] != deviceKey[i]) {
            tmp.deleteFile();
            return false;
        }
    }
    return tmp.moveFileTo(f);
}
namespace {
juce::String U(const char* t) { return juce::String::fromUTF8(t); }
struct Wizard final : juce::Component, juce::Timer {
    int channel;
    std::function<CalSample()> sample;
    std::function<bool(double, double, int)> onApply;
    std::function<bool()> lockOk;
    CalibratorSession session;
    bool measuring = false;
    bool lockBroken = false; // doi device/kenh/engine sau khi do: xoa mau
    juce::Label title, guide, live, verdict;
    juce::ComboBox targetBox;
    juce::TextButton startBtn, applyBtn, cancelBtn;
    Wizard(int ch, std::function<CalSample()> s,
           std::function<bool(double, double, int)> a,
           std::function<bool()> lock)
        : channel(juce::jlimit(0, 7, ch)), sample(std::move(s)),
          onApply(std::move(a)), lockOk(std::move(lock)) {
        session.reset(94.0, channel);
        title.setText(U("Hiệu chuẩn SPL bằng calibrator — Kênh vào ") + juce::String(channel + 1),
                      juce::dontSendNotification);
        title.setFont(juce::FontOptions("Segoe UI", 17.0f, juce::Font::bold));
        guide.setText(U("1) Gắn calibrator (94/114 dB, 1 kHz) khít vào mic kênh đang chọn. "
                        "2) Mở thiết bị và bấm Chạy đo trước. 3) Chọn mức calibrator, bấm Bắt đầu đo, "
                        "giữ yên ít nhất 3 giây. 4) Đạt mới bấm Áp dụng. "
                        "Chưa hiệu chuẩn thì SPL vẫn là tương đối. Đổi thiết bị/backend/rate/kênh "
                        "sau khi đo thì mẫu bị xóa, phải đo lại. Chưa có OSHA/NIOSH dose/TWA. ")
                        + U(splGainWarning()),
                      juce::dontSendNotification);
        guide.setJustificationType(juce::Justification::topLeft);
        targetBox.addItemList({"94 dB", "114 dB"}, 1);
        targetBox.setSelectedId(1, juce::dontSendNotification);
        targetBox.onChange = [this] {
            session.reset(targetBox.getSelectedId() == 2 ? 114.0 : 94.0, channel);
            measuring = false; startBtn.setButtonText(U("Bắt đầu đo")); refresh();
        };
        startBtn.setButtonText(U("Bắt đầu đo"));
        startBtn.onClick = [this] {
            if (!measuring && lockOk && !lockOk()) {
                lockBroken = true; refresh(); return;
            }
            measuring = !measuring;
            if (measuring) { lockBroken = false;
                session.reset(targetBox.getSelectedId() == 2 ? 114.0 : 94.0, channel); }
            startBtn.setButtonText(measuring ? U("Dừng đo") : U("Bắt đầu đo"));
            refresh();
        };
        applyBtn.setButtonText(U("Áp dụng Cal Offset"));
        applyBtn.onClick = [this] {
            // Khoa vo (doi device/kenh sau khi do) thi khong luu, khong dong.
            if (!session.ready() || (lockOk && !lockOk())) {
                lockBroken = true; refresh(); return;
            }
            if (onApply && !onApply(session.offsetDb(), session.targetDb, channel)) {
                lockBroken = true; refresh(); return;
            }
            if (auto* d = findParentComponentOfClass<juce::DialogWindow>()) d->exitModalState(1);
        };
        cancelBtn.setButtonText(U("Hủy"));
        cancelBtn.onClick = [this] {
            if (auto* d = findParentComponentOfClass<juce::DialogWindow>()) d->exitModalState(0);
        };
        for (auto* c : {(juce::Component*)&title, (juce::Component*)&guide,
                        (juce::Component*)&live, (juce::Component*)&verdict,
                        (juce::Component*)&targetBox, (juce::Component*)&startBtn,
                        (juce::Component*)&applyBtn, (juce::Component*)&cancelBtn})
            addAndMakeVisible(c);
        setSize(580, 390);
        startTimerHz(20);
        refresh();
    }
    void timerCallback() override {
        if (lockOk && !lockOk() && (measuring || session.count > 0)) {
            // Doi device/kenh/engine giua chung hoac sau khi do xong:
            // xoa mau cu, khong cho ap dung offset cua thiet bi cu.
            session.reset(targetBox.getSelectedId() == 2 ? 114.0 : 94.0, channel);
            measuring = false; lockBroken = true;
            startBtn.setButtonText(U("Bắt đầu đo"));
        } else if (measuring) { auto s = sample();
            session.addSample(s.rmsDbfs, s.peakDbfs, s.band1kDb, s.dominantHz); }
        refresh();
    }
    void refresh() {
        double rms = sample().rmsDbfs;
        live.setText(U("Mức hiện tại (tương đối): ")
            + (rms <= -119.0 ? U("-- dBFS (chưa chạy đo)") : juce::String(rms, 1) + " dBFS")
            + U(" | Đã đo: ") + juce::String(session.durationSec(), 1) + U(" giây")
            + U(" | Trung bình: ") + (session.count ? juce::String(session.measuredDb(), 2) + " dBFS" : juce::String("--"))
            + U(" | Lệch: ") + juce::String(session.stdDb(), 2) + " dB"
            + U(" | Cal Offset tính được: ")
            + (session.count ? juce::String(session.offsetDb(), 2) + " dB" : juce::String("--")),
            juce::dontSendNotification);
        verdict.setText(lockBroken
            ? U("CHƯA KHÓA ĐƯỢC THIẾT BỊ/KÊNH (đã đổi sau khi đo hoặc chưa Chạy): mẫu cũ đã xóa, không lưu offset sai thiết bị. "
                "Khai đúng thiết bị/kênh, bấm Chạy rồi Bắt đầu đo lại. ")
              + U(splGainWarning())
            : U("Trạng thái: ") + U(session.verdict().c_str())
            + (session.clipCount ? U(" (clip ") + juce::String((int)session.clipCount) + U(" mẫu)") : juce::String()),
            juce::dontSendNotification);
        applyBtn.setEnabled(session.ready() && !lockBroken
                            && (!lockOk || lockOk()));
    }
    void resized() override {
        auto a = getLocalBounds().reduced(12);
        title.setBounds(a.removeFromTop(30));
        guide.setBounds(a.removeFromTop(112));
        auto row = a.removeFromTop(36);
        targetBox.setBounds(row.removeFromLeft(120).reduced(2));
        startBtn.setBounds(row.removeFromLeft(140).reduced(2));
        applyBtn.setBounds(row.removeFromLeft(180).reduced(2));
        cancelBtn.setBounds(row.reduced(2));
        live.setBounds(a.removeFromTop(56));
        verdict.setBounds(a);
    }
};
} // namespace
void showSplCalibratorWizard(juce::Component* parent, int channel,
                             std::function<CalSample()> sample,
                             std::function<bool(double, double, int)> onApply,
                             std::function<bool()> lockOk) {
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new Wizard(channel, std::move(sample),
                                  std::move(onApply), std::move(lockOk)));
    o.dialogTitle = U("Amplitude Calibration — Calibrator 94/114 dB");
    o.componentToCentreAround = parent;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}
bool splCalibratorSelfTest(juce::String& log) {
    bool ok = true;
    auto chk = [&](bool c, const char* name) {
        log += juce::String(c ? "PASS splcal " : "FAIL splcal ") + name + "\n"; ok = ok && c;
    };
    auto near = [](double a, double b, double t) { return std::abs(a - b) <= t; };
    // 94 dB calibrator doc -20 dBFS on dinh 4 giay -> offset 114
    { CalibratorSession s; s.reset(94, 0);
      for (int i = 0; i < 80; ++i) s.addSample(-20.0, -17.0, -20.5, 1000.0);
      chk(s.ready() && near(s.measuredDb(), -20, 0.01) && near(s.offsetDb(), 114, 0.01),
          "94dB -20dBFS offset 114 ready"); }
    // 114 dB doc -6 dBFS -> offset 120, kenh 2
    { CalibratorSession s; s.reset(114, 1);
      for (int i = 0; i < 80; ++i) s.addSample(-6.0, -3.0, -6.5, 1000.0);
      chk(s.ready() && s.channel == 1 && near(s.offsetDb(), 120, 0.01),
          "114dB kenh2 offset 120"); }
    // Chua du 3 giay khong ready
    { CalibratorSession s; s.reset(94, 0);
      for (int i = 0; i < 40; ++i) s.addSample(-20.0, -17.0, -20.5, 1000.0);
      chk(!s.ready(), "2 giay chua ready"); }
    // Clip chan ap dung
    { CalibratorSession s; s.reset(94, 0);
      for (int i = 0; i < 80; ++i) s.addSample(-1.0, -0.1, -1.5, 1000.0);
      chk(!s.ready() && s.clipCount == 80, "clip chan ready"); }
    // Dao dong lon chan ap dung
    { CalibratorSession s; s.reset(94, 0);
      for (int i = 0; i < 80; ++i) s.addSample(i % 2 ? -30.0 : -15.0, -12.0, i % 2 ? -30.5 : -15.5, 1000.0);
      chk(!s.ready() && s.stdDb() > 1.0, "lech >1dB chan ready"); }
    // Mau rac / qua nho bi loai, khong tinh vao trung binh
    { CalibratorSession s; s.reset(94, 0);
      chk(!s.addSample(-120, -120) && !s.addSample(-100, -90) && s.count == 0,
          "mau rac/qua nho bi loai"); }
    // Target sai khong ready
    { CalibratorSession s; s.reset(100, 0);
      for (int i = 0; i < 80; ++i) s.addSample(-20.0, -17.0, -20.5, 1000.0);
      chk(!s.ready(), "target ngoai 94/114 chan ready"); }
    // Luu/doc trang thai theo kenh, file tam tu xoa
    { auto f = juce::File::getSpecialLocation(juce::File::tempDirectory)
                   .getChildFile("mn-splcal-selftest.json");
      SplCalState st; st.calibrated[1] = true; st.targetDb[1] = 114;
      st.offsetDb[1] = 120.5; st.dateIso[1] = "2026-12-28T00:00:00";
      st.deviceKey[1] = "ASIO|umc204hd|48000|1";
      bool saved = st.save(f);
      SplCalState back; bool loaded = saved && back.load(f);
      chk(loaded && !back.calibrated[0] && back.calibrated[1]
              && near(back.offsetDb[1], 120.5, 0.001)
              && back.calibratedFor(1, "ASIO|umc204hd|48000|1")
              && !back.calibratedFor(1, "WinMM|xs|48000|1"),
          "luu/doc calibrated theo kenh+khoa thiet bi, doi thiet bi bo calibrated");
      f.deleteFile(); }
    // Cong 1kHz: tone 250Hz / band1k yeu / thieu thong tin cong deu bi loai
    { CalibratorSession s; s.reset(94, 0);
      for (int i = 0; i < 80; ++i) s.addSample(-20.0, -17.0, -40.0, 250.0);
      chk(!s.ready() && s.count == 0 && s.gateCount == 80, "gate 1kHz chan tone 250Hz"); }
    { CalibratorSession s; s.reset(94, 0);
      for (int i = 0; i < 80; ++i) s.addSample(-20.0, -17.0);
      chk(!s.ready() && s.count == 0, "thieu thong tin cong 1kHz khong tinh mau"); }
    // Bien: rms duong / NaN bi loai
    { CalibratorSession s; s.reset(94, 0);
      chk(!s.addSample(5.0, 6.0, 4.0, 1000.0)
          && !s.addSample(std::nan(""), -17.0, -20.0, 1000.0) && s.count == 0,
          "bien rms duong/NaN bi loai"); }
    // File hong + thieu khoa thiet bi + offset ngoai bien
    { auto f = juce::File::getSpecialLocation(juce::File::tempDirectory)
                   .getChildFile("mn-splcal-selftest.json");
      f.replaceWithText("{hong json");
      SplCalState st; bool loaded = st.load(f);
      chk(!loaded && !st.calibrated[0] && !st.calibrated[1]
          && f.getSiblingFile("spl-calibration.corrupt.json").existsAsFile(),
          "file hong: bo calibrated, giu .corrupt.json");
      f.getSiblingFile("spl-calibration.corrupt.json").deleteFile();
      SplCalState valid; valid.calibrated[0] = true; valid.offsetDb[0] = 114.0;
      valid.dateIso[0] = "2026-12-28T00:00:00";
      valid.deviceKey[0] = "ASIO|dev|48000|0";
      bool validSaved = valid.save(f);
      auto validText = f.loadFileAsString();
      SplCalState old; old.calibrated[0] = true; old.offsetDb[0] = 999.0;
      old.dateIso[0] = "2026-12-28T00:00:00"; // khong deviceKey, offset ngoai bien
      bool invalidSaved = old.save(f);
      SplCalState back2; bool back2Loaded = back2.load(f);
      chk(validSaved && !invalidSaved && f.loadFileAsString() == validText
              && back2Loaded && back2.calibratedFor(0, "ASIO|dev|48000|0"),
          "save calibrated khong khoa/offset ngoai bien bi tu choi, giu file cu");
      f.replaceWithText(
          "{\"calibrated0\":\"true\",\"targetDb0\":\"94\",\"offsetDb0\":\"120\","
          "\"dateIso0\":\"2026-12-28T00:00:00\",\"deviceKey0\":\"ASIO|dev|48000|0\","
          "\"calibrated1\":true,\"targetDb1\":114,\"offsetDb1\":120.5,"
          "\"dateIso1\":\"2026-12-28T00:00:00\",\"deviceKey1\":\"ASIO|dev|48000|1\"}");
      SplCalState typed; bool typedLoaded = typed.load(f);
      chk(typedLoaded && !typed.calibrated[0] && typed.targetDb[0] == 94.0
              && typed.offsetDb[0] == 0.0 && typed.deviceKey[0].isEmpty()
              && typed.calibratedFor(1, "ASIO|dev|48000|1"),
          "load khong ep kieu chuoi thanh calibrated/target/offset");
      f.deleteFile(); }
    // Apply-lock: doi device/kenh sau khi do thi khong duoc luu
    chk(calApplyAllowed("ASIO|umc|48000|0", "ASIO|umc|48000|0", 0, 0)
        && !calApplyAllowed("ASIO|umc|48000|0", "WinMM|xs|48000|0", 0, 0)
        && !calApplyAllowed("ASIO|umc|48000|0", "ASIO|umc|48000|1", 0, 1)
        && !calApplyAllowed("", "ASIO|umc|48000|0", 0, 0)
        && !calApplyAllowed("ASIO|umc|48000|0", "", 0, 0),
        "apply-lock doi device/kenh sau do khong luu sai");
    chk(juce::String::fromUTF8(splGainWarning()).contains("gain"),
        "canh bao gain mic tren UI");
    log += "GOLDEN splcal 94dB@-20dBFS offset=114.00, 114dB@-6dBFS offset=120.00\n";
    return ok;
}
} // namespace mn
