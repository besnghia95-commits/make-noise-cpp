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
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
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

// Successor vong F tren nen vong E 6fb6d32c: ten dump duy nhat
// crash-<pid>-<ngay-gio>.dmp + rotation giu 5 dump moi nhat moi
// thu muc (don luc khoi dong, khong trong handler), dump=skip cho
// ma khong dang dump, kiem dump >0 byte, crash/terminate co tick/
// pid/tid, watchdog fallback ghi native khi mutex log bi giu,
// runtimeLog tra bool + tran cung 8 MiB khi rotation that bai,
// selftest log tam ghi+flush Win32, ms live-ir do rieng suite do.
// Successor vong E tren nen vong D f806216a: minidump local bang
// dbghelp nap dong (khong doi CMake/link), crash log co pid/tid/
// flags/fault, terminate ghi native, watchdog biet suite dang chay,
// selftest log ghi nguyen tu + thoi gian tung suite, tokenizer theo
// quy tac backslash/quote Windows. Khong gui dump/log di dau.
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
    // Quy tac CommandLineToArgvW: 2n backslash truoc quote -> n
    // backslash + quote dong/mo; 2n+1 -> n backslash + quote literal.
    // Backslash khong dung truoc quote giu nguyen (duong dan Windows).
    std::vector<std::string> tokens;
    std::string cur;
    bool inQuotes = false;
    bool hasCur = false;
    for (size_t i = 0; i < cmd.size();) {
        const char c = cmd[i];
        if (c == '\\') {
            size_t run = 0;
            while (i + run < cmd.size() && cmd[i + run] == '\\') ++run;
            if (i + run < cmd.size() && cmd[i + run] == '"') {
                cur.append(run / 2, '\\');
                if (run % 2 == 1) cur += '"';
                else inQuotes = !inQuotes;
                hasCur = true;
                i += run + 1;
            } else {
                cur.append(run, '\\');
                hasCur = true;
                i += run;
            }
        } else if (c == '"') {
            inQuotes = !inQuotes; hasCur = true; ++i;
        } else if (!inQuotes
                   && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
            if (hasCur || !cur.empty()) {
                tokens.push_back(cur); cur.clear(); hasCur = false;
            }
            ++i;
        } else {
            cur += c; hasCur = true; ++i;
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

// Ten dump cua app: crash-<pid>.dmp (vong E) hoac
// crash-<pid>-<yyyyMMdd-HHmmss>.dmp (vong F). Chi file dung mau
// nay moi bi rotation don; file nguoi dung tu dat ten khac giu
// nguyen. Pid/ngay-gio chi chu so va dau gach.
static bool isCrashDumpName(const std::string& name) {
    if (name.rfind("crash-", 0) != 0) return false;
    if (name.size() <= 10 || name.substr(name.size() - 4) != ".dmp")
        return false;
    const std::string mid = name.substr(6, name.size() - 10);
    if (mid.empty() || mid.front() == '-' || mid.back() == '-')
        return false;
    bool hasDigit = false;
    for (char c : mid) {
        if (c >= '0' && c <= '9') hasDigit = true;
        else if (c != '-') return false;
    }
    return hasDigit;
}
// Chon dump cu de don: giu keepNewest file moi nhat theo mtime
// (hoa thi ten lon hon giu lai), tra chi so can xoa. Ham thuan
// std-only de stub test; viec xoa that o pruneCrashDumps().
static std::vector<size_t> crashDumpsToPrune(
        const std::vector<std::pair<std::string, long long>>& dumps,
        size_t keepNewest) {
    std::vector<size_t> order(dumps.size());
    for (size_t i = 0; i < dumps.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        if (dumps[a].second != dumps[b].second)
            return dumps[a].second > dumps[b].second;
        return dumps[a].first > dumps[b].first;
    });
    if (order.size() <= keepNewest) return {};
    return std::vector<size_t>(order.begin() + (long) keepNewest,
                               order.end());
}
// Ve sinh mot dong log tu text ngoai (exception what/sourceFile):
// ky tu dieu khien -> '?', cat 512 ky tu + "...". UTF-8 giu nguyen
// byte >=0x80 (khong cat giua ky tu neu cat dung ranh gioi 512 thi
// van co the dut chuoi UTF-8 o cuoi; chi anh huong hien thi log).
static std::string sanitizeLogText(const std::string& text) {
    std::string out;
    const size_t limit = text.size() < 512 ? text.size() : 512;
    out.reserve(limit + 3);
    for (size_t i = 0; i < limit; ++i) {
        const unsigned char c = (unsigned char) text[i];
        out += (c >= 0x20 && c != 0x7f) ? (char) c : '?';
    }
    if (text.size() > limit) out += "...";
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
            // Rotation that bai keo dai (file bi khoa boi instance
            // khac) khong duoc de log phinh vo han: vuot tran cung
            // 8 MiB thi cat ve mot dong danh dau roi append tiep.
            // Danh doi ghi ro: mat log cu hon tran cung trong truong
            // hop rotation khong lam duoc, doi lay khong day dia.
            if (f.getSize() > 8 * 1024 * 1024)
                f.replaceWithText(
                    "[runtime.log truncated: rotation failed]\n");
        }
        return f.appendText(line);
    } catch (...) {
        return false;
    }
}
static std::mutex runtimeLogMutex;
static juce::File chosenRuntimeLog; // rong = chua chon
static bool runtimeLog(const juce::String& msg, bool tryOnly = false) {
    const juce::String line =
        juce::Time::getCurrentTime().toISO8601(true) + " " + msg + "\n";
    std::unique_lock<std::mutex> lock(runtimeLogMutex, std::defer_lock);
    if (tryOnly) { if (!lock.try_lock()) return false; }
    else lock.lock();
    if (chosenRuntimeLog != juce::File()
        && tryAppendRuntimeLog(chosenRuntimeLog, line))
        return true;
    for (auto candidate : {appDataLogFile(), tempLogFile()}) {
        if (tryAppendRuntimeLog(candidate, line)) {
            chosenRuntimeLog = candidate;
            return true;
        }
    }
    return false;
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
// qua unhandledException cua JUCE. Filter ghi mot dong vao
// runtime.log + minidump LOCAL canh runtime.log (crash-<pid>.dmp)
// bang Win32/dbghelp nap dong luc initialise: khong can them
// dbghelp.lib vao CMake, khong cap phat JUCE/heap trong handler,
// khong gui dump/log di dau (dump co the chua duong dan/ten thiet
// bi trong stack/module; nguoi dung tu quyet gui hay xoa).
// MiniDumpNormal (stack/module/thread), khong full memory/handle.
// Gioi han that: dump trong cung tien trinh da crash co the that
// bai/treo neu heap/stack hong nang; luc do dong crash log van ghi
// dump=fail va tra quyen filter cu/WER. Driver thu vien cai filter
// sau van co the ghi de filter nay.
// Hai duong fallback chot luc initialise: duong dang dung truoc,
// duong con lai (AppData/temp) sau, ca log lan dump. Duong dai
// >=1024 wide char bi bo qua thay vi cat cut thanh duong dan sai.
static wchar_t crashLogPathW[2][1024] = {};
static wchar_t crashDumpPathW[2][1024] = {};
static LPTOP_LEVEL_EXCEPTION_FILTER previousCrashFilter = nullptr;
static volatile LONG crashHandlerEntered = 0;

// Khai bao toi thieu cua dbghelp de nap dong; cau truc/typedef theo
// DbgHelp.h (MINIDUMP_EXCEPTION_INFORMATION, MiniDumpWriteDump).
struct MnMiniDumpExceptionInfo {
    DWORD threadId;
    PEXCEPTION_POINTERS exceptionPointers;
    BOOL clientPointers;
};
using MnMiniDumpWriteDumpFn = BOOL (WINAPI*)(
    HANDLE process, DWORD processId, HANDLE file, int dumpType,
    MnMiniDumpExceptionInfo* exceptionInfo, void* userStream,
    void* callback);
static MnMiniDumpWriteDumpFn mnMiniDumpWriteDump = nullptr;
static constexpr int mnMiniDumpNormal = 0; // MiniDumpNormal

static bool writeAllToCrashLog(const char* buf, DWORD total) {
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
        if (complete) FlushFileBuffers(h);
        CloseHandle(h);
        if (complete) return true;
    }
    return false;
}
static bool crashCodeWorthDump(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
        case EXCEPTION_DATATYPE_MISALIGNMENT:
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_IN_PAGE_ERROR:
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
        case EXCEPTION_PRIV_INSTRUCTION:
        case EXCEPTION_STACK_OVERFLOW:
        case 0xC0000374: // STATUS_HEAP_CORRUPTION
        case 0xC0000409: // STATUS_STACK_BUFFER_OVERRUN
            return true;
        default:
            return false;
    }
}
static bool writeCrashDump(EXCEPTION_POINTERS* info) {
    if (mnMiniDumpWriteDump == nullptr || info == nullptr) return false;
    for (auto& path : crashDumpPathW) {
        if (path[0] == L'\0') continue;
        HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                               nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        MnMiniDumpExceptionInfo mei{};
        mei.threadId = GetCurrentThreadId();
        mei.exceptionPointers = info;
        mei.clientPointers = FALSE;
        BOOL ok = mnMiniDumpWriteDump(
            GetCurrentProcess(), GetCurrentProcessId(), h,
            mnMiniDumpNormal, &mei, nullptr, nullptr);
        // MiniDumpWriteDump bao ok ma file 0 byte van la dump hong:
        // kiem kich thuoc that truoc khi nhan, khong thi xoa + thu
        // duong fallback nhu dump that bai.
        if (ok) {
            LARGE_INTEGER dumpSize{};
            ok = GetFileSizeEx(h, &dumpSize) && dumpSize.QuadPart > 0;
        }
        if (ok) FlushFileBuffers(h);
        CloseHandle(h);
        if (ok) return true;
        // Dump hong/0 byte o duong nay: xoa de khong tuong la dump
        // dung duoc, thu duong fallback.
        DeleteFileW(path);
    }
    return false;
}
static LONG WINAPI nativeCrashFilter(EXCEPTION_POINTERS* info) {
    // Chong tai nhap: crash ngay trong handler/dump thi khong lap.
    if (InterlockedExchange(&crashHandlerEntered, 1) != 0)
        return EXCEPTION_CONTINUE_SEARCH;
    if (info != nullptr && info->ExceptionRecord != nullptr) {
        const auto* rec = info->ExceptionRecord;
        const bool worthDump = crashCodeWorthDump(rec->ExceptionCode);
        const bool dumpOk = worthDump && writeCrashDump(info);
        // AV/in-page: ExceptionInformation[1] la dia chi loi.
        const unsigned long long fault =
            rec->NumberParameters >= 2
                ? (unsigned long long) rec->ExceptionInformation[1] : 0ULL;
        char buf[448];
        const int n = std::snprintf(
            buf, sizeof(buf),
            "crash native code=0x%08lX flags=0x%08lX address=0x%p "
            "fault=0x%llX pid=%lu tid=%lu tick=%llu dump=%s\n",
            (unsigned long) rec->ExceptionCode,
            (unsigned long) rec->ExceptionFlags,
            rec->ExceptionAddress, fault,
            (unsigned long) GetCurrentProcessId(),
            (unsigned long) GetCurrentThreadId(),
            (unsigned long long) GetTickCount64(),
            // Ma khong thuoc nhom chet (vd C++ exception 0xE06D7363
            // lot toi day) ghi dump=skip, khong phai dump that bai.
            !worthDump ? "skip" : (dumpOk ? "ok" : "fail"));
        if (n > 0) {
            const DWORD total = (DWORD) (n < (int) sizeof(buf)
                                             ? n
                                             : (int) sizeof(buf) - 1);
            writeAllToCrashLog(buf, total);
        }
    }
    if (previousCrashFilter != nullptr)
        return previousCrashFilter(info);
    return EXCEPTION_CONTINUE_SEARCH;
}
// Ghi mot dong native khong cap phat (terminate): dung chung duong
// crash log, tra false neu chua chuan bi duong/khong ghi duoc.
static bool nativeCrashLogLine(const char* text) {
    if (text == nullptr) return false;
    const size_t len = std::strlen(text);
    if (len == 0 || len > 1024) return false;
    return writeAllToCrashLog(text, (DWORD) len);
}
static bool copyWidePath(wchar_t* dst, size_t dstCount,
                         const juce::String& path) {
    const wchar_t* wide = path.toWideCharPointer();
    const size_t len = std::wcslen(wide);
    if (len == 0 || len >= dstCount) { dst[0] = L'\0'; return false; }
    std::wcsncpy(dst, wide, len);
    dst[len] = L'\0';
    return true;
}
static void prepareCrashPaths(bool chosenFirst) {
    const juce::File chosen = currentRuntimeLogFile();
    const juce::File candidates[2] = {
        chosenFirst ? chosen : appDataLogFile(),
        chosenFirst
            ? (chosen == appDataLogFile() ? tempLogFile()
                                          : appDataLogFile())
            : tempLogFile(),
    };
    // Ten duy nhat theo pid + ngay-gio luc chuan bi duong: pid bi
    // tai su dung khong ghi de dump crash truoc chua gui. Hai lan
    // prepare (cai som + chon duong that) trong cung mot giay cho
    // cung ten, khong sao vi chua crash. Rotation don dump cu o
    // pruneCrashDumps() luc khoi dong, khong trong handler.
    const juce::String dumpName =
        "crash-" + juce::String((int) GetCurrentProcessId()) + "-"
        + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S")
        + ".dmp";
    for (int i = 0; i < 2; ++i) {
        candidates[i].getParentDirectory().createDirectory();
        copyWidePath(crashLogPathW[i],
                     sizeof(crashLogPathW[i]) / sizeof(crashLogPathW[i][0]),
                     candidates[i].getFullPathName());
        copyWidePath(crashDumpPathW[i],
                     sizeof(crashDumpPathW[i])
                         / sizeof(crashDumpPathW[i][0]),
                     candidates[i].getSiblingFile(dumpName)
                         .getFullPathName());
    }
}
static bool nativeCrashFilterInstalled = false;
static void installNativeCrashFilter() {
    if (nativeCrashFilterInstalled) {
        // Da cai som (truoc dong start): chi sap lai duong dang dung
        // len truoc, khong bat lai filter cua chinh minh thanh
        // previous (lap vo han).
        prepareCrashPaths(true);
        return;
    }
    prepareCrashPaths(false);
    // Nap dbghelp ngay luc khoi dong, khong LoadLibrary trong
    // handler crash. Nap that bai thi chi con crash log, ghi ro
    // dump=fail khi crash, khong chan mo app.
    if (HMODULE dbg = LoadLibraryExW(L"dbghelp.dll", nullptr,
                                     LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        mnMiniDumpWriteDump = (MnMiniDumpWriteDumpFn)
            GetProcAddress(dbg, "MiniDumpWriteDump");
    }
    // Du stack du phong de handler con chay duoc khi stack overflow
    // (best-effort, that bai khong chan mo app).
    ULONG stackGuarantee = 64 * 1024;
    SetThreadStackGuarantee(&stackGuarantee);
    previousCrashFilter = SetUnhandledExceptionFilter(nativeCrashFilter);
    nativeCrashFilterInstalled = true;
}
#endif
// Rotation dump: giu 5 dump moi nhat moi thu muc (AppData + temp),
// don dump cu hon luc khoi dong (initialise, sau dong start), KHONG
// don trong crash handler. Chi xoa file dung mau crash-<...>.dmp
// cua app (isCrashDumpName); dump nguoi dung doi ten giu nguyen.
// Hai instance khoi dong cung luc co the cung don: giu 5 moi nhat
// nen dump vua crash cua instance khac (moi nhat) khong bi don.
// Tra so file da don de ghi log; xoa that bai thi bo qua, khong
// chan mo app.
static int pruneCrashDumps() {
    int pruned = 0;
    const juce::File dirs[] = {
        appDataLogFile().getParentDirectory(),
        tempLogFile().getParentDirectory(),
    };
    for (const auto& dir : dirs) {
        try {
            if (!dir.isDirectory()) continue;
            juce::Array<juce::File> files;
            dir.findChildFiles(files, juce::File::findFiles, false,
                               "crash-*.dmp");
            std::vector<std::pair<std::string, long long>> dumps;
            std::vector<juce::File> dumpFiles;
            for (const auto& f : files) {
                if (!isCrashDumpName(f.getFileName().toStdString()))
                    continue;
                dumps.emplace_back(
                    f.getFileName().toStdString(),
                    (long long) f.getLastModificationTime()
                        .toMilliseconds());
                dumpFiles.push_back(f);
            }
            for (size_t idx : crashDumpsToPrune(dumps, 5))
                if (dumpFiles[idx].deleteFile()) ++pruned;
        } catch (...) {
            // Don dump loi khong duoc chan mo app.
        }
    }
    return pruned;
}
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
        // what()/sourceFile co the chua CR/LF: ep mot dong log.
        runtimeLog(juce::String("unhandledException ")
                   + sanitizeLogText(e ? std::string(e->what())
                                       : std::string("unknown"))
                   + " at "
                   + sanitizeLogText(sourceFile.toStdString()) + ":"
                   + juce::String(lineNumber));
    }
    void initialise(const juce::String& cmd) override {
        const auto opt = parseCmdLine(cmd.toStdString());
#if JUCE_WINDOWS
        // Cai crash filter som (duong AppData/temp mac dinh) de
        // crash ngay trong luc ghi dong start/mo cua so cung co
        // log+dump; sau khi chon duong log that thi sap lai thu tu.
        installNativeCrashFilter();
#endif
        // Ghi dong start truoc de chon duong log ghi duoc that
        // (AppData hoac fallback temp), roi moi ghi logPath that.
        runtimeLog("start version=" + getApplicationVersion());
        runtimeLog("logPath=" + currentRuntimeLogFile().getFullPathName());
        if (const int pruned = pruneCrashDumps(); pruned > 0)
            runtimeLog("crash-dump-rotation pruned="
                       + juce::String(pruned) + " keep=5-per-dir");
#if JUCE_WINDOWS
        installNativeCrashFilter();
#endif
        std::set_terminate([] {
            // terminate co the do bad_alloc/lock hong: ghi native
            // khong cap phat truoc, chi fallback runtimeLog tryOnly
            // khi duong native chua san/khong ghi duoc.
#if JUCE_WINDOWS
            char termBuf[160];
            const int termN = std::snprintf(
                termBuf, sizeof(termBuf),
                "terminate unhandled pid=%lu tid=%lu tick=%llu\n",
                (unsigned long) GetCurrentProcessId(),
                (unsigned long) GetCurrentThreadId(),
                (unsigned long long) GetTickCount64());
            if (termN <= 0 || !nativeCrashLogLine(termBuf))
#endif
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
                // Mutex log bi thread treo giu thi runtimeLog tryOnly
                // tra false: ghi thang native khong cap phat de van
                // co bang chung watchdog da ban.
                if (!runtimeLog("view watchdog timeout exit=3", true)) {
#if JUCE_WINDOWS
                    nativeCrashLogLine(
                        "view watchdog timeout exit=3 (native)\n");
#endif
                }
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
        // Ten suite dang chay (chuoi tinh, khong cap phat) de
        // watchdog ghi dung suite treo ke ca khi checkpoint log
        // khong ghi duoc.
        auto currentSuite =
            std::make_shared<std::atomic<const char*>>("startup");
        std::thread([selftestExitCode, currentSuite] {
            std::this_thread::sleep_for(std::chrono::seconds(25));
            const int done = selftestExitCode->load();
            if (done >= 0) {
                if (!runtimeLog(
                        "selftest watchdog shutdown-timeout exit="
                        + juce::String(done), true)) {
#if JUCE_WINDOWS
                    char wdBuf[128];
                    if (std::snprintf(
                            wdBuf, sizeof(wdBuf),
                            "selftest watchdog shutdown-timeout "
                            "exit=%d (native)\n", done) > 0)
                        nativeCrashLogLine(wdBuf);
#endif
                }
                std::_Exit(done);
            }
            const char* suite = currentSuite->load();
            if (!runtimeLog(
                    juce::String("selftest watchdog timeout suite=")
                    + (suite != nullptr ? suite : "unknown"), true)) {
#if JUCE_WINDOWS
                char wdBuf[192];
                if (std::snprintf(
                        wdBuf, sizeof(wdBuf),
                        "selftest watchdog timeout suite=%s "
                        "(native)\n",
                        suite != nullptr ? suite : "unknown") > 0)
                    nativeCrashLogLine(wdBuf);
#endif
            }
            std::_Exit(4);
        }).detach();

        juce::String log;
        struct Suite { const char* name; bool ok; int passLines; int failLines; long long durationMs; };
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
                               const juce::String& segment,
                               long long durationMs) {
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
            } else if (!ok && fail == 0) {
                // Tra false ma khong in FAIL: bo sung dong FAIL ro
                // rang de failLines tong khong dep hon su that.
                log += juce::String("FAIL ") + name
                     + " returned false with no FAIL line\n";
                ++fail;
            }
            return Suite{name, ok, pass, fail, durationMs};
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
        // Ghi selftest.log nguyen tu: ghi file tam cung thu muc roi
        // thay dich mot buoc (Windows MoveFileExW write-through),
        // crash giua checkpoint khong de log cu bi cat nua chung.
        auto atomicWriteText = [](const juce::File& dest,
                                  const juce::String& text) {
            try {
                if (!dest.getParentDirectory().createDirectory())
                    return false;
                auto tmp = dest.getSiblingFile(
                    dest.getFileName() + ".tmp-"
                    + juce::String((int) GetCurrentProcessId()));
#if JUCE_WINDOWS
                // Ghi + FlushFileBuffers file tam truoc khi thay dich:
                // MoveFileExW WRITE_THROUGH chi dam bao metadata thay
                // the, du lieu tam chua flush co the mat khi mat dien
                // ngay sau khi thay.
                {
                    const std::string utf8 = text.toStdString();
                    const size_t total = utf8.size();
                    HANDLE h = CreateFileW(
                        tmp.getFullPathName().toWideCharPointer(),
                        GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (h == INVALID_HANDLE_VALUE) return false;
                    size_t offset = 0;
                    bool complete = true;
                    while (offset < total) {
                        DWORD written = 0;
                        const DWORD chunk = (DWORD) juce::jmin(
                            total - offset, (size_t) 1024 * 1024);
                        if (!WriteFile(h, utf8.data() + offset, chunk,
                                       &written, nullptr)
                            || written == 0) {
                            complete = false;
                            break;
                        }
                        offset += written;
                    }
                    if (complete) complete = FlushFileBuffers(h) != FALSE;
                    CloseHandle(h);
                    if (!complete) { tmp.deleteFile(); return false; }
                }
#else
                if (!tmp.replaceWithText(text)) {
                    tmp.deleteFile();
                    return false;
                }
#endif
#if JUCE_WINDOWS
                const bool moved = MoveFileExW(
                    tmp.getFullPathName().toWideCharPointer(),
                    dest.getFullPathName().toWideCharPointer(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                    != FALSE;
#else
                dest.deleteFile();
                const bool moved = tmp.moveFileTo(dest);
#endif
                if (!moved) tmp.deleteFile();
                return moved;
            } catch (...) {
                return false;
            }
        };
        auto writeLogTo = [&](const juce::String& text) {
            // Thu duong da chon truoc, roi cac duong con lai.
            for (int k = 0; k < 3; ++k) {
                const int idx = (chosenIdx + k) % 3;
                if (atomicWriteText(candidates[idx], text)) {
                    chosenIdx = idx;
                    return true;
                }
            }
            return false;
        };
        // Checkpoint TRUOC moi suite (CI207): crash giua selftest
        // van doc duoc suite dang chay. Log cuoi khong chua RUNNING.
        auto checkpoint = [&](const char* name) {
            currentSuite->store(name);
            writeLogTo(log + "SELFTEST RUNNING " + name + "\n");
        };

        std::vector<Suite> suites;
        // live-ir chay truoc nhu nen, marker van xep cuoi; boc
        // exception nhu moi suite khac.
        std::string irLog;
        bool okIr = false;
        checkpoint("live-ir");
        const auto irStart = std::chrono::steady_clock::now();
        try {
            okIr = mn::liveIrSelfTest(irLog);
        } catch (const std::exception& e) {
            irLog += std::string("FAIL live-ir exception: ") + e.what() + "\n";
        } catch (...) {
            irLog += "FAIL live-ir exception: unknown\n";
        }
        // ms cua live-ir do rieng suite do: tinh ngay tai day, khong
        // de sau vong suite khac roi cong ca thoi gian suite khac
        // vao marker live-ir (loi vong E).
        const long long irMs =
            (long long) std::chrono::duration_cast<
                std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - irStart).count();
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
            const auto suiteStart = std::chrono::steady_clock::now();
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
            const long long suiteMs =
                (long long) std::chrono::duration_cast<
                    std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - suiteStart)
                    .count();
            suites.push_back(finishSuite(sf.name, ok,
                                         log.substring(logBefore),
                                         suiteMs));
        }
        if (!irLog.empty() && irLog.back() != '\n') irLog += '\n';
        log += juce::String(irLog);
        suites.push_back(finishSuite("live-ir", okIr,
                                     juce::String(irLog), irMs));

        int suitesPass = 0, suitesFail = 0;
        for (auto& suite : suites) {
            log += juce::String(suite.ok ? "SELFTEST SUITE PASS "
                                         : "SELFTEST SUITE FAIL ")
                 + suite.name
                 + " pass=" + juce::String(suite.passLines)
                 + " fail=" + juce::String(suite.failLines)
                 + " ms=" + juce::String(suite.durationMs) + "\n";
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
             + " failLines=" + juce::String(failLines)
             + " durationMs=" + juce::String(elapsedMsSinceStart())
             + "\n";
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
