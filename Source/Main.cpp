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
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

// Successor vong D tren nen vong B tranche 2 6abb8075: watchdog
// selftest khong ket log, crash path fallback + clamp WriteFile,
// PASS bat buoc tung suite, unknown arg chi first instance ghi log
// (token da ve sinh). Giu nguyen phan con lai cua vong B tranche 2.
// Successor vong B tranche 2 (B-M06) tren nen canonical 7a51b688.
// Chi sua entry point: parse arg token chat, exception/watchdog/log
// fallback cho selftest, clamp da man hinh, version ProjectInfo, do
// thoi gian khoi dong, crash log native (Windows). Khong chen
// MainComponent/GraphPaint; Preflight/Selftest trong app van thuoc
// MainComponent/MenuBuilder (diem noi: runtime log path + version
// ghi o dong "start" trong runtime.log, xem NOTES-MAIN-CPP.md).
// DPI mo phong (run98): --dpi100 / --dpi125 / --dpi150 (hoac
// --scale100/125/150) dat Desktop global scale de font/cua so phong
// nhu DPI Windows tuong ung. Gioi han: khong phai DPI Windows that,
// khong kiem chung per-monitor/DPI 150% tren may Nguyen; chi de CI
// chup anh so sanh bo cuc o 3 muc phong.

// BEGIN-PARSE (std-only, stub-test duoc rieng)
// Parse token nguyen ven, KHONG substring: duong dan chua chu
// "selftest"/"--view"/"dpi150" la token la -> loi ro, khong kich
// hoat selftest/view/scale va khong bypass single-instance.
// --view=tf khop dung "tf"; --view=tfx la loi. Arg la -> error
// chua token do; initialise ghi log + exit 2, khong mo cua so.
struct CmdOptions {
    bool selftest = false;
    bool ciShot = false;
    std::string view;          // rong = khong ep view
    int skinOverride = -1;     // -1 khong ep, 0 toi, 1 sang (sau thang)
    double scale = 1.0;        // flag dpi/scale sau cung thang
    std::string error;         // rong = hop le
};

static std::vector<std::string> tokenizeCmdLine(const std::string& cmd) {
    std::vector<std::string> tokens;
    std::string cur;
    bool inQuotes = false;
    bool hasCur = false;
    for (size_t i = 0; i < cmd.size(); ++i) {
        const char c = cmd[i];
        if (inQuotes) {
            if (c == '"') { inQuotes = false; }
            else if (c == '\\' && i + 1 < cmd.size() && cmd[i + 1] == '"') {
                cur += '"'; ++i;
            } else { cur += c; }
        } else if (c == '"') {
            inQuotes = true; hasCur = true;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (hasCur || !cur.empty()) { tokens.push_back(cur); cur.clear(); hasCur = false; }
        } else {
            cur += c; hasCur = true;
        }
    }
    if (hasCur || !cur.empty()) tokens.push_back(cur);
    return tokens;
}

static bool isKnownView(const std::string& v) {
    // Giu nguyen danh sach view cua nen 7a51b688 (alias CI200
    // giaothoa-smartsum/ir va local giaothoa-demo/liveir).
    static const char* views[] = {
        "giaothoa-smartsum", "giaothoa-demo", "feedback", "liveir",
        "ir", "spectrum", "tf-log", "tf-etc", "tf", "scope",
        "impulse", "spl", "autopeq", "submap", "giaothoa",
        "ioinput-ticked", "iooutput-ticked", "ioinput", "iooutput",
        "newspectrum", "newtf", "menuconfig", "datamenu",
        "tracemenu", "graphsettings"
    };
    for (auto* known : views)
        if (v == known) return true;
    return false;
}

static CmdOptions parseCmdLine(const std::string& cmd) {
    CmdOptions opt;
    for (const auto& tok : tokenizeCmdLine(cmd)) {
        if (tok == "--selftest" || tok == "selftest") {
            opt.selftest = true;
        } else if (tok == "--ci-shot") {
            opt.ciShot = true;
        } else if (tok == "--darkskin") {
            opt.skinOverride = 0;
        } else if (tok == "--lightskin") {
            opt.skinOverride = 1;
        } else if (tok == "--dpi100" || tok == "--scale100") {
            opt.scale = 1.0;
        } else if (tok == "--dpi125" || tok == "--scale125") {
            opt.scale = 1.25;
        } else if (tok == "--dpi150" || tok == "--scale150") {
            opt.scale = 1.5;
        } else if (tok.rfind("--view=", 0) == 0) {
            const std::string v = tok.substr(7);
            if (!isKnownView(v)) { opt.error = tok; return opt; }
            opt.view = v; // --view sau cung thang
        } else {
            opt.error = tok;
            return opt;
        }
    }
    return opt;
}

// Token la ghi vao runtime log phai ve sinh: token trong ngoac kep
// co the chua CR/LF/ky tu dieu khien (chen dong log gia) hoac rat
// dai. Thay ky tu khong in duoc bang '?', cat 128 ky tu + "...".
static std::string sanitizeTokenForLog(const std::string& tok) {
    std::string out;
    const size_t limit = tok.size() < 128 ? tok.size() : 128;
    out.reserve(limit + 3);
    for (size_t i = 0; i < limit; ++i) {
        const unsigned char c = (unsigned char) tok[i];
        out += (c >= 0x20 && c != 0x7f) ? (char) c : '?';
    }
    if (tok.size() > limit) out += "...";
    return out;
}

static const char* cmdUsage() {
    return "usage: [--selftest] [--ci-shot] [--view=<view>] "
           "[--darkskin|--lightskin] "
           "[--dpi100|--dpi125|--dpi150]";
}
// END-PARSE

static const std::chrono::steady_clock::time_point processStart =
    std::chrono::steady_clock::now();
static long long elapsedMsSinceStart() {
    return (long long) std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - processStart).count();
}

// Runtime log: AppData/Make Noise/runtime.log truoc, khong ghi duoc
// thi fallback temp/Make Noise/runtime.log (cache duong da ghi duoc;
// ghi that bai o duong cache thi thu lai ca hai). Rotation >1 MiB
// giu mot runtime.old.log nhu nen. Khong ghi thu muc cai dat.
static juce::File appDataLogFile() {
    return juce::File::getSpecialLocation(
               juce::File::userApplicationDataDirectory)
        .getChildFile("Make Noise").getChildFile("runtime.log");
}
static juce::File tempLogFile() {
    return juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("Make Noise").getChildFile("runtime.log");
}
static bool tryAppendRuntimeLog(const juce::File& f, const juce::String& line) {
    try {
        if (!f.getParentDirectory().createDirectory()) return false;
        if (f.getSize() > 1024 * 1024) {
            auto old = f.getSiblingFile("runtime.old.log");
            old.deleteFile();
            f.moveFileTo(old); // that bai van append tiep, khong mat dong nay
        }
        return f.appendText(line);
    } catch (...) {
        return false;
    }
}
static std::mutex runtimeLogMutex;
static juce::File chosenRuntimeLog; // rong = chua chon
static void runtimeLog(const juce::String& msg, bool tryOnly = false) {
    const juce::String line =
        juce::Time::getCurrentTime().toISO8601(true) + " " + msg + "\n";
    std::unique_lock<std::mutex> lock(runtimeLogMutex, std::defer_lock);
    if (tryOnly) { if (!lock.try_lock()) return; }
    else lock.lock();
    if (chosenRuntimeLog != juce::File()
        && tryAppendRuntimeLog(chosenRuntimeLog, line))
        return;
    for (auto candidate : {appDataLogFile(), tempLogFile()}) {
        if (tryAppendRuntimeLog(candidate, line)) {
            chosenRuntimeLog = candidate;
            return;
        }
    }
    // Ca AppData lan temp deu khong ghi duoc: khong con noi nao de
    // bao loi; giu im lang thay vi crash (gioi han ghi trong NOTES).
}
static juce::File currentRuntimeLogFile() {
    std::lock_guard<std::mutex> lock(runtimeLogMutex);
    return chosenRuntimeLog != juce::File() ? chosenRuntimeLog
                                            : appDataLogFile();
}

#if JUCE_WINDOWS
// Crash native (access violation trong callback/ASIO driver) khong
// qua unhandledException cua JUCE. Filter nay chi ghi mot dong
// code/address vao runtime.log bang Win32 thang (khong cap phat
// JUCE trong handler), roi tra quyen cho filter cu / WER.
// CHUA LAM: minidump (can dbghelp + test crash co kiem soat, C-M04).
// Hai duong fallback chot luc initialise: duong dang dung truoc,
// duong con lai (AppData/temp) sau. Duong dang dung hong giua chung
// (quyen/dia day) thi handler thu duong con lai, khong mat dong
// crash. Duong dai >=1024 wide char bi bo qua thay vi cat cut thanh
// duong dan sai.
static wchar_t crashLogPathW[2][1024] = {};
static LPTOP_LEVEL_EXCEPTION_FILTER previousCrashFilter = nullptr;
static LONG WINAPI nativeCrashFilter(EXCEPTION_POINTERS* info) {
    if (info != nullptr && info->ExceptionRecord != nullptr) {
        char buf[256];
        const int n = std::snprintf(
            buf, sizeof(buf),
            "crash native code=0x%08lX address=0x%p\n",
            (unsigned long) info->ExceptionRecord->ExceptionCode,
            info->ExceptionRecord->ExceptionAddress);
        if (n > 0) {
            // snprintf tra do dai se ghi neu du cho: kep vao buffer
            // that truoc khi cast DWORD, khong doc qua buf.
            const DWORD total = (DWORD) (n < (int) sizeof(buf)
                                             ? n
                                             : (int) sizeof(buf) - 1);
            for (auto& path : crashLogPathW) {
                if (path[0] == L'\0') continue;
                HANDLE h = CreateFileW(path, FILE_APPEND_DATA,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       nullptr, OPEN_ALWAYS,
                                       FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h == INVALID_HANDLE_VALUE) continue;
                DWORD offset = 0;
                bool complete = true;
                while (offset < total) {
                    DWORD written = 0;
                    if (!WriteFile(h, buf + offset, total - offset,
                                   &written, nullptr)
                        || written == 0) {
                        complete = false;
                        break;
                    }
                    offset += written;
                }
                CloseHandle(h);
                if (complete) break; // ghi tron mot duong la du
            }
        }
    }
    if (previousCrashFilter != nullptr)
        return previousCrashFilter(info);
    return EXCEPTION_CONTINUE_SEARCH;
}
static void installNativeCrashFilter() {
    const juce::File chosen = currentRuntimeLogFile();
    const juce::File candidates[2] = {
        chosen,
        chosen == appDataLogFile() ? tempLogFile() : appDataLogFile(),
    };
    for (int i = 0; i < 2; ++i) {
        const juce::String path = candidates[i].getFullPathName();
        const wchar_t* wide = path.toWideCharPointer();
        const size_t len = std::wcslen(wide);
        if (len == 0
            || len >= sizeof(crashLogPathW[i]) / sizeof(crashLogPathW[i][0]))
            continue; // qua dai: bo duong nay, giu fallback con lai
        std::wcsncpy(crashLogPathW[i], wide, len);
        crashLogPathW[i][len] = L'\0';
    }
    previousCrashFilter = SetUnhandledExceptionFilter(nativeCrashFilter);
}
#endif

class MakeNoiseApplication final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Make Noise"; }
    // Version mot nguon tu CMake: juce_generate_juce_header sinh
    // ProjectInfo::versionString tu project(... VERSION ...) trong
    // CMakeLists (d1c959ac dong 2 + 32), khong hardcode trung nua.
    const juce::String getApplicationVersion() override {
        return ProjectInfo::versionString;
    }
    bool moreThanOneInstanceAllowed() override {
        // Chi token hop le --selftest/--view=<view>/--ci-shot moi
        // duoc mo ban thu hai; arg la/duong dan chua chu do thi khong.
        const auto opt = parseCmdLine(
            juce::JUCEApplication::getCommandLineParameters().toStdString());
        return opt.error.empty()
            && (opt.selftest || opt.ciShot || !opt.view.empty());
    }
    void anotherInstanceStarted(const juce::String& cmd) override {
        const auto opt = parseCmdLine(cmd.toStdString());
        if (!opt.error.empty()) {
            // Ban thu hai bi JUCE chan truoc initialise nen khong dat
            // duoc exit code cho no va khong tu ghi log duoc; chi ban
            // dau (first instance, ham nay chay o ban dau) ghi mot
            // dong arg-error token da ve sinh, khong dua cua so len
            // nhu lan mo thuong.
            runtimeLog("arg-error second-instance token="
                       + sanitizeTokenForLog(opt.error)
                       + " " + cmdUsage());
            return;
        }
        if (mainWindow) {
            mainWindow->setMinimised(false);
            mainWindow->toFront(true);
        }
    }
    void unhandledException(const std::exception* e,
                            const juce::String& sourceFile,
                            int lineNumber) override {
        runtimeLog(juce::String("unhandledException ")
                   + (e ? e->what() : "unknown")
                   + " at " + sourceFile + ":"
                   + juce::String(lineNumber));
    }
    void initialise(const juce::String& cmd) override {
        const auto opt = parseCmdLine(cmd.toStdString());
        // Ghi dong start truoc de chon duong log ghi duoc that
        // (AppData hoac fallback temp), roi moi ghi logPath that.
        runtimeLog("start version=" + getApplicationVersion());
        runtimeLog("logPath=" + currentRuntimeLogFile().getFullPathName());
#if JUCE_WINDOWS
        installNativeCrashFilter();
#endif
        std::set_terminate([] {
            runtimeLog("terminate unhandled", true);
            std::_Exit(5);
        });
        if (!opt.error.empty()) {
            // Arg la khong bao gio duoc mo ban thu hai
            // (moreThanOneInstanceAllowed false khi co error) nen
            // initialise voi error chi xay ra o first instance:
            // ghi dung mot dong arg-error first-instance, token ve
            // sinh, exit 2, khong mo cua so/thiet bi.
            runtimeLog("arg-error first-instance token="
                       + sanitizeTokenForLog(opt.error)
                       + " " + cmdUsage());
            setApplicationReturnValue(2);
            quit();
            return;
        }
        if (opt.selftest) {
            runSelfTest();
            return;
        }
        // CI screenshot watchdog (run205 treo 40m+ o step Screenshot):
        // che do --view/--ci-shot chi de CI chup anh, tu thoat cung
        // sau 25s bang thread rieng + _Exit(3), ke ca message loop
        // treo trong modal dialog/PopupMenu. Khong anh huong chay
        // thuong (khong co --view/--ci-shot hop le).
        if (opt.ciShot || !opt.view.empty()) {
            std::thread([] {
                std::this_thread::sleep_for(std::chrono::seconds(25));
                std::_Exit(3);
            }).detach();
        }
        juce::Desktop::getInstance().setGlobalScaleFactor((float) opt.scale);
        mainWindow.reset(new MainWindow(
            getApplicationName() + " " + getApplicationVersion(),
            opt.scale, opt.skinOverride, juce::String(opt.view)));
        runtimeLog("window-visible startupMs="
                   + juce::String(elapsedMsSinceStart())
                   + " version=" + getApplicationVersion());
    }
    void shutdown() override { runtimeLog("shutdown"); mainWindow = nullptr; }
    void systemRequestedQuit() override { quit(); }
private:
    void runSelfTest() {
        // Watchdog selftest rieng: suite treo thi _Exit(4) phan biet
        // voi view watchdog (3); checkpoint RUNNING trong log cho
        // biet suite dang chay. 25s nhu view (workflow CI cho 30s).
        // Ghi log tryOnly: mutex log dang bi giu (thread chinh ket
        // trong appendText/rotation) thi bo dong log, van _Exit
        // dung han, khong ket theo log. Selftest xong truoc han ma
        // quit/shutdown treo thi thoat bang dung exit code da tinh.
        auto selftestExitCode = std::make_shared<std::atomic<int>>(-1);
        std::thread([selftestExitCode] {
            std::this_thread::sleep_for(std::chrono::seconds(25));
            const int done = selftestExitCode->load();
            if (done >= 0) std::_Exit(done);
            runtimeLog("selftest watchdog timeout", true);
            std::_Exit(4);
        }).detach();

        juce::String log;
        struct Suite { const char* name; bool ok; int passLines; int failLines; };
        // Dem PASS/FAIL cua rieng doan log mot suite vua in: suite
        // tra true ma khong in PASS nao (hoac in FAIL ma van true)
        // la FAIL, khong duoc suite khac in PASS bu cho.
        auto countSuiteLines = [](const juce::String& segment,
                                  int& pass, int& fail) {
            pass = 0; fail = 0;
            for (auto& line : juce::StringArray::fromLines(segment)) {
                if (line.startsWith("PASS ") || line.startsWith("PASS:")
                    || line.startsWith("SELFTEST PASS "))
                    ++pass;
                else if (line.startsWith("FAIL ") || line.startsWith("FAIL:")
                         || line.startsWith("SELFTEST FAIL "))
                    ++fail;
            }
        };
        auto finishSuite = [&](const char* name, bool ok,
                               const juce::String& segment) {
            int pass = 0, fail = 0;
            countSuiteLines(segment, pass, fail);
            if (ok && pass == 0) {
                log += juce::String("FAIL ") + name
                     + " returned true with no PASS line\n";
                ++fail;
                ok = false;
            } else if (ok && fail > 0) {
                log += juce::String("FAIL ") + name
                     + " returned true with FAIL lines\n";
                ++fail;
                ok = false;
            }
            return Suite{name, ok, pass, fail};
        };
        // Log selftest: CWD/selftest.log truoc (CI doc artifact do);
        // CWD khong ghi duoc thi AppData roi temp, khong exit 2 oan.
        const juce::File candidates[] = {
            juce::File::getCurrentWorkingDirectory()
                .getChildFile("selftest.log"),
            appDataLogFile().getSiblingFile("selftest.log"),
            tempLogFile().getSiblingFile("selftest.log"),
        };
        int chosenIdx = 0;
        auto writeLogTo = [&](const juce::String& text) {
            // Thu duong da chon truoc, roi cac duong con lai.
            for (int k = 0; k < 3; ++k) {
                const int idx = (chosenIdx + k) % 3;
                auto f = candidates[idx];
                try {
                    if (f.getParentDirectory().createDirectory()
                        && f.replaceWithText(text)) {
                        chosenIdx = idx;
                        return true;
                    }
                } catch (...) {}
            }
            return false;
        };
        // Checkpoint TRUOC moi suite (CI207): crash giua selftest
        // van doc duoc suite dang chay. Log cuoi khong chua RUNNING.
        auto checkpoint = [&](const char* name) {
            writeLogTo(log + "SELFTEST RUNNING " + name + "\n");
        };

        std::vector<Suite> suites;
        // live-ir chay truoc nhu nen, marker van xep cuoi; boc
        // exception nhu moi suite khac.
        std::string irLog;
        bool okIr = false;
        checkpoint("live-ir");
        try {
            okIr = mn::liveIrSelfTest(irLog);
        } catch (const std::exception& e) {
            irLog += std::string("FAIL live-ir exception: ") + e.what() + "\n";
        } catch (...) {
            irLog += "FAIL live-ir exception: unknown\n";
        }
        struct SuiteFn { const char* name; bool (*fn)(juce::String&); };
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
        suites.reserve(sizeof(suiteFns) / sizeof(suiteFns[0]) + 1);
        for (auto& sf : suiteFns) {
            checkpoint(sf.name);
            const int logBefore = log.length();
            bool ok = false;
            try {
                ok = sf.fn(log);
            } catch (const std::exception& e) {
                // Suite throw = FAIL suite do, ghi ro, chay tiep de
                // van co marker/SUMMARY/exit code cho toan bo.
                if (log.isNotEmpty() && !log.endsWith("\n")) log += "\n";
                log += juce::String("FAIL ") + sf.name
                     + " exception: " + e.what() + "\n";
            } catch (...) {
                if (log.isNotEmpty() && !log.endsWith("\n")) log += "\n";
                log += juce::String("FAIL ") + sf.name
                     + " exception: unknown\n";
            }
            // Suite in thieu newline cuoi thi bo sung de dong PASS/
            // FAIL cua suite sau khong dinh vao dong cuoi suite nay.
            if (log.length() > logBefore && !log.endsWith("\n"))
                log += "\n";
            suites.push_back(finishSuite(sf.name, ok,
                                         log.substring(logBefore)));
        }
        if (!irLog.empty() && irLog.back() != '\n') irLog += '\n';
        log += juce::String(irLog);
        suites.push_back(finishSuite("live-ir", okIr,
                                     juce::String(irLog)));

        int suitesPass = 0, suitesFail = 0;
        for (auto& suite : suites) {
            log += juce::String(suite.ok ? "SELFTEST SUITE PASS "
                                         : "SELFTEST SUITE FAIL ")
                 + suite.name
                 + " pass=" + juce::String(suite.passLines)
                 + " fail=" + juce::String(suite.failLines) + "\n";
            if (suite.ok) ++suitesPass; else ++suitesFail;
        }
        int passLines = 0, failLines = 0;
        for (auto& line : juce::StringArray::fromLines(log)) {
            if (line.startsWith("PASS ") || line.startsWith("PASS:"))
                ++passLines;
            else if (line.startsWith("FAIL ") || line.startsWith("FAIL:"))
                ++failLines;
        }
        // passLines>0 tong + PASS bat buoc tung suite (finishSuite):
        // suite tra true ma khong in PASS nao khong duoc thanh
        // ALL PASS khi chay tay ngoai CI.
        const bool allOk = suitesFail == 0 && failLines == 0
                        && passLines > 0 && !suites.empty()
                        && !log.contains("SELFTEST FAIL");
        log += "SELFTEST SUMMARY suites=" + juce::String((int) suites.size())
             + " suitesPass=" + juce::String(suitesPass)
             + " suitesFail=" + juce::String(suitesFail)
             + " passLines=" + juce::String(passLines)
             + " failLines=" + juce::String(failLines) + "\n";
        log += allOk ? "SELFTEST ALL PASS\n" : "SELFTEST ALL FAIL\n";
        // CI209: chuan hoa CRLF/CR -> LF ca hai phia roi moi so
        // doc-lai; van giu ma 2 khi ghi that loi/doc lai khong khop.
        auto normalizeEol = [](juce::String s) {
            return s.replace("\r\n", "\n").replace("\r", "\n");
        };
        bool logWritten = writeLogTo(log);
        if (logWritten) {
            auto f = candidates[chosenIdx];
            logWritten = f.existsAsFile() && f.getSize() > 0
                      && normalizeEol(f.loadFileAsString())
                             == normalizeEol(log);
        }
        const int exitCode = !logWritten ? 2 : (allOk ? 0 : 1);
        selftestExitCode->store(exitCode);
        runtimeLog("selftest-done exit=" + juce::String(exitCode)
                   + " durationMs=" + juce::String(elapsedMsSinceStart())
                   + " logPath="
                   + candidates[chosenIdx].getFullPathName());
        setApplicationReturnValue(exitCode);
        quit();
    }

    class MainWindow final : public juce::DocumentWindow {
    public:
        MainWindow(juce::String name, double scale, int skinOverride,
                   juce::String view)
            : DocumentWindow(name, juce::Colour(0xff101820),
                             DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(skinOverride, view), true);
            setResizable(true, true);
            dpiScale = scale;
            // Kep trong WorkingArea (tru taskbar) o moi DPI: userArea
            // cua JUCE da la toa do logic theo global scale (run134:
            // chia scale lan nua lam cua so DPI150 con 455px logic).
            auto wa = primaryWorkingArea();
            setResizeLimits(juce::jmax(1, juce::jmin(620, wa.getWidth())),
                            juce::jmax(1, juce::jmin(440, wa.getHeight())),
                            10000, 10000);
            const int w = juce::jmax(1, juce::jmin(1280, wa.getWidth() - 8));
            const int h = juce::jmax(1, juce::jmin(800, wa.getHeight() - 8));
            setBounds(wa.getX() + (wa.getWidth() - w) / 2,
                      wa.getY() + (wa.getHeight() - h) / 2, w, h);
            setVisible(true);
        }
        void closeButtonPressed() override {
            JUCEApplication::getInstance()->systemRequestedQuit();
        }
        void moved() override { clampToWorkingArea(); }
        void resized() override {
            DocumentWindow::resized();
            clampToWorkingArea();
        }
    private:
        double dpiScale = 1.0;
        bool clamping = false;
        juce::Rectangle<int> primaryWorkingArea() const {
            auto& displays = juce::Desktop::getInstance().getDisplays();
            auto* d = displays.getPrimaryDisplay();
            (void) dpiScale; // userArea da la logic, xem tren
            return d != nullptr ? d->userArea
                                : juce::Rectangle<int>(0, 0, 1280, 800);
        }
        // Clamp theo display chua cua so, khong chi man chinh: cua
        // so con thay duoc (>=160x40 giao voi userArea cua bat ky
        // man nao, keo ca vat qua hai man) thi giu nguyen vi tri;
        // gan nhu ra ngoai moi man thi keo tron vao man giao nhieu
        // nhat (khong giao man nao thi man chinh).
        void clampToWorkingArea() {
            if (clamping) return;
            auto& displays = juce::Desktop::getInstance().getDisplays();
            const auto b = getBounds();
            juce::Rectangle<int> bestArea;
            int bestIntersection = 0;
            bool visibleEnough = false;
            for (auto& d : displays.displays) {
                const auto inter = b.getIntersection(d.userArea);
                if (inter.getWidth() >= 160 && inter.getHeight() >= 40)
                    visibleEnough = true;
                const int area = inter.getWidth() * inter.getHeight();
                if (area > bestIntersection) {
                    bestIntersection = area;
                    bestArea = d.userArea;
                }
            }
            if (visibleEnough) return;
            const auto wa = bestIntersection > 0 ? bestArea
                                                 : primaryWorkingArea();
            auto clamped = b;
            clamped.setSize(
                juce::jmax(1, juce::jmin(b.getWidth(), wa.getWidth())),
                juce::jmax(1, juce::jmin(b.getHeight(), wa.getHeight())));
            clamped.setPosition(
                juce::jlimit(wa.getX(),
                             wa.getRight() - clamped.getWidth(), b.getX()),
                juce::jlimit(wa.getY(),
                             wa.getBottom() - clamped.getHeight(), b.getY()));
            if (clamped != b) {
                clamping = true;
                setBounds(clamped);
                clamping = false;
            }
        }
    };
    std::unique_ptr<MainWindow> mainWindow;
};
START_JUCE_APPLICATION(MakeNoiseApplication)
