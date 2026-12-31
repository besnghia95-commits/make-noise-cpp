#include "CaptureStore.h"
#if defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <atomic>
#include <cstring>
#include <memory>
#if !defined(_WIN32)
 #include <fcntl.h>
 #include <sys/file.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace mn {

static bool validDelayMs(double v) {
    return std::isfinite(v) && v >= -100.0 && v <= 100.0;
}
static double delayOrNan(double v) {
    return validDelayMs(v) ? v
        : std::numeric_limits<double>::quiet_NaN();
}
// Khoang trang Unicode (vong O, cung mien WASAPI/WinMM N):
// ten/stamp chuan hoa thanh trang thuong, so dan tu Excel/
// tai lieu khong bi bo chi vi dem bang NBSP/ideographic.
static bool isUnicodeSpaceChar(unsigned int c) {
    return c == 0x00A0 || c == 0x1680
        || (c >= 0x2000 && c <= 0x200A)
        || c == 0x202F || c == 0x205F || c == 0x3000;
}
// Format vo hinh: zero-width/word-joiner + bidi + BOM + soft
// hyphen/Arabic letter mark/Mongolian vowel separator/format
// cu/interlinear annotation + Main M (combining grapheme
// joiner, Khmer inherent, Braille blank, Hangul filler,
// halfwidth filler, shorthand/musical, tag) + vong N/O
// (variation selector, Hangul choseong/jungseong filler,
// object replacement, noncharacter FDD0-FDEF + xFFFE/xFFFF
// moi mat phang, tag chua gan toi U+E00FF) + vong P (Mongolian
// variation selector U+180B-U+180D/U+180F, U+2065, specials
// U+FFF0-U+FFF8) + vong Q (toan tu vo hinh U+2061-U+2064,
// cung chuan AudioTypes Q/Menu-Config-Main-WASAPI-WinMM P)
// + vong R (format Cf con sot U+0600-U+0605/U+06DD/U+070F/
// U+0890-U+0891/U+08E2/U+110BD/U+110CD/U+13430-U+1343F,
// surrogate le U+D800-U+DFFF/qua U+10FFFF, cung chuan
// AudioTypes/Stage5/GraphPaint R).
static bool isInvisibleFormatChar(unsigned int c) {
    return (c >= 0x200B && c <= 0x200F) || c == 0x2060
        || (c >= 0x202A && c <= 0x202E)
        || (c >= 0x2066 && c <= 0x206F) || c == 0xFEFF
        || c == 0x00AD || c == 0x061C || c == 0x180E
        || (c >= 0xFFF9 && c <= 0xFFFB)
        || c == 0x034F || c == 0x17B4 || c == 0x17B5
        || c == 0x2800 || c == 0x3164 || c == 0xFFA0
        || (c >= 0x1BCA0 && c <= 0x1BCA3)
        || (c >= 0x1D173 && c <= 0x1D17A)
        || c == 0xE0001 || (c >= 0xE0020 && c <= 0xE00FF)
        || (c >= 0xFE00 && c <= 0xFE0F)
        || (c >= 0xE0100 && c <= 0xE01EF)
        || c == 0x115F || c == 0x1160 || c == 0xFFFC
        || (c >= 0xFDD0 && c <= 0xFDEF)
        || (c & 0xFFFEu) == 0xFFFEu
        || (c >= 0x180B && c <= 0x180D) || c == 0x180F
        || c == 0x2065 || (c >= 0xFFF0 && c <= 0xFFF8)
        || (c >= 0x2061 && c <= 0x2064)
        || (c >= 0x0600 && c <= 0x0605) || c == 0x06DD
        || c == 0x070F || (c >= 0x0890 && c <= 0x0891)
        || c == 0x08E2 || c == 0x110BD || c == 0x110CD
        || (c >= 0x13430 && c <= 0x1343F)
        // JUCE/MSVC bien surrogate le/codepoint qua U+10FFFF
        // thanh U+FFFD khi dung chuoi: ky tu thay the do la
        // dau vet du lieu hong, sach nhu format vo hinh thay
        // vi song trong ten/so (CI277 capture-kind).
        || c == 0xFFFD
        || (c >= 0xD800 && c <= 0xDFFF) || c > 0x10FFFF;
}
// Dau to hop (vong P + U+0483-U+0489 vong Q + vong S
// Hebrew/Arabic/Indic/Tibetan/kana, cung mien
// isCombiningMarkChar AudioTypes S/Config-Stage7-Main-
// WASAPI-WinMM R; vong T them dau accent Hebrew
// U+0591-U+05AF + Arabic U+0610-U+061A dong bo
// isCombiningMarkChar AudioTypes T/GraphPaint-UiTheme T +
// Config-Stage7-Main-WASAPI-WinMM S): mo coi dau chuoi/sau
// khoang trang thanh khoang trang khi lam sach ten/stamp,
// sau chu goc (tieng Viet phan ra) giu nguyen, cat tran
// khong tach cum; trong so bo di nhu format vo hinh.
// Vong U them dau Arabic Extended/Indic stress dong bo
// isCombiningMarkChar AudioTypes U/GraphPaint-UiTheme U.
static bool isCombiningMarkChar(unsigned int c) {
    return (c >= 0x0300 && c <= 0x036F)
        || (c >= 0x0483 && c <= 0x0489)
        || (c >= 0x0591 && c <= 0x05AF)
        || (c >= 0x05B0 && c <= 0x05BD) || c == 0x05BF
        || (c >= 0x05C1 && c <= 0x05C2)
        || (c >= 0x05C4 && c <= 0x05C7)
        || (c >= 0x0610 && c <= 0x061A)
        || (c >= 0x0898 && c <= 0x089F)
        || (c >= 0x08CA && c <= 0x08E1)
        || (c >= 0x08E3 && c <= 0x08FF)
        || (c >= 0x0951 && c <= 0x0954) || c == 0x09FE
        || c == 0x0A51 || c == 0x0B55
        || (c >= 0x1CD0 && c <= 0x1CD2)
        || (c >= 0x1CD4 && c <= 0x1CE0)
        || (c >= 0x1CE2 && c <= 0x1CE8) || c == 0x1CED
        || c == 0x1CF4 || (c >= 0x1CF8 && c <= 0x1CF9)
        || (c >= 0xA8E0 && c <= 0xA8F1)
        || (c >= 0x064B && c <= 0x065F) || c == 0x0670
        || (c >= 0x06D6 && c <= 0x06DC)
        || (c >= 0x06DF && c <= 0x06E4)
        || (c >= 0x06E7 && c <= 0x06E8)
        || (c >= 0x06EA && c <= 0x06ED)
        || c == 0x093C || c == 0x09BC || c == 0x0A3C
        || c == 0x0B3C || c == 0x0C56 || c == 0x0DCA
        || (c >= 0x0F71 && c <= 0x0F84)
        || c == 0x3099 || c == 0x309A
        || (c >= 0x1AB0 && c <= 0x1AFF)
        || (c >= 0x1DC0 && c <= 0x1DFF)
        || (c >= 0x20D0 && c <= 0x20FF)
        || (c >= 0xFE20 && c <= 0xFE2F);
}
// Fullwidth U+FF01-U+FF5E dan tu web/Excel (vong S, cung
// Stage7/Main/Stage5/GraphPaint S): chuan hoa ve ASCII
// truoc khi doc so/ten/header/dau phan cach; ngoai mien
// giu nguyen codepoint.
static unsigned int fullwidthAscii(unsigned int c) {
    return (c >= 0xFF01 && c <= 0xFF5E) ? c - 0xFEE0 : c;
}
// Ky tu dieu khien C0/DEL + C1 + tach dong/doan + format vo
// hinh: ten/stamp chua cac ky tu nay doi thanh khoang trang,
// file chua tho thi decode chan (tru BOM dau file UTF-8) -
// ten chua ky tu vo hinh khong gia mao ten khac.
static bool isBadTextChar(unsigned int c) {
    return c < 0x20 || c == 0x7F || (c >= 0x80 && c <= 0x9F)
        || c == 0x2028 || c == 0x2029
        || isInvisibleFormatChar(c);
}
// Chuan hoa so dan tu Excel/tai lieu/web: dau tru Unicode
// U+2212/gach noi U+2010-U+2015 thanh '-', khoang trang
// Unicode + tach dong/doan U+2028/U+2029 (vong Q, cung
// Stage5 Q) thanh trang thuong, format vo hinh bo di. Ky tu
// dieu khien that (tab/newline giua so) giu nguyen de chan,
// khong gop "1\t2" thanh 12.
static juce::String normalizeNumberText(const juce::String& text) {
    juce::String norm;
    for (auto c : text) {
        const unsigned int u = fullwidthAscii((unsigned int) c);
        if (u == 0x2212 || (u >= 0x2010 && u <= 0x2015)) norm += '-';
        else if (isUnicodeSpaceChar(u)
                 || u == 0x2028 || u == 0x2029) norm += ' ';
        else if (isInvisibleFormatChar(u)
                 || isCombiningMarkChar(u)) continue;
        else norm += juce::String::charToString((juce::juce_wchar) u);
    }
    return norm;
}
// Số thập phân chặt: toàn chuỗi phải là một số ("1.2.3", "1abc", "e5"
// bị từ chối thay vì getDoubleValue cắt cụt thành số giả).
static bool strictNumber(const juce::String& text, double& value) {
    // Truong so khong lo (file ngoai/settings hong): tu choi truoc
    // khi trim/quet/copy toan chuoi, giu value de caller giu muc
    // an toan (kieu parse muc Stage5 L). So that dai nhat vai chuc
    // ky tu ke ca so mu.
    if (text.length() > 1024) return false;
    const auto s = normalizeNumberText(text).trim();
    if (s.isEmpty() || s.length() > 64
        || !s.containsOnly("0123456789+-.eE")) return false;
    const std::string utf8 = s.toStdString();
    char* end = nullptr;
    errno = 0;
    value = std::strtod(utf8.c_str(), &end);
    // ERANGE: tran 1e999 thanh inf, duoi tran 1e-999 thanh 0 gia.
    return end != utf8.c_str() && *end == '\0' && errno != ERANGE
        && std::isfinite(value);
}
static bool strictInt(const juce::String& text, int& value) {
    double d = 0.0;
    if (!strictNumber(text, d) || d != std::floor(d)
        || d < -2147483648.0 || d > 2147483647.0)
        return false;
    value = (int)d;
    return true;
}
static double wrapPhase(double phase) {
    double w = std::fmod(phase + 180.0, 360.0);
    if (w <= 0.0) w += 360.0;
    return w - 180.0;
}


namespace {
// Ghi toan bo byte + flush xuong dia truoc khi dong: Windows
// CreateFileW(CREATE_NEW: khong ghi de file tam cua tien trinh khac)
// + WriteFile lap + FlushFileBuffers (fsync that). Chi goi tren file
// tam duy nhat roi thay nguyen tu sang dich.
// Phan biet trung ten tam (thu ten khac) voi loi dia/quyen (dung
// ngay, khong thu mu 8 lan che loi that nhu vong H).
enum class WriteNewResult { ok, exists, failed };
WriteNewResult writeBytesDurableNew(const juce::File& file,
                                    const void* data, size_t bytes) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(file.getFullPathName().toWideCharPointer(),
                           GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        return err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS
            ? WriteNewResult::exists : WriteNewResult::failed;
    }
    const auto* p = static_cast<const unsigned char*>(data);
    size_t left = bytes;
    bool ok = true;
    while (ok && left > 0) {
        const DWORD chunk = (DWORD)std::min<size_t>(left, 1u << 20);
        DWORD done = 0;
        ok = WriteFile(h, p, chunk, &done, nullptr) != FALSE && done > 0;
        if (ok) { p += done; left -= done; }
    }
    if (ok) ok = FlushFileBuffers(h) != FALSE;
    ok = (CloseHandle(h) != FALSE) && ok;
    if (!ok) file.deleteFile(); // chi xoa tam do dang cua minh
    return ok ? WriteNewResult::ok : WriteNewResult::failed;
#else
    // POSIX cung CREATE_NEW that: O_EXCL khong ghi de tam cua tien
    // trinh khac, ghi lap + fsync truoc khi dong (truoc day
    // replaceWithData vua co khe race exists() vua khong fsync).
    const auto pathUtf8 = file.getFullPathName().toUTF8();
    const int fd = ::open(pathUtf8.getAddress(),
                          O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (fd < 0)
        return errno == EEXIST ? WriteNewResult::exists
                               : WriteNewResult::failed;
    const auto* p = static_cast<const unsigned char*>(data);
    size_t left = bytes;
    bool ok = true;
    while (ok && left > 0) {
        const ssize_t done = ::write(fd, p, left);
        if (done <= 0) { if (done < 0 && errno == EINTR) continue; ok = false; }
        else { p += (size_t)done; left -= (size_t)done; }
    }
    if (ok) ok = ::fsync(fd) == 0;
    ok = (::close(fd) == 0) && ok;
    if (!ok) file.deleteFile(); // chi xoa tam do dang cua minh
    return ok ? WriteNewResult::ok : WriteNewResult::failed;
#endif
}
WriteNewResult writeTextDurableNew(const juce::File& file,
                                   const juce::String& text) {
    const auto utf8 = text.toUTF8();
    return writeBytesDurableNew(file, utf8.getAddress(),
                                utf8.sizeInBytes() - 1);
}
// Thay dich bang tam nguyen tu: MoveFileExW REPLACE_EXISTING|
// WRITE_THROUGH, khong co khoang trong dich bien mat nhu doi ten
// dich->old roi tam->dich; dich bi khoa thi thu lai ngan roi bao loi,
// khong xoa dich truoc. Ngoai Windows moveFileTo cung thu muc.
bool replaceFileDurable(const juce::File& tmp, const juce::File& dest) {
#if defined(_WIN32)
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (MoveFileExW(tmp.getFullPathName().toWideCharPointer(),
                        dest.getFullPathName().toWideCharPointer(),
                        MOVEFILE_REPLACE_EXISTING
                            | MOVEFILE_WRITE_THROUGH) != FALSE)
            return true;
        const DWORD err = GetLastError();
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED
            && err != ERROR_LOCK_VIOLATION)
            return false;
        juce::Thread::sleep(20);
    }
    return false;
#else
    // rename(2) cung thu muc: nguyen tu, ghi de dich, khong khe
    // copy+delete cua moveFileTo khi rename loi.
    const auto tmpUtf8 = tmp.getFullPathName().toUTF8();
    const auto destUtf8 = dest.getFullPathName().toUTF8();
    return ::rename(tmpUtf8.getAddress(), destUtf8.getAddress()) == 0;
#endif
}
void flushParentDirectory(const juce::File& file) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(
        file.getParentDirectory().getFullPathName().toWideCharPointer(),
        GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(h); // best-effort, loi khong hong lan luu
        CloseHandle(h);
    }
#else
    const auto dirUtf8 = file.getParentDirectory()
                             .getFullPathName().toUTF8();
    const int fd = ::open(dirUtf8.getAddress(), O_RDONLY);
    if (fd >= 0) { ::fsync(fd); ::close(fd); } // best-effort
#endif
}
juce::File uniqueSiblingTmp(const juce::File& dest, const char* tag) {
    static std::atomic<unsigned int> counter {0};
    // Ten dich gan tran 255 byte: cat ten tam, khong de CREATE_NEW
    // loi ten qua dai mai mai.
    auto base = dest.getFileName();
    // Cat theo byte UTF-8 (ten 80 ky tu tieng Viet co the >200
    // byte, cong hau to vuot tran 255 byte cua he thong file).
    while (base.toUTF8().sizeInBytes() - 1 > 80)
        base = base.dropLastCharacters(1);
    return dest.getSiblingFile(
        base + "." + tag + "-"
        + juce::String(juce::Time::currentTimeMillis()) + "-"
        + juce::String(juce::Random::getSystemRandom().nextInt()) + "-"
        + juce::String::toHexString((long long) counter.fetch_add(1))
        + ".tmp");
}
// Ten .bak canh dich: dich gan tran 255 byte thi cat goc theo
// byte de +.bak van vua, save/load dung chung mot ham de khong
// lech cho tim ban sao luu.
juce::File bakSiblingFile(const juce::File& dest) {
    auto name = dest.getFileName();
    while (name.toUTF8().sizeInBytes() - 1 > 251)
        name = name.dropLastCharacters(1);
    return dest.getSiblingFile(name + ".bak");
}
// Ten .lock canh dich: dich gan tran 255 byte thi cat goc theo
// byte de +.lock van vua (truoc day dich >250 byte khoa POSIX
// mo loi mai mai); ten <=250 byte giu nguyen khoa cu.
juce::File lockSiblingFile(const juce::File& dest) {
    auto name = dest.getFileName();
    while (name.toUTF8().sizeInBytes() - 1 > 250)
        name = name.dropLastCharacters(1);
    return dest.getSiblingFile(name + ".lock");
}
// Khoa duong dan chuan hoa tu vung (kieu Config L): bo '.'/dau
// phan cach trung, giai '..' bang tu vung (giu UNC/goc o dia) -
// dir/sub/../phien.szs va dir/phien.szs cung khoa mutex Windows
// va cung alias khi so .bak/dich, khong hai instance chen nhau
// chi vi duong dan viet khac nhau. Chi la khoa so sanh, khong
// viet lai duong dan ghi (symlink/.. that van theo he thong file).
juce::String normalizedPathKey(const juce::File& file) {
    const auto p = file.getFullPathName().replaceCharacter('\\', '/');
    const bool absolute = p.startsWithChar('/');
    const bool unc = p.startsWith("//");
    // Vong N kieu Config M: C:phien.szs (drive-relative, theo
    // thu muc hien tai cua o C:) khac C:/phien.szs, khoa giu
    // dau rieng; '..' khong vuot server+share UNC/o dia.
    const bool drive = p.length() >= 2 && p[1] == ':';
    const bool driveRooted = drive && p.length() >= 3 && p[2] == '/';
    const bool driveRelative = drive && !driveRooted;
    const size_t rootParts = unc ? 2 : (drive ? 1 : 0);
    const bool rooted = absolute || driveRooted;
    std::vector<juce::String> parts;
    for (auto part : juce::StringArray::fromTokens(p, "/", "")) {
        if (part.isEmpty() || part == ".") continue;
#if defined(_WIN32)
        // Win32 bo dau cham/trang cuoi moi thanh phan:
        // phien.szs. va phien.szs cung mot file, khoa phai cung.
        if (part != ".." && !(parts.empty() && drive))
            while (part.length() > 1
                   && (part.endsWithChar('.') || part.endsWithChar(' ')))
                part = part.dropLastCharacters(1);
#endif
        if (part == "..") {
            if (parts.size() > rootParts && parts.back() != "..")
                parts.pop_back();
            else if (!rooted)
                parts.push_back(part);
            continue;
        }
        parts.push_back(part);
    }
    juce::String key;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) key += "/";
        key += parts[i];
    }
    if (unc) key = "//" + key;
    else if (absolute) key = "/" + key;
    else if (driveRelative && !parts.empty()) {
        // Giu C:./... de khac C:/... sau khi ghep.
        juce::String rest;
        for (size_t i = 1; i < parts.size(); ++i) {
            if (i > 1) rest += "/";
            rest += parts[i];
        }
        key = parts[0] + "/./" + rest;
    }
#if defined(_WIN32)
    key = key.replaceCharacter('/', '\\').toLowerCase();
#endif
    return key;
}
// Hai duong dan cung mot file that (hardlink): .bak hardlink toi
// dich khong phai ban sao doc lap - thay dich nguyen tu pha
// hardlink va .bak giu ban cu tuong la sao luu, phai chan ro.
// POSIX so dev+ino, Windows so volume+file index.
bool sameFileIdentity(const juce::File& a, const juce::File& b) {
#if defined(_WIN32)
    auto identityOf = [](const juce::File& f, unsigned long long& vol,
                         unsigned long long& index) {
        HANDLE h = CreateFileW(f.getFullPathName().toWideCharPointer(),
                               0, FILE_SHARE_READ | FILE_SHARE_WRITE
                                   | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION info {};
        const bool ok = GetFileInformationByHandle(h, &info) != FALSE;
        CloseHandle(h);
        if (!ok) return false;
        vol = info.dwVolumeSerialNumber;
        index = ((unsigned long long) info.nFileIndexHigh << 32)
            | info.nFileIndexLow;
        return true;
    };
    unsigned long long volA = 0, idxA = 0, volB = 0, idxB = 0;
    // File index 0 (he thong file khong cap index that) khong
    // duoc coi la cung file: hai file khac nhau cung index 0
    // se bi chan luu oan nhu .bak hardlink.
    return identityOf(a, volA, idxA) && identityOf(b, volB, idxB)
        && idxA != 0 && volA == volB && idxA == idxB;
#else
    struct stat sa {}, sb {};
    return ::stat(a.getFullPathName().toUTF8().getAddress(), &sa) == 0
        && ::stat(b.getFullPathName().toUTF8().getAddress(), &sb) == 0
        && sa.st_ino != 0
        && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
#endif
}
// Dich ton tai nhung khong phai file thuong (FIFO/thiet bi/
// reparse chua giai): thay nguyen tu se thay ca node do bang
// file thuong im lang, phai tu choi ro (kieu Config J).
bool pathExistsNonRegular(const juce::File& file) {
#if defined(_WIN32)
    const DWORD attrs = GetFileAttributesW(
        file.getFullPathName().toWideCharPointer());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;
    return (attrs & (FILE_ATTRIBUTE_DEVICE
                     | FILE_ATTRIBUTE_REPARSE_POINT)) != 0;
#else
    struct stat st {};
    if (::stat(file.getFullPathName().toUTF8().getAddress(), &st) != 0)
        return false;
    return !S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode);
#endif
}
// Doc tung doan toi da cap byte: file phinh len giua luc kiem
// getSize() va doc cung khong nap het vao RAM (OOM file ngoai).
bool readFileBytesCapped(const juce::File& file, long long cap,
                         juce::MemoryBlock& bytes) {
    bytes.reset();
    if (cap < 0) return false;
#if !defined(_WIN32)
    // Mo fd O_NONBLOCK + fstat tren chinh fd do: stat roi mo lai
    // qua stream co khe doi file thanh FIFO giua hai buoc lam treo
    // cho writer; chi doc file thuong, symlink toi file thuong
    // van qua duoc.
    const auto pathUtf8 = file.getFullPathName().toUTF8();
    const int fd = ::open(pathUtf8.getAddress(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)
        || st.st_size < 0 || (long long) st.st_size > cap) {
        ::close(fd);
        return false;
    }
    const long long initialSize = (long long) st.st_size;
    unsigned char chunk[65536];
    bool ok = true;
    while (ok) {
        const ssize_t done = ::read(fd, chunk, sizeof(chunk));
        if (done < 0) { if (errno == EINTR) continue; ok = false; }
        else if (done == 0) break;
        else {
            if ((long long) bytes.getSize() + done > cap) ok = false;
            else bytes.append(chunk, (size_t) done);
        }
    }
    ::close(fd);
    // File bi cat ngan/phinh giua luc kiem size va doc: ban doc
    // khong con la mot snapshot nhat quan, bao loi thay vi nap
    // phien cut ngam (parse van co the thanh cong thieu trace).
    return ok && (long long) bytes.getSize() == initialSize;
#else
    const long long initialSize = file.getSize();
    if (initialSize < 0 || initialSize > cap) return false;
    auto stream = file.createInputStream();
    if (stream == nullptr || stream->failedToOpen()) return false;
    unsigned char chunk[65536];
    while (!stream->isExhausted()) {
        const int done = stream->read(chunk, (int) sizeof(chunk));
        if (done < 0) return false;
        if (done == 0) break;
        if ((long long) bytes.getSize() + done > cap) return false;
        bytes.append(chunk, (size_t) done);
    }
    return (long long) bytes.getSize() == initialSize;
#endif
}
bool fileBytesEqual(const juce::File& file, const juce::MemoryBlock& want) {
    juce::MemoryBlock back;
    return readFileBytesCapped(file, (long long) want.getSize(), back)
        && back == want;
}
// Dich cua symlink/junction doc thang tu reparse point tren
// Windows (CI277 capture-kind): juce::File::getLinkedTarget()
// dung GetFinalPathNameByHandle, link tro toi dich CHUA ton tai
// (luu lan dau qua link, chuoi link -> link -> dich thieu) thi
// mo dich that bai va tra nguyen duong link, effectiveDestFile
// dung lai o link roi pathExistsNonRegular chan luu. Doc
// FSCTL_GET_REPARSE_POINT lay PrintName/SubstituteName ke ca
// khi dich thieu; dich tuong doi neo theo thu muc chua link.
juce::File linkedTargetFile(const juce::File& file) {
#if defined(_WIN32)
    const DWORD attrs = GetFileAttributesW(
        file.getFullPathName().toWideCharPointer());
    // Port CI277 hardening: link treo (dich chua ton tai) co
    // the lam GetFileAttributesW tra INVALID; van thu mo
    // reparse point truc tiep, CreateFileW OPEN_REPARSE_POINT
    // mo chinh link ke ca dich thieu. Duong khong ton tai
    // that thi CreateFileW that bai va roi xuong duoi.
    if (attrs == INVALID_FILE_ATTRIBUTES
        || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        HANDLE h = CreateFileW(
            file.getFullPathName().toWideCharPointer(), 0,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS
                | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            alignas(8) unsigned char buf[16 * 1024];
            DWORD done = 0;
            const BOOL ok = DeviceIoControl(
                h, 0x000900A8 /*FSCTL_GET_REPARSE_POINT*/, nullptr,
                0, buf, (DWORD) sizeof(buf), &done, nullptr);
            CloseHandle(h);
            if (ok != FALSE && done >= 16) {
                const DWORD tag = *(const DWORD*) buf;
                const bool isSymlink = tag == 0xA000000C;
                const bool isJunction = tag == 0xA0000003;
                if (isSymlink || isJunction) {
                    const unsigned char* body = buf + 8;
                    auto wordAt = [&](size_t off) {
                        return (unsigned int) body[off]
                            | ((unsigned int) body[off + 1] << 8);
                    };
                    const size_t pathOff = isSymlink ? 12 : 8;
                    auto nameAt = [&](size_t offField,
                                      size_t lenField) {
                        const size_t off = wordAt(offField);
                        const size_t len = wordAt(lenField);
                        if (len == 0
                            || pathOff + off + len > done - 8)
                            return juce::String();
                        return juce::String(
                            (const wchar_t*) (body + pathOff + off),
                            len / sizeof(wchar_t));
                    };
                    juce::String target = nameAt(4, 6); // PrintName
                    if (target.isEmpty())
                        target = nameAt(0, 2); // SubstituteName
                    if (target.startsWith("\\\\??\\"))
                        target = target.substring(4);
                    else if (target.startsWith("\\??\\"))
                        target = target.substring(4);
                    // SubstituteName UNC: \??\UNC\may\chia-se
                    // phai thanh \\may\chia-se, khong neo tuong
                    // doi theo thu muc chua link (port CI277).
                    if (target.startsWith("UNC\\"))
                        target = juce::String("\\\\")
                            + target.substring(4);
                    else if (target.startsWith("\\UNC\\"))
                        target = juce::String("\\\\")
                            + target.substring(5);
                    if (target.isNotEmpty()) {
                        const bool rooted =
                            target.startsWithChar('\\')
                            || (target.length() >= 2
                                && target[1] == ':');
                        return rooted
                            ? juce::File(target)
                            : file.getParentDirectory()
                                  .getChildFile(target);
                    }
                }
            }
        }
    }
#endif
    if (file.isSymbolicLink()) {
        const auto target = file.getLinkedTarget();
        if (target.getFullPathName().isNotEmpty()
            && target != file)
            return target;
    }
    return juce::File();
}
// Dich ghi that khi file la symlink (kieu Config I): thay nguyen
// tu tren duong dan link pha link + dich giu ban cu; ghi vao dich
// link thi link con nguyen, link hong cung tao duoc file dich.
juce::File effectiveDestFile(const juce::File& file) {
    // Giai chuoi symlink cua chinh file va moi to tien (link ->
    // link -> dich, thu muc link -> thu muc that, kieu Config K):
    // khoa/tmp/.bak canh dich that, hai duong dan qua link khac
    // nhau toi cung dich chung khoa.
    auto result = file;
    // Chuoi link dai hon 8 (link -> link -> ... -> dich) truoc
    // day dung giua chung roi thay nguyen tu pha link o buoc 9;
    // tran 40 + nho duong da qua chan vong lap that.
    std::vector<juce::String> visited;
    for (int hop = 0; hop < 40; ++hop) {
        const auto here = normalizedPathKey(result);
        bool seen = false;
        for (const auto& v : visited) seen = seen || v == here;
        if (seen) break; // vong lap link: giu duong hien tai
        visited.push_back(here);
        {
            const auto target = linkedTargetFile(result);
            if (target.getFullPathName().isNotEmpty()
                && target != result) {
                result = target;
                continue;
            }
        }
        // To tien xa la symlink (linkDir/sub/phien.szs, kieu
        // Config K): chi giai cha truc tiep thi khoa/tmp/.bak
        // nam canh duong link, hai duong qua link khac nhau toi
        // cung dich khac khoa chen nhau duoc.
        std::vector<juce::String> suffix;
        auto ancestor = result.getParentDirectory();
        suffix.push_back(result.getFileName());
        bool resolved = false;
        while (ancestor.getFullPathName().isNotEmpty()
               && ancestor.getParentDirectory() != ancestor) {
            const auto ancestorTarget = linkedTargetFile(ancestor);
            if (ancestorTarget.getFullPathName().isNotEmpty()
                && ancestorTarget != ancestor) {
                auto rebuilt = ancestorTarget;
                for (auto it = suffix.rbegin(); it != suffix.rend(); ++it)
                    rebuilt = rebuilt.getChildFile(*it);
                result = rebuilt;
                resolved = true;
                break;
            }
            suffix.push_back(ancestor.getFileName());
            ancestor = ancestor.getParentDirectory();
        }
        if (!resolved) break;
    }
    return result;
}
// So hardlink cua file (1 = file thuong mot ten): .bak hardlink
// toi file khac ma thay nguyen tu se pha hardlink, file kia giu
// ban cu; ghi thang tai cho moi qua duoc ca hai ten (CI279
// ".bak hardlink ghi thang qua hardlink").
int hardlinkCount(const juce::File& file) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(file.getFullPathName().toWideCharPointer(),
                           0, FILE_SHARE_READ | FILE_SHARE_WRITE
                               | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 1;
    BY_HANDLE_FILE_INFORMATION info {};
    const bool ok = GetFileInformationByHandle(h, &info) != FALSE;
    CloseHandle(h);
    return ok ? (int)info.nNumberOfLinks : 1;
#else
    struct stat st {};
    return ::stat(file.getFullPathName().toUTF8().getAddress(), &st) == 0
        ? (int)st.st_nlink : 1;
#endif
}
// Ghi thang tai cho (cat ngan + ghi + flush tren cung inode):
// qua symlink toi dich va qua hardlink toi moi ten, link con
// nguyen. Chi dung khi dich la link/hardlink; file thuong van
// thay nguyen tu qua tam de khong co ban do dang khi mat dien.
bool writeBytesInPlace(const juce::File& dest,
                       const juce::MemoryBlock& bytes) {
    juce::FileOutputStream out(dest);
    if (out.failedToOpen()) return false;
    out.setPosition(0);
    out.truncate();
    if (bytes.getSize() > 0
        && !out.write(bytes.getData(), bytes.getSize()))
        return false;
    out.flush();
    return out.getStatus().wasOk();
}
// CI284 (nhan CI283 capture): luu qua symlink/chuoi symlink/
// symlink to tien xa GHI VAO DICH THAT, .bak canh dich that, link
// con nguyen, nap qua duong link du trace. Cong link-thoat CI280
// (tu choi link ra ngoai thu muc chua link) da bo o duong Capture
// nay vi no chan ca ba duong luu tren khi dich/to tien nam ngoai
// thu muc chua link hoac to tien xa tren duong temp la junction.
// effectiveDestFile o tren da giai chuoi link + to tien toi dich
// that truoc khi khoa/tmp/.bak/ghi, nen thay nguyen tu tai dich
// khong pha link. Van chan: dich thu muc/khong phai file thuong,
// dich binary/qua 64 MB (cong o saveSessionSzsAtomic), .bak
// hardlink toi file khac (atomicCopyDurable + cong save).
// Sao chep nguyen byte src->dest an toan (.bak): tam duy nhat + flush
// + thay nguyen tu + doc lai so byte; loi thi dest cu giu nguyen,
// khong copyFileTo ghi de truc tiep lam .bak do dang.
bool atomicCopyDurable(const juce::File& srcIn, const juce::File& destIn) {
    const auto src = effectiveDestFile(srcIn);
    const auto dest = effectiveDestFile(destIn);
    // CI284: .bak symlink (ke ca dich ngoai thu muc chua link)
    // ghi thang qua link toi dich that o duoi, link con nguyen;
    // chi .bak hardlink toi file khac moi tu choi, inode giu nguyen.
    if (hardlinkCount(dest) > 1)
        return false;
    if (dest.isDirectory() || pathExistsNonRegular(dest)) return false;
    if (normalizedPathKey(src) == normalizedPathKey(dest)
        || sameFileIdentity(src, dest))
        return dest.existsAsFile(); // hardlink: khong thay pha link
    // Tran truoc khi doc het vao RAM: file dich/.bak qua 64 MB khong
    // sao luu duoc thi giu nguyen ca hai, khong OOM.
    juce::MemoryBlock bytes;
    if (!readFileBytesCapped(src, 64LL * 1024 * 1024, bytes)) return false;
    // .bak la symlink: ghi thang qua link toi dich that, khong
    // thay nguyen tu pha link; hardlink da bi chan o tren.
    if (destIn.isSymbolicLink()) {
        if (!writeBytesInPlace(dest, bytes)) return false;
        flushParentDirectory(dest);
        return fileBytesEqual(dest, bytes);
    }
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto tmp = uniqueSiblingTmp(dest, "copy");
        const auto wr = writeBytesDurableNew(tmp, bytes.getData(),
                                             bytes.getSize());
        if (wr == WriteNewResult::exists) continue; // trung ten tam
        if (wr != WriteNewResult::ok) return false; // loi dia: dung
        if (!replaceFileDurable(tmp, dest)) { tmp.deleteFile(); return false; }
        flushParentDirectory(dest);
        return fileBytesEqual(dest, bytes);
    }
    return false;
}
// Khoa lien tien trinh theo duong dan dich (kieu Config vong F):
// hai instance cung autosave mot file khong chen nhau lam .bak moi
// hon dich/dich cu de ban moi. Windows named mutex hash duong dan,
// POSIX flock file .lock canh dich. Cho 5 giay roi bao loi giu file
// cu, khong ghi de mu. Load khong khoa vi thay file nguyen tu.
class CaptureFileLock {
public:
    explicit CaptureFileLock(const juce::File& dest) {
#if defined(_WIN32)
        const auto path = normalizedPathKey(dest);
        unsigned long long hash = 1469598103934665603ull;
        unsigned long long hash2 = 1469598103934665603ull;
        for (auto c : path) {
            hash ^= (unsigned long long) (unsigned int) c;
            hash *= 1099511628211ull;
        }
        for (int i = path.length() - 1; i >= 0; --i) {
            hash2 ^= (unsigned long long) (unsigned int) path[i];
            hash2 *= 1099511628211ull;
        }
        const auto name = "Local\\MakeNoiseCapture-"
            + juce::String::toHexString((long long) hash) + "-"
            + juce::String::toHexString((long long) hash2);
        handle_ = CreateMutexW(nullptr, FALSE, name.toWideCharPointer());
        if (handle_ != nullptr) {
            const DWORD wait = WaitForSingleObject(handle_, 5000);
            locked_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        }
#else
        auto parent = dest.getParentDirectory();
        if (!parent.isDirectory()) parent.createDirectory();
        const auto lockUtf8 = lockSiblingFile(dest)
                                  .getFullPathName().toUTF8();
        fd_ = ::open(lockUtf8.getAddress(),
                         O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
        if (fd_ >= 0) {
            struct stat lockSt {};
            if (::fstat(fd_, &lockSt) != 0 || !S_ISREG(lockSt.st_mode)) {
                ::close(fd_); fd_ = -1; // .lock la FIFO/thiet bi: khong flock
            }
        }
        if (fd_ >= 0) {
            for (int i = 0; i < 250 && !locked_; ++i) {
                locked_ = ::flock(fd_, LOCK_EX | LOCK_NB) == 0;
                if (!locked_) juce::Thread::sleep(20);
            }
        }
#endif
    }
    ~CaptureFileLock() {
#if defined(_WIN32)
        if (locked_) ReleaseMutex(handle_);
        if (handle_ != nullptr) CloseHandle(handle_);
#else
        if (locked_) ::flock(fd_, LOCK_UN);
        if (fd_ >= 0) ::close(fd_);
#endif
    }
    CaptureFileLock(const CaptureFileLock&) = delete;
    CaptureFileLock& operator=(const CaptureFileLock&) = delete;
    bool locked() const { return locked_; }
private:
    bool locked_ = false;
#if defined(_WIN32)
    HANDLE handle_ = nullptr;
#else
    int fd_ = -1;
#endif
};
bool numericVar(const juce::var& v, double& out) {
    if (v.isVoid() || v.isString() || v.isBool() || v.isObject()
        || v.isArray())
        return false;
    out = (double)v;
    return std::isfinite(out);
}
juce::String cappedText(const juce::String& s, int maxChars) {
    if (s.length() <= maxChars) return s;
    int cut = maxChars;
    // Cat tran khong tach cum chu+dau to hop o bien (vong P):
    // ky tu ngay sau diem cat la dau to hop thi lui ca cum,
    // khong de chu goc mat dau hay dau mo coi o cuoi. Cum dai
    // hon ca tran (vong Q, cung cutLabel Menu P/WASAPI-WinMM
    // P): lui ve 0 se mat sach ten, giu phan da cat o tran.
    if (cut > 0 && isCombiningMarkChar((unsigned int)s[cut])) {
        int base = cut;
        while (base > 0
               && isCombiningMarkChar((unsigned int)s[base]))
            --base;
        if (base > 0) cut = base;
    }
    while (cut > 0 && s[cut - 1] == ' ') --cut;
    return s.substring(0, cut);
}
// Ten/stamp chua ky tu dieu khien (gan thang/import/settings) doi
// thanh khoang trang + gom trang + trim + cat tran: UI/settings/
// file ghi ra khong mang NUL/newline gia, dau ;/, trong ten giu
// nguyen o tang nay (serialize tu lam sach theo dinh dang).
juce::String cleanControlText(const juce::String& s, int maxChars) {
    juce::String out;
    bool lastSpace = true;
    int scanned = 0;
    for (auto c : s) {
        // Ten khong lo toan khoang trang/ky tu xau: chi quet
        // 8192 ky tu dau (kieu Menu L), khong quet hang MB tren
        // UI; chu that sau tran coi nhu khong co.
        if (++scanned > 8192) break;
        const auto fc = (juce::juce_wchar)
            fullwidthAscii((unsigned int) c);
        if (isBadTextChar((unsigned int)c)
            || isUnicodeSpaceChar((unsigned int)c) || fc == ' '
            || (lastSpace
                && isCombiningMarkChar((unsigned int)c))) {
            if (!lastSpace) out += ' ';
            lastSpace = true;
        } else {
            out += juce::String::charToString(fc);
            lastSpace = false;
        }
        // Ten khong lo tu import/settings: du tran thi dung, phan
        // dau maxChars khong doi boi ky tu sau (da gom trang,
        // khong trang dan dau).
        if (out.length() > maxChars) break;
    }
    return cappedText(out.trim(), maxChars);
}
} // namespace

juce::Colour CaptureStore::captureColour(int colourIndex) {
    static const juce::Colour cols[numColours] = {
        juce::Colour(0xffffff00), juce::Colour(0xff00c8ff),
        juce::Colour(0xffff4fd8), juce::Colour(0xffff8c1a),
        juce::Colour(0xffb6ff00), juce::Colour(0xffc792ff),
        juce::Colour(0xffffffff), juce::Colour(0xff00ffd0)};
    return cols[((colourIndex % numColours) + numColours) % numColours];
}
juce::String CaptureStore::captureColourName(int colourIndex) {
    static const char* names[numColours] = {"Vàng", "Xanh trời", "Hồng",
        "Cam", "Xanh chanh", "Tím nhạt", "Trắng", "Ngọc"};
    int i = ((colourIndex % numColours) + numColours) % numColours;
    return juce::String::fromUTF8(names[i]);
}
juce::String CaptureStore::kindLabel(int kind) {
    return kind == kindSpectrum ? "[Spectrum]" : "[TF]";
}
void CaptureStore::syncParallel() {
    while (histMeta.size() < history.size()) histMeta.push_back(juce::String());
    while (histVisible.size() < history.size()) histVisible.push_back(true);
    while (histKind.size() < history.size()) histKind.push_back(kindTF);
    while (histColour.size() < history.size())
        histColour.push_back((int)histColour.size() % numColours);
    while (histOffset.size() < history.size()) histOffset.push_back(0.0);
    while (histDelayMs.size() < history.size())
        histDelayMs.push_back(std::numeric_limits<double>::quiet_NaN());
    while (histStamp.size() < history.size()) histStamp.push_back(juce::String());
    histMeta.resize(history.size()); histVisible.resize(history.size());
    histKind.resize(history.size()); histColour.resize(history.size());
    histOffset.resize(history.size()); histDelayMs.resize(history.size());
    histStamp.resize(history.size());
    // Du lieu gan thang vao cac mang song song (khong qua
    // addToHistory/readFrom) cung phai ve mien hop le: kind la,
    // mau ngoai bang, offset NaN/qua tran, delay ngoai -100..100,
    // ten/stamp dieu khien khong duoc song den serialize/UI.
    for (size_t i = 0; i < history.size(); ++i) {
        if (histKind[i] != kindSpectrum && histKind[i] != kindTF)
            histKind[i] = kindTF;
        histColour[i] = ((histColour[i] % numColours) + numColours)
                        % numColours;
        histOffset[i] = std::isfinite(histOffset[i])
            ? juce::jlimit(-60.0, 60.0, histOffset[i]) : 0.0;
        histDelayMs[i] = delayOrNan(histDelayMs[i]);
        histMeta[i] = cleanControlText(histMeta[i], 256);
        histStamp[i] = cleanControlText(histStamp[i], 64);
    }
    // Tran 32 la bat bien: du lieu gan thang vao history qua 32 thi
    // day trace cu nhat (nhu addToHistory), khong de serialize/
    // writeTo am tham cat trace moi o cuoi.
    if ((int)history.size() > maxHistory) {
        const int excess = (int)history.size() - maxHistory;
        history.erase(history.begin(), history.begin() + excess);
        histMeta.erase(histMeta.begin(), histMeta.begin() + excess);
        histVisible.erase(histVisible.begin(), histVisible.begin() + excess);
        histKind.erase(histKind.begin(), histKind.begin() + excess);
        histColour.erase(histColour.begin(), histColour.begin() + excess);
        histOffset.erase(histOffset.begin(), histOffset.begin() + excess);
        histDelayMs.erase(histDelayMs.begin(), histDelayMs.begin() + excess);
        histStamp.erase(histStamp.begin(), histStamp.begin() + excess);
    }
}
int CaptureStore::kindAt(int index) const {
    return (index >= 0 && index < (int)histKind.size()
            && histKind[(size_t)index] == kindSpectrum) ? kindSpectrum : kindTF;
}
int CaptureStore::colourAt(int index) const {
    int c = (index >= 0 && index < (int)histColour.size())
                ? histColour[(size_t)index] : index;
    return ((c % numColours) + numColours) % numColours;
}
double CaptureStore::offsetAt(int index) const {
    return (index >= 0 && index < (int)histOffset.size())
               ? histOffset[(size_t)index] : 0.0;
}
bool CaptureStore::setOffset(int index, double offsetDb) {
    if (!isValidIndex(index) || !std::isfinite(offsetDb)) return false;
    if ((int)histOffset.size() <= index) histOffset.resize(history.size(), 0.0);
    histOffset[(size_t)index] = juce::jlimit(-60.0, 60.0, offsetDb);
    return true;
}
bool CaptureStore::shownInView(int index, bool tfView) const {
    if (!isValidIndex(index)) return false;
    if (index < (int)histVisible.size() && !histVisible[(size_t)index]) return false;
    return tfView ? kindAt(index) == kindTF : kindAt(index) == kindSpectrum;
}
std::vector<int> CaptureStore::indicesForView(bool tfView) const {
    std::vector<int> out;
    for (int i = 0; i < (int)history.size(); ++i)
        if (shownInView(i, tfView)) out.push_back(i);
    return out;
}
int CaptureStore::countKind(int kind) const {
    int n = 0;
    for (int i = 0; i < (int)history.size(); ++i) if (kindAt(i) == kind) ++n;
    return n;
}
bool CaptureStore::addToHistory(const TFFrame& frameIn, const juce::String& frameMeta,
                                int kind, int colourIndex, double delayMs, const juce::String& stamp) {
    // Chan Capture hong: Hz phai huu han tang dan, it nhat 1 Mag
    // huu han; Inf -> NaN khoang trong, khong luu Inf xuong settings.
    if (kind != kindSpectrum && kind != kindTF) return false;
    // Frame nguon tu danh dau khong hop le (chua do/Ref duoi cong/
    // live da mat) khong duoc song lai thanh Capture chi vi cac
    // mang con so cu: tu choi truoc khi dung history du lieu cu.
    if (!frameIn.valid) return false;
    TFFrame frame = frameIn;
    if (frame.centerHz.empty() || frame.centerHz.size() > 65536
        || frame.magDb.size() != frame.centerHz.size()
        || frame.phaseDeg.size() != frame.centerHz.size()
        || frame.coherence.size() != frame.centerHz.size())
        return false;
    bool anyMag = false;
    for (size_t i = 0; i < frame.centerHz.size(); ++i) {
        if (!std::isfinite(frame.centerHz[i]) || frame.centerHz[i] <= 0
            || frame.centerHz[i] > 100000.0
            || (i > 0 && frame.centerHz[i] <= frame.centerHz[i - 1]))
            return false;
        for (double* v : {&frame.magDb[i], &frame.phaseDeg[i],
                          &frame.coherence[i]})
            if (std::isinf(*v))
                *v = std::numeric_limits<double>::quiet_NaN();
        // Ngoai dai vat ly -> khoang trong NaN, khong luu so gia:
        // Mag -200..50 dB, Coherence 0..1, Phase goi (-180,180].
        if (std::isfinite(frame.magDb[i])
            && (frame.magDb[i] < -200.0 || frame.magDb[i] > 50.0))
            frame.magDb[i] = std::numeric_limits<double>::quiet_NaN();
        if (std::isfinite(frame.coherence[i])
            && (frame.coherence[i] < 0.0 || frame.coherence[i] > 1.0))
            frame.coherence[i] = std::numeric_limits<double>::quiet_NaN();
        if (std::isfinite(frame.phaseDeg[i])) {
            double w = std::fmod(frame.phaseDeg[i] + 180.0, 360.0);
            if (w <= 0) w += 360.0;
            frame.phaseDeg[i] = w - 180.0;
        }
        if (std::isfinite(frame.magDb[i])) anyMag = true;
    }
    if (!anyMag) return false;
    frame.valid = true;
    syncParallel();
    if (colourIndex < 0) { // mau it dung nhat trong cac capture dang hien
        int used[numColours] = {};
        for (size_t i = 0; i < history.size(); ++i)
            if (histVisible[i]) used[colourAt((int)i)]++;
        colourIndex = 0;
        for (int c = 1; c < numColours; ++c)
            if (used[c] < used[colourIndex]) colourIndex = c;
    }
    history.push_back(frame); // ban sao sau: dong bang, live doi khong anh huong
    histMeta.push_back(cleanControlText(frameMeta, 256));
    histVisible.push_back(true);
    histKind.push_back(kind);
    histColour.push_back(((colourIndex % numColours) + numColours) % numColours);
    histOffset.push_back(0.0);
    histDelayMs.push_back(delayOrNan(delayMs));
    histStamp.push_back(cleanControlText(stamp, 64));
    while ((int)history.size() > maxHistory) eraseHistory(0);
    return true;
}

void CaptureStore::eraseHistory(int index) {
    if (index < 0 || index >= (int)history.size()) return;
    // syncParallel tu day trace cu nhat khi history > tran 32:
    // phai tru so trace da bi day khoi index, khong thi xoa
    // them mot trace nua (them 37 trace con 31 thay vi 32,
    // CI279 "Capture lich su toi da 32 trace").
    const int before = (int)history.size();
    syncParallel();
    index -= before - (int)history.size();
    if (index < 0 || index >= (int)history.size()) return;
    history.erase(history.begin() + index);
    histMeta.erase(histMeta.begin() + index);
    histVisible.erase(histVisible.begin() + index);
    histKind.erase(histKind.begin() + index);
    histColour.erase(histColour.begin() + index);
    histOffset.erase(histOffset.begin() + index);
    histDelayMs.erase(histDelayMs.begin() + index);
    histStamp.erase(histStamp.begin() + index);
}

bool CaptureStore::toggleVisible(int index) {
    if (!isValidIndex(index)) return false;
    if ((int)histVisible.size() <= index) histVisible.resize(history.size(), true);
    histVisible[(size_t)index] = !histVisible[(size_t)index];
    return true;
}
bool CaptureStore::setVisible(int index, bool visible) {
    if (!isValidIndex(index)) return false;
    if ((int)histVisible.size() <= index) histVisible.resize(history.size(), true);
    histVisible[(size_t)index] = visible;
    return true;
}
int CaptureStore::visibleCount() const {
    int n = 0;
    for (size_t i = 0; i < history.size(); ++i)
        if (i >= histVisible.size() || histVisible[i]) ++n;
    return n;
}
void CaptureStore::clearAll() {
    current = TFFrame();
    for (int i = 0; i < 4; ++i) { perEngine[i] = TFFrame(); meta[i].clear(); }
    history.clear(); histMeta.clear(); histVisible.clear();
    histKind.clear(); histColour.clear(); histOffset.clear();
    histDelayMs.clear(); histStamp.clear();
    hasCapture = false;
}

juce::String CaptureStore::joinCsv(const std::vector<double>& values, int decimals) {
    decimals = juce::jlimit(0, 10, decimals);
    juce::String out;
    // NaN = khoang trong chuan TF (khong du Ref/coherence chua du
    // trung binh): ghi token "nan" de nap lai van la khoang trong,
    // khong bien thanh so do gia va khong lam hong ca Capture.
    for (double v : values)
        out += (std::isfinite(v) ? juce::String(v, decimals)
                                 : juce::String("nan")) + ",";
    return out;
}

std::vector<double> CaptureStore::splitCsv(const juce::String& text) {
    std::vector<double> out;
    // Settings hong chuoi hang MB: tu choi truoc khi fromTokens
    // sao chep toan bo; tra tran+1 NaN de frameFrom bat qua
    // 65536 diem va dem skipped, khong nap cat ngam thanh trace.
    if (text.length() > 4 * 1024 * 1024) {
        out.assign(65537, std::numeric_limits<double>::quiet_NaN());
        return out;
    }
    // Chuoi hang trieu dau phay: dem truoc, qua tran thi tra
    // tran+1 NaN ngay thay vi fromTokens dung hang trieu token
    // roi moi break o 65537 (vong N).
    int commas = 0;
    for (auto c : text) if (c == ',' && ++commas > 65536) {
        out.assign(65537, std::numeric_limits<double>::quiet_NaN());
        return out;
    }
    auto tokens = juce::StringArray::fromTokens(text, ",", "");
    // Token rong giua chuoi la khoang trong NaN giu dung vi tri
    // diem (truoc day bo qua lam lech Mag/Hz/Phase/Coh voi nhau);
    // chi token rong cuoi do dau phay ket thuc moi bo.
    if (!tokens.isEmpty() && tokens[tokens.size() - 1].isEmpty())
        tokens.remove(tokens.size() - 1);
    for (auto& t : tokens) {
        if (out.size() > 65536) break; // tran + 1 de frameFrom bat lech
        double v = std::numeric_limits<double>::quiet_NaN();
        // Token hong/"inf"/so tran -> NaN, khong thanh 0/so cat cut.
        if (t.trim().isNotEmpty()
            && !t.trim().equalsIgnoreCase("nan"))
            strictNumber(t, v);
        out.push_back(v);
    }
    return out;
}

static bool parseStrict(const juce::String& text, std::vector<double>& out) {
    out.clear();
    if (text.length() > 4 * 1024 * 1024) return false; // 65536 so dai nhat
    if (text.isEmpty()) return true;
    if (!text.endsWithChar(',')) return false;
    int commas = 0;
    for (auto c : text) if (c == ',' && ++commas > 65536) return false;
    auto tokens = juce::StringArray::fromTokens(text, ",", "");
    // Chuỗi kết thúc bằng dấu phẩy cho token rỗng cuối; bỏ token đó.
    if (!tokens.isEmpty() && tokens[tokens.size() - 1].isEmpty()) tokens.remove(tokens.size() - 1);
    if (tokens.isEmpty() || tokens.size() > 65536) return false; // Sweep dai khong cat diem
    for (auto& t : tokens) {
        auto s = t.trim();
        // Legacy settings: nan/inf/1e999 -> khoang trong NaN khi
        // nap (frameFrom), validate khong duoc lam hong ca settings.
        if (s.equalsIgnoreCase("nan") || s.equalsIgnoreCase("inf")
            || s.equalsIgnoreCase("+inf") || s.equalsIgnoreCase("-inf")) {
            out.push_back(std::numeric_limits<double>::quiet_NaN());
            continue;
        }
        double v = 0.0;
        if (!strictNumber(s, v)) {
            // So tran 1e999 legacy -> khoang trong, chuoi hong that -> loi.
            if (s.containsOnly("0123456789+-.eE")
                && (s.containsIgnoreCase("e999") || s.length() > 24))
                out.push_back(std::numeric_limits<double>::quiet_NaN());
            else
                return false;
            continue;
        }
        out.push_back(v);
    }
    return true;
}

bool CaptureStore::validateFrameStrings(const juce::String& mag, const juce::String& hz,
                                        const juce::String& phase, const juce::String& coh,
                                        bool allowEmpty, juce::String* error) {
    if (error) *error = juce::String();
    auto fail = [&](const juce::String& why) { if (error) *error = why; return false; };
    std::vector<double> m, h, p, c;
    if (!parseStrict(mag, m) || !parseStrict(hz, h) || !parseStrict(phase, p) || !parseStrict(coh, c))
        return fail(juce::String::fromUTF8("chuỗi Capture không phải CSV số hợp lệ"));
    if (m.empty() && h.empty() && p.empty() && c.empty())
        return allowEmpty ? true : fail(juce::String::fromUTF8("Capture rỗng"));
    if (m.size() != h.size() || m.size() != p.size() || m.size() != c.size() || m.empty())
        return fail(juce::String::fromUTF8("Capture Mag/Hz/Phase/Coh lệch số phần tử"));
    // Legacy migrate duoc thi validate phai nhan: Phase huu han
    // bat ky (720 do cu) goi (-180,180], Mag/Coh ngoai dai/inf
    // thanh NaN o frameFrom. Chi chan Hz hong + toan NaN sau migrate.
    bool anyMag = false;
    for (size_t i = 0; i < m.size(); ++i) {
        if (std::isfinite(m[i]) && m[i] >= -200.0 && m[i] <= 50.0)
            anyMag = true;
        if (!std::isfinite(h[i]) || h[i] <= 0.0 || h[i] > 100000.0) return fail(juce::String::fromUTF8("Tần số Capture ngoài khoảng 0..100000 Hz"));
        if (i > 0 && h[i] <= h[i - 1]) return fail(juce::String::fromUTF8("Tần số Capture không tăng dần"));
    }
    if (!anyMag) return fail(juce::String::fromUTF8("Capture toàn NaN/không có Magnitude hợp lệ"));
    return true;
}

void CaptureStore::writeTo(juce::DynamicObject& obj) const {
    // Frame lech mang/qua 65536 diem ghi chuoi rong (nap lai bo
    // qua co dem skipped) thay vi ghi ca mang khong lo roi nap
    // lai thanh trace cat ngam hop le.
    auto frameStringsOk = [](const TFFrame& fr) {
        return fr.centerHz.size() <= 65536
            && fr.magDb.size() == fr.centerHz.size()
            && fr.phaseDeg.size() == fr.centerHz.size()
            && fr.coherence.size() == fr.centerHz.size();
    };
    for (int i = 0; i < 4; ++i) {
        const bool ok = frameStringsOk(perEngine[i]);
        obj.setProperty("captureMeta" + juce::String(i),
                        cleanControlText(meta[i], 256));
        obj.setProperty("captureMag" + juce::String(i),
                        ok ? joinCsv(perEngine[i].magDb, 2) : juce::String());
        obj.setProperty("captureHz" + juce::String(i),
                        ok ? joinCsv(perEngine[i].centerHz, 9) : juce::String());
        obj.setProperty("capturePhase" + juce::String(i),
                        ok ? joinCsv(perEngine[i].phaseDeg, 1) : juce::String());
        obj.setProperty("captureCoh" + juce::String(i),
                        ok ? joinCsv(perEngine[i].coherence, 3) : juce::String());
    }
    // Qua 32 (gan thang chua syncParallel): ghi 32 trace MOI nhat
    // nhu syncParallel day cu nhat, khong cat trace moi o cuoi.
    const int written = juce::jmin((int)history.size(), maxHistory);
    const int first = (int)history.size() - written;
    obj.setProperty("sessionTraces", written);
    obj.setProperty("captureHistorySize", written);
    for (int w = 0; w < written; ++w) {
        const size_t h = (size_t)(first + w);
        const bool ok = frameStringsOk(history[h]);
        obj.setProperty("histMag" + juce::String(w),
                        ok ? joinCsv(history[h].magDb, 2) : juce::String());
        obj.setProperty("histHz" + juce::String(w),
                        ok ? joinCsv(history[h].centerHz, 9) : juce::String());
        obj.setProperty("histPhase" + juce::String(w),
                        ok ? joinCsv(history[h].phaseDeg, 1) : juce::String());
        obj.setProperty("histCoh" + juce::String(w),
                        ok ? joinCsv(history[h].coherence, 3) : juce::String());
        obj.setProperty("histMeta" + juce::String(w),
                        h < histMeta.size()
                            ? cleanControlText(histMeta[h], 256)
                            : juce::String());
        obj.setProperty("histVisible" + juce::String(w),
                        h < histVisible.size() ? histVisible[h] : true);
        obj.setProperty("histKind" + juce::String(w), kindAt((int)h));
        obj.setProperty("histColour" + juce::String(w), colourAt((int)h));
        { const double off = offsetAt((int)h);
          obj.setProperty("histOffset" + juce::String(w),
                          std::isfinite(off) ? juce::jlimit(-60.0, 60.0, off) : 0.0); }
        obj.setProperty("histDelayMs" + juce::String(w),
                        h < histDelayMs.size() && validDelayMs(histDelayMs[h])
                            ? juce::var(histDelayMs[h]) : juce::var());
        obj.setProperty("histStamp" + juce::String(w),
                        h < histStamp.size()
                            ? cleanControlText(histStamp[h], 64)
                            : juce::String());
    }
}

static TFFrame frameFrom(const juce::var& root, const juce::String& magKey,
                         const juce::String& hzKey, const juce::String& phaseKey,
                         const juce::String& cohKey) {
    TFFrame fr;
    // So/bool/object khong thanh chuoi CSV gia qua toString().
    auto csvOf = [&](const juce::String& key) {
        const auto v = root.getProperty(key, juce::var());
        return v.isString() ? CaptureStore::splitCsv(v.toString())
                            : std::vector<double>();
    };
    fr.magDb = csvOf(magKey);
    fr.centerHz = csvOf(hzKey);
    fr.phaseDeg = csvOf(phaseKey);
    fr.coherence = csvOf(cohKey);
    bool anyMag = false, hzOk = !fr.centerHz.empty();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (size_t i = 0; i < fr.centerHz.size(); ++i) {
        if (!std::isfinite(fr.centerHz[i]) || fr.centerHz[i] <= 0
            || fr.centerHz[i] > 100000.0
            || (i > 0 && fr.centerHz[i] <= fr.centerHz[i - 1])) hzOk = false;
        // Settings cu Inf/ngoai dai: thanh khoang trong, Phase
        // goi (-180,180] (-180 cu thanh +180).
        if (i < fr.magDb.size() && std::isfinite(fr.magDb[i])
            && (fr.magDb[i] < -200.0 || fr.magDb[i] > 50.0))
            fr.magDb[i] = nan;
        if (i < fr.coherence.size() && std::isfinite(fr.coherence[i])
            && (fr.coherence[i] < 0.0 || fr.coherence[i] > 1.0))
            fr.coherence[i] = nan;
        if (i < fr.phaseDeg.size() && std::isfinite(fr.phaseDeg[i])) {
            double w = std::fmod(fr.phaseDeg[i] + 180.0, 360.0);
            if (w <= 0) w += 360.0;
            fr.phaseDeg[i] = w - 180.0;
        }
        if (i < fr.magDb.size() && std::isfinite(fr.magDb[i])) anyMag = true;
    }
    fr.valid = hzOk && anyMag && fr.centerHz.size() <= 65536
            && fr.centerHz.size() == fr.magDb.size()
            && fr.phaseDeg.size() == fr.magDb.size() && fr.coherence.size() == fr.magDb.size();
    return fr;
}

void CaptureStore::readFrom(const juce::var& root) {
    clearAll();
    lastReadSkipped = 0;
    for (int i = 0; i < 4; ++i) {
        const auto metaVar = root.getProperty(
            "captureMeta" + juce::String(i), juce::var());
        // So/bool/object khong thanh ten gia qua toString().
        meta[i] = metaVar.isString()
            ? cleanControlText(metaVar.toString(), 256) : juce::String();
        if (!metaVar.isVoid() && !metaVar.isString()) ++lastReadSkipped;
        perEngine[i] = frameFrom(root, "captureMag" + juce::String(i), "captureHz" + juce::String(i),
                                 "capturePhase" + juce::String(i), "captureCoh" + juce::String(i));
        hasCapture = hasCapture || perEngine[i].valid;
        if (!perEngine[i].valid && !perEngine[i].centerHz.empty())
            ++lastReadSkipped; // engine co du lieu nhung hong: dem, khong nuot
    }
    // captureHistorySize mat/hong thi dung sessionTraces cung ghi luc
    // writeTo, khong mat het trace vi mot truong.
    // So dem phai nguyen 0..32: phan so/am/tran la hong, dung
    // sessionTraces du phong (truoc day clamp/cat phan so im lang,
    // 1e20 thanh 32 doc ca trace rac phia sau).
    auto validCount = [](const juce::var& v, int& out) {
        double d = 0.0;
        if (!numericVar(v, d) || d != std::floor(d)
            || d < 0.0 || d > (double)maxHistory)
            return false;
        out = (int)d;
        return true;
    };
    int n = 0;
    if (!validCount(root.getProperty("captureHistorySize", juce::var()), n)
        && !validCount(root.getProperty("sessionTraces", juce::var()), n))
        n = 0;
    for (int h = 0; h < n; ++h) {
        auto fr = frameFrom(root, "histMag" + juce::String(h), "histHz" + juce::String(h),
                            "histPhase" + juce::String(h), "histCoh" + juce::String(h));
        if (!fr.valid) { ++lastReadSkipped; continue; }
        history.push_back(fr);
        { const auto mv = root.getProperty(
              "histMeta" + juce::String(h), juce::var());
          histMeta.push_back(mv.isString()
              ? cleanControlText(mv.toString(), 256) : juce::String());
          if (!mv.isVoid() && !mv.isString()) ++lastReadSkipped; }
        { const auto visVar = root.getProperty("histVisible" + juce::String(h), true);
          bool vis = true;
          if (visVar.isBool()) vis = (bool)visVar;
          else if (visVar.isString()) {
              const auto t = visVar.toString().trim().toLowerCase();
              if (t == "false" || t == "0") vis = false;
              else if (t != "true" && t != "1") ++lastReadSkipped;
          } else if (visVar.isVoid() || visVar.isObject()
                     || visVar.isArray()) {
              ++lastReadSkipped;
          } else {
              double visNum = 1.0;
              if (numericVar(visVar, visNum)
                  && (visNum == 0.0 || visNum == 1.0))
                  vis = visNum == 1.0;
              else ++lastReadSkipped; // 0.5/2 khong doan true/false
          }
          histVisible.push_back(vis); }
        // Settings cu chua co loai/mau/offset: mac dinh TF (capture cu deu TF).
        { double kindNum = kindTF;
          const auto kindVar = root.getProperty(
              "histKind" + juce::String(h), kindTF);
          if (!numericVar(kindVar, kindNum)
              || (kindNum != (double)kindSpectrum && kindNum != (double)kindTF)) {
              kindNum = kindTF; ++lastReadSkipped;
          }
          histKind.push_back((int)kindNum); }
        { double colourNum = h % numColours;
          const auto colourVar = root.getProperty(
              "histColour" + juce::String(h), h % numColours);
          if (!numericVar(colourVar, colourNum)
              || colourNum != std::floor(colourNum)
              || colourNum < 0 || colourNum >= numColours) {
              colourNum = h % numColours; ++lastReadSkipped;
          }
          histColour.push_back((int)colourNum); }
        // Chuoi/bool hong khong thanh offset/delay 0 gia.
        double off = 0.0;
        if (!numericVar(root.getProperty("histOffset" + juce::String(h), 0.0), off))
            { off = 0.0; ++lastReadSkipped; }
        histOffset.push_back(juce::jlimit(-60.0, 60.0, off));
        double delayVal = std::numeric_limits<double>::quiet_NaN();
        const auto delayVar = root.getProperty("histDelayMs" + juce::String(h), juce::var());
        if (!delayVar.isVoid() && !numericVar(delayVar, delayVal))
            { delayVal = std::numeric_limits<double>::quiet_NaN();
              ++lastReadSkipped; }
        histDelayMs.push_back(delayOrNan(delayVal));
        { const auto sv = root.getProperty(
              "histStamp" + juce::String(h), juce::var());
          histStamp.push_back(sv.isString()
              ? cleanControlText(sv.toString(), 64) : juce::String());
          if (!sv.isVoid() && !sv.isString()) ++lastReadSkipped; }
    }
    syncParallel();
}

static juce::String szsNumber(double value, int decimals) {
    if (!std::isfinite(value)) return {};
    // PowerShell v0630 ghi Hz/Level/Phase/Coherence theo vi-VN (dau phay).
    return juce::String(value, decimals).replaceCharacter('.', ',');
}

// Hz ghi 2 thap phan nhu v0630, nhung hai diem sat nhau hon
// 0,005 Hz (Sweep min) se trung nhau khi lam tron roi nap lai
// bi bo diem: tang thap phan toi 6 chi o diem can de giu tang
// dan, so van doc duoc bang parseSzsNumber/Excel.
static juce::String szsHz(double hz, double nextHz,
                          double& prevWrittenHz) {
    // prevWrittenHz la gia tri DA LAM TRON da ghi, khong phai Hz
    // goc, va gia tri ghi phai nho hon Hz ke tiep: 100,009 ghi
    // tron 100,01 thi 100,010 cung thanh 100,01 trung nhau nap
    // lai bi bo diem (probe chan luu oan). Tang thap phan toi 9
    // de diem sat hon 1e-6 van phan biet duoc.
    for (int dec = 2; dec <= 9; ++dec) {
        const double scale = std::pow(10.0, dec);
        const double rounded = std::round(hz * scale) / scale;
        if ((rounded > prevWrittenHz && rounded < nextHz)
            || dec == 9) {
            prevWrittenHz = rounded;
            return juce::String(hz, dec).replaceCharacter('.', ',');
        }
    }
    return juce::String(hz, 9).replaceCharacter('.', ',');
}
static bool parseSzsNumber(const juce::String& text, double& value) {
    if (text.length() > 1024) return false; // truong so khong lo
    const auto norm = normalizeNumberText(text).trim();
    // Nhom nghin vi-VN tu Excel (vong O): 1.000,5 / 1.000.000,25
    // va 1.000.000 (nhieu cham, khong phay) - chi nhan khi nhom
    // dung chuan (nhom dau 1-3 so, cac nhom sau dung 3 so),
    // khong doan so nghin kieu 1,000 (o .szs/CSV ';' do la
    // thap phan 1,000 nhu cu) hay 1.000 mot cham (thap phan).
    if (norm.containsChar('.')) {
        juce::String body = norm;
        juce::String sign;
        if (body.startsWithChar('+') || body.startsWithChar('-')) {
            sign = body.substring(0, 1);
            body = body.substring(1);
        }
        int commaAt = -1;
        for (int i = 0; i < body.length(); ++i)
            if (body[i] == ',') { commaAt = i; break; }
        const auto intPart = commaAt >= 0 ? body.substring(0, commaAt)
                                          : body;
        const auto fracPart = commaAt >= 0
            ? body.substring(commaAt + 1) : juce::String();
        if (intPart.containsChar('.')
            && (commaAt < 0 || fracPart.containsOnly("0123456789"))
            && !fracPart.isEmpty() == (commaAt >= 0)) {
            auto groups = juce::StringArray::fromTokens(intPart, ".", "");
            bool grouped = groups.size() >= 2
                && (commaAt >= 0 || groups.size() >= 3);
            for (int g = 0; grouped && g < groups.size(); ++g) {
                const auto& grp = groups[g];
                grouped = grp.containsOnly("0123456789")
                    && (g == 0 ? (grp.length() >= 1 && grp.length() <= 3)
                               : grp.length() == 3);
            }
            if (grouped) {
                juce::String plain = sign;
                for (auto& grp : groups) plain += grp;
                if (commaAt >= 0) plain += "." + fracPart;
                return strictNumber(plain, value);
            }
        }
    }
    return strictNumber(norm.replaceCharacter(',', '.'), value);
}

static juce::String cleanSzsField(const juce::String& s, bool commaToo,
                                  int maxChars) {
    // Ky tu dieu khien/NUL/vo hinh trong ten lam file nap lai bi
    // chan nhi phan: doi thanh khoang trang ngay luc ghi, mot
    // luot duy nhat + dung khi du tran (ten khong lo khong quet/
    // dung chuoi trung gian toan bo).
    juce::String out;
    bool lastSpace = true;
    int scanned = 0;
    for (auto c : s) {
        if (++scanned > 8192) break; // ten khong lo: xem cleanControlText
        const auto fc = (juce::juce_wchar)
            fullwidthAscii((unsigned int) c);
        if (isBadTextChar((unsigned int)c)
            || isUnicodeSpaceChar((unsigned int)c)
            || fc == ' ' || fc == ';' || (commaToo && fc == ',')
            || (lastSpace
                && isCombiningMarkChar((unsigned int)c))) {
            if (!lastSpace) out += ' ';
            lastSpace = true;
        } else {
            out += juce::String::charToString(fc);
            lastSpace = false;
        }
        if (out.length() > maxChars) break;
    }
    return cappedText(out.trim(), maxChars);
}

juce::String CaptureStore::serializeSessionSzs() const {
    juce::String out =
        "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp\r\n";
    const size_t first = history.size() > (size_t)maxHistory
        ? history.size() - (size_t)maxHistory : 0;
    for (size_t h = first; h < history.size(); ++h) {
        const auto& fr = history[h];
        const size_t n = juce::jmin(fr.centerHz.size(), fr.magDb.size());
        if (n < 1) continue;
        juce::String name = h < histMeta.size() ? histMeta[h] : juce::String();
        name = cleanSzsField(name, true, 256);
        // Ten chi toan dau ;/,/dieu khien sach thanh rong: ve ten
        // mac dinh thay vi hang " #n" nap lai thanh ten "#n" gia.
        if (name.isEmpty()) name = kindLabel(kindAt((int)h)) + " Capture";
        juce::String stamp = h < histStamp.size() ? histStamp[h] : juce::String();
        stamp = cleanSzsField(stamp, false, 64);
        double prevWrittenHz = 0.0;
        const double offset = offsetAt((int)h);
        const bool visible = h >= histVisible.size() || histVisible[h];
        const bool extra = (std::isfinite(offset) && offset != 0.0) || !visible;
        for (size_t i = 0; i < n; ++i) {
            if (!std::isfinite(fr.centerHz[i]) || fr.centerHz[i] <= 0)
                continue; // Hz hong khong ghi duoc; Mag NaN van ghi hang rong
            const bool isTf = kindAt((int)h) == kindTF;
            const bool hasPhase = isTf && i < fr.phaseDeg.size()
                && std::isfinite(fr.phaseDeg[i]);
            const bool hasCoh = isTf && i < fr.coherence.size()
                && std::isfinite(fr.coherence[i])
                && fr.coherence[i] >= 0.0 && fr.coherence[i] <= 1.0;
            out += name + " #" + juce::String((int)(h - first) + 1) + ";"
                + szsHz(fr.centerHz[i],
                        i + 1 < n && std::isfinite(fr.centerHz[i + 1])
                            ? fr.centerHz[i + 1]
                            : std::numeric_limits<double>::infinity(),
                        prevWrittenHz) + ";"
                + (std::isfinite(fr.magDb[i]) && fr.magDb[i] >= -200.0
                       && fr.magDb[i] <= 50.0
                       ? szsNumber(fr.magDb[i], 2) : juce::String()) + ";"
                + juce::String(colourAt((int)h)) + ";"
                + (hasPhase ? szsNumber(wrapPhase(fr.phaseDeg[i]), 2)
                            : juce::String()) + ";"
                + (hasCoh ? szsNumber(fr.coherence[i] * 100.0, 1)
                          : juce::String()) + ";"
                + (kindAt((int)h) == kindTF ? "1" : "") + ";"
                + (h < histDelayMs.size() && validDelayMs(histDelayMs[h])
                       ? juce::String(histDelayMs[h], 2) : juce::String())
                + ";" + stamp
                + (extra ? ";" + szsNumber(juce::jlimit(-60.0, 60.0,
                                std::isfinite(offset) ? offset : 0.0), 2)
                           + ";" + (visible ? "1" : "0")
                         : juce::String())
                + "\r\n";
        }
    }
    return out;
}

bool CaptureStore::parseSessionSzs(const juce::String& text,
                                   juce::String* error) {
    struct Group {
        juce::String key;
        juce::String name;
        TFFrame frame;
        int colour = 0;
        bool tf = false;
        bool hasTfColumn = false;
        bool hasPhase = false;
        double delayMs = std::numeric_limits<double>::quiet_NaN();
        bool delaySeen = false;
        juce::String stamp;
        double offset = 0.0;
        bool visible = true;
        bool offsetSeen = false;
        bool visibleSeen = false;
        bool extraCounted = false;
        bool colourSeen = false;
        bool tfSeen = false;
        // Truong metadata hong dem skipped mot lan/trace/truong,
        // khong phinh theo so diem (5000 dong cung mot loi).
        bool colourBadCounted = false;
        bool tfBadCounted = false;
        bool delayBadCounted = false;
        bool offsetBadCounted = false;
        bool visibleBadCounted = false;
        bool phaseBadCounted = false;
        bool cohBadCounted = false;
        // Trace vuot tran 65536 diem: tu choi ca trace, khong cat
        // cut 65536 diem dau roi nhan nhu trace day du (CI282
        // capture suite: trace qua dai).
        bool tooLong = false;
    };
    std::vector<Group> groups;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    int skippedLines = 0;
    int skippedDelay = 0;
    int skippedFields = 0;
    if (error != nullptr) *error = juce::String();
    juce::String body = text;
    if (body.startsWithChar((juce::juce_wchar)0xFEFF))
        body = body.substring(1); // BOM UTF-8 khong thanh dong hong
    if (body.length() > 64 * 1024 * 1024) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("File Phiên quá lớn (>64 MB)");
        return false;
    }
    bool sawHeader = false;
    bool sawDataLine = false;

    for (const auto& rawLine : juce::StringArray::fromLines(body)) {
        // Vong S: dong .szs dan tu web/Excel fullwidth
        // (header/dau ;/so/ten) chuan hoa ve ASCII truoc khi
        // tach truong; dong thuong khong sao chep lai.
        juce::String line = rawLine;
        bool hasFullwidth = false;
        for (auto c : rawLine)
            if ((unsigned int) c >= 0xFF01
                && (unsigned int) c <= 0xFF5E) {
                hasFullwidth = true; break;
            }
        if (hasFullwidth) {
            line = juce::String();
            for (auto c : rawLine)
                line += juce::String::charToString(
                    (juce::juce_wchar)
                        fullwidthAscii((unsigned int) c));
        }
        if (line.trim().isEmpty()) continue;
        if (line.trim().startsWith("Trace;FrequencyHz;")) {
            if (sawHeader || sawDataLine) ++skippedLines; // header lap/lech cho
            sawHeader = true;
            continue;
        }
        sawDataLine = true;
        auto parts = juce::StringArray::fromTokens(line, ";", "");
        if (parts.size() < 3) { ++skippedLines; continue; }
        double hz = 0.0, db = nan;
        const bool dbEmpty = parts[2].trim().isEmpty(); // khoang trong Sweep
        if (!parseSzsNumber(parts[1], hz)
            || (!dbEmpty && !parseSzsNumber(parts[2], db))
            || hz <= 0.0 || hz > 100000.0
            || (std::isfinite(db) && (db < -200.0 || db > 50.0))) {
            ++skippedLines; continue;
        }
        const auto key = parts[0].trim();
        if (key.isEmpty()) { ++skippedLines; continue; }
        Group* group = nullptr;
        for (auto& candidate : groups)
            if (candidate.key == key) { group = &candidate; break; }
        if (group == nullptr) {
            if ((int)groups.size() >= maxHistory) { ++skippedLines; continue; }
            groups.push_back(Group());
            group = &groups.back();
            group->key = key;
            group->name = cleanControlText(key, 256);
            const int hash = key.lastIndexOf(" #");
            if (hash > 0
                && key.substring(hash + 2).containsOnly("0123456789"))
                group->name = cleanControlText(
                    key.substring(0, hash).trim(), 256);
            if (group->name.isEmpty()) group->name = "Capture";
            group->colour = (int)groups.size() - 1;
        }
        // Mau/Delay/Offset dong dau hong thi thu dong sau, khong khoa
        // ca trace vao gia tri mac dinh vi mot dong loi.
        if (!group->colourSeen && parts.size() >= 4
            && parts[3].trim().isNotEmpty()) {
            // Mau la chi so nguyen 0..7: "1.0"/"1e1"/"8" khong
            // doan modulo thanh mau khac, thu dong sau.
            const auto ct = parts[3].trim();
            int colour = 0;
            if (ct.containsOnly("0123456789") && strictInt(ct, colour)
                && colour >= 0 && colour < numColours) {
                group->colour = colour;
                group->colourSeen = true;
            } else if (!group->colourBadCounted) {
                ++skippedFields; group->colourBadCounted = true;
            }
        }
        if (group->frame.centerHz.size() >= 65536) {
            group->tooLong = true;
            ++skippedLines; continue;
        }
        if (!group->frame.centerHz.empty()
            && hz <= group->frame.centerHz.back()) {
            ++skippedLines; continue;
        }
        group->frame.centerHz.push_back(hz);
        group->frame.magDb.push_back(db);
        double phase = nan, coh = nan;
        if (parts.size() >= 5 && parts[4].trim().isNotEmpty()) {
            if (parseSzsNumber(parts[4], phase)) {
                phase = wrapPhase(phase);
                group->hasPhase = true;
            } else {
                phase = nan;
                if (!group->phaseBadCounted) {
                    ++skippedFields; group->phaseBadCounted = true;
                }
            }
        }
        if (parts.size() >= 6 && parts[5].trim().isNotEmpty()) {
            double pct = nan;
            if (parseSzsNumber(parts[5], pct) && pct >= 0.0 && pct <= 100.0)
                coh = pct / 100.0;
            else if (!group->cohBadCounted) {
                ++skippedFields; group->cohBadCounted = true;
            }
        }
        group->frame.phaseDeg.push_back(phase);
        group->frame.coherence.push_back(coh);
        if (parts.size() >= 7) {
            group->hasTfColumn = true;
            const auto tfText = parts[6].trim();
            // TfMag tuong minh dau tien thang: 0 roi 1 (hay nguoc
            // lai) la file mau thuan, dem skipped giu loai dau;
            // trong khong khoa, dong sau tuong minh van nhan.
            if (tfText == "1" || tfText == "0") {
                const bool rowTf = tfText == "1";
                if (!group->tfSeen) {
                    group->tf = rowTf; group->tfSeen = true;
                } else if (group->tf != rowTf && !group->tfBadCounted) {
                    ++skippedFields; group->tfBadCounted = true;
                }
            } else if (tfText.isNotEmpty() && !group->tfBadCounted) {
                ++skippedFields; group->tfBadCounted = true;
            }
        }
        // Delay/Stamp doc lap: Delay khong Stamp van giu, dem loi 1 lan/trace.
        if (!group->delaySeen && parts.size() >= 8
            && parts[7].trim().isNotEmpty()) {
            double metaDelay = 0.0;
            if (parseSzsNumber(parts[7], metaDelay) && validDelayMs(metaDelay)) {
                group->delayMs = metaDelay;
                group->delaySeen = true;
            } else if (!group->delayBadCounted) {
                ++skippedDelay; group->delayBadCounted = true;
            } // Delay ngoai -100..100 ms -> NaN, thu dong sau
        }
        if (group->stamp.isEmpty() && parts.size() >= 9
            && parts[8].trim().isNotEmpty())
            group->stamp = cleanControlText(parts[8].trim(), 64);
        // Offset/Visible doc lap tung truong: dong dau trong/hong
        // khong khoa truong con lai hay dong sau (truoc day mot
        // extraSeen chung khoa ca hai).
        if (!group->offsetSeen && parts.size() >= 10
            && parts[9].trim().isNotEmpty()) {
            double off = 0.0;
            if (parseSzsNumber(parts[9], off)) {
                group->offset = juce::jlimit(-60.0, 60.0, off);
                group->offsetSeen = true;
            } else if (!group->offsetBadCounted) {
                ++skippedFields; group->offsetBadCounted = true;
            }
        }
        if (!group->visibleSeen && parts.size() >= 11
            && parts[10].trim().isNotEmpty()) {
            const auto vis = parts[10].trim();
            if (vis == "0" || vis == "1") {
                group->visible = vis == "1";
                group->visibleSeen = true;
            } else if (!group->visibleBadCounted) {
                ++skippedFields; group->visibleBadCounted = true;
            }
        }
        if (!group->extraCounted && parts.size() > 11) {
            ++skippedFields; group->extraCounted = true;
        }
    }

    std::vector<Group> valid;
    for (auto& group : groups) {
        bool anyMag = false;
        for (double m : group.frame.magDb) anyMag = anyMag || std::isfinite(m);
        if (!group.tooLong && !group.frame.centerHz.empty() && anyMag) {
            group.frame.valid = true;
            valid.push_back(std::move(group));
        } else {
            skippedLines += (int)group.frame.centerHz.size();
        }
    }
    if (valid.empty() && sawHeader && !sawDataLine) {
        // Phien rong hop le (autosave khi da xoa het trace): nap thanh
        // Data Bar rong, khong bao loi/giữ trace cu da xoa.
        history.clear(); histMeta.clear(); histVisible.clear();
        histKind.clear(); histColour.clear(); histOffset.clear();
        histDelayMs.clear(); histStamp.clear();
        hasCapture = false;
        syncParallel();
        if (error != nullptr)
            *error = skippedLines > 0
                ? juce::String::fromUTF8("Đã bỏ qua ")
                      + juce::String(skippedLines)
                      + juce::String::fromUTF8(" dòng hỏng")
                : juce::String();
        return true;
    }
    if (valid.empty()) {
        if (error != nullptr) {
            *error = juce::String::fromUTF8(
                "File Phiên không có trace hợp lệ - giữ nguyên Data Bar");
            if (skippedLines > 0 || skippedDelay > 0 || skippedFields > 0)
                *error += juce::String::fromUTF8(" (đã bỏ qua ")
                    + juce::String(skippedLines)
                    + juce::String::fromUTF8(" dòng hỏng, ")
                    + juce::String(skippedDelay)
                    + juce::String::fromUTF8(" DelayMs ngoài -100..100 ms, ")
                    + juce::String(skippedFields)
                    + juce::String::fromUTF8(" trường hỏng)");
        }
        return false;
    }

    history.clear(); histMeta.clear(); histVisible.clear();
    histKind.clear(); histColour.clear(); histOffset.clear();
    histDelayMs.clear(); histStamp.clear();
    for (auto& group : valid) {
        history.push_back(std::move(group.frame));
        histMeta.push_back(group.name);
        histVisible.push_back(group.visible);
        histKind.push_back(group.hasTfColumn
            ? (group.tf ? kindTF : kindSpectrum)
            : (group.hasPhase ? kindTF : kindSpectrum));
        histColour.push_back(group.colour);
        histOffset.push_back(group.offset);
        histDelayMs.push_back(group.delayMs);
        histStamp.push_back(group.stamp);
    }
    hasCapture = true;
    syncParallel();
    if (error != nullptr
        && (skippedLines > 0 || skippedDelay > 0 || skippedFields > 0))
        *error = juce::String::fromUTF8("Đã bỏ qua ")
            + juce::String(skippedLines)
            + juce::String::fromUTF8(" dòng hỏng, ")
            + juce::String(skippedDelay)
            + juce::String::fromUTF8(" DelayMs ngoài -100..100 ms, ")
            + juce::String(skippedFields)
            + juce::String::fromUTF8(" trường hỏng");
    return true;
}

static bool decodeSessionBytes(const juce::MemoryBlock& bytes,
                               juce::String& text);

bool CaptureStore::saveSessionSzsAtomic(const juce::File& file,
                                        juce::String* error) const {
    auto fail = [&](const juce::String& why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (file == juce::File()
        || (file.isDirectory() && !file.isSymbolicLink()))
        return fail(juce::String::fromUTF8("Đường dẫn Phiên không hợp lệ"));
    const juce::File dest = effectiveDestFile(file);
    if (dest == juce::File() || dest.isDirectory()
        || pathExistsNonRegular(dest))
        return fail(juce::String::fromUTF8("Đường dẫn Phiên không hợp lệ"));
    // Validate cau truc truoc khi dung dich/.bak: Hz hong/khong tang
    // dan/lech mang se bi serialize bo dong am tham mat diem; chan
    // han, giu file cu. Mag ngoai dai ghi o trong (giu diem).
    if ((int)history.size() > maxHistory)
        return fail(juce::String::fromUTF8(
            "Dữ liệu Phiên quá 32 trace - giữ file cũ"));
    for (size_t h = 0; h < history.size(); ++h) {
        const auto& fr = history[h];
        bool anyMag = false;
        bool structureOk = !fr.centerHz.empty()
            && fr.centerHz.size() <= 65536
            && fr.magDb.size() == fr.centerHz.size()
            && fr.phaseDeg.size() == fr.centerHz.size()
            && fr.coherence.size() == fr.centerHz.size()
            && std::isfinite(offsetAt((int)h));
        for (size_t i = 0; structureOk && i < fr.centerHz.size(); ++i) {
            structureOk = std::isfinite(fr.centerHz[i])
                && fr.centerHz[i] > 0.0 && fr.centerHz[i] <= 100000.0
                && (i == 0 || fr.centerHz[i] > fr.centerHz[i - 1]);
            anyMag = anyMag || (std::isfinite(fr.magDb[i])
                && fr.magDb[i] >= -200.0 && fr.magDb[i] <= 50.0);
        }
        if (!structureOk || !anyMag)
            return fail(juce::String::fromUTF8(
                "Dữ liệu Phiên không tự kiểm tra được - giữ file cũ"));
    }
    // Uoc luong duoi kich thuoc snapshot truoc khi serialize:
    // 32 trace x 65536 diem ten 256 ky tu lap moi dong cho
    // snapshot hang tram MB + probe parse ban nua truoc khi
    // tran 64 MB kip chan. Uoc luong duoi (ten/stamp sach +
    // 16 byte so/dau phan cach toi thieu moi dong) vuot tran
    // thi chac chan snapshot vuot tran, chan giu file cu.
    {
        long long lowerBytes = 128;
        for (size_t h = 0; h < history.size(); ++h) {
            juce::String name = h < histMeta.size()
                ? cleanSzsField(histMeta[h], true, 256) : juce::String();
            if (name.isEmpty())
                name = kindLabel(kindAt((int)h)) + " Capture";
            const juce::String stamp = h < histStamp.size()
                ? cleanSzsField(histStamp[h], false, 64) : juce::String();
            lowerBytes += (long long)history[h].centerHz.size()
                * ((long long)name.toUTF8().sizeInBytes() - 1
                   + (long long)stamp.toUTF8().sizeInBytes() - 1 + 16);
            if (lowerBytes > 64LL * 1024 * 1024) break;
        }
        if (lowerBytes > 64LL * 1024 * 1024)
            return fail(juce::String::fromUTF8(
                "Phiên quá lớn (>64 MB) - giữ file cũ"));
    }
    const juce::String snapshot = serializeSessionSzs();
    if (snapshot.toUTF8().sizeInBytes() - 1 > 64u * 1024 * 1024)
        return fail(juce::String::fromUTF8(
            "Phiên quá lớn (>64 MB) - giữ file cũ"));
    // Serialize ra phai nap lai du trace/diem/loai/mau/offset/an/
    // Delay (phien rong = header), lech thi giu file cu.
    {
        CaptureStore probe; juce::String probeErr;
        bool probeOk = probe.parseSessionSzs(snapshot, &probeErr)
            && probe.history.size() == history.size();
        for (size_t h = 0; probeOk && h < history.size(); ++h) {
            const bool visible = h >= histVisible.size() || histVisible[h];
            const double delay = h < histDelayMs.size()
                ? histDelayMs[h]
                : std::numeric_limits<double>::quiet_NaN();
            // So ca ten/stamp/Mag/Hz/Phase/Coh (trong sai so lam
            // tron dinh dang): serialize lam sach/tron mat du lieu
            // thi chan luu giu file cu, khong bao thanh cong gia.
            juce::String wantName = h < histMeta.size()
                ? cleanSzsField(histMeta[h], true, 256)
                : juce::String();
            if (wantName.isEmpty())
                wantName = kindLabel(kindAt((int)h)) + " Capture";
            const juce::String wantStamp = h < histStamp.size()
                ? cleanSzsField(histStamp[h], false, 64)
                : juce::String();
            probeOk = probe.history[h].centerHz.size()
                          == history[h].centerHz.size()
                && probe.kindAt((int)h) == kindAt((int)h)
                && probe.colourAt((int)h) == colourAt((int)h)
                && probe.histVisible[h] == visible
                && probe.histMeta[h] == wantName
                && probe.histStamp[h] == wantStamp
                && std::abs(probe.offsetAt((int)h)
                            - juce::jlimit(-60.0, 60.0, offsetAt((int)h)))
                       < 0.01
                && (validDelayMs(delay)
                        ? std::abs(probe.histDelayMs[h] - delay) < 0.01
                        : std::isnan(probe.histDelayMs[h]));
            for (size_t i = 0; probeOk
                     && i < history[h].centerHz.size(); ++i) {
                const auto& want = history[h];
                const auto& got = probe.history[h];
                auto nearOrBothNan = [](double a, double b, double tol) {
                    return (std::isnan(a) && std::isnan(b))
                        || (std::isfinite(a) && std::isfinite(b)
                            && std::abs(a - b) <= tol);
                };
                const bool isTf = kindAt((int)h) == kindTF;
                const double wantMag = std::isfinite(want.magDb[i])
                        && want.magDb[i] >= -200.0 && want.magDb[i] <= 50.0
                    ? want.magDb[i]
                    : std::numeric_limits<double>::quiet_NaN();
                const double wantPhase = isTf
                        && std::isfinite(want.phaseDeg[i])
                    ? wrapPhase(want.phaseDeg[i])
                    : std::numeric_limits<double>::quiet_NaN();
                const double wantCoh = isTf
                        && std::isfinite(want.coherence[i])
                        && want.coherence[i] >= 0.0
                        && want.coherence[i] <= 1.0
                    ? want.coherence[i]
                    : std::numeric_limits<double>::quiet_NaN();
                probeOk = std::abs(got.centerHz[i] - want.centerHz[i])
                              <= 0.01
                    && nearOrBothNan(got.magDb[i], wantMag, 0.01)
                    && nearOrBothNan(got.phaseDeg[i], wantPhase, 0.01)
                    && nearOrBothNan(got.coherence[i], wantCoh, 0.002);
            }
        }
        if (!probeOk)
            return fail(juce::String::fromUTF8(
                "Dữ liệu Phiên không tự kiểm tra được - giữ file cũ"));
    }
    // CI284: symlink/chuoi/to tien ghi qua vao dich that (dest da
    // giai o tren), .bak canh dich that, link con nguyen. Cong
    // truoc khi tao thu muc/khoa/ghi byte nao chi con: dich da ton
    // tai ma binary/khong giai ma duoc hoac qua 64 MB thi tu choi
    // giu nguyen dich/.bak; dich/.bak hardlink toi file khac tu
    // choi giu nguyen inode. Dich thu muc/khong phai file thuong
    // da chan o dau ham.
    if (dest.existsAsFile()) {
        juce::MemoryBlock oldBytes;
        juce::String oldText;
        if (!readFileBytesCapped(dest, 64LL * 1024 * 1024, oldBytes)
            || !decodeSessionBytes(oldBytes, oldText))
            return fail(juce::String::fromUTF8(
                "File Phiên đích là binary/quá lớn (>64 MB) - "
                "giữ nguyên đích/.bak"));
    }
    {
        auto bakGate = bakSiblingFile(dest);
        if (hardlinkCount(dest) > 1
            || hardlinkCount(effectiveDestFile(bakGate)) > 1)
            return fail(juce::String::fromUTF8(
                "Lưu Phiên qua hardlink bị từ chối - "
                "đích giữ nguyên"));
    }
    auto parent = dest.getParentDirectory();
    if (!parent.isDirectory() && !parent.createDirectory())
        return fail(juce::String::fromUTF8(
            "Không tạo được thư mục lưu Phiên - giữ file cũ"));
    CaptureFileLock lock(dest);
    if (!lock.locked())
        return fail(juce::String::fromUTF8(
            "File Phiên đang được instance khác lưu - giữ file cũ"));
    const auto utf8 = snapshot.toUTF8();
    juce::MemoryBlock want(utf8.getAddress(), utf8.sizeInBytes() - 1);
    auto bak = effectiveDestFile(bakSiblingFile(dest));
    if (normalizedPathKey(bak) == normalizedPathKey(dest)
        || sameFileIdentity(bak, dest)
        || bak.isDirectory() || pathExistsNonRegular(bak))
        return fail(juce::String::fromUTF8(
            "Bản sao lưu .bak trùng đích/không hợp lệ - chưa ghi đè"));
    try {
        // .bak nguyen tu + doc lai so byte truoc khi thay dich.
        if (dest.existsAsFile() && !atomicCopyDurable(dest, bak))
            return fail(juce::String::fromUTF8(
                "Không sao lưu được Phiên cũ (.bak) - chưa ghi đè"));
        for (int attempt = 0; attempt < 8; ++attempt) {
            auto tmp = uniqueSiblingTmp(dest, "tmp");
            const auto wr = writeTextDurableNew(tmp, snapshot);
            if (wr == WriteNewResult::exists) continue; // trung ten tam
            if (wr != WriteNewResult::ok)
                return fail(juce::String::fromUTF8(
                    "Không ghi được file tạm Phiên - giữ file cũ"));
            if (!fileBytesEqual(tmp, want)) {
                tmp.deleteFile();
                return fail(juce::String::fromUTF8(
                    "Đọc lại file tạm Phiên lệch - giữ file cũ"));
            }
            if (!replaceFileDurable(tmp, dest)) {
                tmp.deleteFile();
                return fail(juce::String::fromUTF8(
                    "Không thay được file Phiên (đang bị khóa?) - giữ file cũ"));
            }
            flushParentDirectory(dest);
            if (!fileBytesEqual(dest, want)) {
                // Dich da thay nhung doc lai lech: khoi phuc .bak;
                // luu lan dau khong .bak thi xoa dich lech, khong
                // de file hong nhu ban luu thanh cong.
                if (bak.existsAsFile()) atomicCopyDurable(bak, dest);
                else dest.deleteFile();
                return fail(juce::String::fromUTF8(
                    "Đọc lại Phiên sau khi lưu lệch - đã cố khôi phục .bak"));
            }
            if (error != nullptr) *error = juce::String();
            return true;
        }
        return fail(juce::String::fromUTF8(
            "Không ghi được file tạm Phiên - giữ file cũ"));
    } catch (...) {
        return fail(juce::String::fromUTF8(
            "Lỗi khi lưu Phiên - file cũ/.bak vẫn giữ nguyên"));
    }
}

static bool decodeSessionBytes(const juce::MemoryBlock& bytes,
                               juce::String& text) {
    const auto* p = static_cast<const unsigned char*>(bytes.getData());
    const size_t n = bytes.getSize();
    if (n >= 2 && ((p[0] == 0xFF && p[1] == 0xFE)
                   || (p[0] == 0xFE && p[1] == 0xFF))) {
        // UTF-16LE/BE (PowerShell 5.1 Out-File mac dinh UTF-16LE):
        // ghep cap surrogate, chan surrogate le/byte du cuoi file.
        if ((n - 2) % 2 != 0) return false;
        const bool littleEndian = p[0] == 0xFF;
        auto unitAt = [&](size_t i) {
            return (unsigned int)(littleEndian
                ? (p[i] | (p[i + 1] << 8)) : ((p[i] << 8) | p[i + 1]));
        };
        text.clear();
        for (size_t i = 2; i + 1 < n; i += 2) {
            const unsigned int unit = unitAt(i);
            // Vong R: surrogate vao isInvisibleFormatChar de
            // chan ten/so chua surrogate le, nhung o tang unit
            // UTF-16 phai cho cap surrogate hop le ghep truoc
            // (kiem cp sau ghep + nhanh surrogate le ben duoi
            // van chan), khong chan oan ky tu tren U+FFFF that.
            if (unit == 0
                || (isBadTextChar(unit) && unit != '\t'
                    && unit != '\r' && unit != '\n'
                    && !(unit >= 0xD800 && unit <= 0xDFFF)))
                return false;
            if (unit >= 0xD800 && unit <= 0xDBFF) {
                if (i + 3 >= n) return false;
                const unsigned int low = unitAt(i + 2);
                if (low < 0xDC00 || low > 0xDFFF) return false;
                const auto cp = (juce::juce_wchar)(
                    0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00));
                // Cap surrogate ghep thanh format vo hinh tren
                // U+FFFF (tag/shorthand/musical, vong N) cung
                // chan nhu UTF-8, khong chi kiem tung unit.
                if (isBadTextChar((unsigned int) cp)) return false;
                text += juce::String::charToString(cp);
                i += 2;
            } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
                return false;
            } else {
                text += juce::String::charToString((juce::juce_wchar)unit);
            }
        }
        return true;
    }
    // UTF-8 chat: chan NUL/overlong/surrogate/qua U+10FFFF thay vi
    // fromUTF8 thay ky tu hong thanh dau ? roi nap ten sai im lang.
    for (size_t i = 0; i < n;) {
        const unsigned char c = p[i];
        if (c == 0 || c == 0x7F
            || (c < 0x20 && c != '\t' && c != '\r' && c != '\n'))
            return false;
        if (c < 0x80) { ++i; continue; }
        size_t len = 0;
        unsigned int cp = 0, minCp = 0;
        if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; minCp = 0x80; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; minCp = 0x800; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; minCp = 0x10000; }
        else return false;
        if (i + len > n) return false;
        for (size_t k = 1; k < len; ++k) {
            if ((p[i + k] & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (p[i + k] & 0x3F);
        }
        if (cp < minCp || cp > 0x10FFFF
            || (cp >= 0xD800 && cp <= 0xDFFF)
            || (isBadTextChar(cp) && !(cp == 0xFEFF && i == 0)))
            return false;
        i += len;
    }
    text = juce::String::fromUTF8(static_cast<const char*>(bytes.getData()),
                                  (int)n);
    return true;
}

bool CaptureStore::loadSessionSzsFile(const juce::File& file,
                                      juce::String* error) {
    const juce::File dest = effectiveDestFile(file);
    if (dest.isDirectory() || pathExistsNonRegular(dest)) {
        if (error != nullptr)
            *error = juce::String::fromUTF8(
                "Đường dẫn Phiên là thư mục/không phải file - giữ nguyên Data Bar");
        return false;
    }
    // .bak canh dich that (save ghi o do), khong phai canh duong
    // dan link o thu muc khac.
    auto bak = effectiveDestFile(bakSiblingFile(dest));
    // File dich da la .bak thi khong leo thang .bak.bak (ban sao
    // cua ban sao khong phai phien nguoi dung chon mo).
    const auto lowerName = file.getFileName().toLowerCase();
    const auto lowerDestName = dest.getFileName().toLowerCase();
    // Mo link.szs tro toi dich .bak thieu: dich that la .bak thi
    // cung khong leo thang .bak.bak nhu mo thang file .bak.
    const bool isBakFile = (lowerName.length() >= 4
        && lowerName.substring(lowerName.length() - 4) == ".bak")
        || (lowerDestName.length() >= 4
            && lowerDestName.substring(lowerDestName.length() - 4)
                   == ".bak");
    if (!dest.existsAsFile()) {
        // Mat file chinh (crash giua lan luu kieu cu): khoi phuc .bak
        // neu nap duoc, bao ro la ban sao luu; khong co thi bao thieu.
        juce::String bakErr;
        if (!isBakFile && bak.existsAsFile()) {
            if (loadSessionSzsFile(bak, &bakErr)) {
                if (error != nullptr)
                    *error = juce::String::fromUTF8(
                        "Không thấy file Phiên, đã khôi phục từ .bak")
                        + (bakErr.isNotEmpty()
                               ? juce::String::fromUTF8(" — cảnh báo: ")
                                     + bakErr
                               : juce::String());
                return true;
            }
        }
        if (error != nullptr) {
            *error = juce::String::fromUTF8("Không thấy file Phiên: ")
                + file.getFullPathName();
            if (!isBakFile && bak.existsAsFile() && bakErr.isNotEmpty())
                *error += juce::String::fromUTF8(" (.bak cũng hỏng: ")
                    + bakErr + ")";
        }
        return false;
    }
    // Doc tung doan co tran 64 MB: file phinh giua luc kiem size
    // va doc cung khong nap het vao RAM.
    juce::MemoryBlock bytes;
    if (!readFileBytesCapped(dest, 64LL * 1024 * 1024, bytes)) {
        if (error != nullptr)
            *error = dest.getSize() > 64LL * 1024 * 1024
                ? juce::String::fromUTF8("File Phiên quá lớn (>64 MB)")
                : juce::String::fromUTF8("Không đọc được file Phiên: ")
                      + file.getFullPathName();
        return false;
    }
    juce::String text;
    if (!decodeSessionBytes(bytes, text)) {
        if (error != nullptr)
            *error = juce::String::fromUTF8(
                "File Phiên không phải text UTF-8/UTF-16 - giữ nguyên Data Bar");
        return false;
    }
    juce::String err;
    if (parseSessionSzs(text, &err)) {
        if (error != nullptr) *error = err;
        return true;
    }
    if (error != nullptr) {
        *error = err;
        if (!isBakFile && bak.existsAsFile())
            *error += juce::String::fromUTF8(
                " (còn bản .bak cạnh file, chưa tự nạp để tránh mất dấu lỗi)");
    }
    return false;
}

juce::String CaptureStore::serializeTraceFile(int index) const {
    if (!isValidIndex(index)) return {};
    CaptureStore one;
    one.history.push_back(history[(size_t)index]);
    one.histMeta.push_back(index < (int)histMeta.size()
                               ? histMeta[(size_t)index] : juce::String());
    one.histVisible.push_back(index >= (int)histVisible.size()
                              || histVisible[(size_t)index]);
    one.histKind.push_back(kindAt(index));
    one.histColour.push_back(colourAt(index));
    one.histOffset.push_back(offsetAt(index));
    one.histDelayMs.push_back(index < (int)histDelayMs.size()
                                  ? histDelayMs[(size_t)index]
                                  : std::numeric_limits<double>::quiet_NaN());
    one.histStamp.push_back(index < (int)histStamp.size()
                                ? histStamp[(size_t)index] : juce::String());
    return one.serializeSessionSzs();
}

bool CaptureStore::parseTraceFile(const juce::String& text, int expectedKind,
                                  juce::String* error) {
    if (expectedKind != kindSpectrum && expectedKind != kindTF) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("Loại trace cần nạp không hợp lệ");
        return false;
    }
    CaptureStore scratch;
    juce::String err;
    if (!scratch.parseSessionSzs(text, &err)) {
        if (error != nullptr) *error = err;
        return false;
    }
    if (scratch.history.size() != 1) {
        if (error != nullptr)
            *error = juce::String::fromUTF8(
                "File .trf/.srf phải chứa đúng một trace - giữ nguyên Data Bar");
        return false;
    }
    if (scratch.kindAt(0) != expectedKind) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("File trace sai loại (cần ")
                + kindLabel(expectedKind)
                + juce::String::fromUTF8(") - giữ nguyên Data Bar");
        return false;
    }
    // Nap tren ban tam roi moi commit: loi giua chung khong them do dang.
    CaptureStore trial = *this;
    if (!trial.addToHistory(scratch.history[0], scratch.histMeta[0],
                            scratch.kindAt(0), scratch.colourAt(0),
                            scratch.histDelayMs[0], scratch.histStamp[0])) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("Trace trong file không hợp lệ");
        return false;
    }
    trial.setOffset((int)trial.history.size() - 1, scratch.offsetAt(0));
    trial.setVisible((int)trial.history.size() - 1, scratch.histVisible[0]);
    const bool evicted = (int)history.size() >= maxHistory;
    *this = std::move(trial);
    if (error != nullptr) {
        *error = err;
        if (evicted) {
            if ((*error).isNotEmpty()) *error += "; ";
            *error += juce::String::fromUTF8(
                "Data Bar đầy 32 trace, trace cũ nhất đã bị đẩy ra");
        }
    }
    return true;
}

juce::String CaptureStore::serializeTraceCsv(int index) const {
    if (!isValidIndex(index)) return {};
    const auto& fr = history[(size_t)index];
    juce::String name = index < (int)histMeta.size()
                            ? histMeta[(size_t)index] : juce::String();
    name = cleanSzsField(name, false, 256);
    if (name.isEmpty()) name = kindLabel(kindAt(index)) + " Capture";
    juce::String out = "# " + name + "\nHz,Magnitude_dB,Phase_deg,Coherence\n";
    const size_t n = juce::jmin(fr.centerHz.size(), fr.magDb.size());
    double prevWrittenHz = 0.0;
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(fr.centerHz[i]) || fr.centerHz[i] <= 0) continue;
        auto num = [](double v, int dec) {
            return std::isfinite(v) ? juce::String(v, dec) : juce::String();
        };
        // Hz sat nhau tang thap phan toi 9; so voi gia tri DA LAM
        // TRON da ghi (khong phai Hz goc) de khong ghi trung nhau.
        int hzDec = 3;
        double roundedHz = 0.0;
        while (true) {
            const double scale = std::pow(10.0, hzDec);
            roundedHz = std::round(fr.centerHz[i] * scale) / scale;
            const double nextHz = i + 1 < n
                    && std::isfinite(fr.centerHz[i + 1])
                ? fr.centerHz[i + 1]
                : std::numeric_limits<double>::infinity();
            if ((roundedHz > prevWrittenHz && roundedHz < nextHz)
                || hzDec >= 9)
                break;
            ++hzDec;
        }
        prevWrittenHz = roundedHz;
        out += num(fr.centerHz[i], hzDec) + ","
            + num(std::isfinite(fr.magDb[i]) && fr.magDb[i] >= -200.0
                      && fr.magDb[i] <= 50.0
                      ? fr.magDb[i]
                      : std::numeric_limits<double>::quiet_NaN(), 3) + ","
            + num(i < fr.phaseDeg.size() ? wrapPhase(fr.phaseDeg[i])
                                         : std::numeric_limits<double>::quiet_NaN(), 2)
            + ","
            + num(i < fr.coherence.size() && fr.coherence[i] >= 0.0
                      && fr.coherence[i] <= 1.0
                      ? fr.coherence[i]
                      : std::numeric_limits<double>::quiet_NaN(), 4)
            + "\n";
    }
    return out;
}

// Tach dong CSV ton trong ngoac kep Excel (vong N): truong
// "100,5";"-3,5" (thap phan phay trong ngoac) hoac ten/so chua
// dau phan cach khong bi cat doi; "" trong ngoac la mot dau
// ngoac that. Truong khong ngoac giu nguyen nhu fromTokens.
static juce::StringArray splitCsvLine(const juce::String& line,
                                      juce::juce_wchar sep) {
    // Gom codepoint mot luot: line[j] cua JUCE quet lai tu dau
    // moi lan, dong hong dai se thanh O(n^2).
    std::vector<juce::juce_wchar> ch;
    ch.reserve((size_t) juce::jmax(0, line.length()));
    for (auto c : line) ch.push_back((juce::juce_wchar)
            fullwidthAscii((unsigned int) c)); // vong S
    juce::StringArray parts;
    const int n = (int) ch.size();
    int i = 0;
    while (true) {
        juce::String field;
        int j = i;
        while (j < n && (ch[(size_t)j] == ' ' || ch[(size_t)j] == '\t'
                         || isUnicodeSpaceChar((unsigned int)ch[(size_t)j])))
            ++j;
        if (j < n && ch[(size_t)j] == '"') {
            ++j;
            bool closed = false;
            while (j < n) {
                if (ch[(size_t)j] == '"') {
                    if (j + 1 < n && ch[(size_t)j + 1] == '"') {
                        field += '"'; j += 2;
                    } else { closed = true; ++j; break; }
                } else {
                    field += juce::String::charToString(ch[(size_t)j]);
                    ++j;
                }
            }
            // Ngoac chua dong/trang thua sau ngoac: giu phan con
            // lai nguyen van de num() chan, khong nuot im lang.
            while (j < n && ch[(size_t)j] != sep) {
                if (ch[(size_t)j] != ' ' && ch[(size_t)j] != '\t'
                    && !isUnicodeSpaceChar((unsigned int)ch[(size_t)j]))
                    field += juce::String::charToString(ch[(size_t)j]);
                ++j;
            }
            if (!closed) field = line.substring(i, j);
        } else {
            while (j < n && ch[(size_t)j] != sep) {
                field += juce::String::charToString(ch[(size_t)j]);
                ++j;
            }
        }
        parts.add(field);
        if (j >= n) break;
        i = j + 1;
        if (i > n) break;
        if (i == n) { parts.add(juce::String()); break; }
    }
    return parts;
}

// ';' chi la dau phan cach Excel khi nam ngoai ngoac kep
// (vong O): CSV dau phay co truong ghi chu "note;still" truoc
// day bi nhan nham thanh CSV ';' roi bo ca dong. Ngoac kep
// chi mo o dau truong (sau dau phan cach/dem trang), "" trong
// ngoac la ngoac thoat, ngoac giua truong thuong khong mo.
static bool hasUnquotedSemicolon(const juce::String& line) {
    std::vector<juce::juce_wchar> ch;
    ch.reserve((size_t) juce::jmax(0, line.length()));
    for (auto c : line) ch.push_back((juce::juce_wchar)
            fullwidthAscii((unsigned int) c)); // vong S
    bool inQuotes = false;
    bool fieldStart = true;
    for (size_t i = 0; i < ch.size(); ++i) {
        const auto c = ch[i];
        const unsigned int u = (unsigned int) c;
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < ch.size() && ch[i + 1] == '"')
                    ++i; // "" thoat: van trong ngoac
                else
                    inQuotes = false;
            }
            continue;
        }
        if (fieldStart && (c == ' ' || c == '\t'
                           || isUnicodeSpaceChar(u)))
            continue;
        if (fieldStart && c == '"') {
            inQuotes = true; fieldStart = false;
            continue;
        }
        if (c == ';') return true;
        fieldStart = (c == ',');
    }
    return false;
}

bool CaptureStore::parseTraceCsv(const juce::String& text, int kind,
                                 juce::String* error) {
    if (kind != kindSpectrum && kind != kindTF) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("Loại trace CSV không hợp lệ");
        return false;
    }
    if (text.length() > 64 * 1024 * 1024) {
        if (error != nullptr)
            *error = juce::String::fromUTF8("File CSV quá lớn (>64 MB)");
        return false;
    }
    struct Block {
        juce::String name; TFFrame frame;
        // Trace vuot tran 65536 diem: tu choi ca khoi, khong cat
        // cut roi nhan (CI282 capture suite: trace qua dai).
        bool tooLong = false;
    };
    std::vector<Block> blocks;
    int skipped = 0;
    bool overflowBlock = false; // khoi >32: bo ca du lieu, khong gop khoi cuoi
    bool extraFieldCounted = false;
    bool phaseBadCounted = false; // dem mot lan/khoi/truong nhu .szs
    bool cohBadCounted = false;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    juce::String body = text;
    if (body.startsWithChar((juce::juce_wchar)0xFEFF)) body = body.substring(1);
    for (const auto& raw : juce::StringArray::fromLines(body)) {
        // Dem trang Unicode/format vo hinh dau dong (vong O):
        // trim() chi cat trang ASCII, dong "# ten"/header/so
        // dem ideographic/NBSP truoc day khong nhan dien duoc.
        int leadSkip = 0;
        for (auto c : raw) {
            const unsigned int u = (unsigned int) c;
            if (c != ' ' && c != '\t' && !isUnicodeSpaceChar(u)
                && !isInvisibleFormatChar(u))
                break;
            if (++leadSkip > 8192) break; // tran quet dem
        }
        const auto line = raw.substring(leadSkip).trim();
        if (line.isEmpty()) continue;
        if (line.startsWith("#")
            || line.startsWithChar((juce::juce_wchar) 0xFF03)) {
            juce::String csvName = line.substring(1).trim();
            if (csvName.length() >= 2 && csvName.startsWithChar('"')
                && csvName.endsWithChar('"'))
                csvName = csvName.substring(1, csvName.length() - 1)
                              .replace("\"\"", "\"");
            // Header cot truoc "# ten" tao khoi rong chua ten: dung
            // lai khoi do, khong dem thanh mot trace rong thua.
            if (!blocks.empty() && blocks.back().frame.centerHz.empty()
                && blocks.back().name.isEmpty() && !overflowBlock) {
                blocks.back().name = cleanSzsField(csvName, false, 256);
                continue;
            }
            if ((int)blocks.size() >= maxHistory) {
                overflowBlock = true; ++skipped; continue;
            }
            overflowBlock = false; extraFieldCounted = false;
            phaseBadCounted = false; cohBadCounted = false;
            blocks.push_back(Block());
            blocks.back().name = cleanSzsField(csvName, false, 256);
            continue;
        }
        // Header Excel co the boc ngoac kep tung cot
        // ("Hz","Magnitude_dB",...) va dem trang Unicode/format
        // (vong O): quet toi da 8192 ky tu dau, bo ngoac kep/
        // trang/format, chi can 3 ky tu that dau (hz, / hz;) -
        // dong du lieu hong hang MB khong sao chep ca dong, dem
        // qua 512 ky tu van nhan dien duoc.
        juce::String bareHeader;
        int headerScanned = 0;
        for (auto c : line) {
            if (bareHeader.length() >= 3) break;
            if (++headerScanned > 8192) break;
            const unsigned int u = fullwidthAscii((unsigned int) c);
            if (u == '"' || u == ' ' || u == '\t'
                || isUnicodeSpaceChar(u) || isInvisibleFormatChar(u))
                continue;
            const auto lower = (u >= 'A' && u <= 'Z')
                ? (juce::juce_wchar)(u - 'A' + 'a')
                : (juce::juce_wchar) u;
            bareHeader += juce::String::charToString(lower);
        }
        const bool isCsvHeader = bareHeader.startsWith("hz,")
            || bareHeader.startsWith("hz;");
        if (isCsvHeader) {
            // Header sau du lieu = khoi moi khong ten (export All
            // CSV nhieu bang), khong gop du lieu khoi sau vao khoi
            // truoc; header lap trong khoi rong thi bo qua.
            if (!overflowBlock
                && (blocks.empty()
                    || !blocks.back().frame.centerHz.empty())) {
                if ((int)blocks.size() >= maxHistory) {
                    overflowBlock = true; ++skipped;
                } else {
                    blocks.push_back(Block());
                    extraFieldCounted = false;
                    phaseBadCounted = false; cohBadCounted = false;
                }
            }
            continue;
        }
        if (overflowBlock) { ++skipped; continue; }
        // CSV Excel vi-VN dung ';' + thap phan phay; CSV Main dung
        // ',' + thap phan cham. Nhan ca hai theo dau phan cach dong.
        const bool semicolon = hasUnquotedSemicolon(line);
        auto parts = splitCsvLine(line, semicolon ? ';' : ',');
        auto num = [&](const juce::String& t, double& v) {
            juce::String u = t.trim();
            if (u.length() >= 2 && u.startsWithChar('"')
                && u.endsWithChar('"'))
                u = u.substring(1, u.length() - 1).trim();
            return semicolon ? parseSzsNumber(u, v) : strictNumber(u, v);
        };
        if (parts.size() > 4 && !extraFieldCounted) {
            ++skipped; extraFieldCounted = true;
        } // truong la dem mot lan/khoi, khong phinh theo dong
        double hz = 0.0, db = nan, phase = nan, coh = nan;
        if (parts.size() < 2 || !num(parts[0], hz)
            || hz <= 0.0 || hz > 100000.0
            || (parts[1].trim().isNotEmpty()
                && (!num(parts[1], db) || db < -200.0 || db > 50.0))) {
            ++skipped; continue;
        }
        if (parts.size() >= 3 && parts[2].trim().isNotEmpty()) {
            if (num(parts[2], phase)) phase = wrapPhase(phase);
            else {
                phase = nan;
                if (!phaseBadCounted) { ++skipped; phaseBadCounted = true; }
            }
        }
        if (parts.size() >= 4 && parts[3].trim().isNotEmpty()) {
            double c = nan;
            if (num(parts[3], c) && c >= 0.0 && c <= 1.0) coh = c;
            else if (!cohBadCounted) { ++skipped; cohBadCounted = true; }
        }
        if (blocks.empty()) blocks.push_back(Block());
        auto& fr = blocks.back().frame;
        if (fr.centerHz.size() >= 65536) {
            blocks.back().tooLong = true;
            ++skipped; continue;
        }
        if (!fr.centerHz.empty() && hz <= fr.centerHz.back()) {
            ++skipped; continue;
        }
        fr.centerHz.push_back(hz); fr.magDb.push_back(db);
        fr.phaseDeg.push_back(phase); fr.coherence.push_back(coh);
    }
    CaptureStore trial = *this;
    const int beforeCount = (int)history.size();
    int added = 0;
    for (auto& block : blocks) {
        block.frame.valid = true;
        if (block.tooLong) {
            // Ca khoi qua dai bi tu choi: khong them ban cat cut,
            // khoi hop le khac van nap, loi bao qua skipped.
            skipped += juce::jmax(1, (int)block.frame.centerHz.size());
            continue;
        }
        if (trial.addToHistory(block.frame,
                               block.name.isEmpty()
                                   ? kindLabel(kind) + " CSV" : block.name,
                               kind))
            ++added;
        else
            skipped += juce::jmax(1, (int)block.frame.centerHz.size());
    }
    if (added == 0) {
        if (error != nullptr)
            *error = juce::String::fromUTF8(
                "File CSV không có trace hợp lệ - giữ nguyên Data Bar");
        return false;
    }
    *this = std::move(trial);
    const int evicted = juce::jmax(0, beforeCount + added - maxHistory);
    if (error != nullptr && (skipped > 0 || evicted > 0)) {
        *error = juce::String();
        if (skipped > 0)
            *error += juce::String::fromUTF8("Đã bỏ qua ")
                + juce::String(skipped)
                + juce::String::fromUTF8(" dòng/trường/khối CSV hỏng hoặc quá 32 khối");
        if (evicted > 0) {
            if ((*error).isNotEmpty()) *error += "; ";
            *error += juce::String::fromUTF8("Data Bar đầy, đã đẩy ra ")
                + juce::String(evicted)
                + juce::String::fromUTF8(" trace cũ nhất");
        }
    } else if (error != nullptr) {
        *error = juce::String();
    }
    return true;
}

bool captureKindSelfTest(juce::String& log) {
    bool allOk = true;
    auto check = [&](const juce::String& name, bool ok) {
        log += juce::String(ok ? "PASS " : "FAIL ") + name + "\n";
        allOk = allOk && ok;
    };
    CaptureStore cap;
    // Capture Spectrum: chup xong live doi manh, ban dong bang khong doi.
    TFFrame spec; spec.centerHz = {100.0, 1000.0, 10000.0};
    spec.magDb = {-30.0, -20.0, -40.0};
    spec.phaseDeg = {0.0, 0.0, 0.0}; spec.coherence = {0.0, 0.0, 0.0};
    spec.valid = true;
    cap.addToHistory(spec, "[Spectrum] Spectrum 1", CaptureStore::kindSpectrum);
    spec.magDb = {-90.0, -90.0, -90.0}; // live tiep tuc nhay
    check(juce::String::fromUTF8("Capture Spectrum đóng băng không đổi theo live"),
          cap.history.size() == 1 && cap.history[0].magDb[1] == -20.0);
    // Capture TF: Magnitude + Phase + Coherence cung mot ban chup.
    TFFrame tf; tf.centerHz = {100.0, 1000.0, 10000.0};
    tf.magDb = {-3.0, 0.0, -6.0}; tf.phaseDeg = {45.0, 0.0, -90.0};
    tf.coherence = {0.9, 0.99, 0.8}; tf.valid = true;
    cap.addToHistory(tf, "[TF] TF1", CaptureStore::kindTF);
    check(juce::String::fromUTF8("Capture TF giữ Magnitude/Phase/Coherence"),
          cap.history.size() == 2 && cap.history[1].phaseDeg[2] == -90.0
              && cap.history[1].coherence[1] == 0.99);
    // Loc theo view: Spectrum chi thay capture Spectrum, TF chi thay TF.
    check(juce::String::fromUTF8("Capture Spectrum/TF không chồng chéo view"),
          cap.indicesForView(false) == std::vector<int>{0}
              && cap.indicesForView(true) == std::vector<int>{1});
    check(juce::String::fromUTF8("Nhiều capture màu khác nhau"),
          cap.colourAt(0) != cap.colourAt(1));
    // An/hien + offset rieng tung capture.
    cap.setVisible(0, false);
    check(juce::String::fromUTF8("Ẩn capture Spectrum khỏi RTA"),
          cap.indicesForView(false).empty() && cap.indicesForView(true).size() == 1);
    cap.setVisible(0, true);
    check(juce::String::fromUTF8("Offset capture riêng, kẹp biên"),
          cap.setOffset(1, 3.0) && cap.offsetAt(1) == 3.0 && cap.offsetAt(0) == 0.0
              && cap.setOffset(1, 999.0) && cap.offsetAt(1) == 60.0
              && !cap.setOffset(9, 1.0));
    cap.setOffset(1, 3.0);
    // Luu-nap round-trip giu loai/mau/offset/an-hien.
    auto* obj = new juce::DynamicObject();
    cap.writeTo(*obj);
    CaptureStore back; back.readFrom(juce::var(obj));
    check(juce::String::fromUTF8("Lưu/nạp capture giữ loại/màu/offset"),
          back.history.size() == 2 && back.kindAt(0) == CaptureStore::kindSpectrum
              && back.kindAt(1) == CaptureStore::kindTF
              && back.colourAt(0) == cap.colourAt(0) && back.offsetAt(1) == 3.0
              && back.history[0].magDb[1] == -20.0);
    // Frame toan NaN bi chan; Inf bi doi NaN khong luu xuong.
    TFFrame allNan; allNan.centerHz = {100.0, 1000.0};
    double nan = std::numeric_limits<double>::quiet_NaN();
    double inf = std::numeric_limits<double>::infinity();
    allNan.magDb = {nan, nan}; allNan.phaseDeg = {nan, nan};
    allNan.coherence = {nan, nan}; allNan.valid = true;
    size_t before = cap.history.size();
    check(juce::String::fromUTF8("Capture toàn NaN bị chặn"),
          !cap.addToHistory(allNan, "[TF] trong", CaptureStore::kindTF)
              && cap.history.size() == before);
    TFFrame withInf = allNan; withInf.magDb = {-3.0, inf};
    withInf.phaseDeg = {180.0, inf}; withInf.coherence = {0.9, inf};
    check(juce::String::fromUTF8("Capture Inf đổi thành khoảng trống NaN"),
          cap.addToHistory(withInf, "[TF] inf", CaptureStore::kindTF)
              && std::isnan(cap.history.back().magDb[1])
              && std::isnan(cap.history.back().phaseDeg[1])
              && std::isnan(cap.history.back().coherence[1]));
    cap.eraseHistory((int)cap.history.size() - 1);
    // Phase -180 goi thanh +180; coherence >1 thanh khoang trong;
    // validate chuoi toan NaN / phase -180 bi chan.
    TFFrame edge; edge.centerHz = {100.0, 1000.0};
    edge.magDb = {-3.0, -3.0}; edge.phaseDeg = {-180.0, 540.0};
    edge.coherence = {1.5, 0.9}; edge.valid = true;
    check(juce::String::fromUTF8("Capture Phase (-180,180], Coh ngoai dai thanh NaN"),
          cap.addToHistory(edge, "[TF] edge", CaptureStore::kindTF)
              && cap.history.back().phaseDeg[0] == 180.0
              && cap.history.back().phaseDeg[1] == 180.0
              && std::isnan(cap.history.back().coherence[0]));
    cap.eraseHistory((int)cap.history.size() - 1);
    // Legacy settings: phase 720/Mag 60/Coh 1.5/inf migrate duoc,
    // validate khong lam hong ca settings.
    {
        auto* lo = new juce::DynamicObject();
        lo->setProperty("captureHistorySize", 1);
        lo->setProperty("histMag0", "60,-3,inf,");
        lo->setProperty("histHz0", "100,1000,10000,");
        lo->setProperty("histPhase0", "720,-180,0,");
        lo->setProperty("histCoh0", "1.5,0.9,inf,");
        lo->setProperty("histMeta0", "legacy");
        lo->setProperty("histVisible0", true);
        lo->setProperty("histKind0", CaptureStore::kindTF);
        lo->setProperty("histColour0", 0);
        lo->setProperty("histOffset0", 0.0);
        CaptureStore legacy; legacy.readFrom(juce::var(lo));
        juce::String lerr;
        check(juce::String::fromUTF8("Capture legacy 720/Mag60/Coh1.5/inf migrate, khong hong settings"),
              CaptureStore::validateFrameStrings("60,-3,inf,", "100,1000,10000,",
                  "720,-180,0,", "1.5,0.9,inf,", false, &lerr)
              && legacy.history.size() == 1
              && std::isnan(legacy.history[0].magDb[0])
              && legacy.history[0].phaseDeg[0] == 0.0
              && legacy.history[0].phaseDeg[1] == 180.0
              && std::isnan(legacy.history[0].coherence[0])
              && std::isnan(legacy.history[0].magDb[2]));
    }
    juce::String verr;
    check(juce::String::fromUTF8("Validate Capture toan NaN bi chan, -180 cu migrate"),
          !CaptureStore::validateFrameStrings("nan,nan,", "100,1000,",
              "0,0,", "0.9,0.9,", false, &verr)
          && CaptureStore::validateFrameStrings("-3,-3,", "100,1000,",
              "-180,0,", "0.9,0.9,", false, &verr) // -180 cu: migrate +180
          && CaptureStore::validateFrameStrings("-3,nan,", "100,1000,",
              "180,nan,", "0.9,nan,", false, &verr));
    // Xoa capture Spectrum khong dung capture TF con lai.
    back.eraseHistory(0);
    check(juce::String::fromUTF8("Xóa capture đúng loại, còn lại TF"),
          back.history.size() == 1 && back.kindAt(0) == CaptureStore::kindTF
              && back.indicesForView(false).empty());
    // Phien .szs v0630: round-trip giu ten/mau/loai/Phase/Coh pct;
    // file cu thieu DelayMs/Stamp van nap, file hong giu Data Bar cu.
    {
        CaptureStore szsBack;
        juce::String szsErr;
        cap.histDelayMs[1] = 5.46;
        cap.histMeta[1] = "TF;X\r\nY"; cap.histStamp[1] = "2026-12-28;16:30\r\n00";
        const auto szsText = cap.serializeSessionSzs();
        check(juce::String::fromUTF8("Phiên .szs v0630 round-trip Spectrum/TF"),
              szsText.startsWith("Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp")
              && szsBack.parseSessionSzs(szsText, &szsErr)
              && szsBack.history.size() == 2
              && szsBack.kindAt(0) == CaptureStore::kindSpectrum
              && szsBack.kindAt(1) == CaptureStore::kindTF
              && szsBack.colourAt(1) == cap.colourAt(1)
              && szsBack.history[1].phaseDeg[0] == 45.0
              && std::abs(szsBack.history[1].coherence[1] - 0.99) < 0.001
              && szsText.contains(";5.46;2026-12-28 16:30 00") && !szsText.contains("TF;X")
              && szsText.contains(";100,00;") && szsText.contains(";1000,00;")
              && szsText.contains("TF X Y #2;") && szsBack.histMeta[1] == "TF X Y"
              && std::abs(szsBack.histDelayMs[1] - 5.46) < 0.001
              && szsBack.histStamp[1] == "2026-12-28 16:30 00"
              && std::isnan(szsBack.histDelayMs[0])
              && szsBack.histStamp[0].isEmpty());
        const juce::String oldSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\n"
            "Cu #1;100,0;-3,00;2;45,00;90,0;1\r\n"
            "Cu #1;1000,0;0,00;2;0,00;99,0;1\r\n";
        check(juce::String::fromUTF8("Phiên .szs cũ thiếu Delay/Stamp vẫn nạp"),
              szsBack.parseSessionSzs(oldSzs, &szsErr)
              && szsBack.history.size() == 1
              && szsBack.histMeta[0] == "Cu"
              && szsBack.kindAt(0) == CaptureStore::kindTF
              && std::isnan(szsBack.histDelayMs[0])
              && szsBack.histStamp[0].isEmpty());
        const juce::String oldSpecSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp\r\n"
            "SpecCu #1;100,0;-30,00;0;0,00;0,0;;\r\n"
            "SpecCu #1;1000,0;-20,00;0;0,00;0,0;;\r\n";
        check(juce::String::fromUTF8("Phiên .szs Spectrum cũ Phase/Coh 0 TfMag trống giữ Spectrum"),
              szsBack.parseSessionSzs(oldSpecSzs, &szsErr)
              && szsBack.history.size() == 1
              && szsBack.kindAt(0) == CaptureStore::kindSpectrum);
        const juce::String noTfColSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct\r\n"
            "TfCu #1;100,0;-3,00;2;45,00;90,0\r\n"
            "TfCu #1;1000,0;0,00;2;0,00;99,0\r\n";
        check(juce::String::fromUTF8("Phiên .szs thiếu cột TfMag có Phase nhận TF"),
              szsBack.parseSessionSzs(noTfColSzs, &szsErr)
              && szsBack.history.size() == 1
              && szsBack.kindAt(0) == CaptureStore::kindTF);
        check(juce::String::fromUTF8("Phiên .szs hỏng giữ nguyên Data Bar"),
              !szsBack.parseSessionSzs("khong phai phien", &szsErr)
              && szsBack.history.size() == 1
              && szsBack.histMeta[0] == "TfCu"
              && szsErr.contains("1"));
        const juce::String mixedSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp\r\n"
            "Good #1;20,00;-3,00;2;45,00;90,0;1;999;2026-12-29 19:00:00\r\n"
            "Good #1;20,00;-3,00;2;45,00;90,0;1;999;2026-12-29 19:00:00\r\n"
            "Good #1;NaN;-3,00;2;45,00;90,0;1;;\r\n"
            "Good #1;100,00;Infinity;2;0,00;99,0;1;;\r\n"
            "dong hong khong co dau cham phay\r\n"
            "Good #1;1000,00;0,00;2;0,00;99,0;1;999;2026-12-29 19:00:00\r\n";
        check(juce::String::fromUTF8("Phiên .szs đếm skipped, DelayMs ngoài -100..100 thành NaN"),
              szsBack.parseSessionSzs(mixedSzs, &szsErr)
              && szsBack.history.size() == 1
              && szsBack.history[0].centerHz.size() == 2
              && szsBack.history[0].centerHz[0] == 20.0
              && szsBack.history[0].centerHz[1] == 1000.0
              && std::isnan(szsBack.histDelayMs[0])
              && szsErr.contains("4") && szsErr.contains("1"));
    }
    // Sweep dai 5000 diem + khoang trong NaN + offset/an: .szs khong cat.
    {
        CaptureStore big;
        TFFrame sweep;
        for (int i = 0; i < 5000; ++i) {
            sweep.centerHz.push_back(20.0 * std::pow(1000.0, i / 4999.0));
            sweep.magDb.push_back(i == 2500 ? nan : -3.0);
            sweep.phaseDeg.push_back(i == 2501 ? nan : 10.0);
            sweep.coherence.push_back(0.95);
        }
        sweep.valid = true;
        big.addToHistory(sweep, "[TF] Sweep dai", CaptureStore::kindTF,
                         2, 5.46, "2026-12-29 21:00:00");
        big.setOffset(0, 2.5); big.setVisible(0, false);
        CaptureStore bigBack; juce::String bigErr;
        const auto bigText = big.serializeSessionSzs();
        check(juce::String::fromUTF8("Sweep 5000 điểm .szs không cắt, giữ NaN/offset/ẩn"),
              bigBack.parseSessionSzs(bigText, &bigErr)
              && bigBack.history.size() == 1
              && bigBack.history[0].centerHz.size() == 5000
              && std::isnan(bigBack.history[0].magDb[2500])
              && std::isnan(bigBack.history[0].phaseDeg[2501])
              && bigBack.offsetAt(0) == 2.5 && !bigBack.histVisible[0]
              && bigErr.isEmpty());
        // Atomic + read-back + .bak ban cu.
        auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-selftest-"
                + juce::String(juce::Time::currentTimeMillis()) + ".szs");
        juce::String saveErr;
        const bool saved1 = big.saveSessionSzsAtomic(file, &saveErr);
        big.setOffset(0, 3.5);
        const bool saved2 = big.saveSessionSzsAtomic(file, &saveErr);
        CaptureStore fileBack;
        const bool loaded = fileBack.loadSessionSzsFile(file, &saveErr);
        auto bak = file.getSiblingFile(file.getFileName() + ".bak");
        check(juce::String::fromUTF8("Lưu Phiên atomic/read-back/.bak, nạp lại đúng"),
              saved1 && saved2 && loaded && bak.existsAsFile()
              && fileBack.history.size() == 1
              && fileBack.history[0].centerHz.size() == 5000
              && fileBack.offsetAt(0) == 3.5);
        file.deleteFile(); bak.deleteFile();
        // .trf them trace, sai loai giu nguyen; CSV round-trip + skipped.
        CaptureStore trf;
        juce::String trfErr;
        check(juce::String::fromUTF8("Trace .trf nạp thêm, .srf sai loại giữ nguyên"),
              trf.parseTraceFile(big.serializeTraceFile(0),
                                 CaptureStore::kindTF, &trfErr)
              && trf.history.size() == 1
              && trf.history[0].centerHz.size() == 5000
              && !trf.parseTraceFile(big.serializeTraceFile(0),
                                     CaptureStore::kindSpectrum, &trfErr)
              && trf.history.size() == 1);
        CaptureStore csvBack; juce::String csvErr;
        check(juce::String::fromUTF8("CSV trace round-trip giữ điểm/NaN"),
              csvBack.parseTraceCsv(big.serializeTraceCsv(0),
                                    CaptureStore::kindTF, &csvErr)
              && csvBack.history.size() == 1
              && csvBack.history[0].centerHz.size() == 5000
              && std::isnan(csvBack.history[0].magDb[2500]));
    }
    // BOM, so chat 1.2.3, Phase rieng, Delay khong Stamp, trace 1 diem.
    {
        CaptureStore odd; juce::String oddErr;
        juce::String bomText = juce::String::charToString((juce::juce_wchar)0xFEFF)
            + "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp\r\n"
            + "Odd #1;100,00;-3,00;2;45,00;;1;7,25;\r\n"
            + "Odd #1;1.2.3;-3,00;2;0,00;90,0;1;;\r\n"
            + "Odd #1;1000,00;0,00;2;;99,0;1;;\r\n";
        check(juce::String::fromUTF8(".szs BOM/số chặt/Phase riêng/Delay không Stamp"),
              odd.parseSessionSzs(bomText, &oddErr)
              && odd.history.size() == 1
              && odd.history[0].centerHz.size() == 2
              && odd.history[0].phaseDeg[0] == 45.0
              && std::isnan(odd.history[0].coherence[0])
              && std::isnan(odd.history[0].phaseDeg[1])
              && std::abs(odd.histDelayMs[0] - 7.25) < 0.001
              && oddErr.contains("1"));
        CaptureStore one; TFFrame single;
        single.centerHz = {1000.0}; single.magDb = {-3.0};
        single.phaseDeg = {0.0}; single.coherence = {0.9}; single.valid = true;
        one.addToHistory(single, "[TF] Mot diem", CaptureStore::kindTF);
        CaptureStore oneBack; juce::String oneErr;
        check(juce::String::fromUTF8("Trace 1 điểm .szs mở lại"),
              oneBack.parseSessionSzs(one.serializeSessionSzs(), &oneErr)
              && oneBack.history.size() == 1
              && oneBack.history[0].centerHz.size() == 1);
    }
    // Settings: historySize tran + trace hong dem skipped.
    {
        auto* so = new juce::DynamicObject();
        so->setProperty("captureHistorySize", 1e20);
        so->setProperty("sessionTraces", 2);
        so->setProperty("histMag0", "-3,0,");
        so->setProperty("histHz0", "100,1000,");
        so->setProperty("histPhase0", "0,0,");
        so->setProperty("histCoh0", "0.9,0.9,");
        so->setProperty("histMag1", "nan,nan,");
        so->setProperty("histHz1", "100,1000,");
        so->setProperty("histPhase1", "0,0,");
        so->setProperty("histCoh1", "0.9,0.9,");
        CaptureStore settings; settings.readFrom(juce::var(so));
        check(juce::String::fromUTF8("Settings Capture tràn số/trace hỏng đếm skipped"),
              settings.history.size() == 1 && settings.lastReadSkipped >= 1);
    }
    // Vong F: phien rong, .bak khoi phuc khi mat file chinh, UTF-16,
    // import nguyen tu/tran/kind, settings delay chuoi.
    {
        CaptureStore empty; juce::String eErr;
        CaptureStore emptyBack = cap;
        check(juce::String::fromUTF8("Phiên rỗng header nạp thành Data Bar rỗng"),
              emptyBack.parseSessionSzs(empty.serializeSessionSzs(), &eErr)
              && emptyBack.history.empty() && eErr.isEmpty());
        auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-f-"
                + juce::String(juce::Time::currentTimeMillis()));
        auto file = dir.getChildFile("phien.szs");
        juce::String fErr;
        const bool saved = cap.saveSessionSzsAtomic(file, &fErr);
        const bool savedAgain = cap.saveSessionSzsAtomic(file, &fErr);
        auto bak = file.getSiblingFile(file.getFileName() + ".bak");
        const bool bakOk = bak.existsAsFile();
        file.deleteFile();
        CaptureStore recovered;
        const bool recOk = recovered.loadSessionSzsFile(file, &fErr);
        check(juce::String::fromUTF8("Lưu durable tạo thư mục/.bak, mất file chính khôi phục .bak"),
              saved && savedAgain && bakOk && recOk
              && recovered.history.size() == cap.history.size()
              && fErr.contains(".bak"));
        // UTF-16LE BOM nhu PowerShell 5.1 Out-File.
        juce::MemoryBlock u16;
        const auto text = cap.serializeSessionSzs();
        u16.append("\xff\xfe", 2);
        for (auto c : text) {
            const auto unit = (juce::uint16)c;
            const unsigned char lo = (unsigned char)(unit & 0xff);
            const unsigned char hi = (unsigned char)(unit >> 8);
            u16.append(&lo, 1); u16.append(&hi, 1);
        }
        auto u16File = dir.getChildFile("phien-utf16.szs");
        CaptureStore u16Back;
        check(juce::String::fromUTF8("Phiên UTF-16LE BOM nạp được"),
              u16File.replaceWithData(u16.getData(), u16.getSize())
              && u16Back.loadSessionSzsFile(u16File, &fErr)
              && u16Back.history.size() == cap.history.size());
        u16File.deleteFile(); bak.deleteFile(); dir.deleteRecursively();
    }
    {
        CaptureStore imp; juce::String iErr;
        const auto twoTraces = cap.serializeSessionSzs(); // 2 trace
        check(juce::String::fromUTF8(".trf nhiều trace/kind sai bị chặn giữ nguyên"),
              !imp.parseTraceFile(twoTraces, CaptureStore::kindTF, &iErr)
              && imp.history.empty()
              && !imp.parseTraceCsv("# x\nHz,Magnitude_dB,Phase_deg,Coherence\n100,-3,0,0.9\n",
                                    7, &iErr)
              && imp.history.empty());
        TFFrame tooHigh; tooHigh.centerHz = {100.0, 200000.0};
        tooHigh.magDb = {-3.0, -3.0}; tooHigh.phaseDeg = {0.0, 0.0};
        tooHigh.coherence = {0.9, 0.9}; tooHigh.valid = true;
        check(juce::String::fromUTF8("Capture Hz trên 100000 bị chặn"),
              !imp.addToHistory(tooHigh, "cao", CaptureStore::kindTF));
        auto* so = new juce::DynamicObject();
        so->setProperty("captureHistorySize", 1);
        so->setProperty("histMag0", "-3,0,");
        so->setProperty("histHz0", "100,1000,");
        so->setProperty("histPhase0", "0,0,");
        so->setProperty("histCoh0", "0.9,0.9,");
        so->setProperty("histOffset0", "abc");
        so->setProperty("histDelayMs0", "abc");
        CaptureStore st; st.readFrom(juce::var(so));
        check(juce::String::fromUTF8("Settings offset/delay chuỗi không thành 0 giả"),
              st.history.size() == 1 && st.offsetAt(0) == 0.0
              && std::isnan(st.histDelayMs[0]) && st.lastReadSkipped >= 2);
        CaptureStore offOnly; juce::String oErr;
        const juce::String offText =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp;OffsetDb\r\n"
            "Off #1;100,00;-3,00;2;45,00;90,0;1;;;2,50\r\n"
            "Off #1;1000,00;0,00;2;0,00;99,0;1;;;2,50\r\n";
        check(juce::String::fromUTF8(".szs OffsetDb không Visible vẫn giữ offset"),
              offOnly.parseSessionSzs(offText, &oErr)
              && offOnly.history.size() == 1 && offOnly.offsetAt(0) == 2.5
              && offOnly.histVisible[0]);
    }

    // Vong G: CSV >32 khoi khong gop, CSV ';' thap phan phay,
    // settings Hz>100k/sessionTraces/visible chuoi, ten dieu khien,
    // metadata dong sau, kind sai, UTF-16 surrogate.
    {
        juce::String many;
        for (int i = 0; i < 33; ++i)
            many += "# T" + juce::String(i)
                + "\nHz,Magnitude_dB,Phase_deg,Coherence\n100,-3,0,0.9\n"
                + (i == 32 ? "200,-3,0,0.9\n" : "");
        CaptureStore csvMany; juce::String mErr;
        check(juce::String::fromUTF8("CSV 33 khối bỏ khối thừa, không gộp khối cuối"),
              csvMany.parseTraceCsv(many, CaptureStore::kindTF, &mErr)
              && csvMany.history.size() == 32
              && csvMany.history.back().centerHz.size() == 1
              && mErr.isNotEmpty());
        CaptureStore csvSemi; juce::String sErr;
        check(juce::String::fromUTF8("CSV Excel vi-VN ';' thập phân phẩy nạp được"),
              csvSemi.parseTraceCsv(
                  "# Semi\nHz;Magnitude_dB;Phase_deg;Coherence\n"
                  "100,00;-3,50;45,00;0,90\n1000,00;0,00;0,00;0,99\n",
                  CaptureStore::kindTF, &sErr)
              && csvSemi.history.size() == 1
              && csvSemi.history[0].magDb[0] == -3.5
              && csvSemi.history[0].phaseDeg[0] == 45.0);
        auto* go = new juce::DynamicObject();
        go->setProperty("sessionTraces", 2);
        go->setProperty("histMag0", "-3,0,");
        go->setProperty("histHz0", "100,200000,");
        go->setProperty("histPhase0", "0,0,");
        go->setProperty("histCoh0", "0.9,0.9,");
        go->setProperty("histMag1", "-3,0,");
        go->setProperty("histHz1", "100,1000,");
        go->setProperty("histPhase1", "0,0,");
        go->setProperty("histCoh1", "0.9,0.9,");
        go->setProperty("histVisible1", "false");
        CaptureStore gst; gst.readFrom(juce::var(go));
        check(juce::String::fromUTF8("Settings Hz>100k bỏ, sessionTraces dự phòng, visible chuỗi"),
              gst.history.size() == 1 && !gst.histVisible[0]
              && gst.lastReadSkipped >= 1);
        CaptureStore ctrl; TFFrame cf;
        cf.centerHz = {100.0, 1000.0}; cf.magDb = {-3.0, -3.0};
        cf.phaseDeg = {0.0, 0.0}; cf.coherence = {0.9, 0.9}; cf.valid = true;
        juce::String ctrlName = "A";
        ctrlName += juce::String::charToString((juce::juce_wchar)1);
        ctrlName += "B";
        ctrl.addToHistory(cf, ctrlName, CaptureStore::kindTF);
        check(juce::String::fromUTF8("Tên ký tự điều khiển sạch khi ghi .szs, kind sai bị chặn"),
              !ctrl.serializeSessionSzs().containsChar((juce::juce_wchar)1)
              && !ctrl.addToHistory(cf, "x", 7));
        CaptureStore meta; juce::String metaErr;
        const juce::String metaText =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp;OffsetDb;Visible\r\n"
            "Meta #1;100,00;-3,00;x;45,00;90,0;0;999;;hong;\r\n"
            "Meta #1;1000,00;0,00;3;0,00;99,0;0;7,25;;2,50;0\r\n";
        check(juce::String::fromUTF8(".szs metadata dòng đầu hỏng thử dòng sau, TfMag 0 là Spectrum"),
              meta.parseSessionSzs(metaText, &metaErr)
              && meta.history.size() == 1
              && meta.kindAt(0) == CaptureStore::kindSpectrum
              && meta.colourAt(0) == 3
              && std::abs(meta.histDelayMs[0] - 7.25) < 0.001
              && meta.offsetAt(0) == 2.5 && !meta.histVisible[0]);
        // UTF-16 cap surrogate (emoji trong ten) + surrogate le bi chan.
        auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-g-"
                + juce::String(juce::Time::currentTimeMillis()));
        dir.createDirectory();
        juce::String emojiText = cap.serializeSessionSzs();
        CaptureStore emojiStore; juce::String emojiErr;
        const juce::String emojiSzs =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\n"
            + juce::String::charToString((juce::juce_wchar)0x1F600)
            + " #1;100,00;-3,00;2;45,00;90,0;1\r\n";
        juce::MemoryBlock u16b; u16b.append("\xff\xfe", 2);
        for (auto c : emojiSzs) {
            if ((unsigned int)c > 0xFFFF) {
                const unsigned int v = (unsigned int)c - 0x10000;
                const unsigned int hiU = 0xD800 + (v >> 10);
                const unsigned int loU = 0xDC00 + (v & 0x3FF);
                const unsigned char b1 = (unsigned char)(hiU & 0xff);
                const unsigned char b2 = (unsigned char)(hiU >> 8);
                const unsigned char b3 = (unsigned char)(loU & 0xff);
                const unsigned char b4 = (unsigned char)(loU >> 8);
                u16b.append(&b1, 1); u16b.append(&b2, 1);
                u16b.append(&b3, 1); u16b.append(&b4, 1);
            } else {
                const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
                const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
                u16b.append(&lo, 1); u16b.append(&hi, 1);
            }
        }
        auto emojiFile = dir.getChildFile("emoji.szs");
        const bool emojiOk = emojiFile.replaceWithData(u16b.getData(), u16b.getSize())
            && emojiStore.loadSessionSzsFile(emojiFile, &emojiErr)
            && emojiStore.history.size() == 1
            && emojiStore.histMeta[0].containsChar((juce::juce_wchar)0x1F600);
        juce::MemoryBlock lone; lone.append("\xff\xfe\x00\xd8", 4);
        auto loneFile = dir.getChildFile("lone.szs");
        CaptureStore loneStore = cap;
        const bool loneRejected = loneFile.replaceWithData(lone.getData(), lone.getSize())
            && !loneStore.loadSessionSzsFile(loneFile, &emojiErr)
            && loneStore.history.size() == cap.history.size();
        check(juce::String::fromUTF8("UTF-16 ghép surrogate, surrogate lẻ bị chặn giữ Data Bar"),
              emojiOk && loneRejected);
        dir.deleteRecursively();
    }

    // Vong H: metadata doc lap, TfMag mau thuan, CSV header/khoi,
    // settings fallback/phan so, save chan Hz hong giu file cu,
    // Mag ngoai dai ghi o trong giu diem, tran 32 day cu nhat.
    {
        CaptureStore metaH; juce::String metaHErr;
        const juce::String metaHText =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp;OffsetDb;Visible\r\n"
            "MetaH #1;100,00;-3,00;2;45,00;90,0;0;;;;1\r\n"
            "MetaH #1;1000,00;0,00;2;0,00;99,0;1;;;2,50;0\r\n";
        check(juce::String::fromUTF8(".szs Offset/Visible dòng sau, TfMag 0 rồi 1 giữ Spectrum"),
              metaH.parseSessionSzs(metaHText, &metaHErr)
              && metaH.history.size() == 1
              && metaH.kindAt(0) == CaptureStore::kindSpectrum
              && metaH.offsetAt(0) == 2.5 && metaH.histVisible[0]
              && metaHErr.isNotEmpty());
        CaptureStore csvH; juce::String csvHErr;
        check(juce::String::fromUTF8("CSV header trước # tên một khối, header sau dữ liệu tách khối"),
              csvH.parseTraceCsv(
                  "Hz,Magnitude_dB,Phase_deg,Coherence\n# Mot\n"
                  "100,-3,0,0.9\nHz,Magnitude_dB,Phase_deg,Coherence\n"
                  "200,-3,0,0.9\n",
                  CaptureStore::kindTF, &csvHErr)
              && csvH.history.size() == 2
              && csvH.histMeta[0] == "Mot"
              && csvH.history[0].centerHz[0] == 100.0
              && csvH.history[1].centerHz[0] == 200.0);
        auto* ho = new juce::DynamicObject();
        ho->setProperty("captureHistorySize", "hong");
        ho->setProperty("sessionTraces", 1);
        ho->setProperty("histMag0", "-3,0,");
        ho->setProperty("histHz0", "100,1000,");
        ho->setProperty("histPhase0", "0,0,");
        ho->setProperty("histCoh0", "0.9,0.9,");
        ho->setProperty("histKind0", 0.5);
        ho->setProperty("histColour0", 2.5);
        ho->setProperty("histVisible0", 0.5);
        CaptureStore hst; hst.readFrom(juce::var(ho));
        check(juce::String::fromUTF8("Settings historySize hỏng dùng sessionTraces, kind/màu/visible phân số không đoán"),
              hst.history.size() == 1
              && hst.kindAt(0) == CaptureStore::kindTF
              && hst.colourAt(0) == 0 && hst.histVisible[0]
              && hst.lastReadSkipped >= 3);
        CaptureStore badHz = cap;
        badHz.history[0].centerHz = {1000.0, 100.0, 10000.0};
        auto dirH = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-h-"
                + juce::String(juce::Time::currentTimeMillis()));
        auto fileH = dirH.getChildFile("phien.szs");
        juce::String hErr;
        const bool goodSaved = cap.saveSessionSzsAtomic(fileH, &hErr);
        const bool badRejected = !badHz.saveSessionSzsAtomic(fileH, &hErr);
        CaptureStore keptH;
        check(juce::String::fromUTF8("Lưu Phiên Hz không tăng dần bị chặn, file cũ giữ nguyên"),
              goodSaved && badRejected
              && keptH.loadSessionSzsFile(fileH, &hErr)
              && keptH.history.size() == cap.history.size());
        dirH.deleteRecursively();
        CaptureStore magOut; TFFrame mf;
        mf.centerHz = {100.0, 1000.0}; mf.magDb = {60.0, -3.0};
        mf.phaseDeg = {0.0, 0.0}; mf.coherence = {0.9, 0.9};
        mf.valid = true;
        magOut.history.push_back(mf); magOut.syncParallel();
        CaptureStore magBack; juce::String magErr;
        check(juce::String::fromUTF8("Mag ngoài dải ghi ô trống .szs/CSV giữ điểm"),
              magBack.parseSessionSzs(magOut.serializeSessionSzs(), &magErr)
              && magBack.history.size() == 1
              && magBack.history[0].centerHz.size() == 2
              && std::isnan(magBack.history[0].magDb[0])
              && !magOut.serializeTraceCsv(0).contains("60.000"));
        CaptureStore manyH;
        for (int i = 0; i < 33; ++i) {
            TFFrame f; f.centerHz = {100.0}; f.magDb = {-3.0};
            f.phaseDeg = {0.0}; f.coherence = {0.9}; f.valid = true;
            manyH.history.push_back(f);
            manyH.histMeta.push_back("T" + juce::String(i));
        }
        manyH.syncParallel();
        check(juce::String::fromUTF8("syncParallel quá 32 đẩy trace cũ nhất"),
              manyH.history.size() == 32 && manyH.histMeta[0] == "T1"
              && manyH.histMeta.back() == "T32");
    }
    // Vong I: ten sach rong ve mac dinh, Hz sat nhau giu diem,
    // mau chat, syncParallel sanitize, settings dem phan so/meta
    // so, splitCsv token rong giu vi tri, CSV header cach/quote,
    // .bak khong leo .bak.bak.
    {
        CaptureStore nameI; TFFrame nf;
        nf.centerHz = {100.0, 100.001, 100.004, 1000.0};
        nf.magDb = {-3.0, -3.0, -3.0, -3.0};
        nf.phaseDeg = {0.0, 0.0, 0.0, 0.0};
        nf.coherence = {0.9, 0.9, 0.9, 0.9}; nf.valid = true;
        nameI.addToHistory(nf, ";;;,,,", CaptureStore::kindTF);
        CaptureStore nameBack; juce::String nameErr;
        check(juce::String::fromUTF8("Tên toàn dấu phân cách về mặc định, Hz sát nhau .szs giữ đủ điểm"),
              nameBack.parseSessionSzs(nameI.serializeSessionSzs(), &nameErr)
              && nameBack.history.size() == 1
              && nameBack.history[0].centerHz.size() == 4
              && nameBack.histMeta[0] == "[TF] Capture");
        CaptureStore colourI; juce::String colourErr;
        const juce::String colourText =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\n"
            "Mau #1;100,00;-3,00;1.0;45,00;90,0;1\r\n"
            "Mau #1;1000,00;0,00;8;0,00;99,0;1\r\n"
            "Mau #1;10000,00;0,00;3;0,00;99,0;1\r\n";
        check(juce::String::fromUTF8(".szs màu 1.0/8 không đoán modulo, dòng sau hợp lệ thắng"),
              colourI.parseSessionSzs(colourText, &colourErr)
              && colourI.history.size() == 1 && colourI.colourAt(0) == 3
              && colourErr.contains("1"));
        CaptureStore syncI; syncI.history.push_back(nf);
        syncI.histKind.push_back(7); syncI.histColour.push_back(99);
        syncI.histOffset.push_back(inf); syncI.histDelayMs.push_back(999.0);
        juce::String ctrlMeta = "A";
        ctrlMeta += juce::String::charToString((juce::juce_wchar)2);
        ctrlMeta += "B";
        syncI.histMeta.push_back(ctrlMeta);
        syncI.syncParallel();
        check(juce::String::fromUTF8("syncParallel sanitize kind/màu/offset/delay/tên gắn thẳng"),
              syncI.kindAt(0) == CaptureStore::kindTF
              && syncI.colourAt(0) == 3 && syncI.offsetAt(0) == 0.0
              && std::isnan(syncI.histDelayMs[0])
              && syncI.histMeta[0] == "A B");
        auto* io = new juce::DynamicObject();
        io->setProperty("captureHistorySize", 1.5);
        io->setProperty("sessionTraces", 1);
        io->setProperty("histMag0", "-3,,0,");
        io->setProperty("histHz0", "100,1000,10000,");
        io->setProperty("histPhase0", "0,0,0,");
        io->setProperty("histCoh0", "0.9,0.9,0.9,");
        io->setProperty("histMeta0", 12345);
        CaptureStore ist; ist.readFrom(juce::var(io));
        check(juce::String::fromUTF8("Settings đếm phân số dùng dự phòng, meta số không thành tên, token rỗng giữ vị trí"),
              ist.history.size() == 1
              && ist.history[0].magDb.size() == 3
              && std::isnan(ist.history[0].magDb[1])
              && ist.histMeta[0].isEmpty()
              && ist.lastReadSkipped >= 1);
        CaptureStore csvI; juce::String csvIErr;
        check(juce::String::fromUTF8("CSV header có cách + số/tên trong ngoặc kép nạp được"),
              csvI.parseTraceCsv(
                  "# \"Ten CSV\"\nHz , Magnitude_dB , Phase_deg , Coherence\n"
                  "\"100\",\"-3\",\"45\",\"0.9\"\n"
                  "1000,0,0,0.99\n",
                  CaptureStore::kindTF, &csvIErr)
              && csvI.history.size() == 1
              && csvI.histMeta[0] == "Ten CSV"
              && csvI.history[0].magDb[0] == -3.0);
        auto dirI = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-i-"
                + juce::String(juce::Time::currentTimeMillis()));
        dirI.createDirectory();
        auto bakFile = dirI.getChildFile("phien.szs.bak");
        auto bakBak = dirI.getChildFile("phien.szs.bak.bak");
        juce::String bakErr;
        const auto bakText = cap.serializeSessionSzs().toUTF8();
        const bool bakBakWritten = bakBak.replaceWithData(
            bakText.getAddress(), bakText.sizeInBytes() - 1);
        CaptureStore bakStore = cap;
        check(juce::String::fromUTF8("Mở .bak thiếu không leo thang .bak.bak giữ Data Bar"),
              bakBakWritten
              && !bakStore.loadSessionSzsFile(bakFile, &bakErr)
              && bakStore.history.size() == cap.history.size());
        dirI.deleteRecursively();
    }
    // Vong J: C1/bidi ten, settings Hz sat nhau, Phase/Coh hong
    // dem mot lan, luu qua symlink, mo thu muc bao loi.
    {
        CaptureStore jStore; TFFrame jf;
        jf.centerHz = {100.0, 100.001, 100.004, 1000.0};
        jf.magDb = {-3.0, -3.0, -3.0, -3.0};
        jf.phaseDeg = {0.0, 0.0, 0.0, 0.0};
        jf.coherence = {0.9, 0.9, 0.9, 0.9}; jf.valid = true;
        juce::String badName = "A";
        badName += juce::String::charToString((juce::juce_wchar)0x85);
        badName += "B";
        badName += juce::String::charToString((juce::juce_wchar)0x202E);
        badName += "C";
        jStore.addToHistory(jf, badName, CaptureStore::kindTF);
        auto* jo = new juce::DynamicObject();
        jStore.writeTo(*jo);
        CaptureStore jBack; jBack.readFrom(juce::var(jo));
        check(juce::String::fromUTF8("Tên C1/bidi sạch, settings Hz sát nhau nạp lại đủ điểm"),
              jStore.histMeta[0] == "A B C"
              && jBack.history.size() == 1
              && jBack.history[0].centerHz.size() == 4);
        CaptureStore badField; juce::String badErr;
        const juce::String badText =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\n"
            "X #1;100,00;-3,00;1;hong;999;1\r\n"
            "X #1;1000,00;0,00;1;hong;999;1\r\n"
            "X #1;10000,00;0,00;1;hong;999;1\r\n";
        check(juce::String::fromUTF8(".szs Phase/Coh hỏng đếm một lần/trace/trường"),
              badField.parseSessionSzs(badText, &badErr)
              && badErr.contains("2 trường hỏng"));
        auto dirJ = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-j-"
                + juce::String(juce::Time::currentTimeMillis()));
        dirJ.createDirectory();
        auto targetJ = dirJ.getChildFile("dich.szs");
        auto linkJ = dirJ.getChildFile("link.szs");
        juce::String jErr;
        // JUCE: dich.createSymbolicLink(linkCanTao, ghiDe) -
        // goi nguoc link.createSymbolicLink(dich) tao link
        // nguoc chieu (CI286 capture 3 FAIL, fixture sai thu tu).
        const bool linkOk = targetJ.createSymbolicLink(linkJ, true);
        CaptureStore dirStore = cap;
        check(juce::String::fromUTF8("Lưu qua symlink ghi vào đích link còn nguyên, mở thư mục báo lỗi giữ Data Bar"),
              linkOk && cap.saveSessionSzsAtomic(linkJ, &jErr)
              && linkJ.isSymbolicLink() && targetJ.existsAsFile()
              && !dirStore.loadSessionSzsFile(dirJ, &jErr)
              && dirStore.history.size() == cap.history.size());
        dirJ.deleteRecursively();
    }

    // Vong K: Hz lam tron trung nhau, chuoi symlink + .bak canh
    // dich that, CSV Phase/Coh hong dem mot lan/khoi.
    {
        CaptureStore kStore; TFFrame kf;
        kf.centerHz = {100.009, 100.010, 100.0100001, 1000.0};
        kf.magDb = {-3.0, -3.0, -3.0, -3.0};
        kf.phaseDeg = {0.0, 0.0, 0.0, 0.0};
        kf.coherence = {0.9, 0.9, 0.9, 0.9}; kf.valid = true;
        kStore.addToHistory(kf, "K", CaptureStore::kindTF);
        CaptureStore kBack; juce::String kErr;
        auto* ko = new juce::DynamicObject();
        kStore.writeTo(*ko);
        CaptureStore kSet; kSet.readFrom(juce::var(ko));
        CaptureStore kCsv; juce::String kCsvErr;
        check(juce::String::fromUTF8("Hz sát nhau .szs/settings/CSV nạp lại đủ điểm không trùng làm tròn"),
              kBack.parseSessionSzs(kStore.serializeSessionSzs(), &kErr)
              && kBack.history.size() == 1
              && kBack.history[0].centerHz.size() == 4
              && kSet.history.size() == 1
              && kSet.history[0].centerHz.size() == 4
              && kCsv.parseTraceCsv(kStore.serializeTraceCsv(0),
                                    CaptureStore::kindTF, &kCsvErr)
              && kCsv.history.size() == 1
              && kCsv.history[0].centerHz.size() == 4);
        CaptureStore csvBad; juce::String csvBadErr;
        check(juce::String::fromUTF8("CSV Phase/Coh hỏng đếm một lần/khối/trường"),
              csvBad.parseTraceCsv(
                  "# X\nHz,Magnitude_dB,Phase_deg,Coherence\n"
                  "100,-3,hong,999\n1000,0,hong,999\n10000,0,hong,999\n",
                  CaptureStore::kindTF, &csvBadErr)
              && csvBadErr.contains("2 dòng"));
        auto dirK = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-k-"
                + juce::String(juce::Time::currentTimeMillis()));
        dirK.createDirectory();
        auto targetK = dirK.getChildFile("dich.szs");
        auto midK = dirK.getChildFile("giua.szs");
        auto linkK = dirK.getChildFile("link.szs");
        juce::String kFileErr;
        const bool chainOk = targetK.createSymbolicLink(midK, true)
            && midK.createSymbolicLink(linkK, true);
        CaptureStore kLoad;
        check(juce::String::fromUTF8("Chuỗi symlink lưu vào đích cuối, .bak cạnh đích, nạp qua link đủ trace"),
              chainOk && cap.saveSessionSzsAtomic(linkK, &kFileErr)
              && linkK.isSymbolicLink() && midK.isSymbolicLink()
              && targetK.existsAsFile()
              && cap.saveSessionSzsAtomic(linkK, &kFileErr)
              && dirK.getChildFile("dich.szs.bak").existsAsFile()
              && kLoad.loadSessionSzsFile(linkK, &kFileErr)
              && kLoad.history.size() == cap.history.size());
        dirK.deleteRecursively();
    }
    // Vong L: ten zero-width/tach dong sach, symlink to tien xa,
    // .bak hardlink chan luu, truong so khong lo bi tu choi.
    {
        CaptureStore lStore; TFFrame lf;
        lf.centerHz = {100.0, 1000.0}; lf.magDb = {-3.0, -3.0};
        lf.phaseDeg = {0.0, 0.0}; lf.coherence = {0.9, 0.9};
        lf.valid = true;
        juce::String zwName = "A";
        zwName += juce::String::charToString((juce::juce_wchar)0x200B);
        zwName += "B";
        zwName += juce::String::charToString((juce::juce_wchar)0x2028);
        zwName += "C";
        lStore.addToHistory(lf, zwName, CaptureStore::kindTF);
        CaptureStore lBack; juce::String lErr;
        juce::String hugeNum;
        for (int i = 0; i < 200; ++i) hugeNum += "1";
        CaptureStore hugeStore; juce::String hugeErr;
        check(juce::String::fromUTF8("Tên zero-width/tách dòng sạch, trường số khổng lồ bị từ chối"),
              lStore.histMeta[0] == "A B C"
              && lBack.parseSessionSzs(lStore.serializeSessionSzs(), &lErr)
              && lBack.histMeta[0] == "A B C"
              && !hugeStore.parseSessionSzs(
                     "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\n"
                     "X #1;" + hugeNum + ";-3,00;1;0,00;90,0;1\r\n",
                     &hugeErr));
        auto dirL = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-l-"
                + juce::String(juce::Time::currentTimeMillis()));
        auto realSub = dirL.getChildFile("that").getChildFile("sub");
        realSub.createDirectory();
        auto linkDir = dirL.getChildFile("linkdir");
        juce::String lFileErr;
        const bool ancOk = dirL.getChildFile("that")
            .createSymbolicLink(linkDir, true);
        auto viaAncestor = linkDir.getChildFile("sub")
                               .getChildFile("phien.szs");
        CaptureStore lLoad;
        check(juce::String::fromUTF8("Symlink tổ tiên xa lưu/.bak cạnh đích thật, nạp qua đường link đủ trace"),
              ancOk && cap.saveSessionSzsAtomic(viaAncestor, &lFileErr)
              && realSub.getChildFile("phien.szs").existsAsFile()
              && cap.saveSessionSzsAtomic(viaAncestor, &lFileErr)
              && realSub.getChildFile("phien.szs.bak").existsAsFile()
              && lLoad.loadSessionSzsFile(viaAncestor, &lFileErr)
              && lLoad.history.size() == cap.history.size());
#if !defined(_WIN32)
        auto hardDest = dirL.getChildFile("hard.szs");
        const bool hardSaved = cap.saveSessionSzsAtomic(hardDest, &lFileErr);
        const auto hardBak = dirL.getChildFile("hard.szs.bak");
        const bool hardLinked = hardSaved
            && ::link(hardDest.getFullPathName().toUTF8().getAddress(),
                      hardBak.getFullPathName().toUTF8().getAddress()) == 0;
        check(juce::String::fromUTF8(".bak hardlink trùng đích bị chặn lưu giữ file cũ"),
              hardLinked
              && !cap.saveSessionSzsAtomic(hardDest, &lFileErr)
              && hardDest.existsAsFile() && hardBak.existsAsFile());
#endif
        dirL.deleteRecursively();
    }
    // Vong M: format vo hinh con sot, khoa duong dan chuan hoa,
    // tran quet ten/splitCsv, header CSV ngoac kep, chuoi link
    // dai, link toi .bak thieu khong leo .bak.bak, phien khong
    // lo chan truoc serialize.
    {
        CaptureStore mStore; TFFrame mf;
        mf.centerHz = {100.0, 1000.0}; mf.magDb = {-3.0, -3.0};
        mf.phaseDeg = {0.0, 0.0}; mf.coherence = {0.9, 0.9};
        mf.valid = true;
        juce::String fmtName;
        const unsigned int fmtChars[] = {0x00AD, 0x061C, 0x180E,
                                         0x206A, 0xFFF9};
        const char* fmtLetters = "ABCDEF";
        for (int i = 0; i < 6; ++i) {
            fmtName += juce::String::charToString(
                (juce::juce_wchar) fmtLetters[i]);
            if (i < 5)
                fmtName += juce::String::charToString(
                    (juce::juce_wchar) fmtChars[i]);
        }
        mStore.addToHistory(mf, fmtName, CaptureStore::kindTF);
        juce::String spacesName;
        for (int i = 0; i < 9000; ++i) spacesName += " ";
        spacesName += "X";
        CaptureStore spaceStore;
        spaceStore.addToHistory(mf, spacesName, CaptureStore::kindTF);
        const auto hugeCsv = CaptureStore::splitCsv(
            juce::String(std::string(4 * 1024 * 1024 + 1, '1')));
        CaptureStore csvStore; juce::String csvErr;
        check(juce::String::fromUTF8("Format vô hình sạch, trần quét tên/splitCsv, header CSV ngoặc kép nạp đúng"),
              mStore.histMeta[0] == "A B C D E F"
              && spaceStore.histMeta[0].isEmpty()
              && hugeCsv.size() == 65537
              && csvStore.parseTraceCsv(
                     "\"Hz\",\"Magnitude_dB\",\"Phase_deg\",\"Coherence\"\n"
                     "100,-3,0,0.9\n1000,-3,0,0.9\n",
                     CaptureStore::kindTF, &csvErr)
              && csvStore.history.size() == 1 && csvErr.isEmpty());
        auto dirM = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-m-"
                + juce::String(juce::Time::currentTimeMillis()));
        auto subM = dirM.getChildFile("sub");
        subM.createDirectory();
        juce::String mErr;
        auto viaDots = subM.getChildFile("..").getChildFile("phien.szs");
        CaptureStore mLoad;
        check(juce::String::fromUTF8("Lưu qua đường .././ .bak cạnh đích thật, nạp lại đủ trace"),
              cap.saveSessionSzsAtomic(viaDots, &mErr)
              && cap.saveSessionSzsAtomic(viaDots, &mErr)
              && dirM.getChildFile("phien.szs").existsAsFile()
              && dirM.getChildFile("phien.szs.bak").existsAsFile()
              && mLoad.loadSessionSzsFile(
                     dirM.getChildFile(".").getChildFile("phien.szs"),
                     &mErr)
              && mLoad.history.size() == cap.history.size());
#if !defined(_WIN32)
        auto realM = dirM.getChildFile("that.szs");
        bool chainOk = cap.saveSessionSzsAtomic(realM, &mErr);
        auto prevM = realM;
        for (int i = 11; i >= 0 && chainOk; --i) {
            auto linkM = dirM.getChildFile("link" + juce::String(i) + ".szs");
            chainOk = prevM.createSymbolicLink(linkM, true);
            prevM = linkM;
        }
        CaptureStore chainLoad;
        check(juce::String::fromUTF8("Chuỗi 12 symlink lưu/nạp vào đích cuối, link còn nguyên"),
              chainOk && cap.saveSessionSzsAtomic(prevM, &mErr)
              && prevM.isSymbolicLink()
              && dirM.getChildFile("that.szs.bak").existsAsFile()
              && chainLoad.loadSessionSzsFile(prevM, &mErr)
              && chainLoad.history.size() == cap.history.size());
        auto bakBak = dirM.getChildFile("gone.szs.bak.bak");
        const bool bakBakSaved = cap.saveSessionSzsAtomic(bakBak, &mErr);
        auto linkBak = dirM.getChildFile("link.szs");
        const bool linkBakOk = bakBakSaved
            && dirM.getChildFile("gone.szs.bak")
                   .createSymbolicLink(linkBak, true);
        CaptureStore bakLoad; juce::String bakErr;
        check(juce::String::fromUTF8("Link tới .bak thiếu không leo thang .bak.bak"),
              linkBakOk && !bakLoad.loadSessionSzsFile(linkBak, &bakErr)
              && bakLoad.history.empty());
#endif
        CaptureStore bigStore;
        TFFrame big;
        big.centerHz.resize(65536); big.magDb.assign(65536, -3.0);
        big.phaseDeg.assign(65536, 0.0);
        big.coherence.assign(65536, 0.9);
        for (size_t i = 0; i < big.centerHz.size(); ++i)
            big.centerHz[i] = 20.0 + (double) i;
        big.valid = true;
        juce::String bigName;
        for (int i = 0; i < 256; ++i) bigName += "A";
        for (int i = 0; i < 10; ++i)
            bigStore.addToHistory(big, bigName, CaptureStore::kindTF);
        auto bigDest = dirM.getChildFile("big.szs");
        juce::String bigErr;
        check(juce::String::fromUTF8("Phiên khổng lồ chặn trước serialize, không tạo file đích"),
              bigStore.history.size() == 10
              && !bigStore.saveSessionSzsAtomic(bigDest, &bigErr)
              && bigErr.contains("64 MB") && !bigDest.existsAsFile());
        dirM.deleteRecursively();
    }
    // Vong N: format vo hinh Main M, so Unicode, CSV ngoac kep
    // chua dau phan cach, tran dau phay splitCsv, UTF-16 tag.
    {
        CaptureStore nStore; TFFrame nf;
        nf.centerHz = {100.0, 1000.0}; nf.magDb = {-3.0, -3.0};
        nf.phaseDeg = {0.0, 0.0}; nf.coherence = {0.9, 0.9};
        nf.valid = true;
        juce::String nName;
        const unsigned int nFmt[] = {0x034F, 0x2800, 0x1BCA0,
                                     0xE0001, 0x3164};
        const char* nLetters = "ABCDEF";
        for (int i = 0; i < 6; ++i) {
            nName += juce::String::charToString(
                (juce::juce_wchar) nLetters[i]);
            if (i < 5)
                nName += juce::String::charToString(
                    (juce::juce_wchar) nFmt[i]);
        }
        nStore.addToHistory(nf, nName, CaptureStore::kindTF);
        CaptureStore nCsv; juce::String nErr;
        const juce::String minus =
            juce::String::charToString((juce::juce_wchar)0x2212);
        const bool csvOk = nCsv.parseTraceCsv(
            "# \"Ten \"\"CSV\"\"\"\n"
            "\"Hz\";\"Magnitude_dB\";\"Phase_deg\";\"Coherence\"\n"
            "\"100,5\";\"" + minus + "3,5\";\"0\";\"0,9\"\n"
            "\"1000\";\"" + minus + "3\";\"0\";\"0,9\"\n",
            CaptureStore::kindTF, &nErr);
        const auto manyCommas = CaptureStore::splitCsv(
            juce::String(std::string(70000, ',')));
        check(juce::String::fromUTF8("Format Main M sạch, CSV ngoặc kép thập phân phẩy + dấu trừ Unicode nạp đúng, trần dấu phẩy"),
              nStore.histMeta[0] == "A B C D E F"
              && csvOk && nCsv.history.size() == 1
              && nCsv.histMeta[0] == "Ten \"CSV\""
              && std::abs(nCsv.history[0].centerHz[0] - 100.5) < 1e-9
              && std::abs(nCsv.history[0].magDb[0] + 3.5) < 1e-9
              && manyCommas.size() == 65537);
        auto dirN = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-n-"
                + juce::String(juce::Time::currentTimeMillis()));
        dirN.createDirectory();
        // UTF-16LE chua tag U+E0001 (cap surrogate DB40 DC01)
        // trong ten trace: decode chan, giu Data Bar cu.
        juce::MemoryBlock tag; tag.append("\xff\xfe", 2);
        const juce::String tagHead =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\nA";
        for (auto c : tagHead) {
            const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
            const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
            tag.append(&lo, 1); tag.append(&hi, 1);
        }
        tag.append("\x40\xdb\x01\xdc", 4);
        const juce::String tagTail = " #1;100,00;-3,00;2;0,00;90,0;1\r\n";
        for (auto c : tagTail) {
            const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
            const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
            tag.append(&lo, 1); tag.append(&hi, 1);
        }
        auto tagFile = dirN.getChildFile("tag.szs");
        CaptureStore tagStore = cap; juce::String tagErr;
        check(juce::String::fromUTF8("UTF-16 tag vô hình bị chặn giữ Data Bar"),
              tagFile.replaceWithData(tag.getData(), tag.getSize())
              && !tagStore.loadSessionSzsFile(tagFile, &tagErr)
              && tagStore.history.size() == cap.history.size());
        dirN.deleteRecursively();
    }
    // Vong O: format/VS/noncharacter + khoang trang Unicode,
    // CSV dau phay co ';' trong ngoac kep, header dem Unicode,
    // so .szs nhom nghin vi-VN, UTF-16 VS astral.
    {
        CaptureStore oStore; TFFrame of;
        of.centerHz = {100.0, 1000.0}; of.magDb = {-3.0, -3.0};
        of.phaseDeg = {0.0, 0.0}; of.coherence = {0.9, 0.9};
        of.valid = true;
        juce::String oName;
        const unsigned int oFmt[] = {0xFE0F, 0x115F, 0xFFFC,
                                     0xFDD0, 0x00A0, 0x3000};
        const char* oLetters = "ABCDEFG";
        for (int i = 0; i < 7; ++i) {
            oName += juce::String::charToString(
                (juce::juce_wchar) oLetters[i]);
            if (i < 6)
                oName += juce::String::charToString(
                    (juce::juce_wchar) oFmt[i]);
        }
        oStore.addToHistory(of, oName, CaptureStore::kindTF);
        const auto ideo =
            juce::String::charToString((juce::juce_wchar)0x3000);
        const auto nbsp =
            juce::String::charToString((juce::juce_wchar)0x00A0);
        const auto vs =
            juce::String::charToString((juce::juce_wchar)0xFE0F);
        CaptureStore oCsv; juce::String oErr;
        const bool oCsvOk = oCsv.parseTraceCsv(
            ideo + "\"Hz\",\"Magnitude_dB\",\"Phase_deg\",\"Coherence\"\n"
            + nbsp + "\"100\",\"-3\",\"0\",\"0.9\",\"note;still\"\n"
            "1000,-3,0,0.9\n",
            CaptureStore::kindTF, &oErr);
        const auto oNums = CaptureStore::splitCsv(
            "1" + ideo + "," + vs + "-2,");
        CaptureStore oSzs; juce::String oSzsErr;
        const bool oSzsOk = oSzs.parseSessionSzs(
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\n"
            "X #1;1.000,5;-3,5;2;0,00;90,0;1\r\n"
            "X #1;2.000,5;-3,5;2;0,00;90,0;1\r\n",
            &oSzsErr);
        check(juce::String::fromUTF8("Format/VS/khoảng trắng Unicode sạch, CSV ';' trong ngoặc + header đệm Unicode, số nhóm nghìn .szs nạp đúng"),
              oStore.histMeta[0] == "A B C D E F G"
              && oCsvOk && oCsv.history.size() == 1
              && oCsv.history[0].centerHz.size() == 2
              && std::abs(oCsv.history[0].centerHz[0] - 100.0) < 1e-9
              && std::abs(oCsv.history[0].magDb[0] + 3.0) < 1e-9
              && oNums.size() == 2 && oNums[0] == 1.0 && oNums[1] == -2.0
              && oSzsOk && oSzs.history.size() == 1
              && std::abs(oSzs.history[0].centerHz[0] - 1000.5) < 1e-9);
        auto dirO = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-o-"
                + juce::String(juce::Time::currentTimeMillis()));
        dirO.createDirectory();
        // UTF-16LE chua variation selector U+E0100 (DB40 DD00).
        juce::MemoryBlock vsBytes; vsBytes.append("\xff\xfe", 2);
        const juce::String vsHead =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\nA";
        for (auto c : vsHead) {
            const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
            const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
            vsBytes.append(&lo, 1); vsBytes.append(&hi, 1);
        }
        vsBytes.append("\x40\xdb\x00\xdd", 4);
        const juce::String vsTail = " #1;100,00;-3,00;2;0,00;90,0;1\r\n";
        for (auto c : vsTail) {
            const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
            const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
            vsBytes.append(&lo, 1); vsBytes.append(&hi, 1);
        }
        auto vsFile = dirO.getChildFile("vs.szs");
        CaptureStore vsStore = cap; juce::String vsErr;
        check(juce::String::fromUTF8("UTF-16 variation selector astral bị chặn giữ Data Bar"),
              vsFile.replaceWithData(vsBytes.getData(), vsBytes.getSize())
              && !vsStore.loadSessionSzsFile(vsFile, &vsErr)
              && vsStore.history.size() == cap.history.size());
        dirO.deleteRecursively();
    }
    // Vong P: format Mongolian VS/U+2065/specials, dau to hop
    // mo coi sach, tieng Viet phan ra giu, cat tran khong tach
    // cum, so chua format/dau to hop, UTF-16 specials chan.
    {
        CaptureStore pStore; TFFrame pf;
        pf.centerHz = {100.0, 1000.0}; pf.magDb = {-3.0, -3.0};
        pf.phaseDeg = {0.0, 0.0}; pf.coherence = {0.9, 0.9};
        pf.valid = true;
        auto chr = [](unsigned int u) {
            return juce::String::charToString((juce::juce_wchar)u);
        };
        // Mo coi dau + sau trang; e + U+0301 phan ra giu nguyen.
        pStore.addToHistory(pf,
            chr(0x0301) + "A" + chr(0x180B) + "B" + chr(0x2065)
                + "C" + chr(0xFFF0) + "D " + chr(0x0300)
                + "e" + chr(0x0301),
            CaptureStore::kindTF);
        CaptureStore pCsv; juce::String pErr;
        const bool pCsvOk = pCsv.parseTraceCsv(
            "# " + chr(0x0301) + "Ten" + chr(0x180F) + "CSV\n"
            "Hz,Magnitude_dB,Phase_deg,Coherence\n"
            "1" + chr(0x0301) + "00,-3" + chr(0xFFF8) + ",0,0.9\n"
            "1000,-3,0,0.9\n",
            CaptureStore::kindTF, &pErr);
        // Ten 255 chu + cum e/U+0301 o bien 256: cat lui ca cum.
        CaptureStore pCap;
        juce::String longName;
        for (int i = 0; i < 255; ++i) longName += "A";
        pCap.addToHistory(pf, longName + "e" + chr(0x0301) + "ZZ",
                          CaptureStore::kindTF);
        check(juce::String::fromUTF8("Format vòng P/dấu tổ hợp mồ côi sạch, tiếng Việt phân rã giữ, CSV số format P nạp, cắt trần không tách cụm"),
              pStore.histMeta[0] == "A B C D e" + chr(0x0301)
              && pCsvOk && pCsv.history.size() == 1
              && pCsv.histMeta[0] == "Ten CSV"
              && std::abs(pCsv.history[0].centerHz[0] - 100.0) < 1e-9
              && pCap.histMeta[0].length() == 255
              && !pCap.histMeta[0].containsChar('e'));
        auto dirP = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-p-"
                + juce::String(juce::Time::currentTimeMillis()));
        dirP.createDirectory();
        juce::MemoryBlock spBytes; spBytes.append("\xff\xfe", 2);
        const juce::String spHead =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\nA";
        for (auto c : spHead) {
            const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
            const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
            spBytes.append(&lo, 1); spBytes.append(&hi, 1);
        }
        spBytes.append("\xf0\xff", 2); // U+FFF0 specials
        const juce::String spTail = " #1;100,00;-3,00;2;0,00;90,0;1\r\n";
        for (auto c : spTail) {
            const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
            const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
            spBytes.append(&lo, 1); spBytes.append(&hi, 1);
        }
        auto spFile = dirP.getChildFile("specials.szs");
        CaptureStore spStore = cap; juce::String spErr;
        check(juce::String::fromUTF8("UTF-16 specials U+FFF0 bị chặn giữ Data Bar"),
              spFile.replaceWithData(spBytes.getData(), spBytes.getSize())
              && !spStore.loadSessionSzsFile(spFile, &spErr)
              && spStore.history.size() == cap.history.size());
        dirP.deleteRecursively();
    }
    // Vong Q: toan tu vo hinh U+2061-U+2064, dau U+0483-U+0489,
    // tach dong U+2028/U+2029 dem so, cum chu+dau dai hon tran
    // cat giu phan da cat, UTF-16 toan tu vo hinh chan.
    {
        CaptureStore qStore; TFFrame qf;
        qf.centerHz = {100.0, 1000.0}; qf.magDb = {-3.0, -3.0};
        qf.phaseDeg = {0.0, 0.0}; qf.coherence = {0.9, 0.9};
        qf.valid = true;
        auto chr = [](unsigned int u) {
            return juce::String::charToString((juce::juce_wchar)u);
        };
        qStore.addToHistory(qf,
            chr(0x2061) + "A" + chr(0x2064) + "B " + chr(0x0483)
                + "e" + chr(0x0487),
            CaptureStore::kindTF);
        CaptureStore qCsv; juce::String qErr;
        const bool qCsvOk = qCsv.parseTraceCsv(
            "# Ten" + chr(0x2063) + "CSV\n"
            "Hz,Magnitude_dB,Phase_deg,Coherence\n"
            "100" + chr(0x2029) + ",-3" + chr(0x2062) + ",0,0.9\n"
            "1000" + chr(0x0483) + ",-3,0,0.9\n",
            CaptureStore::kindTF, &qErr);
        CaptureStore qCap;
        juce::String clusterName = "e";
        for (int i = 0; i < 300; ++i) clusterName += chr(0x0301);
        qCap.addToHistory(qf, clusterName, CaptureStore::kindTF);
        check(juce::String::fromUTF8("Toán tử vô hình/dấu U+0483 sạch, số đệm tách dòng nạp, cụm dài hơn trần giữ phần đã cắt"),
              qStore.histMeta[0] == "A B e" + chr(0x0487)
              && qCsvOk && qCsv.history.size() == 1
              && qCsv.histMeta[0] == "Ten CSV"
              && qCsv.history[0].centerHz.size() == 2
              && std::abs(qCsv.history[0].centerHz[0] - 100.0) < 1e-9
              && std::abs(qCsv.history[0].centerHz[1] - 1000.0) < 1e-9
              && qCap.histMeta[0].length() == 256
              && qCap.histMeta[0].startsWith("e"));
        auto dirQ = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-q-"
                + juce::String(juce::Time::currentTimeMillis()));
        dirQ.createDirectory();
        juce::MemoryBlock opBytes; opBytes.append("\xff\xfe", 2);
        const juce::String opHead =
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\nA";
        for (auto c : opHead) {
            const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
            const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
            opBytes.append(&lo, 1); opBytes.append(&hi, 1);
        }
        opBytes.append("\x61\x20", 2); // U+2061 toan tu vo hinh
        const juce::String opTail = " #1;100,00;-3,00;2;0,00;90,0;1\r\n";
        for (auto c : opTail) {
            const unsigned char lo = (unsigned char)((unsigned int)c & 0xff);
            const unsigned char hi = (unsigned char)((unsigned int)c >> 8);
            opBytes.append(&lo, 1); opBytes.append(&hi, 1);
        }
        auto opFile = dirQ.getChildFile("operator.szs");
        CaptureStore opStore = cap; juce::String opErr;
        check(juce::String::fromUTF8("UTF-16 toán tử vô hình U+2061 bị chặn giữ Data Bar"),
              opFile.replaceWithData(opBytes.getData(), opBytes.getSize())
              && !opStore.loadSessionSzsFile(opFile, &opErr)
              && opStore.history.size() == cap.history.size());
        dirQ.deleteRecursively();
    }
    // Vong R: format Cf con sot + surrogate le/qua U+10FFFF
    // sach ten/so CSV, UTF-16 format Cf chan nhung cap
    // surrogate hop le (ky tu tren U+FFFF that) van nap.
    {
        CaptureStore rStore; TFFrame rf;
        rf.centerHz = {100.0, 1000.0}; rf.magDb = {-3.0, -3.0};
        rf.phaseDeg = {0.0, 0.0}; rf.coherence = {0.9, 0.9};
        rf.valid = true;
        auto chr = [](unsigned int u) {
            return juce::String::charToString((juce::juce_wchar)u);
        };
        rStore.addToHistory(rf,
            chr(0x0600) + "A" + chr(0x13430) + "B " + chr(0xD800)
                + "C" + chr(0x110000) + "D",
            CaptureStore::kindTF);
        CaptureStore rCsv; juce::String rErr;
        const bool rCsvOk = rCsv.parseTraceCsv(
            "# Ten" + chr(0x0600) + "CSV\n"
            "Hz,Magnitude_dB,Phase_deg,Coherence\n"
            "100" + chr(0x0890) + ",-3" + chr(0x08E2) + ",0,0.9\n"
            "1000" + chr(0x110BD) + ",-3,0,0.9\n",
            CaptureStore::kindTF, &rErr);
        check(juce::String::fromUTF8("Format Cf còn sót/surrogate sạch tên, số CSV chứa format Cf nạp đúng"),
              rStore.histMeta[0] == "A B C D"
              && rCsvOk && rCsv.history.size() == 1
              && rCsv.histMeta[0] == "Ten CSV"
              && rCsv.history[0].centerHz.size() == 2
              && std::abs(rCsv.history[0].centerHz[0] - 100.0) < 1e-9
              && std::abs(rCsv.history[0].centerHz[1] - 1000.0) < 1e-9);
        auto dirR = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("mn-capture-r-"
                + juce::String(juce::Time::currentTimeMillis()));
        dirR.createDirectory();
        auto utf16Szs = [](const juce::MemoryBlock& mid) {
            juce::MemoryBlock bytes; bytes.append("\xff\xfe", 2);
            const juce::String head =
                "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag\r\nA";
            for (auto c : head) {
                const unsigned char lo =
                    (unsigned char)((unsigned int)c & 0xff);
                const unsigned char hi =
                    (unsigned char)((unsigned int)c >> 8);
                bytes.append(&lo, 1); bytes.append(&hi, 1);
            }
            bytes.append(mid.getData(), mid.getSize());
            const juce::String tail = " #1;100,00;-3,00;2;0,00;90,0;1\r\n";
            for (auto c : tail) {
                const unsigned char lo =
                    (unsigned char)((unsigned int)c & 0xff);
                const unsigned char hi =
                    (unsigned char)((unsigned int)c >> 8);
                bytes.append(&lo, 1); bytes.append(&hi, 1);
            }
            return bytes;
        };
        juce::MemoryBlock cfMid; cfMid.append("\x00\x06", 2); // U+0600
        auto cfFile = dirR.getChildFile("format-cf.szs");
        CaptureStore cfStore = cap; juce::String cfErr;
        juce::MemoryBlock emojiMid;
        emojiMid.append("\x3d\xd8\x00\xde", 4); // U+1F600
        auto emojiFile = dirR.getChildFile("emoji.szs");
        CaptureStore emojiStore; juce::String emojiErr;
        const auto cfBytes = utf16Szs(cfMid);
        const auto emojiBytes = utf16Szs(emojiMid);
        check(juce::String::fromUTF8("UTF-16 format Cf U+0600 bị chặn giữ Data Bar, cặp surrogate hợp lệ vẫn nạp"),
              cfFile.replaceWithData(cfBytes.getData(), cfBytes.getSize())
              && !cfStore.loadSessionSzsFile(cfFile, &cfErr)
              && cfStore.history.size() == cap.history.size()
              && emojiFile.replaceWithData(emojiBytes.getData(),
                                           emojiBytes.getSize())
              && emojiStore.loadSessionSzsFile(emojiFile, &emojiErr)
              && emojiStore.history.size() == 1);
        dirR.deleteRecursively();
    }
    // Vong S: dau to hop Hebrew/Arabic/kana mo coi sach ten,
    // sau chu goc giu; fullwidth ten/header/so/dau phan cach
    // CSV + .szs nap dung.
    {
        CaptureStore sStore; TFFrame sf;
        sf.centerHz = {100.0, 1000.0}; sf.magDb = {-3.0, -3.0};
        sf.phaseDeg = {0.0, 0.0}; sf.coherence = {0.9, 0.9};
        sf.valid = true;
        auto chr = [](unsigned int u) {
            return juce::String::charToString((juce::juce_wchar)u);
        };
        sStore.addToHistory(sf,
            chr(0x05B0) + "A" + chr(0x064B) + " " + chr(0x3099)
                + "B",
            CaptureStore::kindTF);
        CaptureStore sCsv; juce::String sErr;
        const bool sCsvOk = sCsv.parseTraceCsv(
            chr(0xFF03) + " " + chr(0xFF34) + chr(0xFF45)
                + chr(0xFF4E) + " " + chr(0x05B0) + "\n"
            + chr(0xFF28) + chr(0xFF5A) + chr(0xFF0C)
                + "Magnitude_dB,Phase_deg,Coherence\n"
            + chr(0xFF11) + chr(0xFF10) + chr(0xFF10)
                + chr(0x064B) + chr(0xFF0C) + chr(0xFF0D)
                + chr(0xFF13) + ",0,0.9\n"
            "1000" + chr(0x3099) + ",-3,0,0.9\n",
            CaptureStore::kindTF, &sErr);
        check(juce::String::fromUTF8("Dấu tổ hợp Hebrew/Arabic/kana sạch tên, CSV fullwidth nạp đúng"),
              sStore.histMeta[0] == "A" + chr(0x064B) + " B"
              && sCsvOk && sCsv.history.size() == 1
              && sCsv.histMeta[0] == "Ten"
              && sCsv.history[0].centerHz.size() == 2
              && std::abs(sCsv.history[0].centerHz[0] - 100.0) < 1e-9
              && std::abs(sCsv.history[0].magDb[0] + 3.0) < 1e-9);
        CaptureStore sSzs; juce::String szsErr;
        auto fw = [&](const char* ascii) {
            juce::String out;
            for (const char* p = ascii; *p != '\0'; ++p)
                out += (*p >= '!' && *p <= '~')
                    ? chr(0xFF01 + (unsigned int)(*p - '!'))
                    : juce::String::charToString(
                          (juce::juce_wchar) *p);
            return out;
        };
        const bool szsOk = sSzs.parseSessionSzs(
            fw("Trace;FrequencyHz;LevelDb;Color;PhaseDeg;"
               "CoherencePct;TfMag\r\n")
            + fw("Ten #1;100,00;-3,00;2;0,00;90,0;1\r\n")
            + fw("Ten #1;1000,00;-3,00;2;0,00;90,0;1\r\n"),
            &szsErr);
        check(juce::String::fromUTF8(".szs fullwidth header/dấu ;/số/tên nạp đúng"),
              szsOk && sSzs.history.size() == 1
              && sSzs.histMeta[0] == "Ten"
              && sSzs.history[0].centerHz.size() == 2
              && std::abs(sSzs.history[0].centerHz[1] - 1000.0)
                     < 1e-9);
    }
    // Vong T: dau accent Hebrew/Arabic mo coi sach ten, sau
    // chu goc giu, ngoai mien giu nguyen, cat tran khong tach
    // cum, so CSV/.szs chua dau accent nap dung.
    {
        CaptureStore tStore; TFFrame tf;
        tf.centerHz = {100.0, 1000.0}; tf.magDb = {-3.0, -3.0};
        tf.phaseDeg = {0.0, 0.0}; tf.coherence = {0.9, 0.9};
        tf.valid = true;
        auto chr = [](unsigned int u) {
            return juce::String::charToString((juce::juce_wchar)u);
        };
        tStore.addToHistory(tf,
            chr(0x0591) + "A" + chr(0x0610) + " " + chr(0x05AF)
                + chr(0x061A) + "B " + chr(0x0590) + chr(0x061B)
                + chr(0x05D0),
            CaptureStore::kindTF);
        CaptureStore capStore;
        juce::String longName;
        for (int i = 0; i < 255; ++i) longName += 'A';
        capStore.addToHistory(tf,
            longName + "B" + chr(0x0591) + "C",
            CaptureStore::kindTF);
        CaptureStore tCsv; juce::String tErr;
        const bool tCsvOk = tCsv.parseTraceCsv(
            "# " + chr(0x0591) + "Ten " + chr(0x061A) + "\n"
            "Hz,Magnitude_dB,Phase_deg,Coherence\n"
            "100" + chr(0x0591) + ",-3" + chr(0x0610)
                + ",0,0.9\n"
            "1000,-3,0,0.9\n",
            CaptureStore::kindTF, &tErr);
        CaptureStore tSzs; juce::String tSzsErr;
        const bool tSzsOk = tSzs.parseSessionSzs(
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;"
            "CoherencePct;TfMag\r\n"
            + chr(0x05AF) + "Ten #1;100" + chr(0x0610)
                + ",00;-3" + chr(0x0591)
                + ",00;2;0,00;90,0;1\r\n"
            + chr(0x05AF) + "Ten #1;1000,00;-3,00;2;0,00;"
                "90,0;1\r\n",
            &tSzsErr);
        check(juce::String::fromUTF8("Dấu accent Hebrew/Arabic sạch tên/cắt cụm, số CSV/.szs nạp đúng"),
              tStore.histMeta[0] == "A" + chr(0x0610) + " B "
                  + chr(0x0590) + chr(0x061B) + chr(0x05D0)
              && capStore.histMeta[0].length() == 255
              && !capStore.histMeta[0].containsChar('B')
              && tCsvOk && tCsv.history.size() == 1
              && tCsv.histMeta[0] == "Ten"
              && tCsv.history[0].centerHz.size() == 2
              && std::abs(tCsv.history[0].centerHz[0] - 100.0)
                     < 1e-9
              && std::abs(tCsv.history[0].magDb[0] + 3.0) < 1e-9
              && tSzsOk && tSzs.history.size() == 1
              && tSzs.histMeta[0] == "Ten"
              && tSzs.history[0].centerHz.size() == 2
              && std::abs(tSzs.history[0].centerHz[0] - 100.0)
                     < 1e-9
              && std::abs(tSzs.history[0].magDb[0] + 3.0)
                     < 1e-9);
    }
    // Vong U: dau Arabic Extended/Indic stress mo coi sach
    // ten, sau chu goc giu, ngoai mien giu nguyen, cat tran
    // khong tach cum, so CSV/.szs chua dau stress nap dung.
    {
        CaptureStore uStore; TFFrame tf;
        tf.centerHz = {100.0, 1000.0}; tf.magDb = {-3.0, -3.0};
        tf.phaseDeg = {0.0, 0.0}; tf.coherence = {0.9, 0.9};
        tf.valid = true;
        auto chr = [](unsigned int u) {
            return juce::String::charToString((juce::juce_wchar)u);
        };
        uStore.addToHistory(tf,
            chr(0x0898) + "A" + chr(0x0951) + " " + chr(0x1CD0)
                + chr(0xA8E0) + "B " + chr(0x0897) + chr(0x1CE1)
                + chr(0x05D0),
            CaptureStore::kindTF);
        CaptureStore capStore;
        juce::String longName;
        for (int i = 0; i < 255; ++i) longName += 'A';
        capStore.addToHistory(tf,
            longName + "B" + chr(0x0898) + "C",
            CaptureStore::kindTF);
        CaptureStore uCsv; juce::String uErr;
        const bool uCsvOk = uCsv.parseTraceCsv(
            "# " + chr(0x0898) + "Ten " + chr(0x0951) + "\n"
            "Hz,Magnitude_dB,Phase_deg,Coherence\n"
            "100" + chr(0x0898) + ",-3" + chr(0x0951)
                + ",0,0.9\n"
            "1000,-3,0,0.9\n",
            CaptureStore::kindTF, &uErr);
        CaptureStore uSzs; juce::String uSzsErr;
        const bool uSzsOk = uSzs.parseSessionSzs(
            "Trace;FrequencyHz;LevelDb;Color;PhaseDeg;"
            "CoherencePct;TfMag\r\n"
            + chr(0x1CD0) + "Ten #1;100" + chr(0x0951)
                + ",00;-3" + chr(0x0898)
                + ",00;2;0,00;90,0;1\r\n"
            + chr(0x1CD0) + "Ten #1;1000,00;-3,00;2;0,00;"
                "90,0;1\r\n",
            &uSzsErr);
        check(juce::String::fromUTF8("Dấu Arabic Extended/Indic stress sạch tên/cắt cụm, số CSV/.szs nạp đúng"),
              uStore.histMeta[0] == "A" + chr(0x0951) + " B "
                  + chr(0x0897) + chr(0x1CE1) + chr(0x05D0)
              && capStore.histMeta[0].length() == 255
              && !capStore.histMeta[0].containsChar('B')
              && uCsvOk && uCsv.history.size() == 1
              && uCsv.histMeta[0] == "Ten"
              && uCsv.history[0].centerHz.size() == 2
              && std::abs(uCsv.history[0].centerHz[0] - 100.0)
                     < 1e-9
              && std::abs(uCsv.history[0].magDb[0] + 3.0) < 1e-9
              && uSzsOk && uSzs.history.size() == 1
              && uSzs.histMeta[0] == "Ten"
              && uSzs.history[0].centerHz.size() == 2
              && std::abs(uSzs.history[0].centerHz[0] - 100.0)
                     < 1e-9
              && std::abs(uSzs.history[0].magDb[0] + 3.0)
                     < 1e-9);
    }
    return allOk;
}

} // namespace mn
