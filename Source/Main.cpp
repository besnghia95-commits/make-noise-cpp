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
#include "TFEngine.h" // bang TF tfTable* (CI283)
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

// Successor vong T tren nen vong S b219718e: sanitize log dau
// Arabic Extended U+0898-089F/U+08CA-08E1/U+08E3-08FF va dau
// stress Indic/Vedic/Devanagari Ext mo coi thanh '?' (dong bo
// Config/Stage7 T, no vong S ghi ro; U+08E2 format Cf van chan
// rieng, U+1CE1 Mc chua xet).
// Successor vong S tren nen vong R a4e94753: sanitize log dau
// accent Hebrew U+0591-05AF + Arabic U+0610-061A mo coi thanh
// '?' (dong bo Config/Stage7 S, no vong R ghi ro), parse
// cmdline chuan hoa token fullwidth U+FF01-FF5E ve ASCII truoc
// khi khop flag/view (token la van bao loi nguyen van).
// Successor vong R tren nen vong Q 118d9f26: sanitize log dau
// to hop Hebrew/Arabic/Indic/Tibetan/kana mo coi thanh '?'
// (dong bo Config/Stage7 R), dem PASS/FAIL chuan hoa fullwidth
// U+FF01-FF5E va khoang trang Unicode giua SELFTEST-PASS/bullet,
// sua nhan ma crash 012C/012F/0130/0131 (PAGEFILE_QUOTA_EXCEEDED/
// NOT_MZ/PROTECT/WIN_16) va them PAGEFILE_QUOTA/NE_FORMAT/
// ILLEGAL_FLOAT_CONTEXT/IMAGE_CHECKSUM_MISMATCH/WIN_32/WIN_64
// dang dump.
// Successor vong Q tren nen vong P ef5c7b2b: sanitize log chan
// format Cf con sot Menu/Config/Stage7 Q (U+0600-0605/U+06DD/
// U+070F/U+0890-0891/U+08E2/U+110BD/U+110CD/U+13430-1343F),
// dem PASS/FAIL tach dong U+2028/U+2029 va khoang trang Unicode
// dau/cuoi/sau marker, ma crash anh DLL hash/relocation/init
// logoff dang dump.
// Successor vong P tren nen vong O cf5fe70f: sanitize log chan
// toan tu vo hinh U+2061-2064 (dong bo Menu/Config P) va khoang
// trang Unicode (NBSP/ogham/U+2000-200A/U+202F/U+205F/U+3000,
// dau to hop sau chung la mo coi), cat tran giu cum chu+dau da
// vua mot phan thay vi lui ca cum, dem PASS/FAIL nhan bullet
// "- "/"* ", ngoac tron bao va dau bang sau marker, ma crash
// anh DLL hong (NOT_MZ/LE_FORMAT/PROTECT) va lec lenh dang dump.
// Successor vong O tren nen vong N 29c20620: sanitize log dong
// bo format vong O (Mongolian VS U+180B-180D/U+180F, U+2065,
// specials U+FFF0-FFF8 nhu Menu/Config/Capture O), dau to hop mo
// coi dau dong/sau khoang trang thanh '?' (tieng Viet phan ra sau
// chu goc giu nguyen), cat tran khong tach chu goc khoi dau to
// hop cua no, dem PASS/FAIL nhan [PASS]/phay/cham phay/ngoac mo,
// ma crash het bo nho dang dump, hoa mtime dump co tick moi hon
// dump khong tick cung ngay/gio.
// Successor vong N tren nen vong M d22df6db: sanitize log chan
// variation selector/hangul filler/object replacement/
// noncharacter/tag con lai, hoa mtime dump khong ngay va staging
// khac pid so pid dang so, dem PASS/FAIL nhan dong ngoac vuong/
// gach ngang, ma crash DLL ordinal/entrypoint/image format dang
// dump, quet staging AppData trung temp van quet mot lan,
// staging bang mtime khong thay backup moi bang ban cu hon,
// selftest ALL PASS/stale CWD chan so dem/chi so ngoai mien.
// Successor vong M tren nen vong L db01cfdd: sanitize log chan
// them grapheme joiner/Khmer inherent/braille blank/hangul
// filler/shorthand-musical format/tag chars, dem PASS/FAIL nhan
// dau cham/dong ngoac sau marker, ma crash float multiple/
// fatal user callback/callback pop stack dang dump, hoa mtime
// dump so pid dang so, symlink dich giai toi 40 nac + chan vong
// lap, rotation/quet khong dung symlink dump/backup, selftest
// log CWD cu cua chinh luot nay bi don khi log cuoi phai
// fallback, ALL PASS khong bi chuoi "SELFTEST FAIL" trong dong
// PASS lam hong oan.
// Successor vong L tren nen vong K 38e6da00: token rong "" la arg
// loi (khong kich hoat selftest/bypass single-instance), sanitize
// log chan them soft-hyphen/Arabic letter mark/Mongolian vowel
// separator/format cu/interlinear annotation, hoa mtime staging
// bien the -1..-9 moi hon ban goc, dem PASS/FAIL nhan tab/dau hai
// cham sau SELFTEST va khoang trang dau/cuoi dong, ma crash fatal
// bo sung dang dump, runtimeLog khong thu lai cung mot file khi
// AppData/temp trung duong dan.
// Successor vong K tren nen vong J c9704fc5: quote chua dong trong
// cmdline la arg loi (khong kich hoat selftest/view), sanitize log
// chan them zero-width/word-joiner/U+2028/U+2029, dem PASS/FAIL
// nhan ca dong dung mot tu PASS/FAIL, crash filter vuot tran 3 lan
// van goi filter cu (khong nuot quyen xu ly va khong ket khoa
// chong tai nhap), duong crash/prune dump/quet staging theo dich
// that cua runtime.log symlink nhu runtimeLog vong J.
// Successor vong J tren nen vong I d481619d: staging log/selftest
// ghi CREATE_NEW + bien the -1..-9 (khong cat symlink staging, thu
// muc staging khong chan rotation/truncate), sanitize log chi giu
// UTF-8 hop le (byte rac/C1 don le thanh '?'), dem PASS/FAIL
// selftest mot ham chung ca suite lan tong, ma crash dang dump mo
// rong + tran 3 lan chi tinh ma dang dump, arg loi khong prune
// dump/quet staging, runtimeLog khong thu lai duong da chon (tranh
// ghi trung dong), ghi crash log dut giua chung khong ghi lai o
// duong fallback, shutdown/anotherInstance log tryOnly.
// Successor vong I tren nen vong H 31eb7c65: quet staging log
// mo coi cua pid da chet luc khoi dong (runtime.old-<pid>.log
// khoi phuc thanh runtime.old.log neu moi hon, truncate/selftest
// tmp xoa), rotation >8 MiB thu rotate truoc chi cat tran cung
// khi rotation da that bai, ve sinh log chan ca C1/bidi/BOM giua
// chuoi, ten dump kiem ngay lich that + pid/tick trong mien
// DWORD/uint64 va hoa mtime xep bien the -1..-9 moi hon ban goc,
// thu tu duong crash cap nhat khi duong log chon doi, crash
// filter gioi han 3 lan vao + mo lai khoa khi filter cu cho chay
// tiep, unhandledException khong ket khoa log.
// Successor vong H tren nen vong G 687544f9: ten dump sinh luc
// crash (khong phai luc khoi dong) + thu hau to -1..-9 bang
// CREATE_NEW, isCrashDumpName nhan dung bien the do va kiem
// pid/ngay/gio/tick hop le, rotation dump giu toi da 5 va tong
// 256 MiB/thu muc (dump moi nhat luon giu), rotation runtime.log
// khoi phuc staging cu thay vi xoa, throttle rieng tung duong
// log, cat tran cung Windows thay file nguyen tu qua staging,
// thu tu duong crash doi bang chi so atomic khong ghi de chuoi
// duong dan dang doc trong handler, fault chi ghi cho AV/in-page,
// runtimeLog khong nem exception ra ngoai, duong dan log ve sinh.
// Successor vong G tren nen vong F f322fd66: ten dump them tick +
// CREATE_NEW (khong ghi de/xoa dump trung ten co san), isCrashDumpName
// chat dung mau pid[-ngay-gio[-tick]], dong crash/terminate/watchdog
// native co gio dia phuong, rotation runtime.log giu runtime.old.log
// khi move that bai + throttle thu lai 30s, exception suite ve sinh
// (khong chen dong PASS/FAIL gia), cat log khong dut giua ky tu UTF-8.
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

static std::vector<std::string> tokenizeCmdLine(const std::string& cmd,
                                               bool& balancedQuotes) {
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
    // Quote mo ma khong dong (vd "\"--selftest" thieu quote dong)
    // khong phai token hop le: parseCmdLine bao arg loi thay vi
    // kich hoat selftest/view tu chuoi cmdline hong (vong K).
    balancedQuotes = !inQuotes;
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
    bool balancedQuotes = true;
    const std::vector<std::string> tokens =
        tokenizeCmdLine(cmd, balancedQuotes);
    if (!balancedQuotes) {
        opt.error = "<unbalanced-quote>";
        return opt;
    }
    for (const auto& rawTok : tokens) {
        // Vong S: token go/dan dang fullwidth U+FF01-FF5E
        // (vd --selftest/--view=tf/--dpi150 fullwidth) chuan
        // hoa ve ASCII truoc khi khop, dong bo fullwidth cac
        // vong S khac; token la van bao loi nguyen van rawTok,
        // duong dan chua fullwidth khong khop flag nao.
        std::string tok;
        tok.reserve(rawTok.size());
        for (size_t i = 0; i < rawTok.size();) {
            const unsigned char b0 = (unsigned char) rawTok[i];
            const unsigned char b1 = i + 1 < rawTok.size()
                ? (unsigned char) rawTok[i + 1] : 0;
            const unsigned char b2 = i + 2 < rawTok.size()
                ? (unsigned char) rawTok[i + 2] : 0;
            if (b0 == 0xEF && (b1 == 0xBC || b1 == 0xBD)
                && (b2 & 0xC0) == 0x80) {
                const unsigned long cp =
                    ((unsigned long) (b0 & 0x0F) << 12)
                    | ((unsigned long) (b1 & 0x3F) << 6)
                    | (unsigned long) (b2 & 0x3F);
                if (cp >= 0xFF01 && cp <= 0xFF5E) {
                    tok += (char) (cp - 0xFEE0);
                    i += 3;
                    continue;
                }
            }
            tok += rawTok[i++];
        }
        if (tok.empty()) {
            // Token rong tu "" khong phai arg hop le: error rong
            // la dau hieu hop le o caller nen phai ghi marker ro,
            // khong de --selftest "" kich hoat selftest/bypass
            // single-instance nhu vong K.
            opt.error = "<empty>";
            return opt;
        } else if (tok == "--selftest" || tok == "selftest") {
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
            if (!isKnownView(v)) { opt.error = rawTok; return opt; }
            opt.view = v; // --view sau cung thang
        } else {
            opt.error = rawTok;
            return opt;
        }
    }
    return opt;
}

// Cat chuoi UTF-8 o gioi han byte ma khong dut giua ky tu: lui ve
// dau ky tu chua byte tiep dien tai vi tri cat. Chuoi khong phai
// UTF-8 hop le thi chi lui toi da 3 byte, khong vong vo han.
static size_t utf8SafeLimit(const std::string& text, size_t limit) {
    if (limit >= text.size()) return text.size();
    size_t safe = limit;
    while (safe > 0 && limit - safe < 3
           && ((unsigned char) text[safe] & 0xC0) == 0x80)
        --safe;
    return safe;
}

// Ve sinh text ngoai truoc khi ghi mot dong log: C0/DEL thanh
// '?', ca chuoi UTF-8 cua C1 (U+0080..009F), bidi override/
// isolate (U+202A..202E, U+2066..2069) va BOM giua chuoi cung
// thanh mot '?' (vong H chi chan C0/DEL nen bidi con gia mao
// duoc thu tu doc dong log trong trinh xem). Vong J: chi giu
// chuoi UTF-8 hop le (khong overlong/surrogate/tren U+10FFFF);
// byte rac, byte tiep dien dung mot minh va C1 don le (0x80..
// 0x9F khong phai UTF-8) thanh '?' tung byte thay vi ghi tho
// vao log lam trinh xem hien o vuong/giai ma sai dong sau. Cat
// o maxBytes khong dut giua ky tu UTF-8 + "...".
static std::string sanitizeForLog(const std::string& text,
                                  size_t maxBytes) {
    // Giai ma mot ky tu UTF-8 hop le tai pos (khong overlong/
    // surrogate/tren U+10FFFF); tra false neu byte rac/cat dut.
    auto decodeUtf8 = [&text](size_t pos, unsigned long& cp,
                              size_t& seq) {
        const unsigned char c = (unsigned char) text[pos];
        seq = 0;
        cp = 0;
        if (c >= 0xC2 && c <= 0xDF) { seq = 2; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { seq = 3; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { seq = 4; cp = c & 0x07; }
        if (seq == 0 || pos + seq > text.size()) return false;
        for (size_t k = 1; k < seq; ++k) {
            const unsigned char cc = (unsigned char) text[pos + k];
            if ((cc & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        return (seq == 2 && cp >= 0x80)
            || (seq == 3 && cp >= 0x800
                && !(cp >= 0xD800 && cp <= 0xDFFF))
            || (seq == 4 && cp >= 0x10000 && cp <= 0x10FFFF);
    };
    // Dau to hop chinh (tieng Viet U+0300-036F + mien phu nhu
    // Menu/Config O): sau chu goc la tieng Viet phan ra hop le,
    // dung dau/sau khoang trang thi khong co chu de bam, hien
    // dau cham vong/gia mao chu truoc.
    auto isCombining = [](unsigned long cp) {
        return (cp >= 0x0300 && cp <= 0x036F)
            || (cp >= 0x0483 && cp <= 0x0489)
            // Vong R: dau Hebrew/Arabic/Indic/Tibetan/kana cung
            // mien isCombiningMark Config/Stage7 R; mo coi dau
            // dong/sau khoang trang thanh '?' nhu dau Latin, sau
            // chu goc giu nguyen va cat cum khong tach khoi chu.
            // Vong S: dau accent Hebrew U+0591-05AF + Arabic
            // U+0610-061A (no vong R, dong bo Config/Stage7 S).
            // Vong T: dau Arabic Extended-B U+0898-089F,
            // Extended-A U+08CA-08E1/U+08E3-08FF (U+08E2 format
            // Cf da chan rieng o duoi) + Indic stress Devanagari
            // U+0951-0954/Bengali U+09FE/Gurmukhi U+0A51/Oriya
            // U+0B55/Vedic U+1CD0-1CD2/U+1CD4-1CE0/U+1CE2-1CE8/
            // U+1CED/U+1CF4/U+1CF8-1CF9 (tru U+1CE1 Mc) +
            // Devanagari Ext U+A8E0-A8F1 (no vong S, dong bo
            // Config/Stage7 T): mo coi thanh '?', sau chu goc
            // giu nguyen, cat cum khong tach khoi chu.
            || (cp >= 0x0591 && cp <= 0x05AF)
            || (cp >= 0x0610 && cp <= 0x061A)
            || (cp >= 0x0898 && cp <= 0x089F)
            || (cp >= 0x08CA && cp <= 0x08E1)
            || (cp >= 0x08E3 && cp <= 0x08FF)
            || (cp >= 0x0951 && cp <= 0x0954) || cp == 0x09FE
            || cp == 0x0A51 || cp == 0x0B55
            || (cp >= 0x1CD0 && cp <= 0x1CD2)
            || (cp >= 0x1CD4 && cp <= 0x1CE0)
            || (cp >= 0x1CE2 && cp <= 0x1CE8) || cp == 0x1CED
            || cp == 0x1CF4 || (cp >= 0x1CF8 && cp <= 0x1CF9)
            || (cp >= 0xA8E0 && cp <= 0xA8F1)
            || (cp >= 0x05B0 && cp <= 0x05BD) || cp == 0x05BF
            || (cp >= 0x05C1 && cp <= 0x05C2)
            || (cp >= 0x05C4 && cp <= 0x05C7)
            || (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670
            || (cp >= 0x06D6 && cp <= 0x06DC)
            || (cp >= 0x06DF && cp <= 0x06E4)
            || (cp >= 0x06E7 && cp <= 0x06E8)
            || (cp >= 0x06EA && cp <= 0x06ED)
            || cp == 0x093C || cp == 0x09BC || cp == 0x0A3C
            || cp == 0x0B3C || cp == 0x0C56 || cp == 0x0DCA
            || (cp >= 0x0F71 && cp <= 0x0F84)
            || cp == 0x3099 || cp == 0x309A
            || (cp >= 0x1AB0 && cp <= 0x1AFF)
            || (cp >= 0x1DC0 && cp <= 0x1DFF)
            || (cp >= 0x20D0 && cp <= 0x20FF)
            || (cp >= 0xFE20 && cp <= 0xFE2F);
    };
    std::string out;
    const size_t limit = utf8SafeLimit(
        text, text.size() < maxBytes ? text.size() : maxBytes);
    out.reserve(limit + 3);
    // Vi tri trong out cua chu goc cuoi cung (cum chu+dau dang
    // mo): cat tran dung truoc dau to hop thi lui ca cum nhu
    // cutLabel Menu O, khong de chu thieu dau thanh chu khac.
    size_t lastBaseOutPos = std::string::npos;
    bool lastClusterHasCombining = false;
    for (size_t i = 0; i < limit;) {
        const unsigned char c = (unsigned char) text[i];
        if (c < 0x80) {
            const bool printable = c >= 0x20 && c != 0x7f;
            if (printable && c != ' ')
                lastBaseOutPos = out.size();
            else
                lastBaseOutPos = std::string::npos;
            lastClusterHasCombining = false;
            out += printable ? (char) c : '?';
            ++i;
            continue;
        }
        unsigned long cp = 0;
        size_t seq = 0;
        if (!decodeUtf8(i, cp, seq)) {
            out += '?';
            lastBaseOutPos = std::string::npos;
            lastClusterHasCombining = false;
            ++i;
            continue;
        }
        if (i + seq > limit) break; // cat giua ky tu: bo, co "..."
        const bool bad = (cp >= 0x80 && cp <= 0x9F)
                      || cp == 0x00AD || cp == 0x034F
                      || cp == 0x061C || cp == 0x17B4
                      || (cp >= 0x0600 && cp <= 0x0605)
                      || cp == 0x06DD || cp == 0x070F
                      || cp == 0x0890 || cp == 0x0891
                      || cp == 0x08E2
                      || cp == 0x110BD || cp == 0x110CD
                      || (cp >= 0x13430 && cp <= 0x1343F)
                      || cp == 0x17B5 || cp == 0x180E
                      || (cp >= 0x180B && cp <= 0x180D)
                      || cp == 0x180F
                      || (cp >= 0xFFF0 && cp <= 0xFFF8)
                      || cp == 0x00A0 || cp == 0x1680
                      || (cp >= 0x2000 && cp <= 0x200A)
                      || cp == 0x202F || cp == 0x205F
                      || cp == 0x3000
                      || cp == 0x2800 || cp == 0x3164
                      || cp == 0xFFA0
                      || (cp >= 0x1BCA0 && cp <= 0x1BCA3)
                      || (cp >= 0x1D173 && cp <= 0x1D17A)
                      || cp == 0x115F || cp == 0x1160
                      || (cp >= 0xFDD0 && cp <= 0xFDEF)
                      || (cp & 0xFFFE) == 0xFFFE
                      || cp == 0xFFFC
                      || (cp >= 0xFE00 && cp <= 0xFE0F)
                      || (cp >= 0xE0100 && cp <= 0xE01EF)
                      || cp == 0xE0001
                      || (cp >= 0xE0020 && cp <= 0xE00FF)
                      || (cp >= 0x200B && cp <= 0x200F)
                      || cp == 0x2028 || cp == 0x2029
                      || (cp >= 0x202A && cp <= 0x202E)
                      || (cp >= 0x2060 && cp <= 0x206F)
                      || (cp >= 0xFFF9 && cp <= 0xFFFB)
                      || cp == 0xFEFF;
        if (bad) {
            out += '?';
            lastBaseOutPos = std::string::npos;
            lastClusterHasCombining = false;
        } else if (isCombining(cp)
                   && lastBaseOutPos == std::string::npos) {
            out += '?'; // dau mo coi: khong chu goc de bam
        } else {
            if (isCombining(cp))
                lastClusterHasCombining = true;
            else {
                lastBaseOutPos = out.size();
                lastClusterHasCombining = false;
            }
            out.append(text, i, seq);
        }
        i += seq;
    }
    if (text.size() > limit) {
        // Tran cat dung truoc dau to hop cua chu cuoi chua co
        // dau nao: lui ca cum thay vi giu chu thieu dau. Cum da
        // vua mot dau thi giu phan do (nhu cutLabel Menu P, cum
        // dai hon tran khong lui ve rong).
        unsigned long nextCp = 0;
        size_t nextSeq = 0;
        if (limit < text.size()
            && decodeUtf8(limit, nextCp, nextSeq)
            && isCombining(nextCp)
            && !lastClusterHasCombining
            && lastBaseOutPos != std::string::npos)
            out.resize(lastBaseOutPos);
        out += "...";
    }
    return out;
}

// Token la ghi vao runtime log phai ve sinh: token trong ngoac kep
// co the chua CR/LF/ky tu dieu khien (chen dong log gia) hoac rat
// dai. Cat 128 byte + "...".
static std::string sanitizeTokenForLog(const std::string& tok) {
    return sanitizeForLog(tok, 128);
}

// Ten dump cua app, dung cac mau: crash-<pid>.dmp (vong E),
// crash-<pid>-<yyyyMMdd-HHmmss>.dmp (vong F), them -<tick> o
// cuoi (vong G) va bien the trung ten -<1..9> sau tick (vong H,
// writeCrashDump thu CREATE_NEW). Chi file dung mau nay moi bi
// rotation don; file nguoi dung tu dat ten gan giong
// (crash-1-2.dmp, crash-0123-...-...-...-1.dmp, ngay/gio khong
// hop le) giu nguyen, khong don nham. Pid/tick khong co so 0 dan
// dau vi ten app sinh ra khong bao gio co. Ngay phai la ngay
// lich that (31/02, 29/02 nam khong nhuan khong phai ten app
// sinh), pid trong mien DWORD, tick trong mien uint64.
static std::vector<std::string> crashDumpSegments(
        const std::string& name) {
    std::vector<std::string> seg;
    if (name.rfind("crash-", 0) != 0) return seg;
    if (name.size() <= 10 || name.substr(name.size() - 4) != ".dmp")
        return seg;
    const std::string mid = name.substr(6, name.size() - 10);
    for (size_t pos = 0;;) {
        const size_t dash = mid.find('-', pos);
        seg.push_back(mid.substr(
            pos, dash == std::string::npos ? dash : dash - pos));
        if (dash == std::string::npos) break;
        pos = dash + 1;
    }
    return seg;
}
static bool isCrashDumpName(const std::string& name) {
    const std::vector<std::string> seg = crashDumpSegments(name);
    if (seg.empty()) return false;
    for (const auto& part : seg) {
        if (part.empty()) return false;
        for (char c : part)
            if (c < '0' || c > '9') return false;
    }
    auto noLeadingZero = [](const std::string& part) {
        return part.size() == 1 || part[0] != '0';
    };
    auto field = [](const std::string& part, size_t pos, size_t len) {
        int v = 0;
        for (size_t i = 0; i < len; ++i) v = v * 10 + (part[pos + i] - '0');
        return v;
    };
    // Pid that: 1..10 chu so, khac 0, khong so 0 dan dau, khong
    // vuot DWORD toi da 4294967295.
    if (seg[0].size() > 10 || seg[0] == "0" || !noLeadingZero(seg[0])
        || (seg[0].size() == 10 && seg[0] > "4294967295"))
        return false;
    if (seg.size() == 1) return true;
    if (seg.size() < 3 || seg.size() > 5) return false;
    if (seg[1].size() != 8 || seg[2].size() != 6) return false;
    const int year = field(seg[1], 0, 4);
    const int month = field(seg[1], 4, 2);
    const int day = field(seg[1], 6, 2);
    const int hour = field(seg[2], 0, 2);
    const int minute = field(seg[2], 2, 2);
    const int second = field(seg[2], 4, 2);
    static const int daysInMonth[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0)
                   || year % 400 == 0;
    if (month < 1 || month > 12 || day < 1
        || day > daysInMonth[month - 1] + (month == 2 && leap ? 1 : 0)
        || year < 1 || hour > 23 || minute > 59 || second > 59)
        return false;
    if (seg.size() == 3) return true;
    // Tick: 1..20 chu so, khong so 0 dan dau (tru chinh "0"),
    // khong vuot uint64 toi da 18446744073709551615.
    if (seg[3].size() > 20 || !noLeadingZero(seg[3])
        || (seg[3].size() == 20
            && seg[3] > "18446744073709551615"))
        return false;
    if (seg.size() == 4) return true;
    // Bien the trung ten: dung mot chu so 1..9.
    return seg[4].size() == 1 && seg[4][0] >= '1' && seg[4][0] <= '9';
}
// Hoa mtime (do phan giai ms, hai dump cung ms): ten co ngay/
// gio/tick moi hon thi moi hon, bien the trung ten -1..-9 tao
// sau ban goc nen moi hon ban goc. Vong H so ten chuoi thuong
// nen "...-tick.dmp" ('.'=46) thang "...-tick-9.dmp" ('-'=45),
// giu ban cu hon va don ban moi hon. Ten khong ngay (mau vong E)
// coi nhu cu hon ten co ngay. Chi dung khi hoa mtime; mtime
// van la khoa chinh (dong ho lui thi ca hai deu lui theo).
static bool crashDumpNameNewerOnTie(const std::string& a,
                                    const std::string& b) {
    const auto segA = crashDumpSegments(a);
    const auto segB = crashDumpSegments(b);
    const bool datedA = segA.size() >= 3;
    const bool datedB = segB.size() >= 3;
    if (datedA != datedB) return datedA;
    if (!datedA) {
        // Dump mau cu khong ngay: pid lon hon xep moi hon dang
        // so nhu dump co ngay, khong de crash-9 thang crash-10
        // khi sort so ten chuoi o hoa mtime.
        if (segA.empty() || segB.empty() || segA[0] == segB[0])
            return false;
        if (segA[0].size() != segB[0].size())
            return segA[0].size() > segB[0].size();
        return segA[0] > segB[0];
    }
    if (segA[1] != segB[1]) return segA[1] > segB[1];
    if (segA[2] != segB[2]) return segA[2] > segB[2];
    auto numericGreater = [](const std::string& x,
                             const std::string& y) {
        const size_t xFirst = x.find_first_not_of('0');
        const size_t yFirst = y.find_first_not_of('0');
        const std::string xn = xFirst == std::string::npos
            ? "0" : x.substr(xFirst);
        const std::string yn = yFirst == std::string::npos
            ? "0" : y.substr(yFirst);
        if (xn.size() != yn.size()) return xn.size() > yn.size();
        return xn > yn;
    };
    // Dump co tick (vong G) tao sau dump khong tick (vong F)
    // cung ngay/gio, ke ca tick 0: so ten chuoi de ban khong
    // tick thang ('.' > '-') va don ban moi hon.
    if ((segA.size() >= 4) != (segB.size() >= 4))
        return segA.size() >= 4;
    const std::string tickA = segA.size() >= 4 ? segA[3] : "0";
    const std::string tickB = segB.size() >= 4 ? segB[3] : "0";
    if (tickA != tickB) return numericGreater(tickA, tickB);
    const std::string suffixA = segA.size() >= 5 ? segA[4] : "0";
    const std::string suffixB = segB.size() >= 5 ? segB[4] : "0";
    if (suffixA != suffixB) return numericGreater(suffixA, suffixB);
    // Cung ngay/gio/tick/bien the khac pid: pid lon hon xep moi
    // hon dang so; so ten chuoi o sort giu crash-9 thang
    // crash-10 ('9' > '1') du pid nho hon.
    if (segA[0] != segB[0]) return numericGreater(segA[0], segB[0]);
    return false;
}
// Chon dump cu de don: giu toi da keepNewest file moi nhat theo
// mtime (hoa thi crashDumpNameNewerOnTie, roi ten lon hon) va
// tong dung luong giu lai
// khong vuot maxTotalBytes, tru dump moi nhat luon giu ke ca khi
// mot minh no vuot tran (bang chung crash gan nhat khong bi don
// vi to). Ham thuan std-only de stub test; viec xoa that o
// pruneCrashDumps().
struct CrashDumpInfo {
    std::string name;
    long long mtimeMs = 0;
    long long sizeBytes = 0;
};
static std::vector<size_t> crashDumpsToPrune(
        const std::vector<CrashDumpInfo>& dumps,
        size_t keepNewest, long long maxTotalBytes) {
    std::vector<size_t> order(dumps.size());
    for (size_t i = 0; i < dumps.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        if (dumps[a].mtimeMs != dumps[b].mtimeMs)
            return dumps[a].mtimeMs > dumps[b].mtimeMs;
        const bool aNewer = crashDumpNameNewerOnTie(
            dumps[a].name, dumps[b].name);
        const bool bNewer = crashDumpNameNewerOnTie(
            dumps[b].name, dumps[a].name);
        if (aNewer != bNewer) return aNewer;
        return dumps[a].name > dumps[b].name;
    });
    std::vector<size_t> prune;
    size_t kept = 0;
    long long keptBytes = 0;
    for (size_t idx : order) {
        const long long size =
            dumps[idx].sizeBytes > 0 ? dumps[idx].sizeBytes : 0;
        const bool fits = kept == 0
            || (keptBytes < maxTotalBytes
                && size <= maxTotalBytes - keptBytes);
        if (kept < keepNewest && fits) {
            ++kept;
            keptBytes += size;
        } else {
            prune.push_back(idx);
        }
    }
    return prune;
}
// Ve sinh mot dong log tu text ngoai (exception what/sourceFile):
// sanitizeForLog tran 512 byte.
static std::string sanitizeLogText(const std::string& text) {
    return sanitizeForLog(text, 512);
}

// Duong dan ghi vao log: ten thu muc/nguoi dung co the chua
// CR/LF (chen dong log gia) hoac rat dai. Ve sinh nhu
// sanitizeLogText nhung tran 1024 byte de con doc duoc duong dan
// that.
static std::string sanitizePathForLog(const std::string& path) {
    return sanitizeForLog(path, 1024);
}

// Staging rotation con sot tu luot truoc (buoc cuoi move that
// bai, hoac pid bi tai su dung sau crash): 0 khong lam, 1 move
// staging thanh runtime.old.log (chua co), 2 thay runtime.old.log
// bang staging (staging moi hon/equal, la backup moi hon), 3 xoa
// staging (cu hon runtime.old.log, da bi thay the). Vong G xoa
// thang staging o luot sau nen backup trong staging mat im lang.
// Ham thuan std-only de stub test.
static int runtimeLogStagingAction(bool stagingExists, bool oldExists,
                                   long long stagingMtimeMs,
                                   long long oldMtimeMs) {
    if (!stagingExists) return 0;
    if (!oldExists) return 1;
    return stagingMtimeMs >= oldMtimeMs ? 2 : 3;
}

// Quyet dinh rotation runtime.log: 0 khong lam, 1 rotate >1 MiB,
// 2 cat tran cung >8 MiB. Thu lai toi da 30 giay mot lan: rotation
// that bai (file bi instance khac khoa) ma thu lai o moi dong log
// vua ton I/O vua co the xoa mat runtime.old.log truoc khi move
// thanh cong (loi vong F). Vong I: >8 MiB ma rotation chua that
// bai lan nao thi van rotate truoc (giu backup 8 MiB trong
// runtime.old.log), chi cat tran cung khi rotation da that bai
// it nhat mot lan (file bi khoa keo dai) de khong phinh vo han.
// Vong H cat ngay o lan dau vuot 8 MiB, mat backup oan khi file
// nhay thang qua tran giua hai lan ghi. Ham thuan std-only.
static int logRotationAction(long long sizeBytes,
                             long long msSinceLastAttempt,
                             int rotationFailures) {
    if (sizeBytes <= 1024 * 1024) return 0;
    if (msSinceLastAttempt >= 0 && msSinceLastAttempt < 30000)
        return 0;
    return sizeBytes > 8 * 1024 * 1024 && rotationFailures > 0
        ? 2 : 1;
}

// Ten staging log theo pid cua app: 1 runtime.old-<pid>.log
// (backup rotation), 2 runtime.truncate-<pid>.log (marker cat
// tran cung), 3 selftest.log.tmp-<pid> (log selftest ghi tam).
// Tra 0 neu khong dung mau; pidOut chi ghi khi dung mau. Pid
// 1..10 chu so, khac 0, khong so 0 dan dau, trong mien DWORD.
// Quet staging mo coi luc khoi dong chi dung file dung mau nay
// cua pid da chet, khong dung file nguoi dung dat ten gan giong.
static int parseLogStagingName(const std::string& name,
                               unsigned long long& pidOut) {
    struct Pattern { const char* prefix; const char* suffix; int kind; };
    static const Pattern patterns[] = {
        {"runtime.old-", ".log", 1},
        {"runtime.truncate-", ".log", 2},
        {"selftest.log.tmp-", "", 3},
    };
    for (const auto& pattern : patterns) {
        const std::string prefix = pattern.prefix;
        const std::string suffix = pattern.suffix;
        if (name.size() <= prefix.size() + suffix.size()) continue;
        if (name.rfind(prefix, 0) != 0) continue;
        if (!suffix.empty()
            && name.substr(name.size() - suffix.size()) != suffix)
            continue;
        std::string pidText = name.substr(
            prefix.size(),
            name.size() - prefix.size() - suffix.size());
        // Bien the trung ten -1..-9 sau pid (vong J).
        if (pidText.size() > 2
            && pidText[pidText.size() - 2] == '-'
            && pidText.back() >= '1' && pidText.back() <= '9')
            pidText.resize(pidText.size() - 2);
        if (pidText.empty() || pidText.size() > 10
            || pidText == "0"
            || (pidText.size() > 1 && pidText[0] == '0')
            || (pidText.size() == 10 && pidText > "4294967295"))
            continue;
        unsigned long long pid = 0;
        bool digits = true;
        for (char c : pidText) {
            if (c < '0' || c > '9') { digits = false; break; }
            pid = pid * 10 + (unsigned long long) (c - '0');
        }
        if (!digits) continue;
        pidOut = pid;
        return pattern.kind;
    }
    return 0;
}

// Bien the staging trung ten -1..-9 sau pid (vong J): staging
// ghi CREATE_NEW nhu dump, ten base bi thu muc/symlink/file cu
// chiem thi thu bien the ke tiep thay vi CREATE_ALWAYS cat
// symlink dich hoac ket rotation vi staging la thu muc.
// parseLogStagingName nhan dung cac bien the nay de quet mo coi
// don duoc; pidOut van la pid goc.
static std::string logStagingCandidateName(const std::string& base,
                                           int suffix) {
    if (suffix <= 0) return base;
    const std::string variant = "-" + std::to_string(suffix);
    if (base.size() > 4
        && base.substr(base.size() - 4) == ".log")
        return base.substr(0, base.size() - 4) + variant + ".log";
    return base + variant;
}

// Bien the cua ten staging hop le: 0 ban goc, 1..9 ban trung ten
// tao sau ban goc, -1 khong dung mau. Hoa mtime (do phan giai ms)
// thi bien the lon hon moi hon; so ten chuoi thuong o vong K xep
// "runtime.old-42.log" ('.'=46) moi hon "runtime.old-42-9.log"
// ('-'=45) nen khoi phuc ban cu hon va xoa ban moi hon.
static int logStagingVariant(const std::string& name) {
    unsigned long long pid = 0;
    const int kind = parseLogStagingName(name, pid);
    if (kind == 0) return -1;
    const std::string base =
        (kind == 1 ? "runtime.old-"
                   : kind == 2 ? "runtime.truncate-"
                               : "selftest.log.tmp-")
        + std::to_string(pid)
        + (kind == 3 ? "" : ".log");
    for (int suffix = 0; suffix <= 9; ++suffix)
        if (logStagingCandidateName(base, suffix) == name)
            return suffix;
    return -1;
}
static bool logStagingNameNewerOnTie(const std::string& a,
                                     const std::string& b) {
    const int variantA = logStagingVariant(a);
    const int variantB = logStagingVariant(b);
    if (variantA != variantB) return variantA > variantB;
    // Cung bien the khac pid (quet staging pid da chet): pid lon
    // hon xep moi hon dang so, khong de runtime.old-9.log thang
    // runtime.old-10.log khi sort so ten chuoi o hoa mtime.
    unsigned long long pidA = 0, pidB = 0;
    if (parseLogStagingName(a, pidA) != 0
        && parseLogStagingName(b, pidB) != 0 && pidA != pidB)
        return pidA > pidB;
    return a > b;
}

// Ma exception dang viet minidump (gia tri NTSTATUS, ham thuan
// de stub test): loi truy cap/thuc thi/heap/stack va DLL khong
// nap duoc luc khoi dong. Ma C++ exception (0xE06D7363),
// breakpoint/single-step va ma thong tin khong dump, ghi
// dump=skip. Vong I thieu guard page/invalid handle/non-
// continuable/FLT con lai/DLL not found nen crash that ghi skip.
static bool crashCodeWorthDumpValue(unsigned long code) {
    switch (code) {
        case 0x80000001UL: // STATUS_GUARD_PAGE_VIOLATION
        case 0x80000002UL: // STATUS_DATATYPE_MISALIGNMENT
        case 0xC0000005UL: // STATUS_ACCESS_VIOLATION
        case 0xC0000006UL: // STATUS_IN_PAGE_ERROR
        case 0xC0000007UL: // STATUS_PAGEFILE_QUOTA
        case 0xC0000008UL: // STATUS_INVALID_HANDLE
        case 0xC0000017UL: // STATUS_NO_MEMORY
        case 0xC000001DUL: // STATUS_ILLEGAL_INSTRUCTION
        case 0xC0000025UL: // STATUS_NONCONTINUABLE_EXCEPTION
        case 0xC0000026UL: // STATUS_INVALID_DISPOSITION
        case 0xC000008CUL: // STATUS_ARRAY_BOUNDS_EXCEEDED
        case 0xC000008DUL: // STATUS_FLOAT_DENORMAL_OPERAND
        case 0xC000008EUL: // STATUS_FLOAT_DIVIDE_BY_ZERO
        case 0xC000008FUL: // STATUS_FLOAT_INEXACT_RESULT
        case 0xC0000090UL: // STATUS_FLOAT_INVALID_OPERATION
        case 0xC0000091UL: // STATUS_FLOAT_OVERFLOW
        case 0xC0000092UL: // STATUS_FLOAT_STACK_CHECK
        case 0xC0000093UL: // STATUS_FLOAT_UNDERFLOW
        case 0xC0000094UL: // STATUS_INTEGER_DIVIDE_BY_ZERO
        case 0xC0000095UL: // STATUS_INTEGER_OVERFLOW
        case 0xC0000096UL: // STATUS_PRIVILEGED_INSTRUCTION
        case 0xC000009AUL: // STATUS_INSUFFICIENT_RESOURCES
        case 0xC00000AAUL: // STATUS_INSTRUCTION_MISALIGNMENT
        case 0xC00000FDUL: // STATUS_STACK_OVERFLOW
        case 0xC000007BUL: // STATUS_INVALID_IMAGE_FORMAT
        case 0xC000011BUL: // STATUS_INVALID_IMAGE_NE_FORMAT
        case 0xC000012CUL: // STATUS_PAGEFILE_QUOTA_EXCEEDED
        case 0xC000012DUL: // STATUS_COMMITMENT_LIMIT
        case 0xC000012EUL: // STATUS_INVALID_IMAGE_LE_FORMAT
        case 0xC000012FUL: // STATUS_INVALID_IMAGE_NOT_MZ
        case 0xC0000130UL: // STATUS_INVALID_IMAGE_PROTECT
        case 0xC0000131UL: // STATUS_INVALID_IMAGE_WIN_16
        case 0xC0000359UL: // STATUS_INVALID_IMAGE_WIN_32
        case 0xC000035AUL: // STATUS_INVALID_IMAGE_WIN_64
        case 0xC0000135UL: // STATUS_DLL_NOT_FOUND
        case 0xC0000269UL: // STATUS_ILLEGAL_DLL_RELOCATION
        case 0xC000026BUL: // STATUS_DLL_INIT_FAILED_LOGOFF
        case 0xC0000428UL: // STATUS_INVALID_IMAGE_HASH
        case 0xC0000221UL: // STATUS_IMAGE_CHECKSUM_MISMATCH
        case 0xC000014AUL: // STATUS_ILLEGAL_FLOAT_CONTEXT
        case 0xC0000138UL: // STATUS_ORDINAL_NOT_FOUND
        case 0xC0000139UL: // STATUS_ENTRYPOINT_NOT_FOUND
        case 0xC0000142UL: // STATUS_DLL_INIT_FAILED
        case 0xC0000374UL: // STATUS_HEAP_CORRUPTION
        case 0xC0000409UL: // STATUS_STACK_BUFFER_OVERRUN
        case 0x40000015UL: // STATUS_FATAL_APP_EXIT
        case 0xC000001CUL: // STATUS_INVALID_SYSTEM_SERVICE
        case 0xC000001EUL: // STATUS_INVALID_LOCK_SEQUENCE
        case 0xC0000029UL: // STATUS_INVALID_UNWIND_TARGET
        case 0xC0000194UL: // STATUS_POSSIBLE_DEADLOCK
        case 0xC00001A5UL: // STATUS_INVALID_EXCEPTION_HANDLER
        case 0xC0000417UL: // STATUS_INVALID_CRUNTIME_PARAMETER
        case 0xC0000420UL: // STATUS_ASSERTION_FAILURE
        case 0xC00002B4UL: // STATUS_FLOAT_MULTIPLE_FAULTS
        case 0xC00002B5UL: // STATUS_FLOAT_MULTIPLE_TRAPS
        case 0xC000041DUL: // STATUS_FATAL_USER_CALLBACK_EXCEPTION
        case 0xC0000423UL: // STATUS_CALLBACK_POP_STACK
            return true;
        default:
            return false;
    }
}

// Dem dong PASS/FAIL cua mot doan log selftest, mot dinh nghia
// duy nhat cho ca tung suite lan tong (vong I tong khong dem
// "SELFTEST PASS " nen suite chi in dang do thi tong passLines
// co the 0 va ALL FAIL du moi suite PASS). Dong marker
// "SELFTEST SUITE PASS/FAIL" khong khop tien to nao o day nen
// khong dem trung.
static void countPassFailLines(const std::string& segment,
                               int& pass, int& fail) {
    pass = 0;
    fail = 0;
    auto hasMarker = [](const std::string& line,
                        const char* marker) {
        const size_t len = std::strlen(marker);
        if (line == marker) return true;
        if (line.size() <= len
            || line.compare(0, len, marker) != 0)
            return false;
        const char after = line[len];
        if (after == ' ' || after == '\t' || after == ':'
            || after == '.' || after == ')' || after == ']'
            || after == '-' || after == ',' || after == ';'
            || after == '(' || after == '=')
            return true;
        // Khoang trang Unicode sau marker (NBSP/ogham/U+2000-
        // 200A/U+202F/U+205F/U+3000, dong bo sanitize vong P):
        // suite/log ngoai in "PASS<NBSP>..." van la dong that.
        const std::string rest = line.substr(len);
        return rest.rfind("\xC2\xA0", 0) == 0
            || rest.rfind("\xE1\x9A\x80", 0) == 0
            || rest.rfind("\xE2\x80\xAF", 0) == 0
            || rest.rfind("\xE2\x81\x9F", 0) == 0
            || rest.rfind("\xE3\x80\x80", 0) == 0
            || (rest.size() >= 3
                && (unsigned char) rest[0] == 0xE2
                && (unsigned char) rest[1] == 0x80
                && (unsigned char) rest[2] >= 0x80
                && (unsigned char) rest[2] <= 0x8A);
    };
    for (size_t pos = 0; pos <= segment.size();) {
        // Tach ca U+2028/U+2029 (dong bo Stage5/Capture/Stage7
        // Q): log suite dung tach dong/ doan Unicode khong con
        // gop PASS/FAIL vao mot dong lam sot FAIL.
        size_t nl = segment.find('\n', pos);
        size_t sepLen = 1;
        for (const char* sep : {"\xE2\x80\xA8", "\xE2\x80\xA9"}) {
            const size_t at = segment.find(sep, pos);
            if (at != std::string::npos
                && (nl == std::string::npos || at < nl)) {
                nl = at;
                sepLen = 3;
            }
        }
        std::string line = segment.substr(
            pos, nl == std::string::npos ? nl : nl - pos);
        // Suite in thut le/tab hoac BOM o dau doan log, khoang
        // trang/CR cuoi dong: van la dong marker that. Vong K
        // chi nhan marker sat dau dong va dau cach/dau hai cham
        // sau PASS/FAIL tron, nen "SELFTEST PASS:"/"PASS\t..."
        // khong duoc dem va finishSuite bao khong co PASS oan.
        if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
        // Thut le/khoang trang Unicode dau-cuoi dong (NBSP/
        // ogham/U+2000-200A/U+202F/U+205F/U+3000) cung bo nhu
        // space/tab/CR, khong lam sot dong marker that.
        auto unicodeSpaceLen = [](const std::string& s,
                                  size_t at) -> size_t {
            const std::string rest = s.substr(at);
            if (rest.rfind("\xC2\xA0", 0) == 0) return 2;
            if (rest.rfind("\xE1\x9A\x80", 0) == 0
                || rest.rfind("\xE2\x80\xAF", 0) == 0
                || rest.rfind("\xE2\x81\x9F", 0) == 0
                || rest.rfind("\xE3\x80\x80", 0) == 0)
                return 3;
            if (rest.size() >= 3
                && (unsigned char) rest[0] == 0xE2
                && (unsigned char) rest[1] == 0x80
                && (unsigned char) rest[2] >= 0x80
                && (unsigned char) rest[2] <= 0x8A)
                return 3;
            return 0;
        };
        size_t first = 0;
        while (first < line.size()) {
            if (line[first] == ' ' || line[first] == '\t') {
                ++first;
                continue;
            }
            const size_t sp = unicodeSpaceLen(line, first);
            if (sp == 0) break;
            first += sp;
        }
        size_t last = line.size();
        while (last > first) {
            const char tail = line[last - 1];
            if (tail == ' ' || tail == '\t' || tail == '\r') {
                --last;
                continue;
            }
            bool trimmed = false;
            for (size_t back = 2; back <= 3 && last >= back;
                 ++back) {
                if (unicodeSpaceLen(line, last - back) == back) {
                    last -= back;
                    trimmed = true;
                    break;
                }
            }
            if (!trimmed) break;
        }
        line = first >= last ? std::string()
                             : line.substr(first, last - first);
        // Chuan hoa de dem marker: chu/dau fullwidth U+FF01-
        // FF5E (dan tu web/tai lieu, dong bo Stage7 R) ve ASCII
        // va khoang trang Unicode (NBSP/ogham/U+2000-200A/
        // U+202F/U+205F/U+3000) thanh space, ke ca giua
        // SELFTEST-PASS va sau bullet; "PASSING" fullwidth van
        // khong dem vi sau PASS la chu.
        {
            std::string norm;
            norm.reserve(line.size());
            for (size_t i = 0; i < line.size();) {
                const unsigned char b0 = (unsigned char) line[i];
                const unsigned char b1 = i + 1 < line.size()
                    ? (unsigned char) line[i + 1] : 0;
                const unsigned char b2 = i + 2 < line.size()
                    ? (unsigned char) line[i + 2] : 0;
                if (b0 == 0xEF && (b1 == 0xBC || b1 == 0xBD)
                    && (b2 & 0xC0) == 0x80) {
                    const unsigned long cp =
                        ((unsigned long) (b0 & 0x0F) << 12)
                        | ((unsigned long) (b1 & 0x3F) << 6)
                        | (unsigned long) (b2 & 0x3F);
                    if (cp >= 0xFF01 && cp <= 0xFF5E) {
                        norm += (char) (cp - 0xFEE0);
                        i += 3;
                        continue;
                    }
                }
                if (b0 == 0xC2 && b1 == 0xA0) {
                    norm += ' ';
                    i += 2;
                    continue;
                }
                if ((b0 == 0xE1 && b1 == 0x9A && b2 == 0x80)
                    || (b0 == 0xE2 && b1 == 0x80
                        && ((b2 >= 0x80 && b2 <= 0x8A)
                            || b2 == 0xAF))
                    || (b0 == 0xE2 && b1 == 0x81 && b2 == 0x9F)
                    || (b0 == 0xE3 && b1 == 0x80 && b2 == 0x80)) {
                    norm += ' ';
                    i += 3;
                    continue;
                }
                norm += line[i++];
            }
            line = norm;
        }
        // Dang "[PASS] ..." mot so suite/log ngoai in: bo mot
        // ngoac vuong mo o dau, marker van phai dung sau do
        // ("[PASSING]" khong dem vi sau PASS la chu).
        if (!line.empty() && (line[0] == '[' || line[0] == '('))
            line.erase(0, 1);
        // Bullet "- PASS ..."/"* FAIL ..." cua log ngoai: bo
        // bullet + khoang trang sau no, marker van phai dung
        // ngay sau ("- PASSING" khong dem vi sau PASS la chu).
        if (line.size() > 2 && (line[0] == '-' || line[0] == '*')
            && (line[1] == ' ' || line[1] == '\t')) {
            const size_t afterBullet =
                line.find_first_not_of(" \t", 1);
            if (afterBullet != std::string::npos)
                line.erase(0, afterBullet);
        }
        if (hasMarker(line, "PASS")
            || hasMarker(line, "SELFTEST PASS"))
            ++pass;
        else if (hasMarker(line, "FAIL")
                 || hasMarker(line, "SELFTEST FAIL"))
            ++fail;
        if (nl == std::string::npos) break;
        pos = nl + sepLen;
    }
}

// ALL PASS selftest chi theo so dem marker tung dong/suite:
// chuoi "SELFTEST FAIL" nam trong mot dong PASS (vd PASS kiem
// tra duong FAIL) khong phai dong FAIL. Vong L con
// log.contains("SELFTEST FAIL") nen suite in dong PASS do bi
// ALL FAIL oan du failLines=0.
static bool selftestAllOk(int suitesFail, int failLines,
                          int passLines, int suiteCount) {
    return suitesFail == 0 && failLines == 0 && passLines > 0
        && suiteCount > 0;
}
// Log selftest cu o CWD chi don khi chinh luot nay da ghi
// checkpoint vao do roi log cuoi phai fallback AppData/temp:
// CI doc CWD se doc checkpoint RUNNING cu thay vi ket qua cuoi.
// Chua ghi CWD lan nao thi file o do khong chac cua app, giu
// nguyen nhu ghi nhan vong L.
static bool shouldDeleteStaleCwdSelftestLog(bool wroteCwdThisRun,
                                            int chosenIdx,
                                            bool finalLogWritten) {
    return wroteCwdThisRun && finalLogWritten
        && chosenIdx >= 1 && chosenIdx <= 2;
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
// Chi doc/ghi duoi runtimeLogMutex (runtimeLog giu khoa suot lan
// ghi) nen bien tinh nay khong can atomic. Throttle rieng tung
// duong log (0 AppData, 1 temp): vong G dung chung mot moc nen
// rotation o duong nay chan oan rotation o duong con lai khi
// duong dau khong ghi duoc.
static long long lastLogRotationAttemptMs[2] = {-30000, -30000};
// So lan rotation that bai lien tiep tung duong log (chi duoi
// runtimeLogMutex): >8 MiB chi cat tran cung khi da that bai,
// xem logRotationAction. Ve 0 khi log da nho lai <=1 MiB.
static int lastLogRotationFailures[2] = {0, 0};
#if JUCE_WINDOWS
// Thu tu uu tien duong crash (0 AppData truoc, 1 temp truoc),
// dinh nghia o day de runtimeLog cap nhat ngay khi duong log
// chon doi (vong H chi doi luc installNativeCrashFilter lan hai,
// duong chon doi sau do thi dump van thu duong cu truoc). Chi
// doi chi so atomic, khong ghi de chuoi duong dan handler dang
// doc; mang duong dan co dinh o phan crash ben duoi.
static volatile LONG crashPathFirstIndex = 0;
#endif
// Thay dest bang src mot buoc, giu dest cu toi khi thay thanh
// cong (Windows MoveFileExW replace + write-through; dest dang
// bi instance khac mo ghi thi that bai va ca hai file giu
// nguyen). Ngoai Windows xoa dest truoc roi move (gioi han ghi
// ro, ban Windows la ban giao Nguyen).
// Dich that sau symlink (chuoi toi da 8 buoc chong vong lap):
// thay file nguyen tu tren duong dan link se pha link va dich
// giu ban cu (Config/Capture vong J da sua cung loi). Link hong
// thi getLinkedTarget tra duong dich chua ton tai, ghi vao do
// tao duoc file dich va link song lai.
static juce::File effectiveDestFile(juce::File dest) {
    // Chuoi toi da 40 nac nhu Config/Capture vong M (vong L dung
    // 8 nen chuoi link dai hon bi thay nguyen tu tren link giua,
    // dich that giu ban cu), nho duong da qua chan vong lap.
    std::vector<juce::String> seen;
    for (int step = 0; step < 40 && dest.isSymbolicLink(); ++step) {
        const juce::String path = dest.getFullPathName();
        if (std::find(seen.begin(), seen.end(), path) != seen.end())
            break;
        seen.push_back(path);
        const juce::File target = dest.getLinkedTarget();
        if (target == juce::File() || target == dest) break;
        dest = target;
    }
    return dest;
}
static bool moveReplaceFile(const juce::File& src,
                            const juce::File& destIn) {
    const juce::File dest = effectiveDestFile(destIn);
#if JUCE_WINDOWS
    const juce::String srcPath = src.getFullPathName();
    const juce::String destPath = dest.getFullPathName();
    return MoveFileExW(srcPath.toWideCharPointer(),
                       destPath.toWideCharPointer(),
                       MOVEFILE_REPLACE_EXISTING
                           | MOVEFILE_WRITE_THROUGH) != FALSE;
#else
    if (dest.existsAsFile() && !dest.deleteFile()) return false;
    return src.moveFileTo(dest);
#endif
}
#if JUCE_WINDOWS
// Ghi marker cat tran cung vao staging rieng theo pid + flush,
// roi thay runtime.log nguyen tu bang moveReplaceFile: hai
// instance cung ghi thi thay that bai khi file dang mo, log cu
// giu nguyen va thu lai sau throttle, khong cat nua chung nhu
// replaceWithText o vong G. That bai thi xoa dung staging cua
// minh, khong dung runtime.log.
static bool truncateRuntimeLogAtomic(const juce::File& fIn) {
    const juce::File f = effectiveDestFile(fIn);
    const std::string baseName =
        "runtime.truncate-"
        + std::to_string((int) GetCurrentProcessId())
        + ".log";
    static const char marker[] =
        "[runtime.log truncated: rotation failed]\n";
    // CREATE_NEW + bien the -1..-9 (vong J): CREATE_ALWAYS o
    // vong H cat thang staging cu, staging la symlink thi cat
    // dich link, staging la thu muc thi cat tran cung ket mai.
    for (int suffix = 0; suffix <= 9; ++suffix) {
        auto staging = f.getSiblingFile(juce::String(
            logStagingCandidateName(baseName, suffix)));
        const juce::String stagingPath = staging.getFullPathName();
        HANDLE h = CreateFileW(stagingPath.toWideCharPointer(),
                               GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_EXISTS
                || err == ERROR_ALREADY_EXISTS)
                continue;
            return false;
        }
        DWORD written = 0;
        bool complete = WriteFile(h, marker,
                                  (DWORD) (sizeof(marker) - 1),
                                  &written, nullptr) != FALSE
                     && written == (DWORD) (sizeof(marker) - 1);
        if (complete) complete = FlushFileBuffers(h) != FALSE;
        CloseHandle(h);
        if (!complete || !moveReplaceFile(staging, f)) {
            staging.deleteFile();
            return false;
        }
        return true;
    }
    return false;
}
#endif
static bool tryAppendRuntimeLog(const juce::File& fIn,
                                const juce::String& line, int slot) {
    try {
        // runtime.log la symlink: rotation/append tren dich that,
        // khong move/cat chinh link (vong J).
        const juce::File f = effectiveDestFile(fIn);
        if (!f.getParentDirectory().createDirectory()) return false;
        // runtime.log la thu muc (nguoi dung tao nham/chen): khong
        // rotate/truncate mot thu muc, tra false de fallback duong
        // con lai.
        if (f.exists() && !f.existsAsFile()) return false;
        const long long sizeBytes = (long long) f.getSize();
        if (sizeBytes <= 1024 * 1024)
            lastLogRotationFailures[slot & 1] = 0;
        const long long nowMs = elapsedMsSinceStart();
        const int action = logRotationAction(
            sizeBytes,
            nowMs - lastLogRotationAttemptMs[slot & 1],
            lastLogRotationFailures[slot & 1]);
        if (action != 0) {
            lastLogRotationAttemptMs[slot & 1] = nowMs;
            if (action == 2) {
                // Rotation that bai keo dai (file bi khoa boi
                // instance khac) khong duoc de log phinh vo han:
                // vuot tran cung 8 MiB thi cat ve mot dong danh dau
                // roi append tiep. Danh doi ghi ro: mat log cu hon
                // tran cung trong truong hop rotation khong lam
                // duoc, doi lay khong day dia. Chi toi day khi
                // rotation da that bai it nhat mot lan (vong I);
                // cat that bai cung chi thu lai sau 30 giay.
#if JUCE_WINDOWS
                if (truncateRuntimeLogAtomic(f))
                    lastLogRotationFailures[slot & 1] = 0;
                else
                    ++lastLogRotationFailures[slot & 1];
#else
                if (f.replaceWithText(
                        "[runtime.log truncated: rotation failed]\n"))
                    lastLogRotationFailures[slot & 1] = 0;
                else
                    ++lastLogRotationFailures[slot & 1];
#endif
            } else {
                // Move qua file trung gian rieng theo pid truoc:
                // vong F xoa runtime.old.log truoc khi move nen
                // move that bai (file bi khoa) la mat ban backup
                // cu. Nay chi thay runtime.old.log sau khi ban
                // hien tai da move thanh cong sang trung gian;
                // buoc cuoi that bai thi backup van nam o trung
                // gian va luot sau khoi phuc no (runtimeLogStaging
                // Action) thay vi xoa thang nhu vong G.
                const std::string stagingBase =
                    "runtime.old-"
                    + std::to_string(
                          (int) GetCurrentProcessId())
                    + ".log";
                auto old = f.getSiblingFile("runtime.old.log");
                // Khoi phuc moi staging file con sot (base + bien
                // the vong J) moi nhat truoc: ban moi nhat thanh
                // runtime.old.log, ban cu hon xoa; khoi phuc that
                // bai thi dung rotation lan nay, backup giu nguyen.
                std::vector<juce::File> stagingLeft;
                for (int suffix = 0; suffix <= 9; ++suffix) {
                    auto cand = f.getSiblingFile(juce::String(
                        logStagingCandidateName(stagingBase, suffix)));
                    // Symlink staging khong phai backup cua app:
                    // move no thanh runtime.old.log chi tao link
                    // toi noi khac. Bo qua, ten do van bi chiem
                    // nen staging moi tu chon bien the ke tiep.
                    if (cand.existsAsFile()
                        && !cand.isSymbolicLink())
                        stagingLeft.push_back(cand);
                }
                std::sort(stagingLeft.begin(), stagingLeft.end(),
                          [](const juce::File& a, const juce::File& b) {
                              const auto ma =
                                  a.getLastModificationTime()
                                      .toMilliseconds();
                              const auto mb =
                                  b.getLastModificationTime()
                                      .toMilliseconds();
                              if (ma != mb) return ma > mb;
                              return logStagingNameNewerOnTie(
                                  a.getFileName().toStdString(),
                                  b.getFileName().toStdString());
                          });
                bool stagingReady = true;
                bool stagingRecovered = false;
                for (const auto& left : stagingLeft) {
                    // Da khoi phuc ban moi nhat thi ban con lai
                    // chi xoa: hoa mtime ms thi
                    // runtimeLogStagingAction tra thay the (>=)
                    // va ban cu hon se ghi de backup vua khoi
                    // phuc neu van xet lai theo runtime.old.log.
                    if (stagingRecovered) {
                        if (!left.deleteFile()) {
                            stagingReady = false;
                            break;
                        }
                        continue;
                    }
                    const int recover = runtimeLogStagingAction(
                        true, old.existsAsFile(),
                        (long long) left.getLastModificationTime()
                            .toMilliseconds(),
                        (long long) old.getLastModificationTime()
                            .toMilliseconds());
                    bool done = true;
                    if (recover == 1)
                        done = moveReplaceFile(left, old);
                    else if (recover == 2)
                        done = moveReplaceFile(left, old);
                    else if (recover == 3)
                        done = left.deleteFile();
                    if (!done) { stagingReady = false; break; }
                    if (recover == 1 || recover == 2)
                        stagingRecovered = true;
                }
                // Ten staging moi: ten dau tien chua bi chiem (file,
                // thu muc hay symlink deu tranh, khong ghi de/cat
                // dich link). Het 10 ten thi rotation that bai lan
                // nay, dem de sau nay cat tran cung giu log bounded.
                juce::File staging;
                if (stagingReady) {
                    for (int suffix = 0; suffix <= 9; ++suffix) {
                        auto cand = f.getSiblingFile(juce::String(
                            logStagingCandidateName(stagingBase,
                                                    suffix)));
                        if (!cand.exists()) { staging = cand; break; }
                    }
                    stagingReady = staging != juce::File();
                }
                if (stagingReady && f.moveFileTo(staging))
                    moveReplaceFile(staging, old);
                // Rotation thanh cong khi runtime.log da nho lai
                // (move sang staging xong, ke ca buoc cuoi thay
                // runtime.old.log that bai thi backup van o
                // staging); con >1 MiB la that bai, dem de lan
                // sau vuot 8 MiB moi cat tran cung.
                if ((long long) f.getSize() <= 1024 * 1024)
                    lastLogRotationFailures[slot & 1] = 0;
                else
                    ++lastLogRotationFailures[slot & 1];
            }
        }
        return f.appendText(line);
    } catch (...) {
        return false;
    }
}
static std::mutex runtimeLogMutex;
static juce::File chosenRuntimeLog; // rong = chua chon
static bool runtimeLog(const juce::String& msg, bool tryOnly = false) {
    // Khong bao gio nem ra ngoai: terminate handler goi ham nay
    // khi bad_alloc/lock hong, exception thoat khoi terminate
    // handler la abort ngay khong kip ghi dong nao.
    try {
        const juce::String line =
            juce::Time::getCurrentTime().toISO8601(true) + " " + msg + "\n";
        std::unique_lock<std::mutex> lock(runtimeLogMutex, std::defer_lock);
        if (tryOnly) { if (!lock.try_lock()) return false; }
        else lock.lock();
        if (chosenRuntimeLog != juce::File()) {
            const int slot = chosenRuntimeLog == tempLogFile() ? 1 : 0;
            if (tryAppendRuntimeLog(chosenRuntimeLog, line, slot)) {
#if JUCE_WINDOWS
                InterlockedExchange(&crashPathFirstIndex, slot);
#endif
                return true;
            }
        }
        const juce::File candidates[2] = {appDataLogFile(), tempLogFile()};
        // Duong da chon vua thu that bai o tren: khong thu lai
        // cung duong trong vong fallback (append co the da ghi
        // mot phan roi tra false, thu lai ghi trung dong).
        const int chosenSlot = chosenRuntimeLog == candidates[1] ? 1
                             : chosenRuntimeLog == candidates[0] ? 0
                             : -1;
        for (int slot = 0; slot < 2; ++slot) {
            if (slot == chosenSlot) continue;
            // AppData/temp trung cung mot file (chuyen huong thu
            // muc): khong thu lai cung duong o slot con lai, append
            // ghi mot phan roi tra false se ghi trung dong.
            if (candidates[slot] == chosenRuntimeLog) continue;
            if (slot == 1 && candidates[1] == candidates[0])
                continue;
            if (tryAppendRuntimeLog(candidates[slot], line, slot)) {
                chosenRuntimeLog = candidates[slot];
#if JUCE_WINDOWS
                // Duong log chon doi (AppData het ghi duoc, sang
                // temp hoac nguoc lai): dump/crash log thu duong
                // dang dung truoc, khong tach bang chung hai noi.
                InterlockedExchange(&crashPathFirstIndex, slot);
#endif
                return true;
            }
        }
        return false;
    } catch (...) {
        return false;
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
// Hai duong fallback chot luc initialise: AppData/temp co dinh,
// thu tu uu tien doi bang chi so atomic khi biet duong log dang
// dung, ca log lan dump. Duong dai >=1024 wide char bi bo qua
// thay vi cat cut thanh duong dan sai.
// Duong co dinh [0]=AppData, [1]=temp, chi ghi mot lan truoc khi
// cai filter. Sap lai thu tu uu tien chi doi chi so atomic nay,
// khong ghi de chuoi duong dan ma handler thread khac co the
// dang doc (vong G prepareCrashPaths(true) ghi de ca hai mang).
static wchar_t crashLogPathW[2][1024] = {};
static wchar_t crashDumpDirW[2][1024] = {};
// crashPathFirstIndex dinh nghia tren runtimeLog (vong I).
static LPTOP_LEVEL_EXCEPTION_FILTER previousCrashFilter = nullptr;
static volatile LONG crashHandlerEntered = 0;
// So lan vao handler da xu ly (vong I): filter cu tra
// CONTINUE_EXECUTION/EXECUTE_HANDLER cho tien trinh chay tiep
// thi mo lai khoa chong tai nhap de crash sau con co log/dump,
// nhung toi da 3 lan de lenh loi lap lai khong do dump/log vo
// han (rotation chi don luc khoi dong).
static volatile LONG crashHandlerCount = 0;
// Dong log ma khong dang dump (C++ exception lot toi filter)
// cung co tran rieng, khong an tran dump cua crash that sau do.
static volatile LONG crashSkipLogCount = 0;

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
    const LONG first =
        InterlockedCompareExchange(&crashPathFirstIndex, 0, 0);
    for (int k = 0; k < 2; ++k) {
        const wchar_t* path = crashLogPathW[(first + k) & 1];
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
        // Da ghi mot phan roi dut: ghi lai o duong fallback se
        // trung phan dau dong crash o hai noi, dong dut o duong
        // dau con doc duoc code/pid/tick o phan da ghi.
        if (offset > 0) return false;
    }
    return false;
}
static bool crashCodeWorthDump(DWORD code) {
    return crashCodeWorthDumpValue((unsigned long) code);
}
// Gio dia phuong dang ISO de doi chieu dong crash native voi cac
// dong runtime.log thuong (tick chi la uptime, khong doi chieu
// duoc voi dong ho that). GetLocalTime + snprintf: khong cap phat.
static void nativeLocalTimestamp(char* buf, size_t bufSize) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::snprintf(buf, bufSize,
                  "%04u-%02u-%02uT%02u:%02u:%02u.%03u",
                  (unsigned) st.wYear, (unsigned) st.wMonth,
                  (unsigned) st.wDay, (unsigned) st.wHour,
                  (unsigned) st.wMinute, (unsigned) st.wSecond,
                  (unsigned) st.wMilliseconds);
}
static bool writeCrashDump(EXCEPTION_POINTERS* info) {
    if (mnMiniDumpWriteDump == nullptr || info == nullptr) return false;
    // Ten dump sinh luc crash (pid + ngay-gio + tick hien tai),
    // khong phai luc khoi dong nhu vong G: app chay nhieu ngay
    // roi crash thi ten dump van dung ngay crash, pid tai su
    // dung cung giay van khac tick. Dung snprintf + noi chuoi
    // wide bang tay, khong cap phat JUCE/heap trong handler.
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char baseName[96];
    const int baseLen = std::snprintf(
        baseName, sizeof(baseName),
        "crash-%lu-%04u%02u%02u-%02u%02u%02u-%llu",
        (unsigned long) GetCurrentProcessId(),
        (unsigned) st.wYear, (unsigned) st.wMonth,
        (unsigned) st.wDay, (unsigned) st.wHour,
        (unsigned) st.wMinute, (unsigned) st.wSecond,
        (unsigned long long) GetTickCount64());
    if (baseLen <= 0 || baseLen >= (int) sizeof(baseName)) return false;
    const LONG first =
        InterlockedCompareExchange(&crashPathFirstIndex, 0, 0);
    for (int k = 0; k < 2; ++k) {
        const wchar_t* dir = crashDumpDirW[(first + k) & 1];
        if (dir[0] == L'\0') continue;
        const size_t dirLen = std::wcslen(dir);
        // CREATE_NEW, khong CREATE_ALWAYS: ten trung file co san
        // (dump cu chua gui) thi thu hau to -1..-9 truoc .dmp,
        // tuyet doi khong cat/xoa dump cu chua gui de ghi de dump
        // moi co the that bai. isCrashDumpName nhan dung cac
        // bien the nay de rotation don duoc.
        HANDLE h = INVALID_HANDLE_VALUE;
        wchar_t path[1024 + 128] = {};
        for (int suffix = 0; suffix <= 9; ++suffix) {
            const size_t nameLen = (size_t) baseLen
                                 + (suffix > 0 ? 2 : 0) + 4;
            if (dirLen + 1 + nameLen >= sizeof(path) / sizeof(path[0]))
                break;
            std::wcsncpy(path, dir, dirLen);
            size_t at = dirLen;
            if (at == 0 || path[at - 1] != L'\\') path[at++] = L'\\';
            for (int i = 0; i < baseLen; ++i)
                path[at++] = (wchar_t) baseName[i];
            if (suffix > 0) {
                path[at++] = L'-';
                path[at++] = (wchar_t) (L'0' + suffix);
            }
            path[at++] = L'.'; path[at++] = L'd';
            path[at++] = L'm'; path[at++] = L'p';
            path[at] = L'\0';
            h = CreateFileW(path, GENERIC_WRITE, 0, nullptr,
                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) break;
            const DWORD err = GetLastError();
            if (err != ERROR_FILE_EXISTS && err != ERROR_ALREADY_EXISTS)
                break;
        }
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
        // Dump hong/0 byte o duong nay: chi xoa dung file vua tao,
        // khong dung dump co san.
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
        // Tran 3 lan chi tinh crash dang dump; ma skip chi tran
        // dong log rieng, filter cu van duoc goi moi lan.
        const bool overLimit = worthDump
            ? InterlockedIncrement(&crashHandlerCount) > 3
            : InterlockedIncrement(&crashSkipLogCount) > 3;
        // Vuot tran: khong dump/log nua nhung VAN goi filter cu o
        // duoi (vong J return CONTINUE_SEARCH thang, nuot quyen
        // xu ly cua filter cu va de khoa chong tai nhap ket 1).
        const bool dumpOk = worthDump && !overLimit
                         && writeCrashDump(info);
        // Chi AV/in-page moi co ExceptionInformation[1] la dia
        // chi loi; ma khac ghi fault=0 thay vi in so vo nghia
        // cua tham so thu hai.
        const unsigned long long fault =
            (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION
             || rec->ExceptionCode == EXCEPTION_IN_PAGE_ERROR)
                    && rec->NumberParameters >= 2
                ? (unsigned long long) rec->ExceptionInformation[1] : 0ULL;
        if (!overLimit) {
        char stamp[32];
        nativeLocalTimestamp(stamp, sizeof(stamp));
        char buf[512];
        const int n = std::snprintf(
            buf, sizeof(buf),
            "%s crash native code=0x%08lX flags=0x%08lX "
            "address=0x%p fault=0x%llX pid=%lu tid=%lu "
            "tick=%llu dump=%s\n",
            stamp,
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
    }
    if (previousCrashFilter != nullptr) {
        const LONG result = previousCrashFilter(info);
        // Filter cu cho chay tiep (CONTINUE_EXECUTION/EXECUTE_
        // HANDLER) thi mo khoa de crash sau con xu ly duoc, van
        // trong tran 3 lan o tren. CONTINUE_SEARCH thi tien
        // trinh sap ket thuc, giu khoa.
        if (result != EXCEPTION_CONTINUE_SEARCH)
            InterlockedExchange(&crashHandlerEntered, 0);
        return result;
    }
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
static void prepareCrashPaths() {
    // Co dinh [0]=AppData, [1]=temp; thu tu uu tien doi bang
    // crashPathFirstIndex sau khi biet duong log dang dung.
    // runtime.log la symlink: crash log/dump canh dich that nhu
    // runtimeLog vong J, khong tach bang chung hai thu muc.
    const juce::File candidates[2] = {
        effectiveDestFile(appDataLogFile()),
        effectiveDestFile(tempLogFile())};
    for (int i = 0; i < 2; ++i) {
        candidates[i].getParentDirectory().createDirectory();
        copyWidePath(crashLogPathW[i],
                     sizeof(crashLogPathW[i]) / sizeof(crashLogPathW[i][0]),
                     candidates[i].getFullPathName());
        copyWidePath(crashDumpDirW[i],
                     sizeof(crashDumpDirW[i])
                         / sizeof(crashDumpDirW[i][0]),
                     candidates[i].getParentDirectory()
                         .getFullPathName());
    }
}
static bool nativeCrashFilterInstalled = false;
static void installNativeCrashFilter() {
    if (nativeCrashFilterInstalled) {
        // Da cai som (truoc dong start): chi doi thu tu uu tien
        // theo duong log dang dung bang chi so atomic, khong ghi
        // de chuoi duong dan va khong bat lai filter cua chinh
        // minh thanh previous (lap vo han).
        InterlockedExchange(
            &crashPathFirstIndex,
            currentRuntimeLogFile() == tempLogFile() ? 1 : 0);
        return;
    }
    prepareCrashPaths();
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
// Rotation dump: giu toi da 5 dump moi nhat va tong 256 MiB moi
// thu muc (AppData + temp), dump moi nhat luon giu,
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
        effectiveDestFile(appDataLogFile()).getParentDirectory(),
        effectiveDestFile(tempLogFile()).getParentDirectory(),
    };
    for (size_t dirIdx = 0; dirIdx < 2; ++dirIdx) {
        const auto& dir = dirs[dirIdx];
        // AppData va temp trung thu muc (chuyen huong thu muc):
        // quet mot lan, khong don hai lan cung danh sach.
        if (dirIdx == 1 && dir == dirs[0]) continue;
        try {
            if (!dir.isDirectory()) continue;
            juce::Array<juce::File> files;
            dir.findChildFiles(files, juce::File::findFiles, false,
                               "crash-*.dmp");
            std::vector<CrashDumpInfo> dumps;
            std::vector<juce::File> dumpFiles;
            for (const auto& f : files) {
                // Symlink ten dump khong phai dump cua app: kich
                // thuoc/mtime cua dich lam lech rotation va xoa
                // no khong don duoc dung luong that.
                if (f.isSymbolicLink()
                    || !isCrashDumpName(f.getFileName().toStdString()))
                    continue;
                dumps.push_back(CrashDumpInfo{
                    f.getFileName().toStdString(),
                    (long long) f.getLastModificationTime()
                        .toMilliseconds(),
                    (long long) f.getSize()});
                dumpFiles.push_back(f);
            }
            for (size_t idx : crashDumpsToPrune(
                     dumps, 5, 256LL * 1024 * 1024))
                if (dumpFiles[idx].deleteFile()) ++pruned;
        } catch (...) {
            // Don dump loi khong duoc chan mo app.
        }
    }
    return pruned;
}
#if JUCE_WINDOWS
// Pid con song khong: mo duoc tien trinh (ke ca bi tu choi
// quyen) thi coi nhu con song/khong chac, khong dung staging
// cua no. Chi ERROR_INVALID_PARAMETER moi chac pid da chet.
static bool processIdAliveOrUnknown(unsigned long long pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
                           FALSE, (DWORD) pid);
    if (h != nullptr) { CloseHandle(h); return true; }
    return GetLastError() != ERROR_INVALID_PARAMETER;
}
// Quet staging log mo coi cua pid da chet luc khoi dong (vong H
// ghi no: staging pid khac con sot sau crash chi khoi phuc khi
// pid duoc tai su dung dung luot rotation sau, con lai tich mai
// trong thu muc log). runtime.old-<pid>.log la backup that:
// ban moi nhat khoi phuc thanh runtime.old.log theo
// runtimeLogStagingAction, ban cu hon xoa; khoi phuc that bai
// thi de nguyen tat ca cho lan khoi dong sau. Marker truncate
// va selftest tmp cua pid da chet thi xoa. Pid cua minh va pid
// con song/khong chac khong dung toi (instance khac dang
// rotation/selftest). Thu muc CWD chi quet selftest tmp vi
// runtime.log khong nam o CWD, tranh dung file nguoi dung dat
// ten giong o thu muc lam viec. Tra tong file da xu ly,
// recoveredOut la so backup da khoi phuc. Loi bo qua, khong
// chan mo app. Ngoai Windows khong quet (ban giao la Windows).
static int sweepOrphanLogStaging(int& recoveredOut) {
    recoveredOut = 0;
    int handled = 0;
    const unsigned long long ownPid =
        (unsigned long long) GetCurrentProcessId();
    struct DirSpec { juce::File dir; bool selftestTmpOnly; };
    const juce::File cwd =
        juce::File::getCurrentWorkingDirectory();
    const juce::File appDir =
        effectiveDestFile(appDataLogFile()).getParentDirectory();
    const juce::File tempDir =
        effectiveDestFile(tempLogFile()).getParentDirectory();
    const DirSpec dirs[] = {
        {appDir, false},
        {tempDir, false},
        {cwd, true},
    };
    for (size_t dirIdx = 0;
         dirIdx < sizeof(dirs) / sizeof(dirs[0]); ++dirIdx) {
        const auto& spec = dirs[dirIdx];
        try {
            if (!spec.dir.isDirectory()) continue;
            if (dirIdx == 1 && spec.dir == appDir)
                continue; // temp trung AppData: da quet o muc dau
            if (spec.selftestTmpOnly
                && (spec.dir == appDir || spec.dir == tempDir))
                continue;
            juce::Array<juce::File> files;
            if (!spec.selftestTmpOnly) {
                spec.dir.findChildFiles(
                    files, juce::File::findFiles, false,
                    "runtime.old-*.log");
                spec.dir.findChildFiles(
                    files, juce::File::findFiles, false,
                    "runtime.truncate-*.log");
            }
            spec.dir.findChildFiles(
                files, juce::File::findFiles, false,
                "selftest.log.tmp-*");
            std::vector<juce::File> deadBackups;
            for (const auto& f : files) {
                unsigned long long pid = 0;
                const int kind = parseLogStagingName(
                    f.getFileName().toStdString(), pid);
                if (kind == 0 || pid == ownPid) continue;
                if (spec.selftestTmpOnly && kind != 3) continue;
                if (processIdAliveOrUnknown(pid)) continue;
                // Backup symlink khong khoi phuc thanh
                // runtime.old.log (chi tao link toi noi khac);
                // marker/tmp symlink xoa link nhu cu, dich
                // khong bi dung.
                if (kind == 1) {
                    if (!f.isSymbolicLink())
                        deadBackups.push_back(f);
                }
                else if (f.deleteFile()) ++handled;
            }
            if (deadBackups.empty()) continue;
            std::sort(deadBackups.begin(), deadBackups.end(),
                      [](const juce::File& a, const juce::File& b) {
                          const auto ma = a.getLastModificationTime()
                                              .toMilliseconds();
                          const auto mb = b.getLastModificationTime()
                                              .toMilliseconds();
                          if (ma != mb) return ma > mb;
                          return logStagingNameNewerOnTie(
                              a.getFileName().toStdString(),
                              b.getFileName().toStdString());
                      });
            auto old = spec.dir.getChildFile("runtime.old.log");
            const auto& newest = deadBackups.front();
            const int recover = runtimeLogStagingAction(
                true, old.existsAsFile(),
                (long long) newest.getLastModificationTime()
                    .toMilliseconds(),
                (long long) old.getLastModificationTime()
                    .toMilliseconds());
            bool recovered = false;
            if (recover == 1)
                recovered = moveReplaceFile(newest, old);
            else if (recover == 2)
                recovered = moveReplaceFile(newest, old);
            if (recover == 1 || recover == 2) {
                if (!recovered) continue; // de nguyen, thu lan sau
                ++recoveredOut;
                ++handled;
            }
            // Ban con lai deu cu hon/equal ban da khoi phuc hoac
            // runtime.old.log hien co: xoa, khong tich mai.
            for (size_t i = recover == 3 ? 0 : 1;
                 i < deadBackups.size(); ++i)
                if (deadBackups[i].deleteFile()) ++handled;
        } catch (...) {
            // Quet staging loi khong duoc chan mo app.
        }
    }
    return handled;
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
            // tryOnly: ham nay chay tren message thread ban dau,
            // khong ket cua so dang dung vi rotation log dai.
            runtimeLog("arg-error second-instance token="
                       + sanitizeTokenForLog(opt.error)
                       + " " + cmdUsage(), true);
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
        // tryOnly + thu lai ngan: exception nem ngay trong luc
        // thread nay dang giu khoa log thi ghi blocking se ket
        // cung trong handler; khoa bi thread khac giu tam thoi
        // (rotation) thi thu lai 100 ms la qua. Het luot thi ghi
        // dong native tong quat thay vi treo.
        const juce::String line =
            juce::String("unhandledException ")
            + sanitizeLogText(e ? std::string(e->what())
                                : std::string("unknown"))
            + " at " + sanitizeLogText(sourceFile.toStdString())
            + ":" + juce::String(lineNumber);
        for (int attempt = 0; attempt < 11; ++attempt) {
            if (runtimeLog(line, true)) return;
            if (attempt < 10)
                std::this_thread::sleep_for(
                    std::chrono::milliseconds(10));
        }
#if JUCE_WINDOWS
        char stamp[32];
        nativeLocalTimestamp(stamp, sizeof(stamp));
        char buf[192];
        if (std::snprintf(
                buf, sizeof(buf),
                "%s unhandledException (log busy) pid=%lu tid=%lu "
                "tick=%llu\n",
                stamp,
                (unsigned long) GetCurrentProcessId(),
                (unsigned long) GetCurrentThreadId(),
                (unsigned long long) GetTickCount64()) > 0)
            nativeCrashLogLine(buf);
#endif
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
        runtimeLog("start version="
                   + juce::String(sanitizeLogText(
                         getApplicationVersion().toStdString())));
        runtimeLog("logPath="
                   + juce::String(sanitizePathForLog(
                         currentRuntimeLogFile().getFullPathName()
                             .toStdString())));
        std::set_terminate([] {
            // terminate co the do bad_alloc/lock hong: ghi native
            // khong cap phat truoc, chi fallback runtimeLog tryOnly
            // khi duong native chua san/khong ghi duoc.
#if JUCE_WINDOWS
            char termStamp[32];
            nativeLocalTimestamp(termStamp, sizeof(termStamp));
            char termBuf[192];
            const int termN = std::snprintf(
                termBuf, sizeof(termBuf),
                "%s terminate unhandled pid=%lu tid=%lu "
                "tick=%llu\n",
                termStamp,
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
        // Chi don dump/quet staging khi arg hop le: lan goi sai
        // arg khong duoc xoa bang chung crash/staging cua lan
        // chay truoc roi moi bao loi.
        if (const int pruned = pruneCrashDumps(); pruned > 0)
            runtimeLog("crash-dump-rotation pruned="
                       + juce::String(pruned)
                       + " keep=5-per-dir maxTotalMiB=256");
#if JUCE_WINDOWS
        int stagingRecovered = 0;
        if (const int swept = sweepOrphanLogStaging(stagingRecovered);
            swept > 0)
            runtimeLog("log-staging-sweep handled="
                       + juce::String(swept)
                       + " recovered=" + juce::String(stagingRecovered));
        installNativeCrashFilter();
#endif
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
#if JUCE_WINDOWS
                ULONG wdGuarantee = 64 * 1024;
                SetThreadStackGuarantee(&wdGuarantee);
#endif
                std::this_thread::sleep_for(std::chrono::seconds(25));
                // Mutex log bi thread treo giu thi runtimeLog tryOnly
                // tra false: ghi thang native khong cap phat de van
                // co bang chung watchdog da ban.
                if (!runtimeLog("view watchdog timeout exit=3", true)) {
#if JUCE_WINDOWS
                    char wdStamp[32];
                    nativeLocalTimestamp(wdStamp, sizeof(wdStamp));
                    char wdBuf[192];
                    if (std::snprintf(
                            wdBuf, sizeof(wdBuf),
                            "%s view watchdog timeout exit=3 "
                            "pid=%lu tick=%llu (native)\n",
                            wdStamp,
                            (unsigned long) GetCurrentProcessId(),
                            (unsigned long long) GetTickCount64()) > 0)
                        nativeCrashLogLine(wdBuf);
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
                   + " version="
                   + juce::String(sanitizeLogText(
                         getApplicationVersion().toStdString())));
    }
    void shutdown() override {
        // tryOnly: khoa log bi thread treo giu thi van thoat
        // duoc, mat mot dong shutdown hon ket quit.
        runtimeLog("shutdown", true);
        mainWindow = nullptr;
    }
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
#if JUCE_WINDOWS
            ULONG wdGuarantee = 64 * 1024;
            SetThreadStackGuarantee(&wdGuarantee);
#endif
            std::this_thread::sleep_for(std::chrono::seconds(25));
            const int done = selftestExitCode->load();
            if (done >= 0) {
                if (!runtimeLog(
                        "selftest watchdog shutdown-timeout exit="
                        + juce::String(done), true)) {
#if JUCE_WINDOWS
                    char wdStamp[32];
                    nativeLocalTimestamp(wdStamp, sizeof(wdStamp));
                    char wdBuf[192];
                    if (std::snprintf(
                            wdBuf, sizeof(wdBuf),
                            "%s selftest watchdog shutdown-timeout "
                            "exit=%d tick=%llu (native)\n",
                            wdStamp, done,
                            (unsigned long long) GetTickCount64()) > 0)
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
                char wdStamp[32];
                nativeLocalTimestamp(wdStamp, sizeof(wdStamp));
                char wdBuf[256];
                if (std::snprintf(
                        wdBuf, sizeof(wdBuf),
                        "%s selftest watchdog timeout suite=%s "
                        "tick=%llu (native)\n",
                        wdStamp,
                        suite != nullptr ? suite : "unknown",
                        (unsigned long long) GetTickCount64()) > 0)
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
        auto finishSuite = [&](const char* name, bool ok,
                               const juce::String& segment,
                               long long durationMs) {
            int pass = 0, fail = 0;
            countPassFailLines(segment.toStdString(), pass, fail);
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
        bool wroteCwdThisRun = false;
        // Ghi selftest.log nguyen tu: ghi file tam cung thu muc roi
        // thay dich mot buoc (Windows MoveFileExW write-through),
        // crash giua checkpoint khong de log cu bi cat nua chung.
        auto atomicWriteText = [](const juce::File& destIn,
                                  const juce::String& text) {
            try {
                const juce::File dest = effectiveDestFile(destIn);
                if (!dest.getParentDirectory().createDirectory())
                    return false;
                if (dest.exists() && !dest.existsAsFile())
                    return false;
                const std::string utf8 = text.toStdString();
                const std::string tmpBase =
                    dest.getFileName().toStdString() + ".tmp-"
                    + std::to_string(
                          (int) GetCurrentProcessId());
                // CREATE_NEW + bien the -1..-9 (vong J): tmp la
                // symlink/thu muc/file cu khong bi cat/ghi de,
                // chi xoa dung tmp minh vua tao khi that bai.
                for (int suffix = 0; suffix <= 9; ++suffix) {
                    auto tmp = dest.getSiblingFile(juce::String(
                        logStagingCandidateName(tmpBase, suffix)));
#if JUCE_WINDOWS
                    HANDLE h = CreateFileW(
                        tmp.getFullPathName().toWideCharPointer(),
                        GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (h == INVALID_HANDLE_VALUE) {
                        const DWORD err = GetLastError();
                        if (err == ERROR_FILE_EXISTS
                            || err == ERROR_ALREADY_EXISTS)
                            continue;
                        return false;
                    }
                    size_t offset = 0;
                    bool complete = true;
                    while (offset < utf8.size()) {
                        DWORD written = 0;
                        const DWORD chunk = (DWORD) juce::jmin(
                            utf8.size() - offset,
                            (size_t) 1024 * 1024);
                        if (!WriteFile(h, utf8.data() + offset, chunk,
                                       &written, nullptr)
                            || written == 0) {
                            complete = false;
                            break;
                        }
                        offset += written;
                    }
                    if (complete)
                        complete = FlushFileBuffers(h) != FALSE;
                    CloseHandle(h);
                    if (!complete) { tmp.deleteFile(); return false; }
                    if (!moveReplaceFile(tmp, dest)) {
                        tmp.deleteFile();
                        return false;
                    }
                    return true;
#else
                    std::FILE* fp = std::fopen(
                        tmp.getFullPathName().toStdString().c_str(),
                        "wx");
                    if (fp == nullptr) continue;
                    const bool complete =
                        utf8.empty()
                        || std::fwrite(utf8.data(), 1, utf8.size(), fp)
                               == utf8.size();
                    const bool flushed =
                        std::fflush(fp) == 0;
                    const bool closed = std::fclose(fp) == 0;
                    if (!complete || !flushed || !closed) {
                        tmp.deleteFile();
                        return false;
                    }
                    // rename(2) thay dich nguyen tu tren POSIX.
                    if (std::rename(
                            tmp.getFullPathName().toStdString().c_str(),
                            dest.getFullPathName().toStdString().c_str())
                        != 0) {
                        tmp.deleteFile();
                        return false;
                    }
                    return true;
#endif
                }
                return false;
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
                    if (idx == 0) wroteCwdThisRun = true;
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
            // what() chua CR/LF co the chen dong PASS/FAIL gia vao
            // log selftest: ve sinh mot dong nhu unhandledException.
            irLog += std::string("FAIL live-ir exception: ")
                   + sanitizeLogText(e.what()) + "\n";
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
                     + " exception: "
                     + juce::String(sanitizeLogText(e.what())) + "\n";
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
        countPassFailLines(log.toStdString(), passLines, failLines);
        // passLines>0 tong + PASS bat buoc tung suite (finishSuite):
        // suite tra true ma khong in PASS nao khong duoc thanh
        // ALL PASS khi chay tay ngoai CI.
        const bool allOk = selftestAllOk(
            suitesFail, failLines, passLines, (int) suites.size());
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
        if (shouldDeleteStaleCwdSelftestLog(
                wroteCwdThisRun, chosenIdx, logWritten))
            effectiveDestFile(candidates[0]).deleteFile();
        const int exitCode = !logWritten ? 2 : (allOk ? 0 : 1);
        selftestExitCode->store(exitCode);
        runtimeLog("selftest-done exit=" + juce::String(exitCode)
                   + " durationMs=" + juce::String(elapsedMsSinceStart())
                   + " logPath="
                   + juce::String(sanitizePathForLog(
                         candidates[chosenIdx].getFullPathName()
                             .toStdString())));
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
            long long bestIntersection = 0;
            bool visibleEnough = false;
            for (auto& d : displays.displays) {
                const auto inter = b.getIntersection(d.userArea);
                if (inter.getWidth() >= 160 && inter.getHeight() >= 40)
                    visibleEnough = true;
                const long long area =
                    (long long) inter.getWidth() * inter.getHeight();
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
