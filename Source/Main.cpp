#include <JuceHeader.h>
#include "MainComponent.h"
#include "SettingsStore.h"
#include "ConfigSnapshot.h"
#include "SplCalibrator.h"
#include "Stage5.h"
#include "Stage6.h"
#include "Stage7.h"
#include "Stage8.h"
#include "Stage9.h"
#include "AudioEngine.h"
#include "LiveIR.h"
// DPI mo phong (run98): --dpi100 / --dpi125 / --dpi150 (hoac --scale125...)
// dat Desktop global scale de font/cua so phong nhu DPI Windows tuong ung.
// Gioi han: khong phai DPI Windows that, khong kiem chung per-monitor/DPI 150%
// tren may Nguyen; chi de CI chup anh so sanh bo cuc o 3 muc phong.
static double dpiScaleFromCmd(const juce::String& cmd) {
    if (cmd.contains("dpi150") || cmd.contains("scale150")) return 1.5;
    if (cmd.contains("dpi125") || cmd.contains("scale125")) return 1.25;
    return 1.0; // --dpi100 / mac dinh
}
// Skin ep bang dong lenh (run105): --darkskin / --lightskin thang settings
// da luu (anh DPI dark tung ra skin sang vi settings con lai tu lan chay
// --lightskin truoc). Tra -1 = khong ep, 0 = toi, 1 = sang; neu ca hai
// cung co mat thi flag xuat hien sau cung thang.
static juce::String viewFromCmd(const juce::String& cmd) {
    // Alias CI200: workflow nhanh noise-3-cong dung giaothoa-smartsum/ir,
    // workflow local dung giaothoa-demo/liveir. Xet ten dai truoc ten ngan
    // (giaothoa) de anh Smart Sum khong roi ve hop Giao Thoa trong.
    for (auto v : {"giaothoa-smartsum","giaothoa-demo","feedback","liveir","ir","spectrum","tf-log","tf-etc","tf","scope","impulse","spl","autopeq","submap","giaothoa","ioinput-ticked","iooutput-ticked","ioinput","iooutput","newspectrum","newtf","menuconfig","datamenu","tracemenu","graphsettings"})
        if (cmd.contains(juce::String("--view=") + v)) return v;
    return {};
}
static int skinOverrideFromCmd(const juce::String& cmd) {
    const int dark = cmd.lastIndexOf("--darkskin");
    const int light = cmd.lastIndexOf("--lightskin");
    if (dark < 0 && light < 0) return -1;
    return light > dark ? 1 : 0;
}
class MakeNoiseApplication final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Make Noise"; }
    const juce::String getApplicationVersion() override { return "0.9.0"; }
    void initialise(const juce::String& cmd) override {
        if (cmd.contains("selftest")) {
            juce::String log; bool ok = mn::settingsSelfTest(log); bool ok5 = mn::stage5SelfTest(log); bool ok6 = mn::stage6SelfTest(log); bool ok7 = mn::stage7SelfTest(log); bool ok8 = mn::stage8SelfTest(log); bool ok9 = mn::stage9SelfTest(log); bool okA = mn::audioBackendSelfTest(log); bool okC = mn::configSnapshotSelfTest(log); bool okCal = mn::splCalibratorSelfTest(log); bool okCard = engineCardVisibilitySelfTest(log); bool okCtrl = mn::ui::ctrlRepaintSelfTest(log); bool okCap = mn::captureKindSelfTest(log); bool okIo = ioTickChannelSelfTest(log); std::string irLog; bool okIr = mn::liveIrSelfTest(irLog); log += juce::String(irLog); (void)ok; (void)ok5; (void)ok6; (void)ok7; (void)ok8; (void)ok9; (void)okA; (void)okC; (void)okCal; (void)okCard; (void)okCtrl; (void)okCap; (void)okIo;
            juce::File::getCurrentWorkingDirectory().getChildFile("selftest.log").replaceWithText(log);
            setApplicationReturnValue((ok&&ok5&&ok6&&ok7&&ok8&&ok9&&okA&&okC&&okCal&&okCard&&okCtrl&&okCap&&okIo&&okIr&&!log.contains("\nFAIL")&&!log.startsWith("FAIL"))?0:1);
            quit(); return;
        }
        const double scale = dpiScaleFromCmd(cmd);
        juce::Desktop::getInstance().setGlobalScaleFactor((float)scale);
        mainWindow.reset(new MainWindow(getApplicationName(), scale, skinOverrideFromCmd(cmd), viewFromCmd(cmd)));
    }
    void shutdown() override { mainWindow = nullptr; }
    void systemRequestedQuit() override { quit(); }
private:
    class MainWindow final : public juce::DocumentWindow {
    public:
        MainWindow(juce::String name, double scale, int skinOverride, juce::String view)
            : DocumentWindow(name, juce::Colour(0xff101820), DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(skinOverride, view), true);
            setResizable(true, true);
            dpiScale = scale;
            // Kep trong WorkingArea (tru taskbar) o moi DPI: userArea
            // cua JUCE da la toa do logic theo global scale (run134:
            // chia scale lan nua lam cua so DPI150 con 455px logic,
            // layout vo). Khong chia lai.
            auto wa = workingAreaLogical();
            setResizeLimits(juce::jmin(620, wa.getWidth()),
                            juce::jmin(440, wa.getHeight()), 10000, 10000);
            int w = juce::jmin(1280, wa.getWidth() - 8);
            int h = juce::jmin(800, wa.getHeight() - 8);
            setBounds(wa.getX() + (wa.getWidth() - w) / 2,
                      wa.getY() + (wa.getHeight() - h) / 2, w, h);
            setVisible(true);
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
        void moved() override { clampToWorkingArea(); }
        void resized() override { DocumentWindow::resized(); clampToWorkingArea(); }
    private:
        double dpiScale = 1.0;
        bool clamping = false;
        juce::Rectangle<int> workingAreaLogical() const {
            auto& displays = juce::Desktop::getInstance().getDisplays();
            auto* d = displays.getPrimaryDisplay();
            juce::Rectangle<int> wa = d != nullptr ? d->userArea
                                                   : juce::Rectangle<int>(0, 0, 1280, 800);
            (void)dpiScale;
            return wa; // da la logic, xem chu thich tren
        }
        void clampToWorkingArea() {
            if (clamping) return;
            auto wa = workingAreaLogical();
            auto b = getBounds();
            b.setSize(juce::jmin(b.getWidth(), wa.getWidth()),
                      juce::jmin(b.getHeight(), wa.getHeight()));
            b.setPosition(juce::jlimit(wa.getX(), wa.getRight() - b.getWidth(), b.getX()),
                          juce::jlimit(wa.getY(), wa.getBottom() - b.getHeight(), b.getY()));
            if (b != getBounds()) {
                clamping = true; setBounds(b); clamping = false;
            }
        }
    };
    std::unique_ptr<MainWindow> mainWindow;
};
START_JUCE_APPLICATION(MakeNoiseApplication)
