#include "ConfigSnapshot.h"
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
#include <atomic>
#include <cmath>
#include <cerrno>
#include <cstdio>
#if !defined(_WIN32)
 #include <fcntl.h>
 #include <sys/file.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif
#include <initializer_list>
#include <map>
#include <memory>
#include <vector>

// importLegacyCfgV0630: than that theo header cay e0d7d496... (Noise
// cap tu cay 006ebec3). Dinh dang NghiaRTA-cfg-*.txt v0630 doi chieu
// thang .ps1 v0630 (In/InWinMMIdx/InWasapi/InWasapiId/Out/OutWinMMIdx/
// OutWasapi/OutWasapiId/Driver/Friendly/Channel/Cal/Use/AsioDriver/
// AsioClsid/TfMea/TfRef) + SettingsStore::importLegacyV0630. Chi doi
// nhom device id/friendly/ASIO/Driver/Cal; Channel/Use/TfMea/TfRef
// KHONG ap o day (engine/Use la trang thai Main, khong tu Run/phat).
// Snapshot KHONG luu GBF: khoi phuc o khong khoi phuc GBF. Them truong
// GBF can Main capture/apply + validate o day cung luc; truong la bi
// tu choi nen Main khong tu them truong ma khong sua validate.

namespace mn {

ConfigSnapshotStore::ConfigSnapshotStore(juce::File file) : file_(std::move(file)) {}

namespace {
// Ghi toan bo byte xuong file va flush xuong dia truoc khi dong:
// tren Windows CreateFileW + WriteFile lap + FlushFileBuffers (fsync
// that, khong chi flush buffer cua stream); ngoai Windows dung JUCE
// replaceWithText nhu cu. Loi giua chung: file dich co the do dang,
// nen chi goi tren file tam roi thay nguyen tu sang dich that.
// Phan biet trung ten tam (thu ten khac) voi loi ghi that (dia day/
// quyen: thu lai 8 lan chi de lai 8 tmp do dang). Ghi loi sau khi
// CREATE_NEW thanh cong thi xoa dung tmp minh vua tao; tmp instance
// khac (CREATE_NEW that bai vi da co) khong bao gio bi xoa.
enum class WriteResult { ok, exists, failed };
WriteResult writeBytesDurable(const juce::File& file, const void* data,
                              size_t bytes, bool createNew = false) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(file.getFullPathName().toWideCharPointer(),
                           GENERIC_WRITE, 0, nullptr,
                           createNew ? CREATE_NEW : CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        return createNew && (err == ERROR_FILE_EXISTS
                             || err == ERROR_ALREADY_EXISTS)
                   ? WriteResult::exists : WriteResult::failed;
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
    if (!ok && createNew)
        DeleteFileW(file.getFullPathName().toWideCharPointer());
    return ok ? WriteResult::ok : WriteResult::failed;
#else
    const auto pathUtf8 = file.getFullPathName().toUTF8();
    const int fd = ::open(pathUtf8.getAddress(),
                          O_CREAT | O_WRONLY | (createNew ? O_EXCL : O_TRUNC),
                          0600);
    if (fd < 0)
        return createNew && errno == EEXIST ? WriteResult::exists
                                            : WriteResult::failed;
    const auto* p = static_cast<const unsigned char*>(data);
    size_t left = bytes;
    bool ok = true;
    while (ok && left > 0) {
        const ssize_t done = ::write(fd, p, left);
        if (done < 0 && errno == EINTR) continue;
        ok = done > 0;
        if (ok) { p += (size_t) done; left -= (size_t) done; }
    }
    if (ok) ok = ::fsync(fd) == 0;
    ok = (::close(fd) == 0) && ok;
    if (!ok && createNew) ::unlink(pathUtf8.getAddress());
    return ok ? WriteResult::ok : WriteResult::failed;
#endif
}
WriteResult writeTextDurable(const juce::File& file, const juce::String& text,
                             bool createNew = false) {
    const auto utf8 = text.toUTF8();
    return writeBytesDurable(file, utf8.getAddress(),
                             utf8.sizeInBytes() - 1, createNew);
}
// Thay dich bang file tam nguyen tu: Windows MoveFileExW
// REPLACE_EXISTING|WRITE_THROUGH (metadata thay doi ghi thang xuong
// dia); dich dang bi khoa chia se thi thu lai vai lan ngan roi bao
// loi, khong xoa dich truoc de tranh khoang trong mat file. Ngoai
// Windows: moveFileTo cua JUCE nhu cu.
bool replaceFileDurable(const juce::File& tmp, const juce::File& dest,
                        bool noReplace = false) {
#if defined(_WIN32)
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (MoveFileExW(tmp.getFullPathName().toWideCharPointer(),
                        dest.getFullPathName().toWideCharPointer(),
                        (noReplace ? 0 : MOVEFILE_REPLACE_EXISTING)
                            | MOVEFILE_WRITE_THROUGH)
            != FALSE)
            return true;
        const DWORD err = GetLastError();
        if (noReplace && (err == ERROR_FILE_EXISTS
                          || err == ERROR_ALREADY_EXISTS))
            return false;
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED
            && err != ERROR_LOCK_VIOLATION)
            return false;
        juce::Thread::sleep(20);
    }
    return false;
#else
    const auto tmpUtf8 = tmp.getFullPathName().toUTF8();
    const auto destUtf8 = dest.getFullPathName().toUTF8();
    if (noReplace) {
        // link() that bai neu dich vua xuat hien: khong co khoang
        // trong kiem-tra-roi-ghi-de nhu exists()+moveFileTo.
        if (::link(tmpUtf8.getAddress(), destUtf8.getAddress()) != 0)
            return false;
        // Dich da dung noi dung sau link: unlink tmp loi chi de lai
        // tmp mo coi (don sau 1 ngay), khong bao that bai oan khien
        // nguoi goi tuong chua di tru/sao luu duoc.
        ::unlink(tmpUtf8.getAddress());
        return true;
    }
    return ::rename(tmpUtf8.getAddress(), destUtf8.getAddress()) == 0;
#endif
}
juce::String truncatedFileName(const juce::String& name, int maxBytes);
juce::String normalizedPathKey(const juce::File& file);
// Khoa lien tien trinh theo duong dan file dich: hai instance cung
// luu hai o khac nhau khong ghi de mat cap nhat cua nhau (load-sua-
// ghi khong nguyen tu neu khong khoa). Windows named mutex, POSIX
// flock file .lock canh dich. Cho toi 5 giay roi bao loi, khong
// ghi de mu. Khoa chi giu trong saveSlot/di tru, load khong khoa
// vi thay file nguyen tu.
class ConfigFileLock {
public:
    explicit ConfigFileLock(const juce::File& dest) {
#if defined(_WIN32)
        const auto path = normalizedPathKey(dest);
        // Hai hash doc lap (xuoi/nguoc): trung ca hai moi khoa oan
        // hai file khac nhau, mot hash 64-bit van co the trung.
        unsigned long long hash = 1469598103934665603ull;
        unsigned long long hashRev = 1099511628211ull;
        for (auto c : path) {
            hash ^= (unsigned long long) (unsigned int) c;
            hash *= 1099511628211ull;
        }
        for (int i = path.length() - 1; i >= 0; --i) {
            hashRev ^= (unsigned long long) (unsigned int) path[i];
            hashRev *= 1469598103934665603ull;
        }
        const auto name = "Local\\MakeNoiseConfig-"
                          + juce::String::toHexString((long long) hash)
                          + "-"
                          + juce::String::toHexString((long long) hashRev);
        handle_ = CreateMutexW(nullptr, FALSE, name.toWideCharPointer());
        if (handle_ != nullptr) {
            const DWORD wait = WaitForSingleObject(handle_, 5000);
            locked_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        }
#else
        auto parent = dest.getParentDirectory();
        if (!parent.isDirectory()) parent.createDirectory();
        // Ten dich gan tran 255 byte cong ".lock" vuot tran thanh
        // phan thi khoa POSIX that bai mai du dich hop le (vong J
        // chi cat tmp/.bak/corrupt). Cat goc 200 byte nhu .bak;
        // ten thuong configs.json khong doi, hai ten dai chung
        // tien to 200 byte chi khoa chung an toan hon.
        const auto lockPath = dest.getParentDirectory()
            .getChildFile(truncatedFileName(dest.getFileName(), 200)
                          + ".lock")
            .getFullPathName();
        const auto lockUtf8 = lockPath.toUTF8();
        // O_NOFOLLOW: .lock la symlink thi khong flock sang file
        // khac (hai dich khac nhau co the bi khoa chung/keo khoa
        // sang noi khac); khoa that bai ro thay vi khoa nham.
        fd_ = ::open(lockUtf8.getAddress(),
                     O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
        if (fd_ >= 0) {
            struct stat st {};
            if (::fstat(fd_, &st) != 0 || !S_ISREG(st.st_mode)) {
                ::close(fd_);
                fd_ = -1;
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
    ~ConfigFileLock() {
#if defined(_WIN32)
        if (locked_) ReleaseMutex(handle_);
        if (handle_ != nullptr) CloseHandle(handle_);
#else
        if (locked_) ::flock(fd_, LOCK_UN);
        if (fd_ >= 0) ::close(fd_);
#endif
    }
    ConfigFileLock(const ConfigFileLock&) = delete;
    ConfigFileLock& operator=(const ConfigFileLock&) = delete;
    bool locked() const { return locked_; }
private:
    bool locked_ = false;
#if defined(_WIN32)
    HANDLE handle_ = nullptr;
#else
    int fd_ = -1;
#endif
};
// Flush thu muc chua file (best-effort): Windows mo thu muc bang
// FILE_FLAG_BACKUP_SEMANTICS roi FlushFileBuffers; loi o day khong
// lam hong lan luu da thay file + doc lai khop.
void flushParentDirectory(const juce::File& file) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(
        file.getParentDirectory().getFullPathName().toWideCharPointer(),
        GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(h);
        CloseHandle(h);
    }
#else
    const auto dirUtf8 = file.getParentDirectory().getFullPathName().toUTF8();
    const int fd = ::open(dirUtf8.getAddress(), O_RDONLY);
    if (fd >= 0) { ::fsync(fd); ::close(fd); }
#endif
}
// Cat ten file theo byte UTF-8 khong dut ky tu: ten dich gan tran
// 255 byte ma cong them hau to tmp/.bak/corrupt se vuot tran thanh
// phan, ghi tmp that bai mai du dich hop le. Ten thuong
// (configs.json) khong doi.
juce::String truncatedFileName(const juce::String& name, int maxBytes) {
    const auto utf8 = name.toUTF8();
    const int bytes = (int) utf8.sizeInBytes() - 1;
    if (bytes <= maxBytes) return name;
    int cut = maxBytes;
    const auto* p = (const unsigned char*) utf8.getAddress();
    while (cut > 0 && (p[cut] & 0xc0) == 0x80) --cut;
    return juce::String::fromUTF8(p, cut);
}
juce::File uniqueSiblingTmp(const juce::File& dest, const char* tag) {
    static std::atomic<unsigned int> counter { 0 };
#if defined(_WIN32)
    const auto pid = (long long) GetCurrentProcessId();
#else
    const auto pid = (long long) ::getpid();
#endif
    return dest.getSiblingFile(
        truncatedFileName(dest.getFileName(), 80) + "." + tag + "-"
        + juce::String(juce::Time::currentTimeMillis()) + "-"
        + juce::String(pid) + "-"
        + juce::String(counter.fetch_add(1)) + "-"
        + juce::String(juce::Random().nextInt(1000000000)) + ".tmp");
}
// Doc configs thanh text co tran kich thuoc + giai ma BOM: file
// 9 o that chi vai chuc KB, tran 4 MiB chan file hong/khong lo
// lam JSON parse nghen bo nho. Notepad/PowerShell 5.1 luu UTF-16LE
// BOM van doc duoc; NUL/nhi phan bi chan ro.
constexpr long long maxConfigBytes = 4 * 1024 * 1024;
// Doc file co tran that su: doc tung doan toi da cap+1 byte, file
// lon len giua luc kiem tra kich thuoc va doc cung khong nap het
// vao RAM. Dung cho configs (4 MiB) va sao chep .bak/corrupt/di tru
// (64 MiB: ban hong khong lo thi bao loi giu nguyen goc, khong doc mu).
bool readFileBytesCapped(const juce::File& file, long long cap,
                         juce::MemoryBlock& bytes) {
    bytes.reset();
#if !defined(_WIN32)
    // Mo fd O_NONBLOCK roi fstat tren chinh fd: stat truoc roi mo
    // sau co khe file thuong bi thay bang FIFO giua hai buoc lam mo
    // doc treo cho nguoi ghi. Chi doc file thuong, tong dai lay tu
    // fstat de phat hien cat ngan giua luc doc.
    {
        const auto pathUtf8 = file.getFullPathName().toUTF8();
        const int fd = ::open(pathUtf8.getAddress(),
                              O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return false;
        struct stat st {};
        bool ok = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode)
                  && (long long) st.st_size <= cap;
        unsigned char chunk[65536];
        while (ok) {
            const ssize_t done = ::read(fd, chunk, sizeof(chunk));
            if (done < 0 && errno == EINTR) continue;
            if (done < 0) { ok = false; break; }
            if (done == 0) break;
            if ((long long) bytes.getSize() + done > cap) {
                ok = false;
                break;
            }
            bytes.append(chunk, (size_t) done);
        }
        ::close(fd);
        return ok && (long long) bytes.getSize() == (long long) st.st_size;
    }
#endif
    if (file.getSize() > cap) return false;
    auto stream = file.createInputStream();
    if (stream == nullptr || stream->failedToOpen()) return false;
    // Tong dai luc mo: file bi cat ngan tai cho giua luc doc thi
    // read tra 0 som, khong chap nhan ban cut lam ban day du.
    const long long total = stream->getTotalLength();
    if (total > cap) return false;
    unsigned char chunk[65536];
    while (!stream->isExhausted()) {
        const int done = stream->read(chunk, (int) sizeof(chunk));
        if (done < 0) return false;
        if (done == 0) break;
        if ((long long) bytes.getSize() + done > cap) return false;
        bytes.append(chunk, (size_t) done);
    }
    return total < 0 || (long long) bytes.getSize() == total;
}
// Ghep codepoint bang UTF-8 tu ma hoa: juce_wchar tren Windows la
// wchar_t 16-bit, cast cp > U+FFFF se cat mat phan cao (emoji trong
// ten o/ten thiet bi thanh ky tu khac im lang).
void appendCodePointUtf8(juce::String& out, unsigned int cp) {
    char buf[4];
    int len = 0;
    if (cp < 0x80) {
        buf[len++] = (char) cp;
    } else if (cp < 0x800) {
        buf[len++] = (char) (0xc0 | (cp >> 6));
        buf[len++] = (char) (0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
        buf[len++] = (char) (0xe0 | (cp >> 12));
        buf[len++] = (char) (0x80 | ((cp >> 6) & 0x3f));
        buf[len++] = (char) (0x80 | (cp & 0x3f));
    } else {
        buf[len++] = (char) (0xf0 | (cp >> 18));
        buf[len++] = (char) (0x80 | ((cp >> 12) & 0x3f));
        buf[len++] = (char) (0x80 | ((cp >> 6) & 0x3f));
        buf[len++] = (char) (0x80 | (cp & 0x3f));
    }
    out += juce::String::fromUTF8(buf, len);
}
bool decodeUtf8Strict(const unsigned char* p, size_t n, juce::String& text) {
    juce::String out;
    size_t i = 0;
    if (n >= 3 && p[0] == 0xef && p[1] == 0xbb && p[2] == 0xbf) i = 3;
    while (i < n) {
        const unsigned char c = p[i];
        unsigned int cp = 0;
        size_t len = 0;
        if (c < 0x80) { cp = c; len = 1; }
        else if ((c & 0xe0) == 0xc0) { cp = c & 0x1f; len = 2; }
        else if ((c & 0xf0) == 0xe0) { cp = c & 0x0f; len = 3; }
        else if ((c & 0xf8) == 0xf0) { cp = c & 0x07; len = 4; }
        else return false;
        if (i + len > n) return false;
        for (size_t k = 1; k < len; ++k) {
            if ((p[i + k] & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (p[i + k] & 0x3f);
        }
        const unsigned int minCp = len == 1 ? 0 : len == 2 ? 0x80
                                   : len == 3 ? 0x800 : 0x10000;
        if (cp == 0 || cp < minCp || cp > 0x10ffff
            || (cp >= 0xd800 && cp <= 0xdfff))
            return false;
        appendCodePointUtf8(out, cp);
        i += len;
    }
    text = out;
    return true;
}
bool readConfigText(const juce::File& file, juce::String& text) {
    text = {};
    juce::MemoryBlock bytes;
    if (!readFileBytesCapped(file, maxConfigBytes, bytes)) return false;
    const auto* p = static_cast<const unsigned char*>(bytes.getData());
    const size_t n = bytes.getSize();
    if (n >= 2 && ((p[0] == 0xff && p[1] == 0xfe)
                   || (p[0] == 0xfe && p[1] == 0xff))) {
        const bool littleEndian = p[0] == 0xff;
        if ((n % 2) != 0) return false;
        auto unit = [&](size_t at) {
            return littleEndian
                ? (unsigned int) (p[at] | (p[at + 1] << 8))
                : (unsigned int) ((p[at] << 8) | p[at + 1]);
        };
        juce::String out;
        for (size_t i = 2; i + 1 < n; i += 2) {
            unsigned int cp = unit(i);
            if (cp == 0) return false;
            if (cp >= 0xd800 && cp <= 0xdbff) {
                if (i + 3 >= n) return false; // surrogate cao le cuoi file
                const unsigned int lo = unit(i + 2);
                if (lo < 0xdc00 || lo > 0xdfff) return false;
                cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                i += 2;
            } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                return false; // surrogate thap le
            }
            appendCodePointUtf8(out, cp);
        }
        text = out;
        return true;
    }
    return decodeUtf8Strict(p, n, text);
}
// Quet hinh dang JSON truoc khi parse: JUCE JSON::parse de quy theo
// do long (file 4 MiB toan "[[[[" lam tran stack) va khong bao du
// lieu thua sau object goc (ban tot + rac phia sau nap nhu tot, lan
// luu sau ghi de mat rac ma khong sao luu corrupt). Tran long 64
// (snapshot that long ~4), sau object goc chi duoc khoang trang.
bool jsonTextShapeOk(const juce::String& text) {
    const auto utf8 = text.toUTF8();
    const auto* p = (const unsigned char*) utf8.getAddress();
    const size_t n = utf8.sizeInBytes() - 1;
    size_t i = 0;
    auto skipWs = [&]() {
        while (i < n && (p[i] == ' ' || p[i] == '\t' || p[i] == '\r'
                         || p[i] == '\n'))
            ++i;
    };
    skipWs();
    if (i >= n || p[i] != '{') return false;
    int depth = 0;
    bool inString = false;
    for (; i < n; ++i) {
        const unsigned char c = p[i];
        if (inString) {
            if (c == '\\') { ++i; continue; }
            if (c == '"') inString = false;
            continue;
        }
        if (c == '"') { inString = true; continue; }
        if (c == '{' || c == '[') {
            if (++depth > 64) return false;
        } else if (c == '}' || c == ']') {
            if (--depth == 0) {
                ++i;
                skipWs();
                return i >= n;
            }
            if (depth < 0) return false;
        }
    }
    return false; // chua dong object goc / chuoi chua ket thuc
}
// Dich ghi that khi file la symlink: thay file nguyen tu tren duong
// dan link se thay ca link bang file thuong (POSIX rename/Windows
// MoveFileEx), dich link giu ban cu va link bi pha im lang. Ghi vao
// dich link thi link con nguyen, ca link hong (dich chua co) cung
// tao duoc file dich thay vi bao loi mai.
juce::File effectiveDestFile(const juce::File& file) {
    // Giai chuoi symlink cua chinh file va cua MOI thu muc to tien
    // (link -> link -> dich, linkDir/sub/configs.json): khoa/tmp/
    // .bak canh dich that, hai duong dan qua link khac nhau toi
    // cung dich chung khoa. Vong J chi giai thu muc cha truc tiep,
    // to tien xa hon la link thi khoa/tmp van o phia link. Vong M:
    // tran 40 buoc (chuoi link dai hop le khong bi cat o 8) kem nho
    // duong da qua de dung ngay khi gap vong lap link.
    auto result = file;
    std::vector<juce::String> visited;
    for (int hop = 0; hop < 40; ++hop) {
        const auto key = normalizedPathKey(result);
        if (std::find(visited.begin(), visited.end(), key)
            != visited.end())
            break; // vong lap link: pathExistsNonRegular tu choi
        visited.push_back(key);
        if (result.isSymbolicLink()) {
            const auto target = result.getLinkedTarget();
            if (target.getFullPathName().isEmpty()
                || target == result)
                break;
            result = target;
            continue;
        }
        bool resolved = false;
        for (auto ancestor = result.getParentDirectory();
             ancestor.getFullPathName().isNotEmpty();
             ancestor = ancestor.getParentDirectory()) {
            if (!ancestor.isSymbolicLink()) {
                if (ancestor.getParentDirectory() == ancestor) break;
                continue;
            }
            const auto target = ancestor.getLinkedTarget();
            if (target.getFullPathName().isEmpty()
                || target == ancestor)
                break;
            // Ghep lai phan duoi to tien link bang ten tung cap,
            // khong cat chuoi duong dan (dau phan cach/khac hoa
            // thuong tren Windows de cat nham).
            std::vector<juce::String> tail;
            for (auto cur = result; cur != ancestor;
                 cur = cur.getParentDirectory())
                tail.push_back(cur.getFileName());
            auto rebuilt = target;
            for (int i = (int) tail.size() - 1; i >= 0; --i)
                rebuilt = rebuilt.getChildFile(tail[(size_t) i]);
            if (rebuilt == result) break;
            result = rebuilt;
            resolved = true;
            break;
        }
        if (!resolved) break;
    }
    return result;
}
// Hai duong dan cung mot file that sau khi giai link: .bak/corrupt
// la symlink tro ve chinh dich thi "ban sao luu" chi la alias cua
// dich, ghi de dich xong ban sao cung thanh ban moi, ban cu mat
// im lang du da bao sao luu xong.
// Chuan hoa duong dan theo tu vung de so/khoa: gop dau phan cach
// trung, bo thanh phan ".", giai ".." bang cach bo thanh phan truoc
// (khong vuot goc o dia/goc tuyet doi; ".." dan dau duong tuong doi
// giu nguyen). Duong dir/sub/../configs.json va dir/configs.json
// cung khoa mutex Windows va cung mot file khi so alias; vong K so
// chuoi tho nen hai duong nay khac khoa, hai instance luu song song
// ghi de mat o cua nhau. Khong giai 8.3/subst (can API he thong).
juce::String normalizedPathKey(const juce::File& file) {
    auto p = file.getFullPathName().replaceCharacter('\\', '/');
    const bool absolute = p.startsWithChar('/');
    const bool unc = p.startsWith("//");
    const bool drive = p.length() >= 2 && p[1] == ':';
    const bool driveRooted = drive && p.length() >= 3 && p[2] == '/';
    const bool driveRelative = drive && !driveRooted;
    // Vong M: goc khong duoc bi ".." vuot qua gom server+share cua
    // UNC (//srv/share/../x van trong share) va o dia; duong
    // drive-relative C:foo khac C:/foo nen khoa giu dau "." rieng.
    const int rootParts = unc ? 2 : (drive ? 1 : 0);
    const bool rooted = absolute || driveRooted;
    juce::StringArray parts;
    for (auto part : juce::StringArray::fromTokens(p, "/", "")) {
        if (part.isEmpty() || part == ".") continue;
#if defined(_WIN32)
        // Win32 bo dau cham/trang cuoi moi thanh phan: configs.json.
        // va configs.json cung mot file, khoa phai cung mot.
        if (part != ".." && !(parts.isEmpty() && drive))
            while (part.length() > 1
                   && (part.endsWithChar('.') || part.endsWithChar(' ')))
                part = part.dropLastCharacters(1);
#endif
        if (part == "..") {
            if (parts.size() > rootParts
                && parts[parts.size() - 1] != "..")
                parts.remove(parts.size() - 1);
            else if (!rooted)
                parts.add(part);
            continue;
        }
        parts.add(part);
    }
    auto key = parts.joinIntoString("/");
    if (unc) key = "//" + key;
    else if (absolute) key = "/" + key;
    else if (driveRelative && parts.size() >= 1)
        key = parts[0] + "/./"
              + juce::StringArray(parts).joinIntoString("/").fromFirstOccurrenceOf("/", false, false);

#if defined(_WIN32)
    key = key.replaceCharacter('/', '\\').toLowerCase();
#endif
    return key;
}
// Cung mot file that qua hardlink (hai ten, mot inode/file index):
// .bak/corrupt hardlink ve dich khong phai ban sao doc lap du duong
// dan khac nhau, vong K chi thay alias qua symlink. Kieu Capture L.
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
    // Vong M: file index 0 khong phai danh tinh that.
    return identityOf(a, volA, idxA) && identityOf(b, volB, idxB)
        && volA == volB && idxA != 0 && idxA == idxB;
#else
    struct stat sa {}, sb {};
    return ::stat(a.getFullPathName().toUTF8().getAddress(), &sa) == 0
        && ::stat(b.getFullPathName().toUTF8().getAddress(), &sb) == 0
        && sa.st_dev == sb.st_dev && sa.st_ino != 0
        && sa.st_ino == sb.st_ino;
#endif
}
bool sameEffectivePath(const juce::File& a, const juce::File& b) {
    const auto ea = effectiveDestFile(a);
    const auto eb = effectiveDestFile(b);
    return normalizedPathKey(ea) == normalizedPathKey(eb)
           || sameFileIdentity(ea, eb);
}
// Dich ton tai nhung khong phai file thuong/thu muc (FIFO/thiet bi/
// reparse chua giai duoc): thay file nguyen tu se thay ca node do
// bang file thuong im lang, phai tu choi ro.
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
    if (::stat(file.getFullPathName().toUTF8().getAddress(), &st) != 0) {
        // Vong M: symlink vong lap sau khi giai link van la duong
        // khong thuong, khong ghi de pha link.
        struct stat lst {};
        return ::lstat(file.getFullPathName().toUTF8().getAddress(),
                       &lst) == 0
               && S_ISLNK(lst.st_mode);
    }
    return !S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode);
#endif
}
// Ten file corrupt suy tu ten dich: configs.json ->
// configs.corrupt.json nhu cu, store ten khac khong dung chung mot
// file corrupt voi store khac cung thu muc. Ten dai bi cat de
// khong vuot tran 255 byte khi cong hau to.
juce::String corruptSiblingName(const juce::File& file) {
    return truncatedFileName(file.getFileNameWithoutExtension(), 190)
           + ".corrupt"
           + truncatedFileName(file.getFileExtension(), 16);
}
juce::String bakSiblingName(const juce::File& file) {
    return truncatedFileName(file.getFileName(), 200) + ".bak";
}
// Don file tam mo coi qua 1 ngay cua chinh dich nay (instance chet
// giua luu): chi xoa mau <ten dich>.*.tmp duoi khoa lien tien
// trinh, khong dung *.tmp cua ung dung khac.
void pruneStaleTmp(const juce::File& dest) {
    const auto cutoff = juce::Time::getCurrentTime()
                        - juce::RelativeTime::days(1);
    // Loc tien to bang tay thay wildcard theo ten dich: ten file chua
    // ky tu wildcard khong quet nham, va tmp cua ban sao corrupt/
    // corrupt-<thoi gian> (khong bat dau bang ten dich) cung duoc don.
    const juce::String prefixes[] = {
        dest.getFileName() + ".",
        truncatedFileName(dest.getFileName(), 80) + ".",
        corruptSiblingName(dest) + ".",
        truncatedFileName(corruptSiblingName(dest), 80) + ".",
        dest.getFileNameWithoutExtension() + ".corrupt-",
        truncatedFileName(dest.getFileNameWithoutExtension(), 80)
            + ".corrupt-",
    };
    // Vong M: quet theo mau tien to cua minh thay "*.tmp" toan thu
    // muc, tmp la dung truoc khong che tmp cua minh khoi tran 4096.
    const juce::String patterns[] = {
        truncatedFileName(dest.getFileName(), 80) + ".*.tmp",
        truncatedFileName(corruptSiblingName(dest), 80) + ".*.tmp",
        dest.getFileNameWithoutExtension() + ".corrupt-*.tmp",
        truncatedFileName(dest.getFileNameWithoutExtension(), 80)
            + ".corrupt-*.tmp",
    };
    int scanned = 0;
    std::vector<juce::String> seen;
    for (auto& pattern : patterns) {
        for (auto f : dest.getParentDirectory().findChildFiles(
                 juce::File::findFiles, false, pattern)) {
            if (++scanned > 4096) break;
            const auto seenKey = normalizedPathKey(f);
            if (std::find(seen.begin(), seen.end(), seenKey)
                != seen.end())
                continue;
            seen.push_back(seenKey);
            const auto name = f.getFileName();
            bool ours = false;
            for (auto& prefix : prefixes)
                ours = ours || name.startsWithIgnoreCase(prefix);
            if (ours && f.getLastModificationTime() < cutoff)
                f.deleteFile();
        }
        if (scanned > 4096) break;
    }
}
// Sao chep nguyen byte src -> dest an toan: ghi tam duy nhat cung
// thu muc + flush + thay nguyen tu + doc lai so byte; loi thi xoa
// tam, dest cu giu nguyen. Dung cho .bak/configs.corrupt/di tru.
bool atomicCopyDurable(const juce::File& srcIn, const juce::File& destIn,
                       bool noReplace = false) {
    // Sao vao dich symlink (.bak/corrupt la link) ghi vao dich link,
    // khong thay ca link bang file thuong nhu file chinh vong I.
    const auto src = effectiveDestFile(srcIn);
    const auto dest = effectiveDestFile(destIn);
    if (dest.isDirectory() || pathExistsNonRegular(dest)) return false;
    // Nguon FIFO/thiet bi: doc stream Windows co the treo cho nguoi
    // ghi (POSIX da chan bang fstat); tu choi truoc khi doc.
    if (pathExistsNonRegular(src)) return false;
    if (sameEffectivePath(src, dest))
        // Cung file that: copy ghi de coi nhu xong, nhung
        // noReplace (corrupt timestamped/di tru) phai bao chua
        // sao duoc de nguoi goi doi ten khac, khong nhan alias
        // cua chinh nguon lam ban sao doc lap.
        return !noReplace && dest.existsAsFile();
    juce::MemoryBlock bytes;
    if (!readFileBytesCapped(src, 64 * 1024 * 1024, bytes)) return false;
    auto parent = dest.getParentDirectory();
    if (!parent.isDirectory() && !parent.createDirectory()) return false;
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto tmp = uniqueSiblingTmp(dest, "copy");
        const auto written = writeBytesDurable(
            tmp, bytes.getData(), bytes.getSize(), true);
        if (written == WriteResult::exists) continue;
        if (written != WriteResult::ok) return false;
        if (!replaceFileDurable(tmp, dest, noReplace)) {
            tmp.deleteFile();
            return false;
        }
        flushParentDirectory(dest);
        juce::MemoryBlock back;
        return readFileBytesCapped(dest, 64 * 1024 * 1024, back)
               && back == bytes;
    }
    return false;
}
} // namespace

bool ConfigSnapshotStore::migrateLegacyConfigsFile(const juce::File& destIn,
                                                   const juce::File& legacyIn,
                                                   juce::String* error) {
    const auto dest = effectiveDestFile(destIn);
    const auto legacy = effectiveDestFile(legacyIn);
    // Khoa ca dich lan ban cu theo thu tu duong dan chuan hoa: ban
    // cu dang duoc instance cu luu (khoa o duong dan cu) thi di tru
    // cho, khong sao ban nua voi roi ban moi thang lam mat cap nhat
    // cu vua luu. Thu tu khoa co dinh chong khoa cheo hai chieu.
    auto lockKey = [](const juce::File& f) {
        return normalizedPathKey(f);
    };
    std::unique_ptr<ConfigFileLock> lockA, lockB;
    const bool sameFile = sameEffectivePath(dest, legacy);
    // Thu muc cu chua co thi ban cu khong the dang duoc luu o do;
    // khong tao thu muc cu chi de khoa.
    const bool needLegacyLock = !sameFile
        && legacy.getParentDirectory().isDirectory();
    if (needLegacyLock && lockKey(legacy) < lockKey(dest)) {
        lockA = std::make_unique<ConfigFileLock>(legacy);
        lockB = std::make_unique<ConfigFileLock>(dest);
    } else {
        lockA = std::make_unique<ConfigFileLock>(dest);
        if (needLegacyLock)
            lockB = std::make_unique<ConfigFileLock>(legacy);
    }
    if (!lockA->locked() || (lockB != nullptr && !lockB->locked())) {
        if (error)
            *error = juce::String::fromUTF8(
                "configs.json đang được tiến trình khác giữ, chưa di trú");
        return false;
    }
    pruneStaleTmp(dest);
    if (dest.isDirectory() || pathExistsNonRegular(dest)) {
        if (error)
            *error = juce::String::fromUTF8(
                "Đích di trú configs.json không phải file thường, không ghi đè");
        return false;
    }
    // Mang theo .bak/corrupt/corrupt-<thoi gian> cu khi dich chua co
    // ban tuong ung, ke ca khi configs.json moi da co (ban E da di
    // tru file chinh): khong de ban sao luu tot cuoi cung ket o thu
    // muc cu. Copy khong ghi de (noReplace), loi ban phu khong lam
    // hong file chinh nhung phai bao canh bao qua error, tich luy
    // moi ban phu loi khong ghi de canh bao truoc. Tra true kem
    // error khac rong = file chinh xong, ban phu con thieu.
    juce::String companionWarning;
    auto addWarning = [&](const juce::String& destName) {
        const auto one = juce::String::fromUTF8(
                             "chưa mang được bản phụ ")
                         + destName;
        companionWarning = companionWarning.isEmpty()
                               ? juce::String::fromUTF8(
                                     "Di trú file chính xong nhưng ")
                                     + one
                               : companionWarning + "; " + one;
    };
    auto carryCompanion = [&](const juce::String& legacyName,
                              const juce::String& destName) {
        auto src = legacy.getSiblingFile(legacyName);
        auto dst = dest.getSiblingFile(destName);
        if (dst.existsAsFile()) return;
        if (!src.existsAsFile()) {
            // Ban phu cu la thu muc/FIFO: ket o thu muc cu, bao ro
            // thay vi coi nhu khong co ban phu.
            if (src.exists() || src.isDirectory()) addWarning(destName);
            return;
        }
        if (!atomicCopyDurable(src, dst, true) && !dst.existsAsFile())
            addWarning(destName);
    };
    auto carryCompanions = [&]() {
        carryCompanion(bakSiblingName(legacy), bakSiblingName(dest));
        carryCompanion(corruptSiblingName(legacy), corruptSiblingName(dest));
        // Ban corrupt timestamped la ban sao cuu duy nhat cua lan
        // hong truoc: mang theo nguyen ten, khong ghi de ban dich.
        const auto prefix = legacy.getFileNameWithoutExtension()
                            + ".corrupt-";
        int carried = 0;
        int scanned = 0;
        // Vong M: mau rieng corrupt timestamped, file .json la
        // khong che ban corrupt khoi tran quet 4096.
        for (auto f : legacy.getParentDirectory().findChildFiles(
                 juce::File::findFiles, false, prefix + "*.json")) {
            if (++scanned > 4096) {
                addWarning(juce::String::fromUTF8(
                    "corrupt cũ (thư mục cũ quá nhiều file)"));
                break;
            }
            const auto name = f.getFileName();
            if (!name.startsWithIgnoreCase(prefix)
                || !name.endsWithIgnoreCase(".json"))
                continue;
            if (++carried > 128) {
                addWarning(name + juce::String::fromUTF8(
                                      " (quá nhiều bản corrupt cũ)"));
                break;
            }
            carryCompanion(name, name);
        }
    };
    if (dest.existsAsFile()) {
        carryCompanions();
        if (error) *error = companionWarning;
        return true; // ban moi thang, khong dung file chinh cu
    }
    if (!legacy.existsAsFile()) {
        // File chinh cu da mat nhung .bak/corrupt cu con: van mang
        // ban phu sang de con duong cuu, roi moi bao khong co ban chinh.
        carryCompanions();
        if (error) {
            *error = juce::String::fromUTF8(
                "Không có configs.json cũ để di trú");
            if (companionWarning.isNotEmpty())
                *error += "; " + companionWarning;
        }
        return false;
    }
    // noReplace: dich vua duoc instance khac tao giua luc kiem tra
    // va copy thi ban moi thang, khong ghi de mat ban moi.
    if (!atomicCopyDurable(legacy, dest, true)) {
        if (dest.existsAsFile()) {
            carryCompanions();
            if (error) *error = companionWarning;
            return true;
        }
        if (error)
            *error = juce::String::fromUTF8(
                "Không di trú được configs.json cũ sang thư mục Make Noise, "
                "bản cũ vẫn giữ nguyên");
        return false;
    }
    carryCompanions();
    if (error) *error = companionWarning;
    return true;
}

juce::File ConfigSnapshotStore::defaultFile() {
    const auto appData = juce::File::getSpecialLocation(
        juce::File::userApplicationDataDirectory);
    auto dir = appData.getChildFile("Make Noise");
    dir.createDirectory();
    auto dest = dir.getChildFile("configs.json");
    // Di tru mot lan tu thu muc cu "MakeNoise" (chi ConfigSnapshot
    // tung dung ten nay, Main/settings/log deu "Make Noise"): sao
    // chep khi dich chua co, khong xoa ban cu; loi di tru khong chan
    // mo app, load() se bao chua co file va ban cu van con de cuu tay.
    const auto legacyDir = appData.getChildFile("MakeNoise");
    const auto legacy = legacyDir.getChildFile("configs.json");
    // Dich da co van di tru ban phu neu thu muc cu con .bak/corrupt
    // (vong E da mang file chinh, ban phu ket lai); khong co gi o
    // thu muc cu thi khong khoa/khong cham gi moi lan mo.
    // Dich + ban phu da du thi khong khoa/quet tmp moi lan mo app
    // chi vi thu muc cu con file; chi di tru khi thieu that.
    // Lan chay dau chua co ban cu: khong khoa/quet tmp moi lan mo
    // app chi vi dich chua co; chi di tru khi ban cu that su co.
    const bool needMain = !dest.existsAsFile() && legacy.existsAsFile();
    const bool needBak = legacyDir.getChildFile("configs.json.bak").existsAsFile()
                         && !dir.getChildFile("configs.json.bak").existsAsFile();
    const bool needCorrupt
        = legacyDir.getChildFile("configs.corrupt.json").existsAsFile()
          && !dir.getChildFile("configs.corrupt.json").existsAsFile();
    bool needTimestamped = false;
    if (legacyDir.isDirectory()) {
        int scanned = 0;
        for (auto f : legacyDir.findChildFiles(
                 juce::File::findFiles, false,
                 "configs.corrupt-*.json")) {
            if (++scanned > 4096) {
                // Qua tran van goi di tru de canh bao/mang theo,
                // khong im lang bo sot ban corrupt dung sau tran.
                needTimestamped = true;
                break;
            }
            const auto name = f.getFileName();
            if (name.startsWithIgnoreCase("configs.corrupt-")
                && name.endsWithIgnoreCase(".json")
                && !dir.getChildFile(name).existsAsFile()) {
                needTimestamped = true;
                break;
            }
        }
    }
    if (needMain || needBak || needCorrupt || needTimestamped)
        migrateLegacyConfigsFile(dest, legacy);
    return dest;
}

juce::var ConfigSnapshotStore::emptyRoot() {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("schemaVersion", schemaVersion);
    juce::Array<juce::var> slots;
    for (int i = 0; i < slotCount; ++i) slots.add(juce::var());
    obj->setProperty("slots", juce::var(slots));
    return juce::var(obj);
}

namespace {
// So huu han that: NaN/Infinity/chuoi deu khong phai so hop le.
bool isFiniteNum(const juce::var& v) {
    return (v.isInt() || v.isInt64() || v.isDouble())
           && std::isfinite((double)v);
}
// Kiem mien tren double TRUOC khi cast int: 1e20 bi tu choi, khong UB
// cast tran nhu (int)(double)v cu. Chi cast sau khi da trong [lo,hi].
bool intValueIn(const juce::var& v, int lo, int hi, int* out = nullptr) {
    if (!isFiniteNum(v)) return false;
    const double d = (double)v;
    if (d < (double)lo || d > (double)hi || d != std::floor(d)) return false;
    if (out) *out = (int)d;
    return true;
}
bool hasControlChars(const juce::String& text);
// Khoa schema: truong la o bat ky cap nao bi tu choi kem ten truong,
// khong luu/nap im lang truong khong ai validate.
bool knownKeysOnly(const juce::var& obj,
                   const std::vector<juce::String>& allowed,
                   juce::String* unknown) {
    auto* dyn = obj.getDynamicObject();
    if (dyn == nullptr) return false;
    auto& props = dyn->getProperties();
    for (int i = 0; i < props.size(); ++i) {
        const auto name = props.getName(i).toString();
        if (std::find(allowed.begin(), allowed.end(), name) == allowed.end()) {
            // Ten truong la co the dai hang MB trong file hong: loi
            // bao ra UI chi giu 64 ky tu dau, khong phinh chuoi loi.
            if (unknown)
                // Vong M: ten chua dieu khien/format vo hinh khong
                // in nguyen vao loi UI/log (gia mao hien thi).
                *unknown = hasControlChars(name)
                               ? juce::String::fromUTF8(
                                     "<tên chứa ký tự điều khiển>")
                               : (name.length() > 64
                                      // Vong N: khong cat giua cap
                                      // surrogate astral thanh ky tu le
                                      // trong loi UI/log.
                                      ? name.substring(
                                            0, (name[63] >= 0xd800
                                                && name[63] <= 0xdbff)
                                                   ? 63 : 64) + "..."
                                      : name);
            return false;
        }
    }
    return true;
}
// Ky tu dieu khien theo byte UTF-8: duyet juce_wchar tren Windows
// cat codepoint astral thanh 16-bit, U+10001 thanh 0x0001 bi tu
// choi oan, con byte UTF-8 cua ky tu that luon >= 0x80.
bool hasControlChars(const juce::String& text) {
    const auto utf8 = text.toUTF8();
    const auto* p = (const unsigned char*) utf8.getAddress();
    const size_t n = utf8.sizeInBytes() - 1;
    for (size_t i = 0; i < n; ++i) {
        const auto c = p[i];
        if (c < 0x20 || c == 0x7f) return true;
        // C1 U+0080..U+009F ma hoa C2 80..9F: byte >= 0x80 nen kiem
        // C0 o tren khong thay, hien thi/log van la ky tu dieu khien.
        if (c == 0xc2 && i + 1 < n
            && ((p[i + 1] >= 0x80 && p[i + 1] <= 0x9f)
                || p[i + 1] == 0xad)) // C1 + U+00AD soft hyphen
            return true;
        if (c == 0xd8 && i + 1 < n && p[i + 1] == 0x9c)
            return true; // U+061C arabic letter mark
        if (c == 0xe1 && i + 2 < n && p[i + 1] == 0xa0
            && p[i + 2] == 0x8e)
            return true; // U+180E mongolian vowel separator
        // Bidi override/isolate U+202A..202E, U+2066..2069, tach
        // dong/doan U+2028/U+2029, zero-width U+200B..200F +
        // word-joiner U+2060 va BOM U+FEFF giua chuoi: dao thu tu
        // hien thi hoac lam hai ten/id trong khac nhau ma mat
        // thuong khong phan biet duoc, gia mao UI/trung ten o.
        if (c == 0xe2 && i + 2 < n && p[i + 1] == 0x80
            && ((p[i + 2] >= 0x8b && p[i + 2] <= 0x8f)
                || (p[i + 2] >= 0xa8 && p[i + 2] <= 0xae)))
            return true;
        if (c == 0xe2 && i + 2 < n && p[i + 1] == 0x81
            && (p[i + 2] == 0xa0
                || (p[i + 2] >= 0xa6 && p[i + 2] <= 0xaf)))
            return true; // U+2060 + U+2066..U+206F
        if (c == 0xef && i + 2 < n && p[i + 1] == 0xbb && p[i + 2] == 0xbf)
            return true; // BOM U+FEFF
        if (c == 0xef && i + 2 < n && p[i + 1] == 0xbf
            && p[i + 2] >= 0xb9 && p[i + 2] <= 0xbb)
            return true; // U+FFF9..U+FFFB annotation
        // Vong N: format vo hinh mien Main M/AudioTypes N con sot +
        // variation selector (Menu N): ten/id chi khac nhau o ky tu
        // nay mat thuong khong phan biet, gia mao/trung ten o.
        if (c == 0xcc && i + 1 < n && p[i + 1] == 0x8f)
            return true; // U+034F combining grapheme joiner
        if (c == 0xe1 && i + 2 < n && p[i + 1] == 0x9e
            && (p[i + 2] == 0xb4 || p[i + 2] == 0xb5))
            return true; // U+17B4/U+17B5 khmer inherent
        if (c == 0xe2 && i + 2 < n && p[i + 1] == 0xa0 && p[i + 2] == 0x80)
            return true; // U+2800 braille blank
        if (c == 0xe3 && i + 2 < n && p[i + 1] == 0x85 && p[i + 2] == 0xa4)
            return true; // U+3164 hangul filler
        if (c == 0xef && i + 2 < n && p[i + 1] == 0xbe && p[i + 2] == 0xa0)
            return true; // U+FFA0 halfwidth hangul filler
        if (c == 0xef && i + 2 < n && p[i + 1] == 0xb8
            && p[i + 2] >= 0x80 && p[i + 2] <= 0x8f)
            return true; // U+FE00..U+FE0F variation selector
        if (c == 0xf0 && i + 3 < n && p[i + 1] == 0x9b && p[i + 2] == 0xb2
            && p[i + 3] >= 0xa0 && p[i + 3] <= 0xa3)
            return true; // U+1BCA0..U+1BCA3 shorthand format
        if (c == 0xf0 && i + 3 < n && p[i + 1] == 0x9d && p[i + 2] == 0x85
            && p[i + 3] >= 0xb3 && p[i + 3] <= 0xba)
            return true; // U+1D173..U+1D17A musical begin/end
        if (c == 0xf3 && i + 3 < n && p[i + 1] == 0xa0 && p[i + 2] == 0x80
            && (p[i + 3] == 0x81 || p[i + 3] >= 0xa0))
            return true; // U+E0001 + U+E0020..U+E007F tag
        if (c == 0xf3 && i + 3 < n && p[i + 1] == 0xa0
            && p[i + 2] >= 0x81 && p[i + 2] <= 0x83)
            return true; // U+E0040..U+E00FF tag (phan con lai)
        if (c == 0xf3 && i + 3 < n && p[i + 1] == 0xa0
            && p[i + 2] >= 0x84 && p[i + 2] <= 0x87)
            return true; // U+E0100..U+E01EF variation selector
    }
    return false;
}
// Khoang trang Unicode (NBSP/ogham/en-em/thin/narrow/medium/
// ideographic) trim() JUCE khong chac cat het: ten o toan khoang
// trang nay hien rong ma chon/luu duoc, va trung mat thuong voi
// ten dung dau cach thuong. Chuan hoa ve dau cach thuong de kiem
// rong/trung ten, khong doi ten that da luu.
juce::String normalizedSlotName(const juce::String& text) {
    auto out = text;
    for (auto cp : {0x00a0, 0x1680, 0x2000, 0x2001, 0x2002, 0x2003,
                    0x2004, 0x2005, 0x2006, 0x2007, 0x2008, 0x2009,
                    0x200a, 0x202f, 0x205f, 0x3000})
        out = out.replaceCharacter((juce::juce_wchar) cp, ' ');
    return out.trim();
}
bool hasField(const juce::var& g, const juce::String& k) {
    auto* dyn = g.getDynamicObject();
    return dyn != nullptr && dyn->hasProperty(k);
}

// Validate mot o (entry name+snapshot). Tach rieng de load() cuu tung
// o tot khi mot o hong, thay vi ca document corrupt mat 8 o con lai.
bool validateSlotEntry(const juce::var& s, int i, juce::String* error) {
    auto fail = [&](const juce::String& why) {
        if (error) *error = why;
        return false;
    };
    const juce::String slotLabel = juce::String::fromUTF8("Ô cấu hình ")
                                   + juce::String(i + 1);
    if (!s.isObject() || s.getDynamicObject() == nullptr)
        return fail(slotLabel + juce::String::fromUTF8(" không phải object"));
    juce::String unknown;
    if (!knownKeysOnly(s, {"name", "snapshot"}, &unknown))
        return fail(slotLabel + juce::String::fromUTF8(" có trường lạ ")
                    + unknown);
    auto name = s.getProperty("name", juce::var());
    // Tran tho truoc trim nhu saveSlot: ten trong file hong dai hang
    // MB khong trim/quet toan chuoi moi lan load.
    if (!name.isString() || name.toString().length() > 1024
        || normalizedSlotName(name.toString()).isEmpty()
        || normalizedSlotName(name.toString()).length() > 64
        || hasControlChars(name.toString()))
        return fail(slotLabel + juce::String::fromUTF8(" thiếu tên hợp lệ"));
    auto snap = s.getProperty("snapshot", juce::var());
    if (!snap.isObject() || snap.getDynamicObject() == nullptr)
        return fail(slotLabel + juce::String::fromUTF8(" thiếu snapshot"));
    // Snapshot toan bo phai co du cac nhom chinh; thieu la ban cu/hong,
    // khong nap nua voi roi bao da khoi phuc toan bo.
    for (auto* key : {"device", "engines", "tabs", "ui", "generator", "spl"})
        if (!snap.getProperty(key, juce::var()).isObject())
            return fail(juce::String::fromUTF8("Snapshot ô ")
                        + juce::String(i + 1)
                        + juce::String::fromUTF8(" thiếu nhóm ") + key);
    if (!knownKeysOnly(snap, {"savedAt", "device", "engines", "tabs", "ui",
                              "generator", "spl"}, &unknown))
        return fail(juce::String::fromUTF8("Snapshot ô ")
                    + juce::String(i + 1)
                    + juce::String::fromUTF8(" có trường lạ ") + unknown);
    auto bad = [&](const char* what) {
        return fail(juce::String::fromUTF8("Snapshot ô ")
                    + juce::String(i + 1)
                    + juce::String::fromUTF8(" sai trường ") + what);
    };
    auto badUnknown = [&](const char* group) {
        return fail(juce::String::fromUTF8("Snapshot ô ")
                    + juce::String(i + 1)
                    + juce::String::fromUTF8(" nhóm ") + group
                    + juce::String::fromUTF8(" có trường lạ ") + unknown);
    };
    auto intIn = [&](const juce::var& g, const juce::String& k, int lo, int hi,
                     int* out = nullptr) {
        return intValueIn(g.getProperty(k, juce::var()), lo, hi, out);
    };
    auto numIn = [&](const juce::var& g, const juce::String& k, double lo,
                     double hi) {
        auto v = g.getProperty(k, juce::var());
        return isFiniteNum(v) && (double)v >= lo && (double)v <= hi;
    };
    auto boolF = [](const juce::var& g, const juce::String& k) {
        return g.getProperty(k, juce::var()).isBool();
    };
    auto strF = [](const juce::var& g, const juce::String& k, int maxLen = 256) {
        auto v = g.getProperty(k, juce::var());
        if (!v.isString() || v.toString().length() > maxLen) return false;
        // Ky tu dieu khien/NUL/newline trong ten/id/duong dan lam
        // hong UI/log va co the chen dong gia: tu choi ro.
        return !hasControlChars(v.toString());
    };
    // Truong capture dang luu nhung ban cu co the chua co: co mat thi
    // phai dung kieu/mien, vang mat thi Main dung mac dinh nhu truoc.
    auto optStr = [&](const juce::var& g, const juce::String& k, int maxLen) {
        return !hasField(g, k) || strF(g, k, maxLen);
    };
    auto optBool = [&](const juce::var& g, const juce::String& k) {
        return !hasField(g, k) || boolF(g, k);
    };
    auto optInt = [&](const juce::var& g, const juce::String& k, int lo,
                      int hi) {
        return !hasField(g, k) || intIn(g, k, lo, hi);
    };
    // Truong tuy chon nhung chi nhan dung tap gia tri cua pane do:
    // so nguyen trong khoang chung ma sai pane van bi tu choi.
    auto optIntOneOf = [&](const juce::var& g, const juce::String& k,
                           std::initializer_list<int> allowed) {
        if (!hasField(g, k)) return true;
        int v = 0;
        if (!intIn(g, k, -1000000, 1000000, &v)) return false;
        for (int a : allowed)
            if (v == a) return true;
        return false;
    };
    if (!optStr(snap, "savedAt", 64)) return bad("savedAt");
    auto dev = snap.getProperty("device", juce::var());
    auto eng = snap.getProperty("engines", juce::var());
    auto tb = snap.getProperty("tabs", juce::var());
    auto ui = snap.getProperty("ui", juce::var());
    auto gen = snap.getProperty("generator", juce::var());
    auto spl = snap.getProperty("spl", juce::var());
    {
        std::vector<juce::String> keys = {
            "backend", "rate", "buffer", "inputId", "outputId", "friendlyIn",
            "friendlyOut", "loopback", "activeOutputPreset", "ioIncomplete"};
        for (int c = 0; c < 8; ++c) {
            keys.push_back("inChanName" + juce::String(c));
            keys.push_back("inChanUse" + juce::String(c));
            keys.push_back("calOffsetCh" + juce::String(c));
        }
        for (int c = 0; c < 2; ++c) {
            keys.push_back("outChanName" + juce::String(c));
            keys.push_back("outChanUse" + juce::String(c));
            keys.push_back("trimDb" + juce::String(c));
        }
        for (int c = 0; c < 9; ++c)
            keys.push_back("outputPreset" + juce::String(c));
        if (!knownKeysOnly(dev, keys, &unknown)) return badUnknown("device");
    }
    if (!intIn(dev, "backend", 1, 4) || !intIn(dev, "rate", 1, 3)
        || !intIn(dev, "buffer", 1, 4) || !strF(dev, "inputId")
        || !strF(dev, "outputId") || !boolF(dev, "ioIncomplete")
        || !boolF(dev, "loopback") || !intIn(dev, "activeOutputPreset", 0, 8)
        || !optStr(dev, "friendlyIn", 256) || !optStr(dev, "friendlyOut", 256))
        return bad("device");
    for (int c = 0; c < 9; ++c)
        if (!optStr(dev, "outputPreset" + juce::String(c), 256))
            return bad("device outputPreset");
    // ioIncomplete=false ma thieu id la hong. ioIncomplete=true khi du
    // id van hop le: capture ghi true khi nguoi dung khai thieu I-O
    // (ioIncompleteDeclared) du id cu con do, khong chan oan ban that.
    bool incomplete = (bool)dev.getProperty("ioIncomplete", false);
    bool missingId = dev.getProperty("inputId", "").toString().isEmpty()
                     || dev.getProperty("outputId", "").toString().isEmpty();
    if (missingId && !incomplete) return bad("device.ioIncomplete");
    bool inUse[8] = {};
    for (int c = 0; c < 8; ++c) { juce::String cs(c);
        if (!strF(dev, "inChanName" + cs, 64) || !boolF(dev, "inChanUse" + cs)
            || !numIn(dev, "calOffsetCh" + cs, -50, 150))
            return bad("device in channel");
        inUse[c] = (bool)dev.getProperty("inChanUse" + cs, false); }
    for (int c = 0; c < 2; ++c) { juce::String cs(c);
        if (!strF(dev, "outChanName" + cs, 64) || !boolF(dev, "outChanUse" + cs)
            || !numIn(dev, "trimDb" + cs, -60, 12))
            return bad("device out channel"); }
    {
        std::vector<juce::String> keys = {"specCount", "tfCount", "selected"};
        for (int e = 0; e < 4; ++e) {
            const juce::String es(e);
            for (auto* base : {"delayMs", "bands", "phaseBands", "avg",
                               "enabled", "meaCh", "refCh", "specBands",
                               "deviceId", "specName", "specColor", "specChan",
                               "specWeight", "specAvg", "specFft", "tfName",
                               "tfColor", "traceDbOffset", "specRunning",
                               "tfRunning", "tfTopMode"})
                keys.push_back(juce::String(base) + es);
        }
        if (!knownKeysOnly(eng, keys, &unknown)) return badUnknown("engines");
    }
    int specCount = 0, tfCount = 0, selected = 0;
    if (!intIn(eng, "specCount", 0, 4, &specCount)
        || !intIn(eng, "tfCount", 0, 4, &tfCount)
        || !intIn(eng, "selected", 0, 3, &selected))
        return bad("engines count");
    if (selected >= juce::jmax(1, juce::jmax(specCount, tfCount)))
        return bad("engines.selected");
    auto octOk = [&](const juce::var& g, const juce::String& k) {
        int v = 0;
        return intIn(g, k, 3, 48, &v)
               && (v == 3 || v == 6 || v == 12 || v == 24 || v == 48);
    };
    for (int e = 0; e < 4; ++e) {
        juce::String es(e);
        int avg = 0, specAvg = 0, fft = 0, meaCh = 0, refCh = 0, specChan = 0;
        if (!numIn(eng, "delayMs" + es, -100, 100) || !octOk(eng, "bands" + es)
            || !octOk(eng, "phaseBands" + es) || !octOk(eng, "specBands" + es)
            || !intIn(eng, "avg" + es, 0, 64, &avg)
            || !(avg == 0 || avg == 1 || avg == 2 || avg == 4 || avg == 6
                 || avg == 8 || avg == 16 || avg == 32 || avg == 64)
            || !intIn(eng, "specAvg" + es, -1, 64, &specAvg)
            || !(specAvg == -1 || specAvg == 1 || specAvg == 2 || specAvg == 4
                 || specAvg == 8 || specAvg == 16 || specAvg == 32
                 || specAvg == 64)
            || !boolF(eng, "enabled" + es)
            || !intIn(eng, "meaCh" + es, 0, 7, &meaCh)
            || !intIn(eng, "refCh" + es, 0, 7, &refCh)
            || !intIn(eng, "specChan" + es, 0, 7, &specChan)
            || !intIn(eng, "specColor" + es, 0, 3)
            || !intIn(eng, "tfColor" + es, 0, 3)
            || !intIn(eng, "specWeight" + es, 0, 4)
            || !intIn(eng, "specFft" + es, 4096, 32768, &fft)
            || !(fft == 4096 || fft == 8192 || fft == 16384 || fft == 32768)
            || !numIn(eng, "traceDbOffset" + es, -60, 60)
            || !boolF(eng, "specRunning" + es) || !boolF(eng, "tfRunning" + es)
            || !optStr(eng, "deviceId" + es, 512)
            || !optStr(eng, "specName" + es, 64)
            || !optStr(eng, "tfName" + es, 64)
            // Snapshot cu chua co tfTopMode: mac dinh Lin khi nap,
            // co truong thi phai dung 0 Lin/1 Log/2 ETC.
            || !optInt(eng, "tfTopMode" + es, 0, 2))
            return bad("engines slot");
        // Engine dang khai moi doi chieu kenh: TF Mea phai khac Ref va
        // ca Mea/Ref/Spectrum phai nam tren kenh da tick Use. Slot chua
        // khai (ngoai specCount/tfCount) chi kiem mien 0..7 o tren, de
        // snapshot chua khai engine nao van hop le.
        if (e < tfCount && (meaCh == refCh || !inUse[meaCh] || !inUse[refCh]))
            return bad("engines mea/ref/use");
        if (e < specCount && !inUse[specChan])
            return bad("engines specChan/use");
    }
    {
        std::vector<juce::String> keys = {"count", "active"};
        for (int t = 0; t < 9; ++t) {
            const juce::String ts(t);
            for (auto* base : {"name", "tfView", "showData", "showCtrl", "mode"})
                keys.push_back(juce::String(base) + ts);
        }
        if (!knownKeysOnly(tb, keys, &unknown)) return badUnknown("tabs");
    }
    int tabCount = 0, tabActive = 0;
    if (!intIn(tb, "count", 1, 9, &tabCount)
        || !intIn(tb, "active", 0, 8, &tabActive) || tabActive >= tabCount)
        return bad("tabs");
    for (int t = 0; t < 9; ++t) {
        juce::String ts(t);
        if (t < tabCount) {
            if (!strF(tb, "name" + ts, 64)
                || tb.getProperty("name" + ts, "").toString().trim().isEmpty()
                || !boolF(tb, "tfView" + ts) || !boolF(tb, "showData" + ts)
                || !boolF(tb, "showCtrl" + ts) || !intIn(tb, "mode" + ts, 0, 2))
                return bad("tabs slot");
        } else if (!optStr(tb, "name" + ts, 64)
                   || !optBool(tb, "tfView" + ts)
                   || !optBool(tb, "showData" + ts)
                   || !optBool(tb, "showCtrl" + ts)
                   || !optInt(tb, "mode" + ts, 0, 2)) {
            return bad("tabs slot");
        }
    }
    {
        std::vector<juce::String> keys = {
            "mode", "tfView", "showData", "showCtrl", "showTab", "showCommand",
            "showMeters", "lightSkin", "dbTop", "dbBottom", "fMin", "fMax",
            "tfMagTop", "tfMagBottom", "showSpectro", "showArchived",
            "peakHold"};
        for (int i = 0; i < 2; ++i)
            keys.push_back("specFrameType" + juce::String(i));
        for (int i = 0; i < 3; ++i) {
            keys.push_back("tfFrameType" + juce::String(i));
            keys.push_back("tfSlotVisible" + juce::String(i));
        }
        if (!knownKeysOnly(ui, keys, &unknown)) return badUnknown("ui");
    }
    if (!intIn(ui, "mode", 0, 2) || !boolF(ui, "tfView")
        || !boolF(ui, "showData") || !boolF(ui, "showCtrl")
        || !boolF(ui, "lightSkin")
        || !optBool(ui, "showTab") || !optBool(ui, "showCommand")
        || !optBool(ui, "showMeters") || !optBool(ui, "showSpectro")
        || !optBool(ui, "showArchived") || !optBool(ui, "peakHold")
        || !optInt(ui, "specFrameType0", 0, 1)
        || !optInt(ui, "specFrameType1", 0, 1)
        // tfFrameType theo tung pane TF: pane tren 0/3/4, pane giua
        // 1/5/6/2, pane duoi 2/5/1/6. Gia tri cua pane khac (du
        // trong 0..6) la snapshot hong, khong nap roi hien sai khung.
        || !optIntOneOf(ui, "tfFrameType0", {0, 3, 4})
        || !optIntOneOf(ui, "tfFrameType1", {1, 5, 6, 2})
        || !optIntOneOf(ui, "tfFrameType2", {2, 5, 1, 6})
        || !optBool(ui, "tfSlotVisible0") || !optBool(ui, "tfSlotVisible1")
        || !optBool(ui, "tfSlotVisible2")
        || !numIn(ui, "dbTop", -60, 30) || !numIn(ui, "dbBottom", -140, 30)
        || (double)ui.getProperty("dbBottom", 0)
               > (double)ui.getProperty("dbTop", 0) - 6
        || !numIn(ui, "fMin", 10, 19999) || !numIn(ui, "fMax", 0, 40000)
        || (double)ui.getProperty("fMax", 0)
               <= (double)ui.getProperty("fMin", 0) * 2
        || !numIn(ui, "tfMagTop", -40, 40) || !numIn(ui, "tfMagBottom", -40, 40)
        || (double)ui.getProperty("tfMagTop", 0)
               <= (double)ui.getProperty("tfMagBottom", 0))
        return bad("ui");
    if (!knownKeysOnly(gen, {"type", "freq", "levelDb", "mask", "wavPath"},
                       &unknown))
        return badUnknown("generator");
    // Generator: freq/level dung mien UI, mask 1..3. Type 5 = WAV
    // (thu tu genBox Main): chon WAV ma wavPath rong la snapshot thieu
    // file, tu choi ngay thay vi nap roi moi bao.
    int genType = 0;
    if (!intIn(gen, "type", 0, 7, &genType)
        || !numIn(gen, "freq", 10, 20000)
        || !numIn(gen, "levelDb", -60, 0) || !intIn(gen, "mask", 1, 3)
        || !strF(gen, "wavPath", 1024)
        || (genType == 5
            && gen.getProperty("wavPath", "").toString().trim().isEmpty()))
        return bad("generator");
    if (!knownKeysOnly(spl, {"weight", "fast", "calOffset"}, &unknown))
        return badUnknown("spl");
    if (!intIn(spl, "weight", 0, 2) || !boolF(spl, "fast")
        || !numIn(spl, "calOffset", -50, 150))
        return bad("spl");
    return true;
}

// Cau truc root: object + schemaVersion nguyen dung + dung 9 o + khong
// truong la. Hong cau truc thi khong cuu tung o duoc (khong biet o nao
// la o nao); hong tung o thi load() cuu cac o tot con lai.
bool rootStructureOk(const juce::var& root, juce::String* error) {
    auto fail = [&](const juce::String& why) {
        if (error) *error = why;
        return false;
    };
    if (!root.isObject() || root.getDynamicObject() == nullptr)
        return fail(juce::String::fromUTF8("configs.json không phải object JSON"));
    juce::String unknown;
    if (!knownKeysOnly(root, {"schemaVersion", "slots"}, &unknown))
        return fail(juce::String::fromUTF8("configs.json có trường lạ ")
                    + unknown);
    // 1.9 khong duoc ep (int) thanh 1: phai nguyen dung schemaVersion.
    if (!intValueIn(root.getProperty("schemaVersion", juce::var()),
                    ConfigSnapshotStore::schemaVersion,
                    ConfigSnapshotStore::schemaVersion))
        return fail(juce::String::fromUTF8("configs.json schemaVersion không hỗ trợ"));
    auto slots = root.getProperty("slots", juce::var());
    if (!slots.isArray() || slots.getArray() == nullptr
        || slots.getArray()->size() != ConfigSnapshotStore::slotCount)
        return fail(juce::String::fromUTF8("configs.json phải có đúng 9 ô cấu hình"));
    return true;
}

// --- Legacy cfg v0630 helpers ---
// Doc key=value: dong khong co dau = bo qua, khoa trung lay gia tri
// sau cung (nhu .ps1 nap cfg + SettingsStore::legacyKv). BOM UTF-8
// dau file (Out-File -Encoding UTF8 cua PS5.1 ghi BOM) bo khoi khoa
// dau tien, khong thi khoa dau tien khong bao gio khop.
std::map<juce::String, juce::String> legacyCfgKv(const juce::String& text) {
    // Chi giu khoa importLegacyCfgV0630 that su doc: cfg 1 MiB
    // chua hang chuc nghin khoa la khong phinh map/giu chuoi rac,
    // khoa la von bi bo qua o duoi.
    auto knownKey = [](const juce::String& key) {
        for (auto* k : {"Driver", "AsioClsid", "AsioDriver",
                        "InWasapiId", "OutWasapiId", "In", "Out",
                        "Friendly", "InWasapi", "OutWasapi", "Cal"})
            if (key == k) return true;
        for (int c = 1; c <= 8; ++c)
            if (key == "In" + juce::String(c) + "Cal") return true;
        return false;
    };
    std::map<juce::String, juce::String> kv;
    for (auto line : juce::StringArray::fromLines(text)) {
        const int eq = line.indexOfChar('=');
        if (eq <= 0) continue;
        // Cat bien trim bang chi so, khong sao chep/trim dong khong
        // lo: khoa da biet dai toi da 11 ky tu, gia tri dung duoc
        // toi da 256 (id/friendly) nen tran luu 1024 la du; gia tri
        // da trim dai hon thi luu dau hieu hong de parse/usable tu
        // choi, khong cat thanh gia tri khac dung duoc im lang.
        int keyBegin = 0, keyEnd = eq;
        while (keyBegin < keyEnd
               && juce::CharacterFunctions::isWhitespace(line[keyBegin]))
            ++keyBegin;
        if (keyBegin < keyEnd
            && line[keyBegin] == (juce::juce_wchar) 0xfeff)
            ++keyBegin;
        while (keyBegin < keyEnd
               && juce::CharacterFunctions::isWhitespace(line[keyBegin]))
            ++keyBegin;
        while (keyEnd > keyBegin
               && juce::CharacterFunctions::isWhitespace(line[keyEnd - 1]))
            --keyEnd;
        if (keyEnd - keyBegin <= 0 || keyEnd - keyBegin > 32) continue;
        const auto key = line.substring(keyBegin, keyEnd);
        if (!knownKey(key)) continue;
        int valBegin = eq + 1, valEnd = line.length();
        while (valBegin < valEnd
               && juce::CharacterFunctions::isWhitespace(line[valBegin]))
            ++valBegin;
        while (valEnd > valBegin
               && juce::CharacterFunctions::isWhitespace(line[valEnd - 1]))
            --valEnd;
        kv[key] = valEnd - valBegin > 1024
                      ? juce::String::charToString((juce::juce_wchar) 1)
                      : line.substring(valBegin, valEnd);
    }
    return kv;
}
// Parse so tron chuoi nhu SettingsStore::legacyParseNum: "--1",
// "1abc", "1.2.3", "NaN", "Infinity" bi tu choi, khong lay tien to.
bool legacyCfgParseNum(const juce::String& text, double& value) {
    // Tran tho/da trim truoc replace/quet: so Cal that ngan, chuoi
    // khong lo bi tu choi giu nguyen value cho nguoi goi.
    if (text.length() > 1024) return false;
    // Vong N: so dan tu tai lieu/web dung dau tru U+2212/gach noi
    // U+2010..U+2015, NBSP va format vo hinh nhu Stage5/Capture N:
    // chuan hoa ASCII/bo format truoc parse, ky tu la van bi chan
    // o vong quet duoi.
    auto cleaned = text;
    for (auto cp : {0x2212, 0x2010, 0x2011, 0x2012, 0x2013, 0x2014,
                    0x2015})
        cleaned = cleaned.replaceCharacter((juce::juce_wchar) cp, '-');
    cleaned = normalizedSlotName(cleaned);
    const auto trimmed = cleaned.trim();
    if (trimmed.length() > 64) return false;
    auto t = trimmed.replace(",", ".");
    // Bo format vo hinh/VS con sot khoi so (hasControlChars chan o
    // ten/id, o so thi bo qua nhu Stage5 N): quet codepoint BMP.
    {
        juce::String kept;
        for (int k = 0; k < t.length(); ++k) {
            const auto ch = t[k];
            if (ch == 0x00ad || ch == 0x034f || ch == 0x061c
                || ch == 0x17b4 || ch == 0x17b5 || ch == 0x180e
                || (ch >= 0x200b && ch <= 0x200f)
                || (ch >= 0x202a && ch <= 0x202e)
                || ch == 0x2060 || (ch >= 0x2066 && ch <= 0x206f)
                || ch == 0x2800 || ch == 0x3164 || ch == 0xfeff
                || (ch >= 0xfe00 && ch <= 0xfe0f) || ch == 0xffa0
                || (ch >= 0xfff9 && ch <= 0xfffb))
                continue;
            kept += juce::String::charToString(ch);
        }
        t = kept;
    }
    if (t.isEmpty()) return false;
    int i = 0;
    if (t[i] == '+' || t[i] == '-') ++i;
    bool digit = false;
    while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
        digit = true; ++i;
    }
    if (i < t.length() && t[i] == '.') {
        ++i;
        while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
            digit = true; ++i;
        }
    }
    if (!digit) return false;
    if (i < t.length() && (t[i] == 'e' || t[i] == 'E')) {
        ++i;
        if (i < t.length() && (t[i] == '+' || t[i] == '-')) ++i;
        bool expDigit = false;
        while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
            expDigit = true; ++i;
        }
        if (!expDigit) return false;
    }
    if (i != t.length()) return false;
    value = t.getDoubleValue();
    return std::isfinite(value);
}
// Gia tri legacy dung duoc lam id/friendly: khong rong, khong phai
// placeholder "(...)" cua combo chua chon (.ps1 tu xoa Out dang
// "(...)" khi luu), khong qua gioi han validate 256 ky tu. Sai thi
// bo qua truong, khong cat im lang thanh id khac.
bool legacyCfgUsable(const std::map<juce::String, juce::String>& kv,
                     const char* key, juce::String& out) {
    auto it = kv.find(key);
    if (it == kv.end() || it->second.length() > 1024) return false;
    out = it->second.trim();
    return normalizedSlotName(out).isNotEmpty()
           && !out.startsWithChar('(')
           && out.length() <= 256 && !hasControlChars(out);
}
} // namespace

bool ConfigSnapshotStore::validate(const juce::var& root, juce::String* error) {
    if (!rootStructureOk(root, error)) return false;
    auto slots = root.getProperty("slots", juce::var());
    juce::StringArray names;
    for (int i = 0; i < slotCount; ++i) {
        auto s = (*slots.getArray())[(size_t)i];
        if (s.isVoid() || s.isUndefined()) continue;
        if (!validateSlotEntry(s, i, error)) return false;
        // Vong N: trung ten so tren ban chuan hoa khoang trang
        // Unicode, "Dan cuoi" NBSP khong gia mao ten dau cach thuong.
        const auto nm = normalizedSlotName(
            s.getProperty("name", "").toString());
        for (auto& seen : names)
            if (seen.equalsIgnoreCase(nm)) {
                if (error)
                    *error = juce::String::fromUTF8("Trùng tên ô cấu hình: ")
                             + nm;
                return false;
            }
        names.add(nm);
    }
    return true;
}

bool ConfigSnapshotStore::importLegacyCfgV0630(const juce::var& baseSnapshot,
                                               const juce::String& cfgText,
                                               juce::var& outSnapshot,
                                               juce::String* error) {
    if (cfgText.length() > 1024 * 1024) {
        if (error)
            *error = juce::String::fromUTF8(
                "File cfg cũ quá 1 MiB, không nhập");
        return false;
    }
    // Snapshot nen phai hop le nguyen ven truoc khi de legacy len:
    // validate dung validateSlotEntry nhu mot o that, khong nap nua
    // voi len nen hong roi bao da nhap xong.
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty("name", "legacy-base");
        entry->setProperty("snapshot", baseSnapshot);
        juce::String baseError;
        if (!validateSlotEntry(juce::var(entry), 0, &baseError)) {
            if (error)
                *error = juce::String::fromUTF8(
                             "Snapshot nền không hợp lệ, không nhập cfg cũ: ")
                         + baseError;
            return false;
        }
    }
    // Ban sao sau qua JSON: sua device khong cham snapshot nen cua
    // Main (DynamicObject dung chung), ke ca khi nhap that bai giua
    // chung. Nen da validate nen JSON parse lai phai thanh cong.
    auto snap = juce::JSON::parse(juce::JSON::toString(baseSnapshot));
    auto* dev = snap.getProperty("device", juce::var()).getDynamicObject();
    if (dev == nullptr) {
        if (error)
            *error = juce::String::fromUTF8(
                "Snapshot nền thiếu nhóm device, không nhập cfg cũ");
        return false;
    }
    const auto kv = legacyCfgKv(cfgText);
    // DynamicObject::getProperty chi 1 doi so (khac var::getProperty
    // 2 doi so): thieu khoa tra var void -> mac dinh 4 nhu truoc.
    const juce::var backendVar = dev->getProperty("backend");
    const int baseBackend = backendVar.isVoid() ? 4 : (int) backendVar;
    // Driver: WinMM=1, WASAPI=2 Shared/3 Exclusive (cfg cu khong ghi
    // shared/exclusive: nen dang WASAPI thi giu nguyen 2/3, nen khac
    // thi Shared nhu .ps1), ASIO=4. Driver la/rong bo qua, giu nen.
    int backend = baseBackend;
    bool driverKnown = false;
    auto driverIt = kv.find("Driver");
    if (driverIt != kv.end()) {
        const auto d = driverIt->second.trim();
        if (d.equalsIgnoreCase("WinMM")) { backend = 1; driverKnown = true; }
        else if (d.equalsIgnoreCase("WASAPI")) {
            backend = (baseBackend == 2 || baseBackend == 3) ? baseBackend : 2;
            driverKnown = true;
        } else if (d.equalsIgnoreCase("ASIO")) { backend = 4; driverKnown = true; }
    }
    if (driverKnown) dev->setProperty("backend", backend);
    const bool backendChanged = driverKnown
        && ((backend == 1) != (baseBackend == 1)
            || (backend == 4) != (baseBackend == 4)
            || ((backend == 2 || backend == 3)
                != (baseBackend == 2 || baseBackend == 3)));
    // Id theo dung Driver hieu luc. ASIO mot thiet bi cho ca thu/phat:
    // AsioClsid uu tien "asio:{CLSID}" nhu DeviceInfo.id C++, thieu
    // CLSID moi "asio:<ten driver>" (Main/AsioBackend nhan id cu).
    // WASAPI giu nguyen endpoint id legacy nhu SettingsStore (khong
    // bia tien to wasapi: ContainerId khac endpoint GUID, thiet bi
    // vang mat thi Main bao incomplete, khong mo nham). WinMM giu ten
    // legacy In/Out (idx khong co trong schema snapshot).
    juce::String inId, outId;
    bool haveIn = false, haveOut = false;
    if (backend == 4) {
        juce::String asioId;
        if (legacyCfgUsable(kv, "AsioClsid", asioId)
            || legacyCfgUsable(kv, "AsioDriver", asioId)) {
            // Tien to hoa/thuong tuy y trong cfg cu ("ASIO:{...}"):
            // chuan hoa ve "asio:" thay vi chong thanh "asio:ASIO:...".
            if (asioId.startsWithIgnoreCase("asio:"))
                asioId = "asio:" + asioId.substring(5);
            else
                asioId = "asio:" + asioId;
            if (asioId.length() <= 256) {
                inId = outId = asioId;
                haveIn = haveOut = true;
            }
        }
    } else if (backend == 2 || backend == 3) {
        haveIn = legacyCfgUsable(kv, "InWasapiId", inId);
        haveOut = legacyCfgUsable(kv, "OutWasapiId", outId);
    } else {
        haveIn = legacyCfgUsable(kv, "In", inId);
        haveOut = legacyCfgUsable(kv, "Out", outId);
    }
    if (haveIn) dev->setProperty("inputId", inId);
    if (haveOut) dev->setProperty("outputId", outId);
    // Doi Driver ma cfg khong co id cho Driver moi: xoa id cu cua
    // Driver khac + incomplete, khong giu id WASAPI duoi backend ASIO
    // de Main mo nham. Cung Driver thi id thieu giu nguyen nen.
    if (backendChanged && !haveIn) dev->setProperty("inputId", "");
    if (backendChanged && !haveOut) dev->setProperty("outputId", "");
    const bool missingId
        = dev->getProperty("inputId").toString().isEmpty()
          || dev->getProperty("outputId").toString().isEmpty();
    if (missingId)
        dev->setProperty("ioIncomplete", true);
    else if (haveIn && haveOut)
        dev->setProperty("ioIncomplete", false);
    // Friendly: Friendly la ten than thien thu (SettingsStore map
    // friendlyIn), thieu thi ten thiet bi theo Driver; phat tu ten
    // Out/OutWasapi, ASIO dung ten driver cho ca hai phia.
    juce::String friendly;
    if (legacyCfgUsable(kv, "Friendly", friendly)
        || (backend == 4 && legacyCfgUsable(kv, "AsioDriver", friendly))
        || ((backend == 2 || backend == 3)
            && legacyCfgUsable(kv, "InWasapi", friendly))
        || (backend == 1 && legacyCfgUsable(kv, "In", friendly)))
        dev->setProperty("friendlyIn", friendly);
    if ((backend == 4 && legacyCfgUsable(kv, "AsioDriver", friendly))
        || (backend == 4 && legacyCfgUsable(kv, "Friendly", friendly))
        || ((backend == 2 || backend == 3)
            && legacyCfgUsable(kv, "OutWasapi", friendly))
        || (backend == 1 && legacyCfgUsable(kv, "Out", friendly)))
        dev->setProperty("friendlyOut", friendly);
    // Cal chung v0630 ap In1/In2 nhu SettingsStore; InNCal rieng
    // (txt 8 kenh moi hon) ghi de tung kenh, da khai ma hong/ngoai
    // -50..150 thi ve 0 dung kenh do, khong kep/giu Cal chung.
    // Cal sai/thieu: giu nguyen nen, khong dat 0 im lang.
    double cal = 0;
    auto calIt = kv.find("Cal");
    if (calIt != kv.end() && legacyCfgParseNum(calIt->second, cal)
        && cal >= -50.0 && cal <= 150.0) {
        dev->setProperty("calOffsetCh0", cal);
        dev->setProperty("calOffsetCh1", cal);
    }
    for (int c = 0; c < 8; ++c) {
        auto it = kv.find("In" + juce::String(c + 1) + "Cal");
        // Khoa co mat nhung gia tri rong = chua khai, giu nen/Cal
        // chung nhu Cal rong; chi gia tri co noi dung ma hong moi ve 0.
        if (it == kv.end() || it->second.trim().isEmpty()) continue;
        double v = 0;
        dev->setProperty("calOffsetCh" + juce::String(c),
                         legacyCfgParseNum(it->second, v)
                                     && v >= -50.0 && v <= 150.0
                             ? v : 0.0);
    }
    // Validate lai ket qua truoc khi tra; hong thi khong giao ban
    // nua voi, outSnapshot giu nguyen gia tri nguoi goi dang co.
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty("name", "legacy-result");
        entry->setProperty("snapshot", snap);
        juce::String resultError;
        if (!validateSlotEntry(juce::var(entry), 0, &resultError)) {
            if (error)
                *error = juce::String::fromUTF8(
                             "Cfg cũ cho snapshot không hợp lệ: ")
                         + resultError;
            return false;
        }
    }
    outSnapshot = snap;
    if (error) *error = {};
    return true;
}

ConfigSnapshotStore::Document ConfigSnapshotStore::load() const {
    Document doc;
    doc.exists = file_.existsAsFile();
    if (pathExistsNonRegular(effectiveDestFile(file_))) {
        doc.exists = true;
        doc.corrupt = true;
        doc.error = juce::String::fromUTF8(
            "configs.json không phải file thường, không nạp được");
        doc.root = emptyRoot();
        return doc;
    }
    if (file_.isDirectory()) {
        doc.exists = true;
        doc.corrupt = true;
        doc.error = juce::String::fromUTF8(
            "configs.json đang là thư mục, không nạp được");
        doc.root = emptyRoot();
        return doc;
    }
    if (!doc.exists) { doc.root = emptyRoot(); return doc; }
    juce::String text;
    if (!readConfigText(file_, text) || text.isEmpty()) {
        // File vua bi xoa giua kiem tra ton tai va doc: coi nhu chua
        // co file, khong bao corrupt oan.
        if (!file_.existsAsFile() && !file_.isDirectory()) {
            doc.exists = false;
            doc.root = emptyRoot();
            return doc;
        }
        doc.corrupt = true;
        doc.error = file_.getSize() == 0
            ? juce::String::fromUTF8("configs.json rỗng")
            : file_.getSize() > maxConfigBytes
                  ? juce::String::fromUTF8(
                        "configs.json quá 4 MiB, không nạp")
                  : juce::String::fromUTF8(
                        "Không đọc được configs.json (quyền/khóa/mã hóa file)");
        doc.root = emptyRoot();
        return doc;
    }
    if (!jsonTextShapeOk(text)) {
        doc.corrupt = true;
        doc.error = juce::String::fromUTF8(
            "configs.json không phải một object JSON nguyên vẹn "
            "(lồng quá sâu hoặc thừa dữ liệu sau object)");
        doc.root = emptyRoot();
        return doc;
    }
    auto root = juce::JSON::parse(text);
    juce::String error;
    if (!rootStructureOk(root, &error)) {
        doc.corrupt = true;
        doc.error = error;
        doc.root = emptyRoot();
        return doc;
    }
    // Cuu tung o: o hong thanh o trong + bao ro o nao, 8 o tot giu
    // nguyen de lan luu sau khong xoa mat chung. corrupt=true de
    // saveSlot sao luu file goc thanh configs.corrupt*.json truoc khi
    // ghi de, va Main hien canh bao kem error nay.
    auto slots = root.getProperty("slots", juce::var());
    juce::StringArray badSlots, names;
    juce::String firstError;
    int goodSlots = 0;
    for (int i = 0; i < slotCount; ++i) {
        auto s = (*slots.getArray())[(size_t)i];
        if (s.isVoid() || s.isUndefined()) continue;
        juce::String slotError;
        bool ok = validateSlotEntry(s, i, &slotError);
        if (ok) {
            const auto nm = s.getProperty("name", "").toString().trim();
            for (auto& seen : names)
                if (seen.equalsIgnoreCase(nm)) {
                    ok = false;
                    slotError = juce::String::fromUTF8("Trùng tên ô cấu hình: ")
                                + nm;
                }
            if (ok) names.add(nm);
        }
        if (!ok) {
            if (firstError.isEmpty()) firstError = slotError;
            badSlots.add(juce::String::fromUTF8("ô ") + juce::String(i + 1));
            slots.getArray()->set(i, juce::var());
        } else {
            ++goodSlots;
        }
    }
    doc.root = root;
    if (!badSlots.isEmpty()) {
        doc.corrupt = true;
        doc.error = juce::String::fromUTF8("configs.json hỏng ")
                    + badSlots.joinIntoString(", ")
                    + juce::String::fromUTF8(" (") + firstError
                    + (goodSlots > 0
                           ? juce::String::fromUTF8("); đã cứu ")
                                 + juce::String(goodSlots)
                                 + juce::String::fromUTF8(" ô tốt còn lại")
                           : juce::String::fromUTF8(
                                 "); không cứu được ô nào"));
    }
    return doc;
}

juce::var ConfigSnapshotStore::slotSnapshot(const juce::var& root, int slot) {
    if (slot < 0 || slot >= slotCount || !validate(root)) return {};
    auto s = (*root.getProperty("slots", juce::var()).getArray())[(size_t)slot];
    if (!s.isObject()) return {};
    return s.getProperty("snapshot", juce::var());
}

juce::String ConfigSnapshotStore::slotName(const juce::var& root, int slot) {
    if (slot < 0 || slot >= slotCount || !validate(root)) return {};
    auto s = (*root.getProperty("slots", juce::var()).getArray())[(size_t)slot];
    if (!s.isObject()) return {};
    return s.getProperty("name", "").toString();
}

bool ConfigSnapshotStore::saveSlot(int slot, const juce::String& name,
                                   const juce::var& snapshot,
                                   juce::String* error) const {
    if (slot < 0 || slot >= slotCount) {
        if (error) *error = juce::String::fromUTF8("Ô cấu hình ngoài 1..9");
        return false;
    }
    // Chan do dai tho truoc trim/quet: ten o that toi da 64 ky tu,
    // chuoi khong lo chi ton bo nho/quet validate oan.
    if (name.length() > 1024) {
        if (error)
            *error = juce::String::fromUTF8(
                "Tên ô cấu hình quá dài, không cắt im lặng");
        return false;
    }
    const auto trimmedName = normalizedSlotName(name).isEmpty()
                                 ? juce::String()
                                 : name.trim();
    if (normalizedSlotName(name).length() > 64) {
        if (error)
            *error = juce::String::fromUTF8(
                "Tên ô cấu hình quá 64 ký tự, không cắt im lặng");
        return false;
    }
    // Ghi vao dich symlink neu co: thay nguyen tu tren duong dan
    // link se pha link, dich link giu ban cu. Khoa/tmp/.bak/corrupt
    // deu canh dich that.
    const auto destFile = effectiveDestFile(file_);
    ConfigFileLock lock(destFile);
    if (!lock.locked()) {
        if (error)
            *error = juce::String::fromUTF8(
                "configs.json đang được tiến trình khác giữ, chưa lưu");
        return false;
    }
    pruneStaleTmp(destFile);
    if (destFile.isDirectory() || pathExistsNonRegular(destFile)) {
        if (error)
            *error = juce::String::fromUTF8(
                "configs.json không phải file thường, không ghi đè");
        return false;
    }
    // Vong M: nap dung dich da khoa/giai link, link bi doi giua
    // luc giai va nap khong lam luu dua tren document cua file khac.
    auto doc = ConfigSnapshotStore(destFile).load();
    auto root = doc.root;
    auto* entry = new juce::DynamicObject();
    entry->setProperty("name", trimmedName.isEmpty()
                                   ? juce::String::fromUTF8("Cấu hình ")
                                         + juce::String(slot + 1)
                                   : trimmedName);
    entry->setProperty("snapshot", snapshot);
    auto slots = root.getProperty("slots", juce::var());
    slots.getArray()->set(slot, juce::var(entry));
    // Validate ca root moi (gom trung ten voi 8 o con lai) truoc khi
    // cham file: snapshot sai thi file cu giu nguyen.
    if (!validate(root, error)) return false;
    auto parent = destFile.getParentDirectory();
    if (!parent.isDirectory() && !parent.createDirectory()) {
        if (error)
            *error = juce::String::fromUTF8("Không tạo được thư mục configs.json");
        return false;
    }
    // File cu hong (ke ca hong mot o da cuu): sao luu goc truoc khi ghi
    // de, khong ghi de ban corrupt cu khac noi dung, copy loi thi dung.
    if (doc.corrupt && destFile.existsAsFile()) {
        auto backup = destFile.getSiblingFile(corruptSiblingName(destFile));
        // So nguyen byte (tran sao chep 64 MiB), khong so text 4 MiB:
        // ban hong khong giai ma duoc/qua 4 MiB giong het ban sao cu
        // khong sinh them file corrupt-<thoi gian> moi lan luu.
        juce::MemoryBlock backupBytes, currentBytes;
        const bool sameBackup = !sameEffectivePath(backup, destFile)
            && backup.existsAsFile()
            && readFileBytesCapped(backup, 64 * 1024 * 1024, backupBytes)
            && readFileBytesCapped(destFile, 64 * 1024 * 1024, currentBytes)
            && backupBytes == currentBytes;
        bool backedUp = sameBackup;
        if (!backedUp && !backup.existsAsFile())
            backedUp = atomicCopyDurable(destFile, backup);
        // Ban sao chinh khac noi dung: ghi ban timestamped khong ghi
        // de (noReplace), trung ten thi doi ten khac, khong de mat
        // ban corrupt truoc do cung mili-giay/ngau nhien.
        for (int attempt = 0; attempt < 8 && !backedUp; ++attempt) {
            backup = destFile.getSiblingFile(
                truncatedFileName(destFile.getFileNameWithoutExtension(),
                                  190)
                + ".corrupt-"
                + juce::String(juce::Time::currentTimeMillis()) + "-"
                + juce::String(juce::Random().nextInt(1000000000)) + ".json");
            if (backup.exists()) continue;
            backedUp = atomicCopyDurable(destFile, backup, true);
            if (!backedUp && !backup.exists()) break; // loi that, khong thu mu
        }
        if (!backedUp) {
            if (error)
                *error = juce::String::fromUTF8(
                    "Không sao lưu được configs.json hỏng, không ghi đè");
            return false;
        }
    }
    // Tmp duy nhat theo thoi gian+ngau nhien: hai instance/luu dong
    // thoi khong tranh mot ten configs.tmp.json co dinh.
    juce::File tmp;
    const auto written = juce::JSON::toString(root);
    if ((long long) written.toUTF8().sizeInBytes() - 1 > maxConfigBytes) {
        if (error)
            *error = juce::String::fromUTF8(
                "configs.json sau khi lưu quá 4 MiB, không ghi");
        return false;
    }
    // Ghi tam CREATE_NEW + FlushFileBuffers truoc khi thay: mat dien
    // sau khi thay khong de lai configs.json nua voi/trong, tam trung
    // ten instance khac thi doi ten khac khong ghi de tam cua nhau.
    bool tmpWritten = false;
    for (int attempt = 0; attempt < 8 && !tmpWritten; ++attempt) {
        tmp = uniqueSiblingTmp(destFile, "tmp");
        const auto result = writeTextDurable(tmp, written, true);
        tmpWritten = result == WriteResult::ok;
        if (result == WriteResult::failed) break;
    }
    if (!tmpWritten) {
        if (error) *error = juce::String::fromUTF8("Không ghi được file tạm configs");
        return false;
    }
    juce::String tmpText;
    if (!readConfigText(tmp, tmpText)
        || !validate(juce::JSON::parse(tmpText), error)) {
        tmp.deleteFile();
        return false;
    }
    // .bak ban tot truoc: chi cap nhat khi file hien tai khong hong,
    // de ban hong khong de mat ban tot cuoi cung. Trang thai dich
    // truoc khi ghi duoc ghi lai de rollback dung ca lan luu dau
    // (chua co file dich/.bak) va lan luu tao .bak dau tien: ban cu
    // chi kiem haveBak TRUOC khi copy nen .bak vua tao khong duoc
    // dung de khoi phuc, file moi hong o lai tren dia.
    auto bak = destFile.getSiblingFile(bakSiblingName(destFile));
    const bool hadDest = destFile.existsAsFile();
    // Byte goc truoc khi ghi de rollback dung nguyen byte ke ca khi
    // ban cu hong/khong giai ma duoc (priorText rong): rollback bang
    // text rong se xoa mat ban hong goc. Qua tran sao chep thi
    // priorBytesOk=false va rollback khong ghi de mu.
    juce::MemoryBlock priorBytes;
    const bool priorBytesOk = !hadDest
        || readFileBytesCapped(destFile, 64 * 1024 * 1024, priorBytes);
    const bool bakAliasDest = sameEffectivePath(bak, destFile);
    bool bakReady = bak.existsAsFile() && !bakAliasDest;
    if (bakAliasDest && !doc.corrupt) {
        {
            // Ke ca chua co dich: .bak link hong tro ve dich ma
            // luu lan dau xong se thanh alias ban moi, lan sau
            // moi bi chan thi da mat duong sao luu.
            // .bak la symlink tro ve chinh dich: cap nhat .bak
            // chi la alias ban moi, ban tot truoc mat ma van bao
            // da sao luu. Dung ro, dich giu nguyen.
            tmp.deleteFile();
            if (error)
                *error = juce::String::fromUTF8(
                    "configs.json.bak đang trỏ về chính configs.json, "
                    "không lưu để tránh mất bản sao lưu");
            return false;
        }
    } else if (hadDest && !doc.corrupt) {
        if (!atomicCopyDurable(destFile, bak)) {
            tmp.deleteFile();
            if (error)
                *error = juce::String::fromUTF8("Không sao lưu được configs.json.bak");
            return false;
        }
        bakReady = true;
    }
    // Rollback ve dung trang thai truoc khi ghi: co file dich thi
    // khoi phuc noi dung cu (uu tien .bak vua sao luu khi ban cu
    // tot), chua co file dich thi xoa file moi ghi do dang.
    auto rollback = [&]() -> bool {
        if (!hadDest)
            return !destFile.existsAsFile() || destFile.deleteFile();
        juce::MemoryBlock currentBytes;
        if (priorBytesOk
            && readFileBytesCapped(destFile, 64 * 1024 * 1024, currentBytes)
            && currentBytes == priorBytes)
            return true; // thay file that bai, dich chua bi dung toi
        if (priorBytesOk) {
            bool restored = false;
            for (int attempt = 0; attempt < 8 && !restored; ++attempt) {
                auto restoreTmp = uniqueSiblingTmp(destFile, "restore");
                const auto result = writeBytesDurable(
                    restoreTmp, priorBytes.getData(), priorBytes.getSize(),
                    true);
                if (result == WriteResult::exists) continue;
                restored = result == WriteResult::ok
                           && replaceFileDurable(restoreTmp, destFile);
                if (!restored && result == WriteResult::ok)
                    restoreTmp.deleteFile();
                break;
            }
            juce::MemoryBlock restoredBytes;
            if (restored
                && readFileBytesCapped(destFile, 64 * 1024 * 1024, restoredBytes)
                && restoredBytes == priorBytes) {
                flushParentDirectory(destFile);
                return true;
            }
        }
        // Khong doc duoc byte goc (qua tran/khoa): chi khoi phuc tu
        // .bak khi ban cu tot; ban cu hong thi giu nguyen tren dia
        // thay vi ghi text rong/ban tot cu de len.
        return !doc.corrupt && bakReady && atomicCopyDurable(bak, destFile);
    };
    if (!replaceFileDurable(tmp, destFile)) {
        tmp.deleteFile();
        const bool rolledBack = rollback();
        if (error)
            *error = juce::String::fromUTF8("Không thay được configs.json")
                     + (rolledBack
                            ? juce::String::fromUTF8(", đã giữ nguyên bản trước")
                            : juce::String::fromUTF8(", không khôi phục được bản trước"));
        return false;
    }
    // Read-back sau move: noi dung dich phai dung byte da ghi va
    // validate lai duoc; sai thi rollback ve trang thai truoc khi
    // ghi, ke ca khi chua tung co .bak/file dich.
    flushParentDirectory(destFile);
    juce::String readBack;
    const bool readOk = readConfigText(destFile, readBack);
    juce::String readError;
    if (!readOk || readBack != written
        || !validate(juce::JSON::parse(readBack), &readError)) {
        const bool restored = rollback();
        if (error)
            *error = juce::String::fromUTF8("Đọc lại configs.json sau khi lưu không khớp")
                     + (restored
                            ? (hadDest
                                   ? juce::String::fromUTF8(", đã khôi phục bản trước")
                                   : juce::String::fromUTF8(
                                         ", đã xóa file mới lỗi vì chưa có bản trước"))
                            : juce::String::fromUTF8(", không khôi phục được bản trước"));
        return false;
    }
    return true;
}

static juce::var sampleSnapshot(const juce::String& deviceId, int mode) {
    // Snapshot mau DAY DU truong that nhu captureConfigSnapshot ghi,
    // gia tri phan biet de round-trip kiem tung truong, khong mau rut gon.
    auto* snap = new juce::DynamicObject();
    auto* dev = new juce::DynamicObject();
    dev->setProperty("backend", 4); dev->setProperty("rate", 2);
    dev->setProperty("buffer", 3);
    dev->setProperty("inputId", deviceId);
    dev->setProperty("outputId", deviceId + "-out");
    dev->setProperty("friendlyIn", "Mic"); dev->setProperty("friendlyOut", "Loa");
    dev->setProperty("loopback", true); dev->setProperty("activeOutputPreset", 2);
    dev->setProperty("ioIncomplete", false);
    for (int c = 0; c < 8; ++c) { juce::String cs(c);
        dev->setProperty("inChanName" + cs, c==0?juce::String::repeatedString("M",64):"In"+cs);
        dev->setProperty("inChanUse" + cs, c==0||c==1||c==6||c==7);
        dev->setProperty("calOffsetCh" + cs, 1.5 + c);
        if (c < 2) { dev->setProperty("outChanName" + cs, "Out" + cs);
            dev->setProperty("outChanUse" + cs, true);
            dev->setProperty("trimDb" + cs, c==0?-60.0:12.0); } }
    for (int i = 0; i < 9; ++i)
        dev->setProperty("outputPreset" + juce::String(i), "Preset" + juce::String(i));
    snap->setProperty("device", juce::var(dev));
    auto* eng = new juce::DynamicObject();
    eng->setProperty("specCount", 2); eng->setProperty("tfCount", 3);
    eng->setProperty("selected", 1);
    for (int e = 0; e < 4; ++e) { juce::String es(e);
        eng->setProperty("delayMs" + es, e==0?-42.5:5.46-e);
        eng->setProperty("bands" + es, 6); eng->setProperty("phaseBands" + es, 12);
        eng->setProperty("avg" + es, e==0?0:16); eng->setProperty("enabled" + es, e != 3);
        eng->setProperty("meaCh" + es, e==0?6:0); eng->setProperty("refCh" + es, e==0?7:1);
        eng->setProperty("specBands" + es, 48);
        eng->setProperty("deviceId" + es, deviceId);
        eng->setProperty("specName" + es, "Spec" + es);
        eng->setProperty("specColor" + es, e); eng->setProperty("specChan" + es, e==0?7:0);
        eng->setProperty("specWeight" + es, e==0?4:1); eng->setProperty("specAvg" + es, e==0?-1:4);
        eng->setProperty("specFft" + es, 8192);
        eng->setProperty("tfName" + es, "TF" + es);
        eng->setProperty("tfColor" + es, e);
        eng->setProperty("traceDbOffset" + es, 0.5 * e);
        eng->setProperty("specRunning" + es, true);
        eng->setProperty("tfRunning" + es, e < 3);
        eng->setProperty("tfTopMode" + es, e % 3); }
    snap->setProperty("engines", juce::var(eng));
    auto* tb = new juce::DynamicObject();
    tb->setProperty("count", 2); tb->setProperty("active", 1);
    for (int t = 0; t < 9; ++t) { juce::String ts(t);
        tb->setProperty("name" + ts, "Tab " + juce::String(t + 1));
        tb->setProperty("tfView" + ts, t == 1);
        tb->setProperty("showData" + ts, true);
        tb->setProperty("showCtrl" + ts, t != 1);
        tb->setProperty("mode" + ts, t == 1 ? mode : 0); }
    snap->setProperty("tabs", juce::var(tb));
    auto* ui = new juce::DynamicObject();
    ui->setProperty("mode", mode); ui->setProperty("tfView", true);
    ui->setProperty("showData", true); ui->setProperty("showCtrl", false);
    ui->setProperty("showTab", true); ui->setProperty("showCommand", true);
    ui->setProperty("showMeters", true); ui->setProperty("lightSkin", false);
    ui->setProperty("dbTop", -12.0); ui->setProperty("dbBottom", -96.0);
    ui->setProperty("fMin", 20.0); ui->setProperty("fMax", 20000.0);
    ui->setProperty("tfMagTop", 18.0); ui->setProperty("tfMagBottom", -18.0);
    ui->setProperty("showSpectro", false); ui->setProperty("showArchived", false);
    ui->setProperty("peakHold", true);
    for (int i = 0; i < 2; ++i) ui->setProperty("specFrameType" + juce::String(i), i);
    for (int i = 0; i < 3; ++i) {
        ui->setProperty("tfFrameType" + juce::String(i), i);
        ui->setProperty("tfSlotVisible" + juce::String(i), true); }
    snap->setProperty("ui", juce::var(ui));
    auto* gen = new juce::DynamicObject();
    gen->setProperty("type", 4); gen->setProperty("freq", 440.0);
    gen->setProperty("levelDb", -36.0); gen->setProperty("mask", 1);
    gen->setProperty("wavPath", "C:/audio/test.wav");
    snap->setProperty("generator", juce::var(gen));
    auto* spl = new juce::DynamicObject();
    spl->setProperty("weight", 1); spl->setProperty("fast", true);
    spl->setProperty("calOffset", 2.5);
    snap->setProperty("spl", juce::var(spl));
    return juce::var(snap);
}

bool configSnapshotSelfTest(juce::String& log) {
    bool allOk = true;
    auto check = [&](const juce::String& name, bool ok) {
        log += juce::String(ok ? "PASS " : "FAIL ") + name + "\n";
        allOk = allOk && ok;
    };
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                   .getChildFile("MakeNoiseConfigSelfTest-"
                                 + juce::String(juce::Random().nextInt()));
    dir.createDirectory();
    ConfigSnapshotStore store(dir.getChildFile("configs.json"));
    juce::String error;
    check(juce::String::fromUTF8("configs chưa có file thì 9 ô trống"),
          !store.load().exists
              && ConfigSnapshotStore::slotSnapshot(store.load().root, 0).isVoid());
    check(juce::String::fromUTF8("lưu snapshot ô 1"),
          store.saveSlot(0, juce::String::fromUTF8("Dàn cưới"),
                         sampleSnapshot("umc204hd-in", 0), &error));
    check(juce::String::fromUTF8("lưu snapshot ô 9 không đè ô 1"),
          store.saveSlot(8, juce::String::fromUTF8("Đo sub"),
                         sampleSnapshot("xs-in", 2), &error));
    auto doc = store.load();
    check(juce::String::fromUTF8("nạp lại đúng tên/thiết bị/mode từng ô"),
          !doc.corrupt
              && ConfigSnapshotStore::slotName(doc.root, 0).contains("cưới")
              && ConfigSnapshotStore::slotSnapshot(doc.root, 0)
                         .getProperty("device", juce::var())
                         .getProperty("inputId", "").toString() == "umc204hd-in"
              && (int)ConfigSnapshotStore::slotSnapshot(doc.root, 8)
                         .getProperty("ui", juce::var())
                         .getProperty("mode", -1) == 2
              && ConfigSnapshotStore::slotSnapshot(doc.root, 4).isVoid());
    auto bad = sampleSnapshot("x", 0);
    bad.getDynamicObject()->removeProperty("generator");
    check(juce::String::fromUTF8("snapshot thiếu nhóm Generator bị từ chối"),
          !store.saveSlot(1, "Hỏng", bad, &error)
              && ConfigSnapshotStore::slotSnapshot(store.load().root, 1).isVoid());
    check(juce::String::fromUTF8("ô ngoài 1..9 bị từ chối"),
          !store.saveSlot(9, "Ngoài", sampleSnapshot("x", 0), &error));
    // Round-trip that: JSON snapshot nap lai khop nguyen van ban da luu.
    {
        auto want = sampleSnapshot("roundtrip-in", 1);
        bool saved = store.saveSlot(3, "RoundTrip", want, &error);
        auto got = ConfigSnapshotStore::slotSnapshot(store.load().root, 3);
        check(juce::String::fromUTF8("round-trip snapshot khớp nguyên JSON"),
              saved && juce::JSON::toString(got) == juce::JSON::toString(want));
    }
    // Validate chat: tung truong sai bi tu choi, khong kep am tham.
    auto reject = [&](const char* name, const juce::String& group,
                      const juce::String& key, const juce::var& value) {
        auto v = sampleSnapshot("x", 0);
        v.getProperty(group, juce::var()).getDynamicObject()->setProperty(key, value);
        check(juce::String::fromUTF8(name),
              !store.saveSlot(4, "Sai", v, &error)
                  && ConfigSnapshotStore::slotSnapshot(store.load().root, 4).isVoid());
    };
    reject("ioIncomplete false mà thiếu inputId bị từ chối", "device", "inputId", "");
    reject("generator freq ngoài miền bị từ chối", "generator", "freq", 5.0);
    reject("generator level ngoài miền bị từ chối", "generator", "levelDb", 0.1);
    reject("generator mask sai bị từ chối", "generator", "mask", 0);
    reject("In8 cal sai miền bị từ chối", "device", "calOffsetCh7", 999.0);
    reject("In3 use sai kiểu bị từ chối", "device", "inChanUse2", "x");
    reject("trim ngoài -60..12 bị từ chối", "device", "trimDb0", -60.1);
    reject("tên kênh quá 64 bị từ chối", "device", "inChanName0", juce::String::repeatedString("A",65));
    reject("tab active ngoài count bị từ chối", "tabs", "active", 5);
    reject("engine FFT sai bị từ chối", "engines", "specFft0", 12345);
    reject("engine selected ngoài count bị từ chối", "engines", "selected", 3);
    reject("ui dbTop<=dbBottom bị từ chối", "ui", "dbTop", -100.0);
    {   // Chua khai engine nao (0/0) la snapshot hop le: nap vao khong hien the.
        auto v = sampleSnapshot("x", 0);
        auto* e = v.getProperty("engines", juce::var()).getDynamicObject();
        e->setProperty("specCount", 0); e->setProperty("tfCount", 0);
        e->setProperty("selected", 0);
        check(juce::String::fromUTF8("snapshot 0 Spectrum/0 TF (chưa khai) hợp lệ"),
              store.saveSlot(5, "ChuaKhai", v, &error));
    }
    reject("avg=3 bị từ chối", "engines", "avg0", 3);
    reject("specAvg=0 bị từ chối", "engines", "specAvg0", 0);
    reject("specAvg=3 bị từ chối", "engines", "specAvg0", 3);
    { auto v = sampleSnapshot("x", 0); auto* ui2 = v.getProperty("ui", juce::var()).getDynamicObject();
      ui2->setProperty("dbTop", 0.0); ui2->setProperty("dbBottom", -5.9);
      check(juce::String::fromUTF8("hở dB 5.9 bị từ chối"), !store.saveSlot(4, "Sai", v, &error)); }
    { auto v = sampleSnapshot("x", 0); auto* ui2 = v.getProperty("ui", juce::var()).getDynamicObject();
      ui2->setProperty("fMin", 5000.0); ui2->setProperty("fMax", 20000.0);
      ui2->setProperty("dbTop", 0.0); ui2->setProperty("dbBottom", -6.0);
      check(juce::String::fromUTF8("fMin5000/fMax20000 + hở dB đúng 6 hợp lệ"),
            store.saveSlot(6, "Bien", v, &error)); }
    { auto v = sampleSnapshot("x", 0); auto* ui2 = v.getProperty("ui", juce::var()).getDynamicObject();
      ui2->setProperty("fMin", 20.0); ui2->setProperty("fMax", 50.0);
      check(juce::String::fromUTF8("fMin20/fMax50 hợp lệ"), store.saveSlot(7, "Bien2", v, &error));
      ui2->setProperty("fMax", 40.0);
      check(juce::String::fromUTF8("fMax=2*fMin bị từ chối"), !store.saveSlot(4, "Sai", v, &error)); }

    reject("Mea=Ref bị từ chối", "engines", "meaCh0", 7);
    reject("Mea trên kênh bỏ tick Use bị từ chối", "device", "inChanUse6", false);
    reject("Spectrum trên kênh bỏ tick Use bị từ chối", "engines", "specChan0", 2);
    reject("trường lạ trong device bị từ chối", "device", "truongLa", 1);
    reject("friendlyIn sai kiểu bị từ chối", "device", "friendlyIn", 123);
    reject("outputPreset sai kiểu bị từ chối", "device", "outputPreset0", 123);
    reject("deviceId engine sai kiểu bị từ chối", "engines", "deviceId0", 123);
    reject("specFrameType ngoài miền bị từ chối", "ui", "specFrameType0", 9);
    // tfFrameType theo pane: gia tri cua pane khac bi tu choi du
    // trong 0..6; dung tap tung pane thi hop le.
    reject("tfFrameType0=1 (của pane giữa) bị từ chối", "ui", "tfFrameType0", 1);
    reject("tfFrameType0=6 bị từ chối", "ui", "tfFrameType0", 6);
    reject("tfFrameType1=0 (của pane trên) bị từ chối", "ui", "tfFrameType1", 0);
    reject("tfFrameType1=3 bị từ chối", "ui", "tfFrameType1", 3);
    reject("tfFrameType1=4 bị từ chối", "ui", "tfFrameType1", 4);
    reject("tfFrameType2=0 bị từ chối", "ui", "tfFrameType2", 0);
    reject("tfFrameType2=3 bị từ chối", "ui", "tfFrameType2", 3);
    reject("tfFrameType2=4 bị từ chối", "ui", "tfFrameType2", 4);
    { auto v = sampleSnapshot("x", 0);
      auto* ui2 = v.getProperty("ui", juce::var()).getDynamicObject();
      ui2->setProperty("tfFrameType0", 4);
      ui2->setProperty("tfFrameType1", 6);
      ui2->setProperty("tfFrameType2", 5);
      auto root = ConfigSnapshotStore::emptyRoot();
      auto* entry = new juce::DynamicObject();
      entry->setProperty("name", "TfPane");
      entry->setProperty("snapshot", v);
      root.getProperty("slots", juce::var()).getArray()->set(0, juce::var(entry));
      check(juce::String::fromUTF8("tfFrameType 4/6/5 đúng pane hợp lệ"),
            ConfigSnapshotStore::validate(root, &error)); }
    reject("số nguyên khổng lồ 1e20 bị từ chối không tràn cast", "engines",
           "meaCh0", 1.0e20);
    { auto v = sampleSnapshot("x", 0);
      auto* g = v.getProperty("generator", juce::var()).getDynamicObject();
      g->setProperty("type", 5); g->setProperty("wavPath", "");
      check(juce::String::fromUTF8("Generator WAV mà wavPath rỗng bị từ chối"),
            !store.saveSlot(4, "Sai", v, &error)); }
    { auto v = sampleSnapshot("x", 0);
      v.getDynamicObject()->setProperty("truongLa", 1);
      check(juce::String::fromUTF8("trường lạ trong snapshot bị từ chối"),
            !store.saveSlot(4, "Sai", v, &error)); }
    { auto r = juce::JSON::parse(juce::JSON::toString(store.load().root));
      r.getDynamicObject()->setProperty("schemaVersion", 1.9);
      check(juce::String::fromUTF8("schemaVersion 1.9 bị từ chối"),
            !ConfigSnapshotStore::validate(r, &error));
      r.getDynamicObject()->setProperty("schemaVersion", 1);
      r.getDynamicObject()->setProperty("truongLa", 1);
      check(juce::String::fromUTF8("trường lạ ở root bị từ chối"),
            !ConfigSnapshotStore::validate(r, &error)); }
    check(juce::String::fromUTF8("tên ô trùng bị từ chối"),
          !store.saveSlot(4, juce::String::fromUTF8("Dàn cưới"),
                          sampleSnapshot("x", 0), &error));
    check(juce::String::fromUTF8("tên ô quá 64 bị từ chối không cắt"),
          !store.saveSlot(4, juce::String::repeatedString("A", 65),
                          sampleSnapshot("x", 0), &error));
    {   // Hong mot o cuu o tot + atomic .bak/tmp duy nhat/read-back.
        auto dir2 = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("MakeNoiseConfigSelfTest2-"
                                      + juce::String(juce::Random().nextInt()));
        dir2.createDirectory();
        ConfigSnapshotStore store2(dir2.getChildFile("configs.json"));
        bool ok2 = store2.saveSlot(0, "Tot1", sampleSnapshot("a-in", 0), &error)
                   && store2.saveSlot(1, "SeHong", sampleSnapshot("b-in", 1),
                                      &error);
        check(juce::String::fromUTF8("lưu 2 ô để test cứu ô + .bak"), ok2);
        check(juce::String::fromUTF8("có configs.json.bak, không còn file tạm"),
              dir2.getChildFile("configs.json.bak").existsAsFile()
                  && dir2.findChildFiles(juce::File::findFiles, false,
                                         "configs.tmp-*.json").isEmpty());
        auto broken = juce::JSON::parse(store2.file().loadFileAsString());
        (*broken.getProperty("slots", juce::var()).getArray())[(size_t)1]
            .getProperty("snapshot", juce::var())
            .getProperty("engines", juce::var())
            .getDynamicObject()->setProperty("delayMs0", 999.0);
        store2.file().replaceWithText(juce::JSON::toString(broken));
        auto rescued = store2.load();
        check(juce::String::fromUTF8("hỏng ô 2 vẫn cứu ô 1, báo rõ ô hỏng"),
              rescued.corrupt
                  && rescued.error.contains(juce::String::fromUTF8("ô 2"))
                  && ConfigSnapshotStore::slotName(rescued.root, 0) == "Tot1"
                  && ConfigSnapshotStore::slotSnapshot(rescued.root, 1).isVoid());
        check(juce::String::fromUTF8("lưu ô 3 sau hỏng không mất ô 1 đã cứu"),
              store2.saveSlot(2, "Tot3", sampleSnapshot("c-in", 2), &error)
                  && ConfigSnapshotStore::slotName(store2.load().root, 0) == "Tot1"
                  && ConfigSnapshotStore::slotName(store2.load().root, 2) == "Tot3"
                  && dir2.getChildFile("configs.corrupt.json").existsAsFile());
        dir2.deleteRecursively();
    }

    {   // Rescue 0/9: ca 9 o hong thi bao khong cuu duoc o nao,
        // khong ghi "da cuu 0 o". Lan luu dau chua co file dich:
        // luu thanh cong khong de .bak/tmp, noi dung doc lai dung.
        auto dir3 = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("MakeNoiseConfigSelfTest3-"
                                      + juce::String(juce::Random().nextInt()));
        dir3.createDirectory();
        ConfigSnapshotStore store3(dir3.getChildFile("configs.json"));
        check(juce::String::fromUTF8("lưu đầu chưa có file đích thành công, không .bak/tmp thừa"),
              !store3.file().existsAsFile()
                  && store3.saveSlot(0, "DauTien", sampleSnapshot("dau-in", 0), &error)
                  && store3.file().existsAsFile()
                  && !dir3.getChildFile("configs.json.bak").existsAsFile()
                  && dir3.findChildFiles(juce::File::findFiles, false,
                                         "configs.tmp-*.json").isEmpty()
                  && ConfigSnapshotStore::slotName(store3.load().root, 0) == "DauTien");
        auto allBad = juce::JSON::parse(store3.file().loadFileAsString());
        for (int i = 0; i < 9; ++i) {
            auto* entry = new juce::DynamicObject();
            entry->setProperty("name", "Hong" + juce::String(i + 1));
            auto snapBad = sampleSnapshot("x", 0);
            snapBad.getProperty("engines", juce::var())
                .getDynamicObject()->setProperty("delayMs0", 999.0);
            entry->setProperty("snapshot", snapBad);
            allBad.getProperty("slots", juce::var()).getArray()
                ->set(i, juce::var(entry));
        }
        store3.file().replaceWithText(juce::JSON::toString(allBad));
        auto none = store3.load();
        check(juce::String::fromUTF8("hỏng cả 9 ô báo không cứu được ô nào, không ghi đã cứu 0"),
              none.corrupt
                  && none.error.contains(juce::String::fromUTF8("không cứu được ô nào"))
                  && !none.error.contains(juce::String::fromUTF8("đã cứu 0"))
                  && ConfigSnapshotStore::slotSnapshot(none.root, 0).isVoid()
                  && ConfigSnapshotStore::slotSnapshot(none.root, 8).isVoid());
        dir3.deleteRecursively();
    }

    {   // Legacy cfg v0630: chi doi device, khong cham engine/Generator.
        auto base = sampleSnapshot("base-in", 1);
        const auto baseJson = juce::JSON::toString(base);
        juce::var out;
        const juce::String cfgAsio =
            "In=Mic WinMM\r\nDriver=ASIO\r\nFriendly=ECM8000\r\n"
            "Cal=3,5\r\nUse=1\r\nChannel=Right\r\n"
            "AsioDriver=UMC204HD ASIO\r\n"
            "AsioClsid={12345678-1234-1234-1234-1234567890AB}\r\n"
            "TfMea=Right\r\nTfRef=Left\r\n";
        bool okAsio = ConfigSnapshotStore::importLegacyCfgV0630(
            base, cfgAsio, out, &error);
        auto devOut = out.getProperty("device", juce::var());
        check(juce::String::fromUTF8("legacy ASIO: backend/id/friendly/Cal đúng, nền không bị sửa"),
              okAsio
                  && juce::JSON::toString(base) == baseJson
                  && (int) devOut.getProperty("backend", 0) == 4
                  && devOut.getProperty("inputId", "").toString()
                         == "asio:{12345678-1234-1234-1234-1234567890AB}"
                  && devOut.getProperty("outputId", "").toString()
                         == devOut.getProperty("inputId", "").toString()
                  && devOut.getProperty("friendlyIn", "").toString() == "ECM8000"
                  && devOut.getProperty("friendlyOut", "").toString()
                         == "UMC204HD ASIO"
                  && (double) devOut.getProperty("calOffsetCh0", 0.0) == 3.5
                  && (double) devOut.getProperty("calOffsetCh1", 0.0) == 3.5
                  && (double) devOut.getProperty("calOffsetCh2", 0.0) == 3.5
                  && !(bool) devOut.getProperty("ioIncomplete", true)
                  && juce::JSON::toString(out.getProperty("engines", juce::var()))
                         == juce::JSON::toString(
                                base.getProperty("engines", juce::var()))
                  && juce::JSON::toString(out.getProperty("generator", juce::var()))
                         == juce::JSON::toString(
                                base.getProperty("generator", juce::var())));
        juce::var outWasapi;
        check(juce::String::fromUTF8("legacy WASAPI thiếu OutWasapiId khi đổi Driver: xóa id phát cũ, incomplete, Cal riêng hỏng về 0"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  base,
                  "Driver=WASAPI\nInWasapi=Mic WASAPI\n"
                  "InWasapiId={0.0.1.00000000}.{aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa}\n"
                  "Cal=2\nIn2Cal=hong\nIn3Cal=7.5\n",
                  outWasapi, &error)
                  && (int) outWasapi.getProperty("device", juce::var())
                                 .getProperty("backend", 0) == 2
                  && outWasapi.getProperty("device", juce::var())
                             .getProperty("inputId", "").toString()
                         .startsWith("{0.0.1.")
                  && outWasapi.getProperty("device", juce::var())
                             .getProperty("outputId", "x").toString()
                         .isEmpty()
                  && (bool) outWasapi.getProperty("device", juce::var())
                                    .getProperty("ioIncomplete", false)
                  && (double) outWasapi.getProperty("device", juce::var())
                                      .getProperty("calOffsetCh0", 0.0) == 2.0
                  && (double) outWasapi.getProperty("device", juce::var())
                                      .getProperty("calOffsetCh1", 9.0) == 0.0
                  && (double) outWasapi.getProperty("device", juce::var())
                                      .getProperty("calOffsetCh2", 0.0) == 7.5);
        juce::var outBad;
        check(juce::String::fromUTF8("legacy Driver/Cal sai bị bỏ qua, snapshot giữ nguyên nền"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  base, "Driver=Foo\nCal=999\nInWasapiId=\n", outBad, &error)
                  && juce::JSON::toString(outBad) == baseJson);
        juce::var outEmpty;
        check(juce::String::fromUTF8("legacy cfg rỗng/thiếu trường: trả snapshot nền hợp lệ"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  base, "", outEmpty, &error)
                  && juce::JSON::toString(outEmpty) == baseJson);
        juce::var outWinMm;
        check(juce::String::fromUTF8("legacy WinMM: backend 1, id là tên In/Out"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  base, "Driver=WinMM\nIn=Mic USB\nOut=Loa USB\n",
                  outWinMm, &error)
                  && (int) outWinMm.getProperty("device", juce::var())
                                 .getProperty("backend", 0) == 1
                  && outWinMm.getProperty("device", juce::var())
                             .getProperty("inputId", "").toString() == "Mic USB"
                  && outWinMm.getProperty("device", juce::var())
                             .getProperty("friendlyOut", "").toString()
                         == "Loa USB");
        auto brokenBase = sampleSnapshot("x", 0);
        brokenBase.getDynamicObject()->removeProperty("generator");
        juce::var outBroken = sampleSnapshot("giu-nguyen", 0);
        const auto outBrokenJson = juce::JSON::toString(outBroken);
        check(juce::String::fromUTF8("legacy nền hỏng bị từ chối, out giữ nguyên"),
              !ConfigSnapshotStore::importLegacyCfgV0630(
                   brokenBase, cfgAsio, outBroken, &error)
                  && error.isNotEmpty()
                  && juce::JSON::toString(outBroken) == outBrokenJson);
    }
    store.file().replaceWithText("{hong");
    auto corrupt = store.load();
    check(juce::String::fromUTF8("configs hỏng báo corrupt, không nạp mù"),
          corrupt.corrupt && corrupt.error.isNotEmpty());
    check(juce::String::fromUTF8("lưu sau hỏng giữ configs.corrupt.json"),
          store.saveSlot(2, juce::String::fromUTF8("Khôi phục"),
                         sampleSnapshot("umc204hd-in", 1), &error)
              && dir.getChildFile("configs.corrupt.json").loadFileAsString() == "{hong"
              && !store.load().corrupt);
    {   // Vong H: ten/emoji astral khong bi cat 16-bit, ten dieu
        // khien bi tu choi, ban hong khong giai ma giong het khong
        // sinh corrupt timestamped, tmp corrupt cu duoc don.
        auto emojiSnap = sampleSnapshot("emoji-in", 0);
        emojiSnap.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("Mic \xf0\x9f\x98\x80"));
        check(juce::String::fromUTF8("emoji astral trong snapshot round-trip nguyên vẹn"),
              store.saveSlot(4, juce::String::fromUTF8("Dan \xf0\x9f\x98\x80"),
                             emojiSnap, &error)
                  && ConfigSnapshotStore::slotSnapshot(store.load().root, 4)
                             .getProperty("device", juce::var())
                             .getProperty("friendlyIn", "").toString()
                         == juce::String::fromUTF8("Mic \xf0\x9f\x98\x80"));
        check(juce::String::fromUTF8("tên ô chứa ký tự điều khiển bị từ chối"),
              !store.saveSlot(5, juce::String("X\x01Y"),
                              sampleSnapshot("x", 0), &error));
        const unsigned char badBytes[] = { '{', 0xff, 0xfe, 'h' };
        store.file().replaceWithData(badBytes, sizeof(badBytes));
        const int corruptBefore = dir.findChildFiles(
            juce::File::findFiles, false, "configs.corrupt*.json").size();
        bool firstSave = store.saveSlot(0, "SauHong1",
                                        sampleSnapshot("h1-in", 0), &error);
        store.file().replaceWithData(badBytes, sizeof(badBytes));
        bool secondSave = store.saveSlot(0, "SauHong2",
                                         sampleSnapshot("h2-in", 0), &error);
        check(juce::String::fromUTF8("bản hỏng không giải mã giống hệt không sinh corrupt mới"),
              firstSave && secondSave
                  && dir.findChildFiles(juce::File::findFiles, false,
                                        "configs.corrupt*.json").size()
                         <= corruptBefore + 1);
        auto staleTmp = dir.getChildFile("configs.corrupt.json.copy-cu.tmp");
        staleTmp.replaceWithText("cu");
        staleTmp.setLastModificationTime(
            juce::Time::getCurrentTime() - juce::RelativeTime::days(2));
        auto freshTmp = dir.getChildFile("configs.corrupt.json.copy-moi.tmp");
        freshTmp.replaceWithText("moi");
        check(juce::String::fromUTF8("dọn tmp corrupt mồ côi quá 1 ngày, giữ tmp mới"),
              store.saveSlot(1, "DonTmp", sampleSnapshot("dt-in", 1), &error)
                  && !staleTmp.existsAsFile() && freshTmp.existsAsFile());
        freshTmp.deleteFile();
        check(juce::String::fromUTF8("configs là thư mục báo corrupt rõ"),
              ConfigSnapshotStore(dir).load().corrupt);
    }
    {   // Vong I: JSON thua du lieu/long sau, C1/bidi, legacy ASIO
        // tien to hoa + InNCal rong, luu qua symlink khong pha link.
        store.file().replaceWithText(
            juce::JSON::toString(ConfigSnapshotStore::emptyRoot()) + " rac");
        check(juce::String::fromUTF8("JSON thừa dữ liệu sau object báo corrupt"),
              store.load().corrupt);
        store.file().replaceWithText(
            "{\"a\":" + juce::String::repeatedString("[", 200));
        check(juce::String::fromUTF8("JSON lồng quá sâu báo corrupt không tràn stack"),
              store.load().corrupt);
        check(juce::String::fromUTF8("tên ô chứa bidi override bị từ chối"),
              !store.saveSlot(5, juce::String::fromUTF8("X\xe2\x80\xaeY"),
                              sampleSnapshot("x", 0), &error));
        auto c1 = sampleSnapshot("x", 0);
        c1.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("Mic\xc2\x85Gia"));
        check(juce::String::fromUTF8("chuỗi C1 trong snapshot bị từ chối"),
              !store.saveSlot(5, "C1", c1, &error));
        juce::var outAsioHoa;
        check(juce::String::fromUTF8("legacy ASIO: tiền tố hoa chuẩn hóa, In2Cal rỗng giữ Cal chung"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  sampleSnapshot("base-in", 1),
                  "Driver=ASIO\nAsioClsid=ASIO:{AAAAAAAA-AAAA-AAAA-AAAA-AAAAAAAAAAAA}\n"
                  "Cal=4\nIn2Cal=\n",
                  outAsioHoa, &error)
                  && outAsioHoa.getProperty("device", juce::var())
                             .getProperty("inputId", "").toString()
                         == "asio:{AAAAAAAA-AAAA-AAAA-AAAA-AAAAAAAAAAAA}"
                  && (double) outAsioHoa.getProperty("device", juce::var())
                                      .getProperty("calOffsetCh1", 0.0) == 4.0);
        auto linkTarget = dir.getChildFile("dich-link.json");
        auto linkFile = dir.getChildFile("link-configs.json");
        if (linkFile.createSymbolicLink(linkTarget, true)) {
            ConfigSnapshotStore linkStore(linkFile);
            check(juce::String::fromUTF8("lưu qua symlink ghi vào đích, link còn nguyên"),
                  linkStore.saveSlot(0, "QuaLink",
                                     sampleSnapshot("link-in", 0), &error)
                      && linkFile.isSymbolicLink()
                      && linkTarget.existsAsFile()
                      && ConfigSnapshotStore::slotName(linkStore.load().root, 0)
                             == "QuaLink");
        }
    }
    {   // Di tru thu muc cu MakeNoise -> Make Noise + luu ben vung.
        auto migRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("MakeNoiseConfigSelfTestMig-"
                                         + juce::String(juce::Random().nextInt(1000000000)));
        auto legacyDir = migRoot.getChildFile("MakeNoise");
        auto newDir = migRoot.getChildFile("Make Noise");
        legacyDir.createDirectory();
        auto legacyFile = legacyDir.getChildFile("configs.json");
        auto destFile = newDir.getChildFile("configs.json");
        ConfigSnapshotStore legacyStore(legacyFile);
        check(juce::String::fromUTF8("dựng configs cũ ở MakeNoise để test di trú"),
              legacyStore.saveSlot(0, juce::String::fromUTF8("Cũ"),
                                   sampleSnapshot("legacy-in", 0), &error));
        const auto legacyBytes = legacyFile.loadFileAsString();
        check(juce::String::fromUTF8("di trú sao chép nguyên byte, bản cũ giữ nguyên"),
              ConfigSnapshotStore::migrateLegacyConfigsFile(destFile, legacyFile, &error)
                  && destFile.loadFileAsString() == legacyBytes
                  && legacyFile.loadFileAsString() == legacyBytes
                  && !ConfigSnapshotStore(destFile).load().corrupt
                  && ConfigSnapshotStore::slotName(
                         ConfigSnapshotStore(destFile).load().root, 0)
                         == juce::String::fromUTF8("Cũ"));
        // Ca hai cung co: ban moi thang, khong de ban cu len.
        ConfigSnapshotStore destStore(destFile);
        check(juce::String::fromUTF8("lưu tiếp ở thư mục mới sau di trú"),
              destStore.saveSlot(1, juce::String::fromUTF8("Mới"),
                                 sampleSnapshot("new-in", 1), &error));
        const auto destBytes = destFile.loadFileAsString();
        check(juce::String::fromUTF8("cả hai cùng có thì không di trú đè bản mới"),
              ConfigSnapshotStore::migrateLegacyConfigsFile(destFile, legacyFile, &error)
                  && destFile.loadFileAsString() == destBytes
                  && legacyFile.loadFileAsString() == legacyBytes);
        check(juce::String::fromUTF8(".bak bằng đúng bản trước, không còn file tạm"),
              newDir.getChildFile("configs.json.bak").loadFileAsString()
                      == legacyBytes
                  && newDir.findChildFiles(juce::File::findFiles, false,
                                           "*.tmp").isEmpty());
        // Khong co nguon: bao loi, khong tao dich rong.
        auto orphanDest = migRoot.getChildFile("Trong")
                              .getChildFile("configs.json");
        check(juce::String::fromUTF8("không có bản cũ thì báo lỗi, không tạo file rỗng"),
              !ConfigSnapshotStore::migrateLegacyConfigsFile(
                   orphanDest,
                   migRoot.getChildFile("KhongCo").getChildFile("configs.json"),
                   &error)
                  && error.isNotEmpty() && !orphanDest.existsAsFile());
        // Ban cu hong van di tru nguyen byte de load() bao corrupt +
        // saveSlot giu configs.corrupt.json, khong mat du lieu cu.
        legacyFile.replaceWithText("{cu-hong");
        destFile.deleteFile();
        check(juce::String::fromUTF8("bản cũ hỏng di trú nguyên byte, load báo corrupt"),
              ConfigSnapshotStore::migrateLegacyConfigsFile(destFile, legacyFile, &error)
                  && destFile.loadFileAsString() == "{cu-hong"
                  && ConfigSnapshotStore(destFile).load().corrupt);
        check(juce::String::fromUTF8("thư mục mặc định chuẩn Make Noise"),
              ConfigSnapshotStore::defaultFile().getParentDirectory()
                      .getFileName() == "Make Noise");
        // Vong F: .bak/corrupt cu duoc mang theo khi dich chua co,
        // ke ca configs.json moi da co; ban phu dich co san khong de.
        legacyDir.getChildFile("configs.json.bak").replaceWithText("bak-cu");
        legacyDir.getChildFile("configs.corrupt.json").replaceWithText("corrupt-cu");
        newDir.getChildFile("configs.json.bak").deleteFile();
        newDir.getChildFile("configs.corrupt.json").deleteFile();
        check(juce::String::fromUTF8("di trú mang theo .bak/corrupt cũ"),
              ConfigSnapshotStore::migrateLegacyConfigsFile(destFile, legacyFile, &error)
                  && newDir.getChildFile("configs.json.bak").loadFileAsString() == "bak-cu"
                  && newDir.getChildFile("configs.corrupt.json").loadFileAsString() == "corrupt-cu");
        // UTF-16LE BOM (Notepad/PowerShell 5.1) doc duoc, file qua
        // tran 4 MiB bao corrupt ro, chuoi dieu khien bi tu choi.
        {
            juce::MemoryOutputStream mos;
            mos.writeByte((char) 0xff); mos.writeByte((char) 0xfe);
            for (auto c : juce::JSON::toString(ConfigSnapshotStore::emptyRoot())) {
                mos.writeByte((char) (c & 0xff));
                mos.writeByte((char) ((c >> 8) & 0xff));
            }
            destFile.replaceWithData(mos.getData(), mos.getDataSize());
            check(juce::String::fromUTF8("configs UTF-16LE BOM nạp được"),
                  !ConfigSnapshotStore(destFile).load().corrupt);
            destFile.replaceWithText(juce::String::repeatedString(" ", 4 * 1024 * 1024 + 1));
            auto tooBig = ConfigSnapshotStore(destFile).load();
            check(juce::String::fromUTF8("configs quá 4 MiB báo corrupt rõ"),
                  tooBig.corrupt && tooBig.error.contains(juce::String::fromUTF8("quá 4 MiB")));
            auto ctrl = sampleSnapshot("ctrl-in", 0);
            ctrl.getProperty("device", juce::var()).getDynamicObject()
                ->setProperty("friendlyIn", "Mic\nGia");
            check(juce::String::fromUTF8("chuỗi điều khiển trong snapshot bị từ chối"),
                  !ConfigSnapshotStore(destFile).saveSlot(0, "Ctrl", ctrl, &error));
        }
        // Vong G: UTF-16 surrogate le va UTF-8 hong bao corrupt ro,
        // khong thay ky tu im lang; ban phu cu van duoc mang khi
        // file chinh cu da mat.
        {
            juce::MemoryOutputStream mos;
            mos.writeByte((char) 0xff); mos.writeByte((char) 0xfe);
            mos.writeByte((char) 0x00); mos.writeByte((char) 0xd8);
            destFile.replaceWithData(mos.getData(), mos.getDataSize());
            check(juce::String::fromUTF8("UTF-16 surrogate lẻ báo corrupt"),
                  ConfigSnapshotStore(destFile).load().corrupt);
            const unsigned char badUtf8[] = { '{', 0xc0, 0x80, '}' };
            destFile.replaceWithData(badUtf8, sizeof(badUtf8));
            check(juce::String::fromUTF8("UTF-8 overlong báo corrupt"),
                  ConfigSnapshotStore(destFile).load().corrupt);
            legacyFile.deleteFile();
            newDir.getChildFile("configs.json.bak").deleteFile();
            check(juce::String::fromUTF8("mất file chính cũ vẫn mang .bak cũ"),
                  !ConfigSnapshotStore::migrateLegacyConfigsFile(
                       migRoot.getChildFile("Moi2").getChildFile("configs.json"),
                       legacyFile, &error)
                      && migRoot.getChildFile("Moi2")
                             .getChildFile("configs.json.bak")
                             .loadFileAsString() == "bak-cu");
        }
        // Vong J: corrupt timestamped duoc mang theo, canh bao ban
        // phu tich luy ca hai ban loi.
        {
            legacyDir.getChildFile("configs.corrupt-123-456.json")
                .replaceWithText("corrupt-timestamped");
            check(juce::String::fromUTF8("di trú mang theo corrupt timestamped cũ"),
                  !ConfigSnapshotStore::migrateLegacyConfigsFile(
                       migRoot.getChildFile("Moi3").getChildFile("configs.json"),
                       legacyFile, &error)
                      && migRoot.getChildFile("Moi3")
                             .getChildFile("configs.corrupt-123-456.json")
                             .loadFileAsString() == "corrupt-timestamped");
            legacyDir.getChildFile("configs.json.bak").deleteFile();
            legacyDir.getChildFile("configs.json.bak").createDirectory();
            legacyDir.getChildFile("configs.corrupt.json").deleteFile();
            legacyDir.getChildFile("configs.corrupt.json").createDirectory();
            newDir.getChildFile("configs.json.bak").deleteFile();
            newDir.getChildFile("configs.corrupt.json").deleteFile();
            const bool migOk = ConfigSnapshotStore::migrateLegacyConfigsFile(
                destFile, legacyFile, &error);
            check(juce::String::fromUTF8("cảnh báo bản phụ tích lũy cả .bak và corrupt"),
                  migOk && error.contains("configs.json.bak")
                      && error.contains("configs.corrupt.json"));
        }
        migRoot.deleteRecursively();
    }
    {   // Vong J: .bak symlink ghi vao dich link, thu muc cha symlink
        // ghi vao thu muc that, ten file dai tmp/.bak khong vuot tran.
        auto bakTarget = dir.getChildFile("bak-dich.json");
        auto bakLink = dir.getChildFile("configs.json.bak");
        // Dua dich ve ban tot truoc: ban hong thi .bak co y khong
        // cap nhat de giu ban tot cuoi cung.
        store.saveSlot(2, "TruocBakLink", sampleSnapshot("bak-in", 1),
                       &error);
        bakLink.deleteFile();
        if (bakLink.createSymbolicLink(bakTarget, true)) {
            const auto beforeBak = store.file().loadFileAsString();
            check(juce::String::fromUTF8(".bak symlink ghi vào đích, link còn nguyên"),
                  store.saveSlot(3, "BakLink", sampleSnapshot("bak-in2", 1),
                                 &error)
                      && bakLink.isSymbolicLink()
                      && bakTarget.loadFileAsString() == beforeBak);
        }
        auto realDir = dir.getChildFile("thu-muc-that");
        realDir.createDirectory();
        auto linkDir = dir.getChildFile("thu-muc-link");
        if (linkDir.createSymbolicLink(realDir, true)) {
            ConfigSnapshotStore dirLinkStore(
                linkDir.getChildFile("configs.json"));
            check(juce::String::fromUTF8("lưu qua thư mục symlink vào thư mục thật"),
                  dirLinkStore.saveSlot(0, "QuaThuMucLink",
                                        sampleSnapshot("dirlink-in", 0),
                                        &error)
                      && linkDir.isSymbolicLink()
                      && realDir.getChildFile("configs.json").existsAsFile());
        }
#if !defined(_WIN32)
        auto longStore = ConfigSnapshotStore(dir.getChildFile(
            juce::String::repeatedString("a", 220) + ".json"));
        check(juce::String::fromUTF8("tên file dài lưu được, tmp/.bak không vượt trần"),
              longStore.saveSlot(0, "TenDai", sampleSnapshot("long-in", 0),
                                 &error)
                  && longStore.saveSlot(1, "TenDai2",
                                        sampleSnapshot("long-in2", 1),
                                        &error)
                  && !longStore.load().corrupt
                  && dir.findChildFiles(juce::File::findFiles, false,
                                        "*.tmp").isEmpty());
        auto fifoFile = dir.getChildFile("fifo-configs.json");
        if (::mkfifo(fifoFile.getFullPathName().toUTF8().getAddress(),
                     0600) == 0) {
            ConfigSnapshotStore fifoStore(fifoFile);
            check(juce::String::fromUTF8("configs là FIFO báo corrupt, không ghi đè"),
                  fifoStore.load().corrupt
                      && !fifoStore.saveSlot(0, "Fifo",
                                             sampleSnapshot("fifo-in", 0),
                                             &error)
                      && fifoFile.exists());
        }
#endif
    }
    {   // Vong K: zero-width bi tu choi, ten tho khong lo bi chan,
        // .bak alias dich dung luu, corrupt alias dich sinh ban
        // timestamped doc lap, symlink to tien xa, ten dai 250.
        auto zw = sampleSnapshot("zw-in", 0);
        zw.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("Mic\xe2\x80\x8bGia"));
        check(juce::String::fromUTF8("zero-width trong friendlyIn bị từ chối"),
              !store.saveSlot(4, "ZeroWidth", zw, &error));
        check(juce::String::fromUTF8("tên ô thô khổng lồ bị chặn trước trim"),
              !store.saveSlot(4,
                              juce::String::repeatedString(" ", 2000) + "x",
                              sampleSnapshot("x", 0), &error));
        auto bakAlias = dir.getChildFile("configs.json.bak");
        bakAlias.deleteFile();
        if (bakAlias.createSymbolicLink(store.file(), true)) {
            const auto beforeAlias = store.file().loadFileAsString();
            check(juce::String::fromUTF8(".bak trỏ về chính đích thì dừng lưu, đích nguyên"),
                  !store.saveSlot(4, "BakAlias",
                                  sampleSnapshot("alias-in", 0), &error)
                      && store.file().loadFileAsString() == beforeAlias);
            bakAlias.deleteFile();
        }
        auto corruptAlias = dir.getChildFile("configs.corrupt.json");
        store.file().replaceWithText("hong-alias-k");
        corruptAlias.deleteFile();
        if (corruptAlias.createSymbolicLink(store.file(), true)) {
            bool savedAlias = store.saveSlot(0, "SauHongAlias",
                                             sampleSnapshot("alias2-in", 0),
                                             &error);
            bool stamped = false;
            for (auto f : dir.findChildFiles(juce::File::findFiles, false,
                                             "configs.corrupt-*.json"))
                stamped = stamped
                          || f.loadFileAsString() == "hong-alias-k";
            check(juce::String::fromUTF8("corrupt trỏ về đích vẫn sao bản hỏng timestamped"),
                  savedAlias && stamped && !store.load().corrupt);
            corruptAlias.deleteFile();
        }
        auto realSub = dir.getChildFile("to-tien-that").getChildFile("sub");
        realSub.createDirectory();
        auto linkAncestor = dir.getChildFile("to-tien-link");
        if (linkAncestor.createSymbolicLink(
                dir.getChildFile("to-tien-that"), true)) {
            ConfigSnapshotStore ancestorStore(
                linkAncestor.getChildFile("sub")
                    .getChildFile("configs.json"));
            check(juce::String::fromUTF8("lưu qua symlink thư mục tổ tiên vào đích thật"),
                  ancestorStore.saveSlot(0, "ToTien",
                                         sampleSnapshot("ancestor-in", 0),
                                         &error)
                      && linkAncestor.isSymbolicLink()
                      && realSub.getChildFile("configs.json").existsAsFile()
                      && realSub.getChildFile("configs.json.lock")
                             .existsAsFile());
        }
#if !defined(_WIN32)
        auto long250 = ConfigSnapshotStore(dir.getChildFile(
            juce::String::repeatedString("b", 245) + ".json"));
        check(juce::String::fromUTF8("tên file 250 byte lưu được, .lock không vượt trần"),
              long250.saveSlot(0, "Ten250", sampleSnapshot("long250-in", 0),
                               &error)
                  && long250.saveSlot(1, "Ten250b",
                                      sampleSnapshot("long250-in2", 1),
                                      &error)
                  && !long250.load().corrupt);
#endif
    }
    {   // Vong L: .bak hardlink ve dich dung luu, duong .. cung
        // dich, truong la khong lo loi ngan, cfg legacy gia tri
        // khong lo bi tu choi giu nen.
        auto bakHard = dir.getChildFile("configs.json.bak");
        bakHard.deleteFile();
#if defined(_WIN32)
        const bool hardMade = CreateHardLinkW(
            bakHard.getFullPathName().toWideCharPointer(),
            store.file().getFullPathName().toWideCharPointer(),
            nullptr) != FALSE;
#else
        const bool hardMade = ::link(
            store.file().getFullPathName().toUTF8().getAddress(),
            bakHard.getFullPathName().toUTF8().getAddress()) == 0;
#endif
        if (hardMade) {
            const auto beforeHard = store.file().loadFileAsString();
            check(juce::String::fromUTF8(".bak hardlink về chính đích thì dừng lưu, đích nguyên"),
                  !store.saveSlot(4, "BakHard",
                                  sampleSnapshot("hard-in", 0), &error)
                      && store.file().loadFileAsString() == beforeHard);
            bakHard.deleteFile();
        }
        auto subDir = dir.getChildFile("sub-dotdot");
        subDir.createDirectory();
        ConfigSnapshotStore dotDotStore(
            subDir.getChildFile("..").getChildFile("configs.json"));
        check(juce::String::fromUTF8("lưu qua đường .. vào cùng configs.json"),
              dotDotStore.saveSlot(5, "DotDot",
                                   sampleSnapshot("dotdot-in", 1), &error)
                  && ConfigSnapshotStore::slotName(store.load().root, 5)
                         == "DotDot");
        auto hugeRoot = ConfigSnapshotStore::emptyRoot();
        hugeRoot.getDynamicObject()->setProperty(
            juce::String::repeatedString("x", 5000), 1);
        juce::String hugeError;
        check(juce::String::fromUTF8("trường lạ khổng lồ lỗi báo ngắn"),
              !ConfigSnapshotStore::validate(hugeRoot, &hugeError)
                  && hugeError.length() < 200);
        juce::var legacyOut;
        const auto cfgHuge = juce::String("Driver=ASIO\nCal=")
            + juce::String::repeatedString("9", 5000)
            + "\nIn1Cal=3\n";
        check(juce::String::fromUTF8("cfg legacy Cal khổng lồ bị từ chối, In1Cal vẫn áp"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  sampleSnapshot("legacy-huge", 0), cfgHuge, legacyOut,
                  &error)
                  && (double) legacyOut.getProperty("device", juce::var())
                             .getProperty("calOffsetCh0", -999.0) == 1.5
                  && (double) legacyOut.getProperty("device", juce::var())
                             .getProperty("calOffsetCh1", -999.0) == 3.0);
    }
    {   // Vong M: format vo hinh con sot bi tu choi, chuoi symlink
        // dai hon tran 8 cu van ghi vao dich that.
        auto fmt = sampleSnapshot("fmt-in", 0);
        fmt.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("Mic\xc2\xadGia"));
        check(juce::String::fromUTF8("soft hyphen trong friendlyIn bị từ chối"),
              !store.saveSlot(4, "FormatAn", fmt, &error));
        auto chainReal = dir.getChildFile("chain-that.json");
        chainReal.replaceWithText("{}");
        auto chainHead = chainReal;
        bool chainMade = true;
        for (int i = 0; i < 12; ++i) {
            auto link = dir.getChildFile("chain-" + juce::String(i)
                                         + ".json");
            if (!link.createSymbolicLink(chainHead, true)) {
                chainMade = false;
                break;
            }
            chainHead = link;
        }
        if (chainMade) {
            ConfigSnapshotStore chainStore(chainHead);
            check(juce::String::fromUTF8("chuỗi symlink 12 nấc lưu vào đích thật"),
                  chainStore.saveSlot(0, "ChuoiLink",
                                      sampleSnapshot("chain-in", 0),
                                      &error)
                      && chainHead.isSymbolicLink()
                      && !ConfigSnapshotStore(chainReal).load().corrupt);
        }
    }
    {   // Vong N: VS/format mien moi bi tu choi, ten trung khoang
        // trang Unicode bi chan, so legacy dau tru Unicode parse dung.
        auto vs = sampleSnapshot("vs-in", 0);
        vs.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("Mic\xef\xb8\x8fGia"));
        check(juce::String::fromUTF8("variation selector trong friendlyIn bị từ chối"),
              !store.saveSlot(4, "VsAn", vs, &error));
        check(juce::String::fromUTF8("tên ô trùng khoảng trắng Unicode bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("Dàn\xc2\xa0cưới"),
                              sampleSnapshot("dup-in", 0), &error));
        juce::var legacyN;
        check(juce::String::fromUTF8("cfg legacy Cal dấu trừ Unicode áp đúng"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  sampleSnapshot("legacy-n", 0),
                  juce::String::fromUTF8("In1Cal=\xe2\x88\x922,5\n"),
                  legacyN, &error)
                  && (double) legacyN.getProperty("device", juce::var())
                             .getProperty("calOffsetCh0", 999.0) == -2.5);
    }
    dir.deleteRecursively();
    log += allOk ? "SELFTEST PASS config-snapshot\n" : "SELFTEST FAIL config-snapshot\n";
    return allOk;
}

} // namespace mn
