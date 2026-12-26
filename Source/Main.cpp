#include <JuceHeader.h>
#include "MainComponent.h"
#include "SettingsStore.h"
#include "Stage5.h"
#include "Stage6.h"
#include "Stage7.h"
#include "Stage8.h"
#include "Stage9.h"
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
    for (auto v : {"spectrum","tf","scope","impulse","spl","autopeq","submap","giaothoa"})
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
            juce::String log; bool ok = mn::settingsSelfTest(log); bool ok5 = mn::stage5SelfTest(log); bool ok6 = mn::stage6SelfTest(log); bool ok7 = mn::stage7SelfTest(log); bool ok8 = mn::stage8SelfTest(log); bool ok9 = mn::stage9SelfTest(log); (void)ok; (void)ok5; (void)ok6; (void)ok7; (void)ok8; (void)ok9;
            juce::File::getCurrentWorkingDirectory().getChildFile("selftest.log").replaceWithText(log);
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
            // Kich thuoc logic chia theo scale de anh chup CI 1024x768 khong cat
            // o 125/150% mo phong; tren man lon nguoi dung keo rong binh thuong.
            setResizeLimits(juce::jmax(480, (int)(760 / scale)),
                            juce::jmax(360, (int)(540 / scale)), 10000, 10000);
            centreWithSize(juce::jmin(getWidth(), (int)(1280 / scale)),
                           juce::jmin(getHeight(), (int)(800 / scale)));
            setVisible(true);
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    std::unique_ptr<MainWindow> mainWindow;
};
START_JUCE_APPLICATION(MakeNoiseApplication)
