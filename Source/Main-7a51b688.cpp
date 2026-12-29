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
#include <chrono>
#include <cstdlib>
#include <thread>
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

static juce::File runtimeLogFile(){auto d=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Make Noise");d.createDirectory();return d.getChildFile("runtime.log");}
static void runtimeLog(const juce::String& msg){try{auto f=runtimeLogFile();if(f.getSize()>1024*1024){auto old=f.getSiblingFile("runtime.old.log");old.deleteFile();f.moveFileTo(old);}f.appendText(juce::Time::getCurrentTime().toISO8601(true)+" "+msg+"\n");}catch(...){}}
class MakeNoiseApplication final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Make Noise"; }
    const juce::String getApplicationVersion() override { return "0.9.0"; }
    bool moreThanOneInstanceAllowed() override { return juce::JUCEApplication::getCommandLineParameters().contains("selftest")||juce::JUCEApplication::getCommandLineParameters().contains("--view")||juce::JUCEApplication::getCommandLineParameters().contains("--ci-shot"); }
    void anotherInstanceStarted(const juce::String&) override { if(mainWindow){mainWindow->setMinimised(false);mainWindow->toFront(true);} }
    void unhandledException(const std::exception* e,const juce::String&,int) override { runtimeLog(juce::String("unhandledException ")+(e?e->what():"unknown")); }
    void initialise(const juce::String& cmd) override { runtimeLog("start");
        if (cmd.contains("selftest")) {
            juce::String log;
            // Moi suite mot marker SELFTEST SUITE PASS/FAIL <ten> de CI
            // kiem du tung suite, khong chi dem PASS chung (xanh gia).
            struct Suite { const char* name; bool ok; };
            auto logFile = juce::File::getCurrentWorkingDirectory()
                               .getChildFile("selftest.log");
            // CI207: crash giua selftest khong de lai log nao. Ghi
            // checkpoint TRUOC moi suite (log da xong + RUNNING ten
            // suite) vao chinh selftest.log; crash thi CI doc duoc
            // suite dang chay. Log cuoi cung khong chua RUNNING.
            auto checkpoint = [&](const char* name) {
                logFile.replaceWithText(log + "SELFTEST RUNNING "
                                        + name + "\n");
            };
            std::string irLog;
            checkpoint("live-ir");
            const bool okIr = mn::liveIrSelfTest(irLog);
            // Chay tuan tu tung suite + checkpoint, khong danh gia
            // tat ca trong initializer list nhu truoc.
            struct SuiteFn { const char* name;
                             bool (*fn)(juce::String&); };
            const SuiteFn suiteFns[] = {
                {"settings", mn::settingsSelfTest},
                {"stage5", mn::stage5SelfTest},
                {"stage6", mn::stage6SelfTest},
                {"stage7", mn::stage7SelfTest},
                {"stage8", mn::stage8SelfTest},
                {"stage9", mn::stage9SelfTest},
                {"audio-backend", mn::audioBackendSelfTest},
                {"config-snapshot", mn::configSnapshotSelfTest},
                {"spl-calibrator", mn::splCalibratorSelfTest},
                {"engine-card-visibility", engineCardVisibilitySelfTest},
                {"tf-delay-card", tfDelayCardSelfTest},
                {"ctrl-repaint", mn::ui::ctrlRepaintSelfTest},
                {"capture-kind", mn::captureKindSelfTest},
                {"io-tick-channel", ioTickChannelSelfTest},
            };
            Suite suites[15];
            int suiteCount = 0;
            for (auto& sf : suiteFns) {
                checkpoint(sf.name);
                suites[suiteCount++] = {sf.name, sf.fn(log)};
            }
            suites[suiteCount++] = {"live-ir", okIr};
            log += juce::String(irLog);
            int suitesPass = 0, suitesFail = 0;
            for (auto& suite : suites) {
                log += juce::String(suite.ok ? "SELFTEST SUITE PASS "
                                             : "SELFTEST SUITE FAIL ")
                     + suite.name + "\n";
                if (suite.ok) ++suitesPass; else ++suitesFail;
            }
            int passLines = 0, failLines = 0;
            for (auto& line : juce::StringArray::fromLines(log)) {
                if (line.startsWith("PASS ") || line.startsWith("PASS:"))
                    ++passLines;
                else if (line.startsWith("FAIL ") || line.startsWith("FAIL:"))
                    ++failLines;
            }
            const bool allOk = suitesFail == 0 && failLines == 0
                            && !log.contains("SELFTEST FAIL");
            log += "SELFTEST SUMMARY suites="
                 + juce::String(suiteCount)
                 + " suitesPass=" + juce::String(suitesPass)
                 + " suitesFail=" + juce::String(suitesFail)
                 + " passLines=" + juce::String(passLines)
                 + " failLines=" + juce::String(failLines) + "\n";
            log += allOk ? "SELFTEST ALL PASS\n" : "SELFTEST ALL FAIL\n";
            // CI209: log ghi dung + ALL PASS nhung exe thoat 2 vi so
            // sanh doc-lai nguyen van lech (xuong dong/encoding tren
            // Windows). Chuan hoa CRLF/CR -> LF o ca hai phia roi moi
            // so; van giu ma 2 khi ghi that loi/doc lai khong khop noi
            // dung, khong noi tieu chi PASS/FAIL.
            auto normalizeEol = [](juce::String s) {
                return s.replace("\r\n", "\n").replace("\r", "\n");
            };
            const bool logWritten = logFile.replaceWithText(log)
                                 && logFile.existsAsFile()
                                 && logFile.getSize() > 0
                                 && normalizeEol(logFile.loadFileAsString())
                                        == normalizeEol(log);
            // Ghi log loi = nonzero rieng (2), suite fail = 1.
            setApplicationReturnValue(!logWritten ? 2 : (allOk ? 0 : 1));
            quit(); return;
        }
        // CI screenshot watchdog (run205 treo 40m+ o step Screenshot):
        // che do --view chi de CI chup anh, tu thoat cung sau 25s bang
        // thread rieng + _Exit, ke ca message loop treo trong modal
        // dialog/PopupMenu (timer JUCE khong chay duoc khi do).
        // Workflow chup roi kill + assert exit; watchdog la luoi cuoi
        // cho MOI step chup (stage/light/DPI/dialog deu --ci-shot),
        // khong anh huong chay thuong (khong co --view/--ci-shot).
        if (cmd.contains("--view=") || cmd.contains("--ci-shot")) {
            std::thread([] {
                std::this_thread::sleep_for(std::chrono::seconds(25));
                std::_Exit(3);
            }).detach();
        }
        const double scale = dpiScaleFromCmd(cmd);
        juce::Desktop::getInstance().setGlobalScaleFactor((float)scale);
        mainWindow.reset(new MainWindow(getApplicationName(), scale, skinOverrideFromCmd(cmd), viewFromCmd(cmd)));
    }
    void shutdown() override { runtimeLog("shutdown"); mainWindow = nullptr; }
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
