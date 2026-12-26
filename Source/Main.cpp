#include <JuceHeader.h>
#include "MainComponent.h"
#include "SettingsStore.h"
// DPI mo phong (run98): --dpi100 / --dpi125 / --dpi150 (hoac --scale125...)
// dat Desktop global scale de font/cua so phong nhu DPI Windows tuong ung.
// Gioi han: khong phai DPI Windows that, khong kiem chung per-monitor/DPI 150%
// tren may Nguyen; chi de CI chup anh so sanh bo cuc o 3 muc phong.
static double dpiScaleFromCmd(const juce::String& cmd) {
    if (cmd.contains("dpi150") || cmd.contains("scale150")) return 1.5;
    if (cmd.contains("dpi125") || cmd.contains("scale125")) return 1.25;
    return 1.0; // --dpi100 / mac dinh
}
class MakeNoiseApplication final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Make Noise Stage 2"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    void initialise(const juce::String& cmd) override {
        if (cmd.contains("selftest")) {
            juce::String log; bool ok = mn::settingsSelfTest(log); (void)ok;
            juce::File::getCurrentWorkingDirectory().getChildFile("selftest.log").replaceWithText(log);
            quit(); return;
        }
        const double scale = dpiScaleFromCmd(cmd);
        juce::Desktop::getInstance().setGlobalScaleFactor((float)scale);
        mainWindow.reset(new MainWindow(getApplicationName(), scale));
    }
    void shutdown() override { mainWindow = nullptr; }
    void systemRequestedQuit() override { quit(); }
private:
    class MainWindow final : public juce::DocumentWindow {
    public:
        MainWindow(juce::String name, double scale)
            : DocumentWindow(name, juce::Colour(0xff101820), DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(), true);
            setResizable(true, true);
            // Kich thuoc logic chia theo scale de anh chup CI 1024x768 khong cat
            // o 125/150% mo phong; tren man lon nguoi dung keo rong binh thuong.
            setResizeLimits(juce::jmax(480, (int)(760 / scale)),
                            juce::jmax(360, (int)(540 / scale)), 10000, 10000);
            centreWithSize(juce::jmin(getWidth(), (int)(1000 / scale)),
                           juce::jmin(getHeight(), (int)(720 / scale)));
            setVisible(true);
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    std::unique_ptr<MainWindow> mainWindow;
};
START_JUCE_APPLICATION(MakeNoiseApplication)
