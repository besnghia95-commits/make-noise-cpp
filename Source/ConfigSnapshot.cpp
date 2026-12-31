#include "ConfigSnapshot.h"
#if defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <winioctl.h>
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cerrno>
#include <cstdio>
#include <cstring>
#if !defined(_WIN32)
 #include <fcntl.h>
 #include <sys/file.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif
#include <functional>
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
// Sao chep sau var JSON: juce::var chia se DynamicObject/Array theo
// tham chieu. Tra/gan thang snapshot thi khoi phuc A sua truc tiep
// vao o luu, A/B tron lan, khoi phuc lai khong con gia tri cu.
// Scalar giu nguyen kieu (int/double/bool/chuoi).
juce::var cloneVarDeep(const juce::var& v, int depth = 0) {
    if (depth > 64) return juce::var();
    if (v.isObject()) {
        auto* src = v.getDynamicObject();
        if (src == nullptr) return v;
        auto* obj = new juce::DynamicObject();
        auto& props = src->getProperties();
        for (int i = 0; i < props.size(); ++i)
            obj->setProperty(props.getName(i),
                             cloneVarDeep(props.getValueAt(i), depth + 1));
        return juce::var(obj);
    }
    if (v.isArray()) {
        juce::Array<juce::var> arr;
        for (auto& e : *v.getArray()) arr.add(cloneVarDeep(e, depth + 1));
        return juce::var(arr);
    }
    return v;
}
} // namespace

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
    return juce::String::fromUTF8((const char*) p, cut);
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
bool isLinkNode(const juce::File& file);
bool readFileBytesCapped(const juce::File& file, long long cap,
                         juce::MemoryBlock& bytes) {
    bytes.reset();
#if defined(_WIN32)
    // CI295: doc qua node link bang CreateFileW OPEN_EXISTING
    // khong OPEN_REPARSE_POINT de he thong di theo link toi
    // dich that, doi xung voi ghi qua node o writeBytesInPlace
    // (CI292). Doc bang JUCE stream/getSize tren node link
    // khong khop byte vua ghi (DIAG CI294: ghi xong read-back
    // khong khop, rollback xoa dich vua tao; chuoi 12 nac
    // cung doc lai qua node dau chuoi nen cung do). Kich thuoc
    // va byte doc lay tu cung handle da di theo link.
    if (isLinkNode(file)) {
        HANDLE h = CreateFileW(file.getFullPathName().toWideCharPointer(),
                               GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE
                                   | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING,
                               FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION info {};
        const bool infoOk = GetFileInformationByHandle(h, &info) != FALSE
            && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
        const long long initialSize = infoOk
            ? (long long) (((unsigned long long) info.nFileSizeHigh << 32)
                           | info.nFileSizeLow)
            : -1;
        bool ok = infoOk && initialSize <= cap;
        unsigned char chunk[65536];
        while (ok) {
            DWORD done = 0;
            if (ReadFile(h, chunk, (DWORD) sizeof(chunk), &done, nullptr)
                    == FALSE) {
                ok = false;
                break;
            }
            if (done == 0) break;
            if ((long long) bytes.getSize() + done > cap) {
                ok = false;
                break;
            }
            bytes.append(chunk, (size_t) done);
        }
        ok = ok && (long long) bytes.getSize() == initialSize;
        ok = (CloseHandle(h) != FALSE) && ok;
        if (!ok) bytes.reset();
        return ok;
    }
#endif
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
// Vong Q: quet cau truc that (ngoac khop loai), trung khoa trong
// cung object va escape chuoi hong/NUL/surrogate le bi chan truoc
// parse, khong de JUCE ghi de khoa truoc/mat ky tu im lang.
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
    auto hex4 = [&](unsigned int& value) {
        if (i + 4 > n) return false;
        value = 0;
        for (int k = 0; k < 4; ++k) {
            const unsigned char c = p[i++];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= (unsigned int) (c - '0');
            else if (c >= 'a' && c <= 'f') value |= (unsigned int) (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= (unsigned int) (c - 'A' + 10);
            else return false;
        }
        return true;
    };
    // Giai ma chuoi de so trung khoa dung dang JUCE se thay:
    // "name" va "\u006eame" la mot khoa, JUCE parse ghi de im
    // lang khoa truoc. Escape hong, NUL, dieu khien tho va
    // surrogate le bi chan o day vi hasControlChars tren chuoi
    // da parse co the mat NUL/surrogate le khi ma hoa lai UTF-8.
    std::function<bool(juce::String*)> parseString =
        [&](juce::String* decoded) -> bool {
        if (i >= n || p[i] != '"') return false;
        ++i;
        juce::String out;
        while (i < n) {
            const unsigned char c = p[i++];
            if (c == '"') {
                if (decoded) *decoded = out;
                return true;
            }
            if (c < 0x20) return false;
            if (c != '\\') {
                if (c < 0x80) {
                    out += (char) c;
                    continue;
                }
                // Giai ma nguyen codepoint UTF-8: cong tung byte
                // rieng le se bien byte tiep theo thanh ky tu thay
                // the, khoa non-ASCII khac nhau thanh trung gia va
                // khoa tho khong trung ban viet bang escape.
                size_t len = 0;
                unsigned int cp = 0;
                unsigned int minCp = 0;
                if ((c & 0xe0) == 0xc0) {
                    len = 2; cp = c & 0x1f; minCp = 0x80;
                } else if ((c & 0xf0) == 0xe0) {
                    len = 3; cp = c & 0x0f; minCp = 0x800;
                } else if ((c & 0xf8) == 0xf0) {
                    len = 4; cp = c & 0x07; minCp = 0x10000;
                } else {
                    return false;
                }
                if (i + len - 1 > n) return false;
                for (size_t k = 1; k < len; ++k) {
                    const unsigned char cont = p[i + k - 1];
                    if ((cont & 0xc0) != 0x80) return false;
                    cp = (cp << 6) | (cont & 0x3f);
                }
                if (cp < minCp || cp > 0x10ffff
                    || (cp >= 0xd800 && cp <= 0xdfff))
                    return false;
                i += len - 1;
                appendCodePointUtf8(out, cp);
                continue;
            }
            if (i >= n) return false;
            const unsigned char esc = p[i++];
            switch (esc) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned int cp = 0;
                    if (!hex4(cp) || cp == 0) return false;
                    if (cp >= 0xd800 && cp <= 0xdbff) {
                        if (i + 1 >= n || p[i] != '\\' || p[i + 1] != 'u')
                            return false;
                        i += 2;
                        unsigned int lo = 0;
                        if (!hex4(lo) || lo < 0xdc00 || lo > 0xdfff)
                            return false;
                        cp = 0x10000 + ((cp - 0xd800) << 10)
                             + (lo - 0xdc00);
                    } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                        return false;
                    }
                    appendCodePointUtf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    };
    std::function<bool(int)> parseValue = [&](int depth) -> bool {
        if (depth > 64) return false;
        skipWs();
        if (i >= n) return false;
        if (p[i] == '{') {
            ++i;
            skipWs();
            std::vector<juce::String> keys;
            if (i < n && p[i] == '}') { ++i; return true; }
            while (true) {
                skipWs();
                juce::String key;
                if (!parseString(&key)) return false;
                if (std::find(keys.begin(), keys.end(), key) != keys.end())
                    return false; // trung khoa: ban sau ghi de ban truoc
                keys.push_back(key);
                skipWs();
                if (i >= n || p[i] != ':') return false;
                ++i;
                if (!parseValue(depth + 1)) return false;
                skipWs();
                if (i < n && p[i] == ',') { ++i; continue; }
                if (i < n && p[i] == '}') { ++i; return true; }
                return false;
            }
        }
        if (p[i] == '[') {
            ++i;
            skipWs();
            if (i < n && p[i] == ']') { ++i; return true; }
            while (true) {
                if (!parseValue(depth + 1)) return false;
                skipWs();
                if (i < n && p[i] == ',') { ++i; continue; }
                if (i < n && p[i] == ']') { ++i; return true; }
                return false;
            }
        }
        if (p[i] == '"') return parseString(nullptr);
        const size_t begin = i;
        while (i < n && p[i] != ',' && p[i] != '}' && p[i] != ']'
               && p[i] != ' ' && p[i] != '\t' && p[i] != '\r'
               && p[i] != '\n')
            ++i;
        return i > begin; // so/true/false/null: JUCE parse kiem tiep
    };
    skipWs();
    if (i >= n || p[i] != '{' || !parseValue(0)) return false;
    skipWs();
    return i >= n;
}
// Dich ghi that khi file la symlink: thay file nguyen tu tren duong
// dan link se thay ca link bang file thuong (POSIX rename/Windows
// MoveFileEx), dich link giu ban cu va link bi pha im lang. Ghi vao
// dich link thi link con nguyen, ca link hong (dich chua co) cung
// tao duoc file dich thay vi bao loi mai.

// CI287: tren Windows, juce::File::isSymbolicLink() dung
// GetFileAttributes (di theo link) nen symlink treo (dich chua ton
// tai, vd link-configs.json -> dich-link.json chua co, .bak ->
// bak-dich.json chua co) tra false: effectiveDestFile khong giai
// link, thay file nguyen tu de len duong link pha link, dich khong
// bao gio duoc tao. Link dich da ton tai (alias/to tien/chuoi) van
// giai dung nen chi hai ca treo FAIL o CI286. Doc reparse point
// truc tiep (FindFirstFile khong di theo link + FSCTL_GET_REPARSE_POINT)
// de thay ca link treo; dich tuong doi ghep theo thu muc chua link.
#if defined(_WIN32)
// CI291: nhan dien node reparse bang cach mo chinh node
// (OPEN_REPARSE_POINT) roi doc thuoc tinh/tag tu handle, khong
// dua FindFirstFileW/GetFileAttributesW: hai ham do tra INVALID
// tren symlink treo du node link ton tai (comment CI289), nen
// isDanglingLinkNode/pathExistsNonRegular dung FindFirstFileW o
// CI290 khong thay node treo, writeThroughLink=false va thay
// nguyen tu de len duong link. Quyen doc thuoc tinh/EA truoc,
// access 0 du phong khi ACL chan quyen doc thuoc tinh.
bool reparseNodeInfo(const juce::File& file, DWORD& attrs,
                     DWORD& tag) {
    attrs = 0;
    tag = 0;
    const DWORD accesses[] = { FILE_READ_ATTRIBUTES | FILE_READ_EA,
                               FILE_READ_ATTRIBUTES, FILE_READ_EA,
                               0 };
    bool haveAny = false;
    for (const DWORD access : accesses) {
        HANDLE h = CreateFileW(
            file.getFullPathName().toWideCharPointer(), access,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT
                | FILE_FLAG_BACKUP_SEMANTICS,
            nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        BY_HANDLE_FILE_INFORMATION info {};
        const bool haveAttrs =
            GetFileInformationByHandle(h, &info) != FALSE;
        FILE_ATTRIBUTE_TAG_INFO tagInfo {};
        const bool haveTag = GetFileInformationByHandleEx(
                                 h, FileAttributeTagInfo, &tagInfo,
                                 sizeof(tagInfo)) != FALSE;
        CloseHandle(h);
        if (!haveAttrs && !haveTag) continue;
        if (!haveAny) {
            attrs = haveAttrs ? info.dwFileAttributes
                              : tagInfo.FileAttributes;
            haveAny = true;
        }
        if (haveTag) {
            tag = tagInfo.ReparseTag;
            if (!haveAttrs) attrs = tagInfo.FileAttributes;
            return true;
        }
        // Co attrs nhung chua co tag: thu access du phong de lay
        // tag truoc khi ket luan node co phai link hay khong.
    }
    if (tag == 0) {
        // CI292: tag tu handle co the loi quyen du attrs doc
        // duoc; FindFirstFileW tra attrs + tag reparse cua chinh
        // node (dwReserved0) ke ca link treo, dung lam nguon tag
        // du phong, khong dung lam cong ton tai duy nhat.
        WIN32_FIND_DATAW findData {};
        HANDLE find = FindFirstFileW(
            file.getFullPathName().toWideCharPointer(), &findData);
        if (find != INVALID_HANDLE_VALUE) {
            if (!haveAny) {
                attrs = findData.dwFileAttributes;
                haveAny = true;
            }
            if ((findData.dwFileAttributes
                 & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
                tag = findData.dwReserved0;
            FindClose(find);
        }
    }
    return haveAny;
}
#endif
bool linkTargetIfSymlink(const juce::File& file, juce::File& target) {
#if defined(_WIN32)
    // CI289/CI291: link treo lam GetFileAttributesW/FindFirstFileW
    // tra INVALID du node link ton tai, nen cong nhan dien phai
    // mo chinh node reparse (reparseNodeInfo) thay vi hai ham
    // do. Node mo duoc ma khong co REPARSE_POINT la file/thu muc
    // thuong, khong phai link; mo khong duoc (duong khong ton
    // tai that) thi van thu doc reparse/fallback o duoi.
    DWORD nodeAttrs = 0;
    DWORD nodeTag = 0;
    if (reparseNodeInfo(file, nodeAttrs, nodeTag)
        && (nodeAttrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
        return false;
    // CI291: doc du lieu reparse can quyen doc thuoc tinh/EA tren
    // mot so he thong; access 0 chi du phong khi ACL chan quyen
    // do, khong de DeviceIoControl loi quyen roi fallback
    // getLinkedTarget (link treo fallback tra nguyen duong link).
    // CI292: thu tung muc quyen doc du lieu reparse; handle mo
    // duoc nhung DeviceIoControl loi quyen o muc nay phai thu
    // muc tiep theo, khong roi thang fallback getLinkedTarget.
    const DWORD payloadAccesses[] = {
        FILE_READ_ATTRIBUTES | FILE_READ_EA, FILE_READ_EA,
        FILE_READ_ATTRIBUTES, 0 };
    // CI290: moi nhanh parse reparse that bai deu roi xuong
    // getLinkedTarget nhu CaptureStore linkedTargetFile (ban cu
    // return false ngay khi DeviceIoControl/tag/ten loi, khong
    // cho fallback co hoi; dich chinh treo van FAIL CI289 trong
    // khi .bak treo PASS nho ghi tai cho qua link, khong phai
    // nho giai link).
    auto fallback = [&]() {
        target = file.getLinkedTarget();
        return target.getFullPathName().isNotEmpty()
               && target != file;
    };
    alignas(8) unsigned char buffer[16384];
    DWORD returned = 0;
    bool ok = false;
    for (const DWORD access : payloadAccesses) {
        HANDLE h = CreateFileW(
            file.getFullPathName().toWideCharPointer(), access,
            FILE_SHARE_READ | FILE_SHARE_WRITE
                | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT
                | FILE_FLAG_BACKUP_SEMANTICS,
            nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        returned = 0;
        ok = DeviceIoControl(
                 h, FSCTL_GET_REPARSE_POINT, nullptr, 0, buffer,
                 (DWORD) sizeof(buffer), &returned, nullptr)
             != FALSE;
        CloseHandle(h);
        if (ok && returned >= 16) break;
        ok = false;
    }
    if (!ok) return fallback();
    struct ReparseLayout {
        ULONG tag; USHORT dataLength; USHORT reserved;
        USHORT substituteOffset; USHORT substituteLength;
        USHORT printOffset; USHORT printLength;
        ULONG flags; // chi symlink co truong nay truoc PathBuffer
    };
    const auto* layout =
        reinterpret_cast<const ReparseLayout*>(buffer);
    const bool isSymlink = layout->tag == 0xA000000Cu; // IO_REPARSE_TAG_SYMLINK
    const bool isJunction = layout->tag == 0xA0000003u; // IO_REPARSE_TAG_MOUNT_POINT
    if (!isSymlink && !isJunction) return fallback();
    const size_t pathBufferOffset = isSymlink ? 20u : 16u;
    if (returned < pathBufferOffset) return fallback();
    const auto* pathBuffer = reinterpret_cast<const wchar_t*>(
        buffer + pathBufferOffset);
    auto nameAt = [&](USHORT offset, USHORT length) {
        if (pathBufferOffset + offset + length > returned)
            return juce::String();
        return juce::String(
            pathBuffer + offset / sizeof(wchar_t),
            length / sizeof(wchar_t));
    };
    // CI292: doc ca PrintName lan SubstituteName, cat tien to
    // NT cho ca hai; uu tien SubstituteName tuyet doi (dang
    // chuan hoa cua he thong) hon PrintName tuong doi, tranh
    // giai dich sai thu muc khi PrintName chi la ten tuong doi.
    auto stripNt = [](juce::String n) {
        if (n.startsWith("\\??\\UNC\\"))
            return juce::String("\\\\") + n.substring(8);
        if (n.startsWith("\\??\\")) return n.substring(4);
        if (n.startsWith("\\\\?\\UNC\\"))
            return juce::String("\\\\") + n.substring(8);
        if (n.startsWith("\\\\?\\")) return n.substring(4);
        return n;
    };
    const auto printName =
        stripNt(nameAt(layout->printOffset, layout->printLength));
    const auto substituteName = stripNt(
        nameAt(layout->substituteOffset, layout->substituteLength));
    const bool substituteAbsolute =
        substituteName.startsWithChar('\\')
        || substituteName.startsWithChar('/')
        || (substituteName.length() >= 2
            && substituteName[1] == ':');
    auto name = substituteAbsolute ? substituteName
                : printName.isNotEmpty() ? printName
                                         : substituteName;
    if (name.isEmpty()) return fallback();
    const bool absolute = name.startsWithChar('\\')
        || name.startsWithChar('/')
        || (name.length() >= 2 && name[1] == ':');
    target = absolute ? juce::File(name)
                      : file.getParentDirectory().getChildFile(name);
    return true;
#else
    if (!file.isSymbolicLink()) return false;
    target = file.getLinkedTarget();
    return target.getFullPathName().isNotEmpty();
#endif
}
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
        juce::File linkTarget;
        if (linkTargetIfSymlink(result, linkTarget)) {
            const auto target = linkTarget;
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
            juce::File ancestorTarget;
            if (!linkTargetIfSymlink(ancestor, ancestorTarget)) {
                if (ancestor.getParentDirectory() == ancestor) break;
                continue;
            }
            const auto target = ancestorTarget;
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
            while (part.isNotEmpty()
                   && (part.endsWithChar('.') || part.endsWithChar(' ')))
                part = part.dropLastCharacters(1);
        // Vong O: thanh phan toan cham/trang ("...", "   ") sau khi
        // bo cham/trang cuoi thanh rong: bo han, khong de "."/" "
        // con lai thanh thanh phan khoa rieng sai lech alias.
        if (part.isEmpty() || part == ".") continue;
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
    // CI291: mo chinh node reparse (reparseNodeInfo) thay
    // FindFirstFileW: FindFirstFileW tra INVALID tren symlink
    // treo nen khong phan biet duoc node treo voi duong khong
    // ton tai, va sau khi dich duoc tao no lai bao reparse khien
    // load() qua link chua giai duoc bao corrupt du dich la file
    // thuong. Link symlink/junction toi file/thu muc that la
    // thuong; link treo/vong lap va reparse tag khac la khong
    // thuong; link toi thiet bi van khong thuong.
    DWORD attrs = 0;
    DWORD tag = 0;
    if (!reparseNodeInfo(file, attrs, tag)) return false;
    if (tag == 0xA000000Cu || tag == 0xA0000003u
        || (tag == 0
            && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0
            && (file.existsAsFile() || file.isDirectory()))) {
        // CI292: tag doc khong duoc (0) nhung node reparse da
        // toi file/thu muc that thi mo qua link kiem thiet bi
        // nhu link da xac nhan, khong bao corrupt oan khi nap
        // lai qua link; node reparse treo tag 0 van khong thuong
        // o nhanh duoi va chi duoc ghi qua khi isLinkNode xac
        // nhan bang payload/JUCE.
        if (!file.existsAsFile() && !file.isDirectory())
            return true; // treo/vong lap: chua co dich thuong
        HANDLE h = CreateFileW(
            file.getFullPathName().toWideCharPointer(),
            FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE
                | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
            nullptr);
        if (h == INVALID_HANDLE_VALUE) return true;
        BY_HANDLE_FILE_INFORMATION info {};
        const bool ok =
            GetFileInformationByHandle(h, &info) != FALSE;
        CloseHandle(h);
        return !ok
               || (info.dwFileAttributes
                   & FILE_ATTRIBUTE_DEVICE) != 0;
    }
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) return true;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;
    return (attrs & FILE_ATTRIBUTE_DEVICE) != 0;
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
// CI290: node symlink treo (dich chua co) ma giai link khong ra
// dich: ghi tai cho qua link tao file dich, link con nguyen
// (nhu .bak symlink ghi tai cho da PASS); thay nguyen tu tren
// duong link thi pha link, chan luu thi khong bao gio luu duoc
// lan dau qua link treo. Link vong lap ghi tai cho se loi mo
// file va bao loi, khong pha link.
bool isLinkNode(const juce::File& file) {
#if defined(_WIN32)
    // CI291: mo node reparse + tag symlink/junction tu handle;
    // FindFirstFileW o CI290 tra INVALID tren link treo nen
    // khong bao gio nhan ra node treo. Link thu muc/junction
    // (DIRECTORY) khong phai node file de ghi qua.
    DWORD attrs = 0;
    DWORD tag = 0;
    if (!reparseNodeInfo(file, attrs, tag)
        || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0
        || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return false;
    if (tag == 0xA000000Cu || tag == 0xA0000003u) return true;
    // CI292: tag tu handle/FindFirstFileW deu khong lay duoc
    // (tag 0) thi xac nhan bang payload reparse giai duoc dich
    // hoac JUCE isSymbolicLink (link da co dich); reparse tag
    // khac (cloud placeholder...) khong bi nhan nham la link.
    if (tag != 0) return false;
    juce::File payloadTarget;
    return linkTargetIfSymlink(file, payloadTarget)
           || file.isSymbolicLink();
#else
    struct stat lst {};
    return ::lstat(file.getFullPathName().toUTF8().getAddress(),
                   &lst) == 0
           && S_ISLNK(lst.st_mode);
#endif
}
bool isDanglingLinkNode(const juce::File& file) {
    if (!isLinkNode(file)) return false;
    // CI293 (DIAG CI292: node=1 juceLink=1 eff=dich-link.json
    // nhung dangling=0 nonreg=1): JUCE existsAsFile tren node
    // symlink treo tra true theo thuoc tinh cua chinh node
    // reparse, khong phai dich, nen khong dung existsAsFile/
    // isDirectory cua node de xet treo. Dich hieu dung giai tu
    // payload: dich khac node ma chua ton tai la treo; dich da
    // co file/thu muc that la khong treo. Khong giai duoc dich
    // (eff trung node: vong lap hoac payload hong) thi mo qua
    // link: loi khong tim thay dich la treo, loi vong lap
    // (ERROR_CANT_RESOLVE_FILENAME) khong phai treo.
    const auto eff = effectiveDestFile(file);
    if (normalizedPathKey(eff) != normalizedPathKey(file))
        // Dich la thiet bi/FIFO dang ton tai khong phai treo:
        // pathExistsNonRegular(eff) chan, cong saveSlot tu choi.
        return !eff.existsAsFile() && !eff.isDirectory()
               && !pathExistsNonRegular(eff);
#if defined(_WIN32)
    HANDLE h = CreateFileW(
        file.getFullPathName().toWideCharPointer(),
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return false;
    }
    const DWORD err = GetLastError();
    return err == ERROR_FILE_NOT_FOUND
           || err == ERROR_PATH_NOT_FOUND;
#else
    return !file.existsAsFile() && !file.isDirectory();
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
        // CI284: tmp corrupt mo coi dang <ten>.tmp-* / corrupt.tmp-*
        // / corrupt-<thoi gian>.tmp-* cung don qua 1 ngay.
        truncatedFileName(dest.getFileName(), 80) + ".tmp*",
        truncatedFileName(corruptSiblingName(dest), 80) + ".tmp*",
        dest.getFileNameWithoutExtension() + ".corrupt-*.tmp*",
        truncatedFileName(dest.getFileNameWithoutExtension(), 80)
            + ".corrupt-*.tmp*",
    };
    int scanned = 0;
    std::vector<juce::String> seen;
    for (auto& pattern : patterns) {
        for (auto f : dest.getParentDirectory().findChildFiles(
                 juce::File::findFiles, false, pattern)) {
            const auto seenKey = normalizedPathKey(f);
            if (std::find(seen.begin(), seen.end(), seenKey)
                != seen.end())
                continue;
            seen.push_back(seenKey);
            const auto name = f.getFileName();
            bool ours = false;
            for (auto& prefix : prefixes)
                ours = ours || name.startsWithIgnoreCase(prefix);
            // Vong O/P: tran 4096 dem file duy nhat CUA MINH, mau
            // quet trung nhau va file la khop mau rong (ten dich
            // chua * / ? thanh wildcard) khong an tran lam tmp
            // cua minh dung sau tran bi bo sot oan.
            if (!ours || !name.containsIgnoreCase(".tmp")) continue;
            if (++scanned > 4096) break;
            if (f.getLastModificationTime() < cutoff)
                f.deleteFile();
        }
        if (scanned > 4096) break;
    }
}
// Vong O: sao chep theo doan 64 KiB thay doc het vao RAM tran
// 64 MiB: .bak/corrupt/di tru file lon hon tran cu khong con chan
// luu/di tru vinh vien, RAM khong phinh theo kich thuoc file.
// Ghi tmp CREATE_NEW/O_EXCL + flush/fsync + thay nguyen tu + so
// byte theo doan sau thay; nguon doi kich thuoc giua luc sao thi
// bao loi giu dest cu, khong nhan ban sao nua voi.
WriteResult streamCopyToNewFile(const juce::File& src,
                                const juce::File& tmp) {
#if defined(_WIN32)
    HANDLE in = CreateFileW(src.getFullPathName().toWideCharPointer(),
                            GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE
                                | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING,
                            FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (in == INVALID_HANDLE_VALUE) return WriteResult::failed;
    BY_HANDLE_FILE_INFORMATION info {};
    const bool infoOk = GetFileInformationByHandle(in, &info) != FALSE
        && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
    const long long initialSize = infoOk
        ? (long long) (((unsigned long long) info.nFileSizeHigh << 32)
                       | info.nFileSizeLow)
        : -1;
    if (!infoOk) { CloseHandle(in); return WriteResult::failed; }
    HANDLE out = CreateFileW(tmp.getFullPathName().toWideCharPointer(),
                             GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        CloseHandle(in);
        return err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS
                   ? WriteResult::exists : WriteResult::failed;
    }
    unsigned char chunk[65536];
    long long copied = 0;
    bool ok = true;
    while (ok) {
        DWORD done = 0;
        if (ReadFile(in, chunk, (DWORD) sizeof(chunk), &done, nullptr)
                == FALSE) {
            ok = false;
            break;
        }
        if (done == 0) break;
        copied += done;
        DWORD left = done;
        const unsigned char* at = chunk;
        while (ok && left > 0) {
            DWORD wrote = 0;
            ok = WriteFile(out, at, left, &wrote, nullptr) != FALSE
                 && wrote > 0;
            if (ok) { at += wrote; left -= wrote; }
        }
    }
    ok = ok && copied == initialSize;
    if (ok) ok = FlushFileBuffers(out) != FALSE;
    ok = (CloseHandle(out) != FALSE) && ok;
    ok = (CloseHandle(in) != FALSE) && ok;
    if (!ok) DeleteFileW(tmp.getFullPathName().toWideCharPointer());
    return ok ? WriteResult::ok : WriteResult::failed;
#else
    const auto srcUtf8 = src.getFullPathName().toUTF8();
    const int in = ::open(srcUtf8.getAddress(),
                          O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (in < 0) return WriteResult::failed;
    struct stat st {};
    if (::fstat(in, &st) != 0 || !S_ISREG(st.st_mode)) {
        ::close(in);
        return WriteResult::failed;
    }
    const long long initialSize = (long long) st.st_size;
    const auto tmpUtf8 = tmp.getFullPathName().toUTF8();
    const int out = ::open(tmpUtf8.getAddress(),
                           O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW,
                           0600);
    if (out < 0) {
        const int err = errno;
        ::close(in);
        return err == EEXIST ? WriteResult::exists
                             : WriteResult::failed;
    }
    unsigned char chunk[65536];
    long long copied = 0;
    bool ok = true;
    while (ok) {
        const ssize_t done = ::read(in, chunk, sizeof(chunk));
        if (done < 0 && errno == EINTR) continue;
        if (done < 0) { ok = false; break; }
        if (done == 0) break;
        copied += done;
        ssize_t left = done;
        const unsigned char* at = chunk;
        while (ok && left > 0) {
            const ssize_t wrote = ::write(out, at, (size_t) left);
            if (wrote < 0 && errno == EINTR) continue;
            ok = wrote > 0;
            if (ok) { at += wrote; left -= wrote; }
        }
    }
    ok = ok && copied == initialSize;
    if (ok) ok = ::fsync(out) == 0;
    ok = (::close(out) == 0) && ok;
    ok = (::close(in) == 0) && ok;
    if (!ok) ::unlink(tmpUtf8.getAddress());
    return ok ? WriteResult::ok : WriteResult::failed;
#endif
}
bool filesEqualStreaming(const juce::File& a, const juce::File& b) {
#if defined(_WIN32)
    auto openRead = [](const juce::File& f, long long& size) {
        HANDLE h = CreateFileW(f.getFullPathName().toWideCharPointer(),
                               GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE
                                   | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING,
                               FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (h == INVALID_HANDLE_VALUE) return h;
        BY_HANDLE_FILE_INFORMATION info {};
        if (GetFileInformationByHandle(h, &info) == FALSE
            || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            CloseHandle(h);
            return INVALID_HANDLE_VALUE;
        }
        size = (long long) (((unsigned long long) info.nFileSizeHigh << 32)
                            | info.nFileSizeLow);
        return h;
    };
    long long sizeA = -1, sizeB = -2;
    HANDLE ha = openRead(a, sizeA);
    if (ha == INVALID_HANDLE_VALUE) return false;
    HANDLE hb = openRead(b, sizeB);
    if (hb == INVALID_HANDLE_VALUE) { CloseHandle(ha); return false; }
    bool ok = sizeA == sizeB;
    unsigned char chunkA[65536], chunkB[65536];
    long long left = sizeA;
    while (ok && left > 0) {
        const DWORD want = (DWORD) std::min<long long>(
            left, (long long) sizeof(chunkA));
        DWORD gotA = 0, gotB = 0;
        while (ok && gotA < want) {
            DWORD done = 0;
            ok = ReadFile(ha, chunkA + gotA, want - gotA, &done, nullptr)
                     != FALSE && done > 0;
            if (ok) gotA += done;
        }
        while (ok && gotB < want) {
            DWORD done = 0;
            ok = ReadFile(hb, chunkB + gotB, want - gotB, &done, nullptr)
                     != FALSE && done > 0;
            if (ok) gotB += done;
        }
        ok = ok && std::memcmp(chunkA, chunkB, want) == 0;
        left -= want;
    }
    ok = (CloseHandle(ha) != FALSE) && ok;
    ok = (CloseHandle(hb) != FALSE) && ok;
    return ok;
#else
    auto openRead = [](const juce::File& f, long long& size) {
        const int fd = ::open(f.getFullPathName().toUTF8().getAddress(),
                              O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return -1;
        struct stat st {};
        if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
            ::close(fd);
            return -1;
        }
        size = (long long) st.st_size;
        return fd;
    };
    long long sizeA = -1, sizeB = -2;
    const int fa = openRead(a, sizeA);
    if (fa < 0) return false;
    const int fb = openRead(b, sizeB);
    if (fb < 0) { ::close(fa); return false; }
    bool ok = sizeA == sizeB;
    unsigned char chunkA[65536], chunkB[65536];
    long long left = sizeA;
    auto readFull = [](int fd, unsigned char* at, size_t want) {
        size_t got = 0;
        while (got < want) {
            const ssize_t done = ::read(fd, at + got, want - got);
            if (done < 0 && errno == EINTR) continue;
            if (done <= 0) return false;
            got += (size_t) done;
        }
        return true;
    };
    while (ok && left > 0) {
        const size_t want = (size_t) std::min<long long>(
            left, (long long) sizeof(chunkA));
        ok = readFull(fa, chunkA, want) && readFull(fb, chunkB, want)
             && std::memcmp(chunkA, chunkB, want) == 0;
        left -= (long long) want;
    }
    ok = (::close(fa) == 0) && ok;
    ok = (::close(fb) == 0) && ok;
    return ok;
#endif
}
// So hardlink + ghi thang tai cho qua symlink/hardlink (kieu
// Capture CI279): thay nguyen tu pha hardlink, file cung inode
// giu ban cu; ghi thang tren cung inode qua duoc moi ten.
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
bool writeBytesInPlace(const juce::File& dest,
                       const juce::MemoryBlock& bytes) {
#if defined(_WIN32)
    // CI292: node link ghi bang CreateFileW CREATE_ALWAYS
    // khong OPEN_REPARSE_POINT de he thong di theo link va tao
    // dich treo; khong phu thuoc FileOutputStream cua JUCE co
    // di theo link treo hay khong.
    if (isLinkNode(dest))
        return writeBytesDurable(dest, bytes.getData(),
                                 bytes.getSize(), false)
               == WriteResult::ok;
#endif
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
// Sao chep nguyen byte src -> dest an toan: ghi tam duy nhat cung
// thu muc + flush + thay nguyen tu + doc lai so byte; loi thi xoa
// tam, dest cu giu nguyen. Dung cho .bak/configs.corrupt/di tru.
bool atomicCopyDurable(const juce::File& srcIn, const juce::File& destIn,
                       bool noReplace = false) {
    // Sao vao dich symlink (.bak/corrupt la link) ghi vao dich link,
    // khong thay ca link bang file thuong nhu file chinh vong I.
    const auto src = effectiveDestFile(srcIn);
    const auto dest = effectiveDestFile(destIn);
    // CI280: dich sao chep (.bak/corrupt/di tru) la link thoat hoac
    // hardlink toi file khac thi tu choi, inode/dich ngoai giu
    // nguyen; .bak symlink nam trong thu muc chua link van ghi
    // thang theo nhan cu o duoi.
    // CI284: dich symlink (ke ca thoat thu muc chua link) ghi
    // vao dich that o duoi, link con nguyen; hardlink van tu choi.
    if (hardlinkCount(dest) > 1)
        return false;
    // CI291: dich la node link chua giai duoc (treo hoac toi file
    // that) thi ghi qua link o duoi, khong thay nguyen tu de len
    // node link; pathExistsNonRegular bao treo la khong thuong
    // nen phai tru node link khoi cong chan nay.
    const bool destLinkNode = isLinkNode(destIn);
    if (dest.isDirectory()
        || (pathExistsNonRegular(dest) && !destLinkNode))
        return false;
    // Nguon FIFO/thiet bi: doc stream Windows co the treo cho nguoi
    // ghi (POSIX da chan bang fstat); tu choi truoc khi doc.
    if (pathExistsNonRegular(src)) return false;
    if (sameEffectivePath(src, dest))
        // Cung file that: copy ghi de coi nhu xong, nhung
        // noReplace (corrupt timestamped/di tru) phai bao chua
        // sao duoc de nguoi goi doi ten khac, khong nhan alias
        // cua chinh nguon lam ban sao doc lap.
        return !noReplace && dest.existsAsFile();
    auto parent = dest.getParentDirectory();
    if (!parent.isDirectory() && !parent.createDirectory()) return false;
    // .bak/corrupt la symlink nam trong thu muc chua link (khong
    // phai ban timestamped noReplace): ghi thang qua link, khong
    // pha link (nhan cu); link thoat/hardlink da bi chan o tren.
    juce::File destLinkTarget;
    if (destLinkNode
        || (!noReplace
            && linkTargetIfSymlink(destIn, destLinkTarget))) {
        // noReplace + dich link da co file that: dich da ton tai,
        // khong ghi de; dich link treo thi ghi qua link tao dich.
        if (noReplace && destIn.existsAsFile()) return false;
        juce::MemoryBlock bytes;
        if (!readFileBytesCapped(src, 64LL * 1024 * 1024, bytes))
            return false;
        if (!writeBytesInPlace(destIn, bytes)) return false;
        flushParentDirectory(dest);
        flushParentDirectory(destIn);
        return filesEqualStreaming(src, destIn);
    }
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto tmp = uniqueSiblingTmp(dest, "copy");
        const auto written = streamCopyToNewFile(src, tmp);
        if (written == WriteResult::exists) continue;
        if (written != WriteResult::ok) return false;
        if (!replaceFileDurable(tmp, dest, noReplace)) {
            tmp.deleteFile();
            return false;
        }
        flushParentDirectory(dest);
        return filesEqualStreaming(src, dest);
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
    // CI291: dich di tru la link treo chua giai duoc thi
    // atomicCopyDurable ghi qua link tao dich, khong chan o cong
    // khong-thuong; link vong lap ghi qua link se loi va bao ro.
    if (dest.isDirectory()
        || (pathExistsNonRegular(dest)
            && !isDanglingLinkNode(dest)
            && !isDanglingLinkNode(destIn))) {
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
            const auto name = f.getFileName();
            if (!name.startsWithIgnoreCase(prefix)
                || !name.endsWithIgnoreCase(".json"))
                continue; // vong P: file la khop mau rong (* / ?
                          // trong ten) khong an tran quet 4096
            if (++scanned > 4096) {
                addWarning(juce::String::fromUTF8(
                    "corrupt cũ (thư mục cũ quá nhiều file)"));
                break;
            }
            // Vong O: ban da co o dich khong tinh vao tran 128,
            // hon 128 ban da mang xong khong canh bao oan moi lan
            // mo app; chi ban that su con thieu moi tinh.
            if (dest.getSiblingFile(name).existsAsFile()) continue;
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
        // Vong R (dong bo AudioTypes/Stage5 R): surrogate le trong
        // chuoi JUCE ma hoa UTF-8 dang CESU ED A0..ED BF, codepoint
        // qua U+10FFFF dang F4 90.. hoac byte dau F5..FF; ten/id
        // chua chung hien o vuong/mat ky tu khi luu lai, chan ro.
        // ED 80..ED 9F la U+D000..U+D7FF (Hangul) hop le, giu nguyen.
        if (c == 0xed && i + 1 < n && p[i + 1] >= 0xa0
            && p[i + 1] <= 0xbf)
            return true; // U+D800..U+DFFF surrogate le
        if (c >= 0xf5 || (c == 0xf4 && i + 1 < n && p[i + 1] >= 0x90))
            return true; // qua U+10FFFF
        // C1 U+0080..U+009F ma hoa C2 80..9F: byte >= 0x80 nen kiem
        // C0 o tren khong thay, hien thi/log van la ky tu dieu khien.
        if (c == 0xc2 && i + 1 < n
            && ((p[i + 1] >= 0x80 && p[i + 1] <= 0x9f)
                || p[i + 1] == 0xad)) // C1 + U+00AD soft hyphen
            return true;
        if (c == 0xd8 && i + 1 < n && p[i + 1] == 0x9c)
            return true; // U+061C arabic letter mark
        // Vong Q (dong bo Menu Q): format Cf con sot Arabic
        // prepend/end-of-ayah/Syriac/Pound/Egyptian, ten/id chi
        // khac nhau o ky tu nay mat thuong khong phan biet.
        if (c == 0xd8 && i + 1 < n && p[i + 1] >= 0x80
            && p[i + 1] <= 0x85)
            return true; // U+0600..U+0605 arabic prepend
        if (c == 0xdb && i + 1 < n && p[i + 1] == 0x9d)
            return true; // U+06DD arabic end of ayah
        if (c == 0xdc && i + 1 < n && p[i + 1] == 0x8f)
            return true; // U+070F syriac abbreviation mark
        if (c == 0xe0 && i + 2 < n && p[i + 1] == 0xa2
            && (p[i + 2] == 0x90 || p[i + 2] == 0x91))
            return true; // U+0890/U+0891 pound/number sign above
        if (c == 0xe0 && i + 2 < n && p[i + 1] == 0xa3
            && p[i + 2] == 0xa2)
            return true; // U+08E2 arabic disputed end of ayah
        if (c == 0xf0 && i + 3 < n && p[i + 1] == 0x91
            && ((p[i + 2] == 0x82 && p[i + 3] == 0xbd)
                || (p[i + 2] == 0x83 && p[i + 3] == 0x8d)))
            return true; // U+110BD/U+110CD brahmi/kaithi number sign
        if (c == 0xf0 && i + 3 < n && p[i + 1] == 0x93
            && p[i + 2] == 0x90 && p[i + 3] >= 0xb0
            && p[i + 3] <= 0xbf)
            return true; // U+13430..U+1343F egyptian format control
        // Vong O (dong bo Menu/Capture O): Hangul filler
        // U+115F/U+1160 hien rong nhu U+3164/U+FFA0 da chan.
        if (c == 0xe1 && i + 2 < n && p[i + 1] == 0x85
            && (p[i + 2] == 0x9f || p[i + 2] == 0xa0))
            return true; // U+115F/U+1160 hangul filler
        if (c == 0xe1 && i + 2 < n && p[i + 1] == 0xa0
            && p[i + 2] >= 0x8b && p[i + 2] <= 0x8f)
            return true; // U+180B..U+180F mongolian VS/separator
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
            && p[i + 2] >= 0xa0 && p[i + 2] <= 0xaf)
            return true; // U+2060..U+206F: word-joiner, toan tu vo
                         // hinh U+2061..U+2064 (vong P, dong bo
                         // Menu P), U+2065 chua gan, bidi/format cu
        if (c == 0xef && i + 2 < n && p[i + 1] == 0xbb && p[i + 2] == 0xbf)
            return true; // BOM U+FEFF
        // Vong O: specials U+FFF0..U+FFF8 + object replacement
        // U+FFFC + annotation U+FFF9..U+FFFB, va noncharacter
        // U+FFFE/U+FFFF; U+FFFD replacement that van duoc phep.
        if (c == 0xef && i + 2 < n && p[i + 1] == 0xbf
            && ((p[i + 2] >= 0xb0 && p[i + 2] <= 0xbc)
                || p[i + 2] >= 0xbe))
            return true; // U+FFF0..U+FFFC + U+FFFE/U+FFFF
        if (c == 0xef && i + 2 < n && p[i + 1] == 0xb7
            && p[i + 2] >= 0x90 && p[i + 2] <= 0xaf)
            return true; // U+FDD0..U+FDEF noncharacter
        // Noncharacter xFFFE/xFFFF moi mat phang astral: byte thu
        // hai phai co 4 bit thap 1111 (bit 12..15 cua codepoint),
        // khong thi U+10FFE (ket thuc 0FFE) bi chan oan.
        if (c >= 0xf0 && c <= 0xf4 && i + 3 < n
            && (p[i + 1] & 0x0f) == 0x0f && p[i + 2] == 0xbf
            && p[i + 3] >= 0xbe)
            return true; // U+1FFFE/U+1FFFF/.../U+10FFFF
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
// Vong S: fullwidth U+FF01..U+FF5E dan tu web/Excel chuan hoa ve
// ASCII dong bo Stage7/Main/Stage5/GraphPaint/Capture/AudioEngine/
// Menu S: ten o "Ａ"/"１／６" trung khoa voi "A"/"1/6" khong gia
// mao o khac, gia tri legacy Driver/id/friendly/Cal fullwidth
// ("ＡＳＩＯ", "－２，５") doc dung ASCII. Ngoai mien (U+FF5F)
// giu nguyen. Chi dung lai chuoi khi that co fullwidth.
juce::String normalizedSlotName(const juce::String& text) {
    auto out = text;
    bool hasFullwidth = false;
    for (int i = 0; i < out.length(); ++i) {
        const auto c = out[i];
        if (c >= 0xff01 && c <= 0xff5e) { hasFullwidth = true; break; }
    }
    if (hasFullwidth) {
        juce::String norm;
        for (int i = 0; i < out.length(); ++i) {
            const auto c = out[i];
            norm += (c >= 0xff01 && c <= 0xff5e)
                        ? juce::String::charToString(
                              (juce::juce_wchar) (c - 0xfee0))
                        : out.substring(i, i + 1);
        }
        out = norm;
    }
    for (auto cp : {0x00a0, 0x1680, 0x2000, 0x2001, 0x2002, 0x2003,
                    0x2004, 0x2005, 0x2006, 0x2007, 0x2008, 0x2009,
                    0x200a, 0x202f, 0x205f, 0x3000})
        out = out.replaceCharacter((juce::juce_wchar) cp, ' ');
    return out.trim();
}
// Vong T: fullwidth tho U+FF01..U+FF5E trong id/friendly snapshot
// validate truc tiep (no vong S: chi cfg legacy moi chuan hoa):
// backend WASAPI/WinMM S da chuan hoa friendly khi doc va chan cfg
// fullwidth, snapshot con fullwidth la ban cu/gia mao khong khop
// identity that, phai Lam moi/chon lai I-O. Ten o/ten kenh nguoi
// dung tu go fullwidth van hop le (khoa trung moi chuan hoa).
bool hasFullwidthCodePoint(const juce::String& text) {
    for (int i = 0; i < text.length(); ++i) {
        const auto c = text[i];
        if (c >= 0xff01 && c <= 0xff5e) return true;
    }
    return false;
}
// Vong O/P: khoa trung ten gom chuoi khoang trang lien tiep ve
// mot dau cach ("Dan  cuoi" hai dau cach trung mat thuong voi
// "Dan cuoi"), dung chung validate()/load() de o cuu duoc khong
// lam lan luu sau hong vi trung ten validate bat ma load bo qua.
// Vong P/Q: khoa phan ra chuan (NFD) precomposed thanh chu goc +
// dau to hop roi sap xep dau theo lop ket hop chuan, "Dan"
// precomposed trung "Da"+dau huyen decomposed trong mat thuong
// nhu nhau, ke ca thu tu dau cham duoi/dau thanh dao nhau.
// Vong R: bang phan ra chuan toan BMP (1.486 muc, gom Latin/
// tieng Viet, Greek/Cyrillic, Arabic, Indic, Tibetan, kana,
// Hebrew trinh bay, CJK tuong thich BMP, ky hieu Ohm/Kelvin/
// Angstrom) + am tiet Hangul phan ra thuat toan trong slotNameKey
// (dong bo Menu R); phan ra de quy vi mot so muc chi phan ra mot
// nac (U+1EE2 -> U+01A0 + dau cham, U+01A0 -> O + horn, U+212B
// -> U+00C5 -> A + vong) nen mot nac van khac ban decomposed day
// du. Chi con 7 muc CJK tuong thich phan ra codepoint astral
// (U+FA6C/U+FACF/U+FAD0/U+FAD1/U+FAD5..U+FAD7) va phan ra astral
// giu nguyen codepoint vi duyet juce_wchar tren Windows cat
// codepoint astral thanh cap surrogate.
struct CanonicalDecomp {
    unsigned short cp;
    unsigned short part[3];
};
static const CanonicalDecomp kCanonicalDecomp[] = {
    {0xc0,0x41,0x300,0x0}, {0xc1,0x41,0x301,0x0}, {0xc2,0x41,0x302,0x0}, {0xc3,0x41,0x303,0x0},
    {0xc4,0x41,0x308,0x0}, {0xc5,0x41,0x30a,0x0}, {0xc7,0x43,0x327,0x0}, {0xc8,0x45,0x300,0x0},
    {0xc9,0x45,0x301,0x0}, {0xca,0x45,0x302,0x0}, {0xcb,0x45,0x308,0x0}, {0xcc,0x49,0x300,0x0},
    {0xcd,0x49,0x301,0x0}, {0xce,0x49,0x302,0x0}, {0xcf,0x49,0x308,0x0}, {0xd1,0x4e,0x303,0x0},
    {0xd2,0x4f,0x300,0x0}, {0xd3,0x4f,0x301,0x0}, {0xd4,0x4f,0x302,0x0}, {0xd5,0x4f,0x303,0x0},
    {0xd6,0x4f,0x308,0x0}, {0xd9,0x55,0x300,0x0}, {0xda,0x55,0x301,0x0}, {0xdb,0x55,0x302,0x0},
    {0xdc,0x55,0x308,0x0}, {0xdd,0x59,0x301,0x0}, {0xe0,0x61,0x300,0x0}, {0xe1,0x61,0x301,0x0},
    {0xe2,0x61,0x302,0x0}, {0xe3,0x61,0x303,0x0}, {0xe4,0x61,0x308,0x0}, {0xe5,0x61,0x30a,0x0},
    {0xe7,0x63,0x327,0x0}, {0xe8,0x65,0x300,0x0}, {0xe9,0x65,0x301,0x0}, {0xea,0x65,0x302,0x0},
    {0xeb,0x65,0x308,0x0}, {0xec,0x69,0x300,0x0}, {0xed,0x69,0x301,0x0}, {0xee,0x69,0x302,0x0},
    {0xef,0x69,0x308,0x0}, {0xf1,0x6e,0x303,0x0}, {0xf2,0x6f,0x300,0x0}, {0xf3,0x6f,0x301,0x0},
    {0xf4,0x6f,0x302,0x0}, {0xf5,0x6f,0x303,0x0}, {0xf6,0x6f,0x308,0x0}, {0xf9,0x75,0x300,0x0},
    {0xfa,0x75,0x301,0x0}, {0xfb,0x75,0x302,0x0}, {0xfc,0x75,0x308,0x0}, {0xfd,0x79,0x301,0x0},
    {0xff,0x79,0x308,0x0}, {0x100,0x41,0x304,0x0}, {0x101,0x61,0x304,0x0}, {0x102,0x41,0x306,0x0},
    {0x103,0x61,0x306,0x0}, {0x104,0x41,0x328,0x0}, {0x105,0x61,0x328,0x0}, {0x106,0x43,0x301,0x0},
    {0x107,0x63,0x301,0x0}, {0x108,0x43,0x302,0x0}, {0x109,0x63,0x302,0x0}, {0x10a,0x43,0x307,0x0},
    {0x10b,0x63,0x307,0x0}, {0x10c,0x43,0x30c,0x0}, {0x10d,0x63,0x30c,0x0}, {0x10e,0x44,0x30c,0x0},
    {0x10f,0x64,0x30c,0x0}, {0x112,0x45,0x304,0x0}, {0x113,0x65,0x304,0x0}, {0x114,0x45,0x306,0x0},
    {0x115,0x65,0x306,0x0}, {0x116,0x45,0x307,0x0}, {0x117,0x65,0x307,0x0}, {0x118,0x45,0x328,0x0},
    {0x119,0x65,0x328,0x0}, {0x11a,0x45,0x30c,0x0}, {0x11b,0x65,0x30c,0x0}, {0x11c,0x47,0x302,0x0},
    {0x11d,0x67,0x302,0x0}, {0x11e,0x47,0x306,0x0}, {0x11f,0x67,0x306,0x0}, {0x120,0x47,0x307,0x0},
    {0x121,0x67,0x307,0x0}, {0x122,0x47,0x327,0x0}, {0x123,0x67,0x327,0x0}, {0x124,0x48,0x302,0x0},
    {0x125,0x68,0x302,0x0}, {0x128,0x49,0x303,0x0}, {0x129,0x69,0x303,0x0}, {0x12a,0x49,0x304,0x0},
    {0x12b,0x69,0x304,0x0}, {0x12c,0x49,0x306,0x0}, {0x12d,0x69,0x306,0x0}, {0x12e,0x49,0x328,0x0},
    {0x12f,0x69,0x328,0x0}, {0x130,0x49,0x307,0x0}, {0x134,0x4a,0x302,0x0}, {0x135,0x6a,0x302,0x0},
    {0x136,0x4b,0x327,0x0}, {0x137,0x6b,0x327,0x0}, {0x139,0x4c,0x301,0x0}, {0x13a,0x6c,0x301,0x0},
    {0x13b,0x4c,0x327,0x0}, {0x13c,0x6c,0x327,0x0}, {0x13d,0x4c,0x30c,0x0}, {0x13e,0x6c,0x30c,0x0},
    {0x143,0x4e,0x301,0x0}, {0x144,0x6e,0x301,0x0}, {0x145,0x4e,0x327,0x0}, {0x146,0x6e,0x327,0x0},
    {0x147,0x4e,0x30c,0x0}, {0x148,0x6e,0x30c,0x0}, {0x14c,0x4f,0x304,0x0}, {0x14d,0x6f,0x304,0x0},
    {0x14e,0x4f,0x306,0x0}, {0x14f,0x6f,0x306,0x0}, {0x150,0x4f,0x30b,0x0}, {0x151,0x6f,0x30b,0x0},
    {0x154,0x52,0x301,0x0}, {0x155,0x72,0x301,0x0}, {0x156,0x52,0x327,0x0}, {0x157,0x72,0x327,0x0},
    {0x158,0x52,0x30c,0x0}, {0x159,0x72,0x30c,0x0}, {0x15a,0x53,0x301,0x0}, {0x15b,0x73,0x301,0x0},
    {0x15c,0x53,0x302,0x0}, {0x15d,0x73,0x302,0x0}, {0x15e,0x53,0x327,0x0}, {0x15f,0x73,0x327,0x0},
    {0x160,0x53,0x30c,0x0}, {0x161,0x73,0x30c,0x0}, {0x162,0x54,0x327,0x0}, {0x163,0x74,0x327,0x0},
    {0x164,0x54,0x30c,0x0}, {0x165,0x74,0x30c,0x0}, {0x168,0x55,0x303,0x0}, {0x169,0x75,0x303,0x0},
    {0x16a,0x55,0x304,0x0}, {0x16b,0x75,0x304,0x0}, {0x16c,0x55,0x306,0x0}, {0x16d,0x75,0x306,0x0},
    {0x16e,0x55,0x30a,0x0}, {0x16f,0x75,0x30a,0x0}, {0x170,0x55,0x30b,0x0}, {0x171,0x75,0x30b,0x0},
    {0x172,0x55,0x328,0x0}, {0x173,0x75,0x328,0x0}, {0x174,0x57,0x302,0x0}, {0x175,0x77,0x302,0x0},
    {0x176,0x59,0x302,0x0}, {0x177,0x79,0x302,0x0}, {0x178,0x59,0x308,0x0}, {0x179,0x5a,0x301,0x0},
    {0x17a,0x7a,0x301,0x0}, {0x17b,0x5a,0x307,0x0}, {0x17c,0x7a,0x307,0x0}, {0x17d,0x5a,0x30c,0x0},
    {0x17e,0x7a,0x30c,0x0}, {0x1a0,0x4f,0x31b,0x0}, {0x1a1,0x6f,0x31b,0x0}, {0x1af,0x55,0x31b,0x0},
    {0x1b0,0x75,0x31b,0x0}, {0x1cd,0x41,0x30c,0x0}, {0x1ce,0x61,0x30c,0x0}, {0x1cf,0x49,0x30c,0x0},
    {0x1d0,0x69,0x30c,0x0}, {0x1d1,0x4f,0x30c,0x0}, {0x1d2,0x6f,0x30c,0x0}, {0x1d3,0x55,0x30c,0x0},
    {0x1d4,0x75,0x30c,0x0}, {0x1d5,0xdc,0x304,0x0}, {0x1d6,0xfc,0x304,0x0}, {0x1d7,0xdc,0x301,0x0},
    {0x1d8,0xfc,0x301,0x0}, {0x1d9,0xdc,0x30c,0x0}, {0x1da,0xfc,0x30c,0x0}, {0x1db,0xdc,0x300,0x0},
    {0x1dc,0xfc,0x300,0x0}, {0x1de,0xc4,0x304,0x0}, {0x1df,0xe4,0x304,0x0}, {0x1e0,0x226,0x304,0x0},
    {0x1e1,0x227,0x304,0x0}, {0x1e2,0xc6,0x304,0x0}, {0x1e3,0xe6,0x304,0x0}, {0x1e6,0x47,0x30c,0x0},
    {0x1e7,0x67,0x30c,0x0}, {0x1e8,0x4b,0x30c,0x0}, {0x1e9,0x6b,0x30c,0x0}, {0x1ea,0x4f,0x328,0x0},
    {0x1eb,0x6f,0x328,0x0}, {0x1ec,0x1ea,0x304,0x0}, {0x1ed,0x1eb,0x304,0x0}, {0x1ee,0x1b7,0x30c,0x0},
    {0x1ef,0x292,0x30c,0x0}, {0x1f0,0x6a,0x30c,0x0}, {0x1f4,0x47,0x301,0x0}, {0x1f5,0x67,0x301,0x0},
    {0x1f8,0x4e,0x300,0x0}, {0x1f9,0x6e,0x300,0x0}, {0x1fa,0xc5,0x301,0x0}, {0x1fb,0xe5,0x301,0x0},
    {0x1fc,0xc6,0x301,0x0}, {0x1fd,0xe6,0x301,0x0}, {0x1fe,0xd8,0x301,0x0}, {0x1ff,0xf8,0x301,0x0},
    {0x200,0x41,0x30f,0x0}, {0x201,0x61,0x30f,0x0}, {0x202,0x41,0x311,0x0}, {0x203,0x61,0x311,0x0},
    {0x204,0x45,0x30f,0x0}, {0x205,0x65,0x30f,0x0}, {0x206,0x45,0x311,0x0}, {0x207,0x65,0x311,0x0},
    {0x208,0x49,0x30f,0x0}, {0x209,0x69,0x30f,0x0}, {0x20a,0x49,0x311,0x0}, {0x20b,0x69,0x311,0x0},
    {0x20c,0x4f,0x30f,0x0}, {0x20d,0x6f,0x30f,0x0}, {0x20e,0x4f,0x311,0x0}, {0x20f,0x6f,0x311,0x0},
    {0x210,0x52,0x30f,0x0}, {0x211,0x72,0x30f,0x0}, {0x212,0x52,0x311,0x0}, {0x213,0x72,0x311,0x0},
    {0x214,0x55,0x30f,0x0}, {0x215,0x75,0x30f,0x0}, {0x216,0x55,0x311,0x0}, {0x217,0x75,0x311,0x0},
    {0x218,0x53,0x326,0x0}, {0x219,0x73,0x326,0x0}, {0x21a,0x54,0x326,0x0}, {0x21b,0x74,0x326,0x0},
    {0x21e,0x48,0x30c,0x0}, {0x21f,0x68,0x30c,0x0}, {0x226,0x41,0x307,0x0}, {0x227,0x61,0x307,0x0},
    {0x228,0x45,0x327,0x0}, {0x229,0x65,0x327,0x0}, {0x22a,0xd6,0x304,0x0}, {0x22b,0xf6,0x304,0x0},
    {0x22c,0xd5,0x304,0x0}, {0x22d,0xf5,0x304,0x0}, {0x22e,0x4f,0x307,0x0}, {0x22f,0x6f,0x307,0x0},
    {0x230,0x22e,0x304,0x0}, {0x231,0x22f,0x304,0x0}, {0x232,0x59,0x304,0x0}, {0x233,0x79,0x304,0x0},
    {0x340,0x300,0x0,0x0}, {0x341,0x301,0x0,0x0}, {0x343,0x313,0x0,0x0}, {0x344,0x308,0x301,0x0},
    {0x374,0x2b9,0x0,0x0}, {0x37e,0x3b,0x0,0x0}, {0x385,0xa8,0x301,0x0}, {0x386,0x391,0x301,0x0},
    {0x387,0xb7,0x0,0x0}, {0x388,0x395,0x301,0x0}, {0x389,0x397,0x301,0x0}, {0x38a,0x399,0x301,0x0},
    {0x38c,0x39f,0x301,0x0}, {0x38e,0x3a5,0x301,0x0}, {0x38f,0x3a9,0x301,0x0}, {0x390,0x3ca,0x301,0x0},
    {0x3aa,0x399,0x308,0x0}, {0x3ab,0x3a5,0x308,0x0}, {0x3ac,0x3b1,0x301,0x0}, {0x3ad,0x3b5,0x301,0x0},
    {0x3ae,0x3b7,0x301,0x0}, {0x3af,0x3b9,0x301,0x0}, {0x3b0,0x3cb,0x301,0x0}, {0x3ca,0x3b9,0x308,0x0},
    {0x3cb,0x3c5,0x308,0x0}, {0x3cc,0x3bf,0x301,0x0}, {0x3cd,0x3c5,0x301,0x0}, {0x3ce,0x3c9,0x301,0x0},
    {0x3d3,0x3d2,0x301,0x0}, {0x3d4,0x3d2,0x308,0x0}, {0x400,0x415,0x300,0x0}, {0x401,0x415,0x308,0x0},
    {0x403,0x413,0x301,0x0}, {0x407,0x406,0x308,0x0}, {0x40c,0x41a,0x301,0x0}, {0x40d,0x418,0x300,0x0},
    {0x40e,0x423,0x306,0x0}, {0x419,0x418,0x306,0x0}, {0x439,0x438,0x306,0x0}, {0x450,0x435,0x300,0x0},
    {0x451,0x435,0x308,0x0}, {0x453,0x433,0x301,0x0}, {0x457,0x456,0x308,0x0}, {0x45c,0x43a,0x301,0x0},
    {0x45d,0x438,0x300,0x0}, {0x45e,0x443,0x306,0x0}, {0x476,0x474,0x30f,0x0}, {0x477,0x475,0x30f,0x0},
    {0x4c1,0x416,0x306,0x0}, {0x4c2,0x436,0x306,0x0}, {0x4d0,0x410,0x306,0x0}, {0x4d1,0x430,0x306,0x0},
    {0x4d2,0x410,0x308,0x0}, {0x4d3,0x430,0x308,0x0}, {0x4d6,0x415,0x306,0x0}, {0x4d7,0x435,0x306,0x0},
    {0x4da,0x4d8,0x308,0x0}, {0x4db,0x4d9,0x308,0x0}, {0x4dc,0x416,0x308,0x0}, {0x4dd,0x436,0x308,0x0},
    {0x4de,0x417,0x308,0x0}, {0x4df,0x437,0x308,0x0}, {0x4e2,0x418,0x304,0x0}, {0x4e3,0x438,0x304,0x0},
    {0x4e4,0x418,0x308,0x0}, {0x4e5,0x438,0x308,0x0}, {0x4e6,0x41e,0x308,0x0}, {0x4e7,0x43e,0x308,0x0},
    {0x4ea,0x4e8,0x308,0x0}, {0x4eb,0x4e9,0x308,0x0}, {0x4ec,0x42d,0x308,0x0}, {0x4ed,0x44d,0x308,0x0},
    {0x4ee,0x423,0x304,0x0}, {0x4ef,0x443,0x304,0x0}, {0x4f0,0x423,0x308,0x0}, {0x4f1,0x443,0x308,0x0},
    {0x4f2,0x423,0x30b,0x0}, {0x4f3,0x443,0x30b,0x0}, {0x4f4,0x427,0x308,0x0}, {0x4f5,0x447,0x308,0x0},
    {0x4f8,0x42b,0x308,0x0}, {0x4f9,0x44b,0x308,0x0}, {0x622,0x627,0x653,0x0}, {0x623,0x627,0x654,0x0},
    {0x624,0x648,0x654,0x0}, {0x625,0x627,0x655,0x0}, {0x626,0x64a,0x654,0x0}, {0x6c0,0x6d5,0x654,0x0},
    {0x6c2,0x6c1,0x654,0x0}, {0x6d3,0x6d2,0x654,0x0}, {0x929,0x928,0x93c,0x0}, {0x931,0x930,0x93c,0x0},
    {0x934,0x933,0x93c,0x0}, {0x958,0x915,0x93c,0x0}, {0x959,0x916,0x93c,0x0}, {0x95a,0x917,0x93c,0x0},
    {0x95b,0x91c,0x93c,0x0}, {0x95c,0x921,0x93c,0x0}, {0x95d,0x922,0x93c,0x0}, {0x95e,0x92b,0x93c,0x0},
    {0x95f,0x92f,0x93c,0x0}, {0x9cb,0x9c7,0x9be,0x0}, {0x9cc,0x9c7,0x9d7,0x0}, {0x9dc,0x9a1,0x9bc,0x0},
    {0x9dd,0x9a2,0x9bc,0x0}, {0x9df,0x9af,0x9bc,0x0}, {0xa33,0xa32,0xa3c,0x0}, {0xa36,0xa38,0xa3c,0x0},
    {0xa59,0xa16,0xa3c,0x0}, {0xa5a,0xa17,0xa3c,0x0}, {0xa5b,0xa1c,0xa3c,0x0}, {0xa5e,0xa2b,0xa3c,0x0},
    {0xb48,0xb47,0xb56,0x0}, {0xb4b,0xb47,0xb3e,0x0}, {0xb4c,0xb47,0xb57,0x0}, {0xb5c,0xb21,0xb3c,0x0},
    {0xb5d,0xb22,0xb3c,0x0}, {0xb94,0xb92,0xbd7,0x0}, {0xbca,0xbc6,0xbbe,0x0}, {0xbcb,0xbc7,0xbbe,0x0},
    {0xbcc,0xbc6,0xbd7,0x0}, {0xc48,0xc46,0xc56,0x0}, {0xcc0,0xcbf,0xcd5,0x0}, {0xcc7,0xcc6,0xcd5,0x0},
    {0xcc8,0xcc6,0xcd6,0x0}, {0xcca,0xcc6,0xcc2,0x0}, {0xccb,0xcca,0xcd5,0x0}, {0xd4a,0xd46,0xd3e,0x0},
    {0xd4b,0xd47,0xd3e,0x0}, {0xd4c,0xd46,0xd57,0x0}, {0xdda,0xdd9,0xdca,0x0}, {0xddc,0xdd9,0xdcf,0x0},
    {0xddd,0xddc,0xdca,0x0}, {0xdde,0xdd9,0xddf,0x0}, {0xf43,0xf42,0xfb7,0x0}, {0xf4d,0xf4c,0xfb7,0x0},
    {0xf52,0xf51,0xfb7,0x0}, {0xf57,0xf56,0xfb7,0x0}, {0xf5c,0xf5b,0xfb7,0x0}, {0xf69,0xf40,0xfb5,0x0},
    {0xf73,0xf71,0xf72,0x0}, {0xf75,0xf71,0xf74,0x0}, {0xf76,0xfb2,0xf80,0x0}, {0xf78,0xfb3,0xf80,0x0},
    {0xf81,0xf71,0xf80,0x0}, {0xf93,0xf92,0xfb7,0x0}, {0xf9d,0xf9c,0xfb7,0x0}, {0xfa2,0xfa1,0xfb7,0x0},
    {0xfa7,0xfa6,0xfb7,0x0}, {0xfac,0xfab,0xfb7,0x0}, {0xfb9,0xf90,0xfb5,0x0}, {0x1026,0x1025,0x102e,0x0},
    {0x1b06,0x1b05,0x1b35,0x0}, {0x1b08,0x1b07,0x1b35,0x0}, {0x1b0a,0x1b09,0x1b35,0x0}, {0x1b0c,0x1b0b,0x1b35,0x0},
    {0x1b0e,0x1b0d,0x1b35,0x0}, {0x1b12,0x1b11,0x1b35,0x0}, {0x1b3b,0x1b3a,0x1b35,0x0}, {0x1b3d,0x1b3c,0x1b35,0x0},
    {0x1b40,0x1b3e,0x1b35,0x0}, {0x1b41,0x1b3f,0x1b35,0x0}, {0x1b43,0x1b42,0x1b35,0x0}, {0x1e00,0x41,0x325,0x0},
    {0x1e01,0x61,0x325,0x0}, {0x1e02,0x42,0x307,0x0}, {0x1e03,0x62,0x307,0x0}, {0x1e04,0x42,0x323,0x0},
    {0x1e05,0x62,0x323,0x0}, {0x1e06,0x42,0x331,0x0}, {0x1e07,0x62,0x331,0x0}, {0x1e08,0xc7,0x301,0x0},
    {0x1e09,0xe7,0x301,0x0}, {0x1e0a,0x44,0x307,0x0}, {0x1e0b,0x64,0x307,0x0}, {0x1e0c,0x44,0x323,0x0},
    {0x1e0d,0x64,0x323,0x0}, {0x1e0e,0x44,0x331,0x0}, {0x1e0f,0x64,0x331,0x0}, {0x1e10,0x44,0x327,0x0},
    {0x1e11,0x64,0x327,0x0}, {0x1e12,0x44,0x32d,0x0}, {0x1e13,0x64,0x32d,0x0}, {0x1e14,0x112,0x300,0x0},
    {0x1e15,0x113,0x300,0x0}, {0x1e16,0x112,0x301,0x0}, {0x1e17,0x113,0x301,0x0}, {0x1e18,0x45,0x32d,0x0},
    {0x1e19,0x65,0x32d,0x0}, {0x1e1a,0x45,0x330,0x0}, {0x1e1b,0x65,0x330,0x0}, {0x1e1c,0x228,0x306,0x0},
    {0x1e1d,0x229,0x306,0x0}, {0x1e1e,0x46,0x307,0x0}, {0x1e1f,0x66,0x307,0x0}, {0x1e20,0x47,0x304,0x0},
    {0x1e21,0x67,0x304,0x0}, {0x1e22,0x48,0x307,0x0}, {0x1e23,0x68,0x307,0x0}, {0x1e24,0x48,0x323,0x0},
    {0x1e25,0x68,0x323,0x0}, {0x1e26,0x48,0x308,0x0}, {0x1e27,0x68,0x308,0x0}, {0x1e28,0x48,0x327,0x0},
    {0x1e29,0x68,0x327,0x0}, {0x1e2a,0x48,0x32e,0x0}, {0x1e2b,0x68,0x32e,0x0}, {0x1e2c,0x49,0x330,0x0},
    {0x1e2d,0x69,0x330,0x0}, {0x1e2e,0xcf,0x301,0x0}, {0x1e2f,0xef,0x301,0x0}, {0x1e30,0x4b,0x301,0x0},
    {0x1e31,0x6b,0x301,0x0}, {0x1e32,0x4b,0x323,0x0}, {0x1e33,0x6b,0x323,0x0}, {0x1e34,0x4b,0x331,0x0},
    {0x1e35,0x6b,0x331,0x0}, {0x1e36,0x4c,0x323,0x0}, {0x1e37,0x6c,0x323,0x0}, {0x1e38,0x1e36,0x304,0x0},
    {0x1e39,0x1e37,0x304,0x0}, {0x1e3a,0x4c,0x331,0x0}, {0x1e3b,0x6c,0x331,0x0}, {0x1e3c,0x4c,0x32d,0x0},
    {0x1e3d,0x6c,0x32d,0x0}, {0x1e3e,0x4d,0x301,0x0}, {0x1e3f,0x6d,0x301,0x0}, {0x1e40,0x4d,0x307,0x0},
    {0x1e41,0x6d,0x307,0x0}, {0x1e42,0x4d,0x323,0x0}, {0x1e43,0x6d,0x323,0x0}, {0x1e44,0x4e,0x307,0x0},
    {0x1e45,0x6e,0x307,0x0}, {0x1e46,0x4e,0x323,0x0}, {0x1e47,0x6e,0x323,0x0}, {0x1e48,0x4e,0x331,0x0},
    {0x1e49,0x6e,0x331,0x0}, {0x1e4a,0x4e,0x32d,0x0}, {0x1e4b,0x6e,0x32d,0x0}, {0x1e4c,0xd5,0x301,0x0},
    {0x1e4d,0xf5,0x301,0x0}, {0x1e4e,0xd5,0x308,0x0}, {0x1e4f,0xf5,0x308,0x0}, {0x1e50,0x14c,0x300,0x0},
    {0x1e51,0x14d,0x300,0x0}, {0x1e52,0x14c,0x301,0x0}, {0x1e53,0x14d,0x301,0x0}, {0x1e54,0x50,0x301,0x0},
    {0x1e55,0x70,0x301,0x0}, {0x1e56,0x50,0x307,0x0}, {0x1e57,0x70,0x307,0x0}, {0x1e58,0x52,0x307,0x0},
    {0x1e59,0x72,0x307,0x0}, {0x1e5a,0x52,0x323,0x0}, {0x1e5b,0x72,0x323,0x0}, {0x1e5c,0x1e5a,0x304,0x0},
    {0x1e5d,0x1e5b,0x304,0x0}, {0x1e5e,0x52,0x331,0x0}, {0x1e5f,0x72,0x331,0x0}, {0x1e60,0x53,0x307,0x0},
    {0x1e61,0x73,0x307,0x0}, {0x1e62,0x53,0x323,0x0}, {0x1e63,0x73,0x323,0x0}, {0x1e64,0x15a,0x307,0x0},
    {0x1e65,0x15b,0x307,0x0}, {0x1e66,0x160,0x307,0x0}, {0x1e67,0x161,0x307,0x0}, {0x1e68,0x1e62,0x307,0x0},
    {0x1e69,0x1e63,0x307,0x0}, {0x1e6a,0x54,0x307,0x0}, {0x1e6b,0x74,0x307,0x0}, {0x1e6c,0x54,0x323,0x0},
    {0x1e6d,0x74,0x323,0x0}, {0x1e6e,0x54,0x331,0x0}, {0x1e6f,0x74,0x331,0x0}, {0x1e70,0x54,0x32d,0x0},
    {0x1e71,0x74,0x32d,0x0}, {0x1e72,0x55,0x324,0x0}, {0x1e73,0x75,0x324,0x0}, {0x1e74,0x55,0x330,0x0},
    {0x1e75,0x75,0x330,0x0}, {0x1e76,0x55,0x32d,0x0}, {0x1e77,0x75,0x32d,0x0}, {0x1e78,0x168,0x301,0x0},
    {0x1e79,0x169,0x301,0x0}, {0x1e7a,0x16a,0x308,0x0}, {0x1e7b,0x16b,0x308,0x0}, {0x1e7c,0x56,0x303,0x0},
    {0x1e7d,0x76,0x303,0x0}, {0x1e7e,0x56,0x323,0x0}, {0x1e7f,0x76,0x323,0x0}, {0x1e80,0x57,0x300,0x0},
    {0x1e81,0x77,0x300,0x0}, {0x1e82,0x57,0x301,0x0}, {0x1e83,0x77,0x301,0x0}, {0x1e84,0x57,0x308,0x0},
    {0x1e85,0x77,0x308,0x0}, {0x1e86,0x57,0x307,0x0}, {0x1e87,0x77,0x307,0x0}, {0x1e88,0x57,0x323,0x0},
    {0x1e89,0x77,0x323,0x0}, {0x1e8a,0x58,0x307,0x0}, {0x1e8b,0x78,0x307,0x0}, {0x1e8c,0x58,0x308,0x0},
    {0x1e8d,0x78,0x308,0x0}, {0x1e8e,0x59,0x307,0x0}, {0x1e8f,0x79,0x307,0x0}, {0x1e90,0x5a,0x302,0x0},
    {0x1e91,0x7a,0x302,0x0}, {0x1e92,0x5a,0x323,0x0}, {0x1e93,0x7a,0x323,0x0}, {0x1e94,0x5a,0x331,0x0},
    {0x1e95,0x7a,0x331,0x0}, {0x1e96,0x68,0x331,0x0}, {0x1e97,0x74,0x308,0x0}, {0x1e98,0x77,0x30a,0x0},
    {0x1e99,0x79,0x30a,0x0}, {0x1e9b,0x17f,0x307,0x0}, {0x1ea0,0x41,0x323,0x0}, {0x1ea1,0x61,0x323,0x0},
    {0x1ea2,0x41,0x309,0x0}, {0x1ea3,0x61,0x309,0x0}, {0x1ea4,0xc2,0x301,0x0}, {0x1ea5,0xe2,0x301,0x0},
    {0x1ea6,0xc2,0x300,0x0}, {0x1ea7,0xe2,0x300,0x0}, {0x1ea8,0xc2,0x309,0x0}, {0x1ea9,0xe2,0x309,0x0},
    {0x1eaa,0xc2,0x303,0x0}, {0x1eab,0xe2,0x303,0x0}, {0x1eac,0x1ea0,0x302,0x0}, {0x1ead,0x1ea1,0x302,0x0},
    {0x1eae,0x102,0x301,0x0}, {0x1eaf,0x103,0x301,0x0}, {0x1eb0,0x102,0x300,0x0}, {0x1eb1,0x103,0x300,0x0},
    {0x1eb2,0x102,0x309,0x0}, {0x1eb3,0x103,0x309,0x0}, {0x1eb4,0x102,0x303,0x0}, {0x1eb5,0x103,0x303,0x0},
    {0x1eb6,0x1ea0,0x306,0x0}, {0x1eb7,0x1ea1,0x306,0x0}, {0x1eb8,0x45,0x323,0x0}, {0x1eb9,0x65,0x323,0x0},
    {0x1eba,0x45,0x309,0x0}, {0x1ebb,0x65,0x309,0x0}, {0x1ebc,0x45,0x303,0x0}, {0x1ebd,0x65,0x303,0x0},
    {0x1ebe,0xca,0x301,0x0}, {0x1ebf,0xea,0x301,0x0}, {0x1ec0,0xca,0x300,0x0}, {0x1ec1,0xea,0x300,0x0},
    {0x1ec2,0xca,0x309,0x0}, {0x1ec3,0xea,0x309,0x0}, {0x1ec4,0xca,0x303,0x0}, {0x1ec5,0xea,0x303,0x0},
    {0x1ec6,0x1eb8,0x302,0x0}, {0x1ec7,0x1eb9,0x302,0x0}, {0x1ec8,0x49,0x309,0x0}, {0x1ec9,0x69,0x309,0x0},
    {0x1eca,0x49,0x323,0x0}, {0x1ecb,0x69,0x323,0x0}, {0x1ecc,0x4f,0x323,0x0}, {0x1ecd,0x6f,0x323,0x0},
    {0x1ece,0x4f,0x309,0x0}, {0x1ecf,0x6f,0x309,0x0}, {0x1ed0,0xd4,0x301,0x0}, {0x1ed1,0xf4,0x301,0x0},
    {0x1ed2,0xd4,0x300,0x0}, {0x1ed3,0xf4,0x300,0x0}, {0x1ed4,0xd4,0x309,0x0}, {0x1ed5,0xf4,0x309,0x0},
    {0x1ed6,0xd4,0x303,0x0}, {0x1ed7,0xf4,0x303,0x0}, {0x1ed8,0x1ecc,0x302,0x0}, {0x1ed9,0x1ecd,0x302,0x0},
    {0x1eda,0x1a0,0x301,0x0}, {0x1edb,0x1a1,0x301,0x0}, {0x1edc,0x1a0,0x300,0x0}, {0x1edd,0x1a1,0x300,0x0},
    {0x1ede,0x1a0,0x309,0x0}, {0x1edf,0x1a1,0x309,0x0}, {0x1ee0,0x1a0,0x303,0x0}, {0x1ee1,0x1a1,0x303,0x0},
    {0x1ee2,0x1a0,0x323,0x0}, {0x1ee3,0x1a1,0x323,0x0}, {0x1ee4,0x55,0x323,0x0}, {0x1ee5,0x75,0x323,0x0},
    {0x1ee6,0x55,0x309,0x0}, {0x1ee7,0x75,0x309,0x0}, {0x1ee8,0x1af,0x301,0x0}, {0x1ee9,0x1b0,0x301,0x0},
    {0x1eea,0x1af,0x300,0x0}, {0x1eeb,0x1b0,0x300,0x0}, {0x1eec,0x1af,0x309,0x0}, {0x1eed,0x1b0,0x309,0x0},
    {0x1eee,0x1af,0x303,0x0}, {0x1eef,0x1b0,0x303,0x0}, {0x1ef0,0x1af,0x323,0x0}, {0x1ef1,0x1b0,0x323,0x0},
    {0x1ef2,0x59,0x300,0x0}, {0x1ef3,0x79,0x300,0x0}, {0x1ef4,0x59,0x323,0x0}, {0x1ef5,0x79,0x323,0x0},
    {0x1ef6,0x59,0x309,0x0}, {0x1ef7,0x79,0x309,0x0}, {0x1ef8,0x59,0x303,0x0}, {0x1ef9,0x79,0x303,0x0},
    {0x1f00,0x3b1,0x313,0x0}, {0x1f01,0x3b1,0x314,0x0}, {0x1f02,0x1f00,0x300,0x0}, {0x1f03,0x1f01,0x300,0x0},
    {0x1f04,0x1f00,0x301,0x0}, {0x1f05,0x1f01,0x301,0x0}, {0x1f06,0x1f00,0x342,0x0}, {0x1f07,0x1f01,0x342,0x0},
    {0x1f08,0x391,0x313,0x0}, {0x1f09,0x391,0x314,0x0}, {0x1f0a,0x1f08,0x300,0x0}, {0x1f0b,0x1f09,0x300,0x0},
    {0x1f0c,0x1f08,0x301,0x0}, {0x1f0d,0x1f09,0x301,0x0}, {0x1f0e,0x1f08,0x342,0x0}, {0x1f0f,0x1f09,0x342,0x0},
    {0x1f10,0x3b5,0x313,0x0}, {0x1f11,0x3b5,0x314,0x0}, {0x1f12,0x1f10,0x300,0x0}, {0x1f13,0x1f11,0x300,0x0},
    {0x1f14,0x1f10,0x301,0x0}, {0x1f15,0x1f11,0x301,0x0}, {0x1f18,0x395,0x313,0x0}, {0x1f19,0x395,0x314,0x0},
    {0x1f1a,0x1f18,0x300,0x0}, {0x1f1b,0x1f19,0x300,0x0}, {0x1f1c,0x1f18,0x301,0x0}, {0x1f1d,0x1f19,0x301,0x0},
    {0x1f20,0x3b7,0x313,0x0}, {0x1f21,0x3b7,0x314,0x0}, {0x1f22,0x1f20,0x300,0x0}, {0x1f23,0x1f21,0x300,0x0},
    {0x1f24,0x1f20,0x301,0x0}, {0x1f25,0x1f21,0x301,0x0}, {0x1f26,0x1f20,0x342,0x0}, {0x1f27,0x1f21,0x342,0x0},
    {0x1f28,0x397,0x313,0x0}, {0x1f29,0x397,0x314,0x0}, {0x1f2a,0x1f28,0x300,0x0}, {0x1f2b,0x1f29,0x300,0x0},
    {0x1f2c,0x1f28,0x301,0x0}, {0x1f2d,0x1f29,0x301,0x0}, {0x1f2e,0x1f28,0x342,0x0}, {0x1f2f,0x1f29,0x342,0x0},
    {0x1f30,0x3b9,0x313,0x0}, {0x1f31,0x3b9,0x314,0x0}, {0x1f32,0x1f30,0x300,0x0}, {0x1f33,0x1f31,0x300,0x0},
    {0x1f34,0x1f30,0x301,0x0}, {0x1f35,0x1f31,0x301,0x0}, {0x1f36,0x1f30,0x342,0x0}, {0x1f37,0x1f31,0x342,0x0},
    {0x1f38,0x399,0x313,0x0}, {0x1f39,0x399,0x314,0x0}, {0x1f3a,0x1f38,0x300,0x0}, {0x1f3b,0x1f39,0x300,0x0},
    {0x1f3c,0x1f38,0x301,0x0}, {0x1f3d,0x1f39,0x301,0x0}, {0x1f3e,0x1f38,0x342,0x0}, {0x1f3f,0x1f39,0x342,0x0},
    {0x1f40,0x3bf,0x313,0x0}, {0x1f41,0x3bf,0x314,0x0}, {0x1f42,0x1f40,0x300,0x0}, {0x1f43,0x1f41,0x300,0x0},
    {0x1f44,0x1f40,0x301,0x0}, {0x1f45,0x1f41,0x301,0x0}, {0x1f48,0x39f,0x313,0x0}, {0x1f49,0x39f,0x314,0x0},
    {0x1f4a,0x1f48,0x300,0x0}, {0x1f4b,0x1f49,0x300,0x0}, {0x1f4c,0x1f48,0x301,0x0}, {0x1f4d,0x1f49,0x301,0x0},
    {0x1f50,0x3c5,0x313,0x0}, {0x1f51,0x3c5,0x314,0x0}, {0x1f52,0x1f50,0x300,0x0}, {0x1f53,0x1f51,0x300,0x0},
    {0x1f54,0x1f50,0x301,0x0}, {0x1f55,0x1f51,0x301,0x0}, {0x1f56,0x1f50,0x342,0x0}, {0x1f57,0x1f51,0x342,0x0},
    {0x1f59,0x3a5,0x314,0x0}, {0x1f5b,0x1f59,0x300,0x0}, {0x1f5d,0x1f59,0x301,0x0}, {0x1f5f,0x1f59,0x342,0x0},
    {0x1f60,0x3c9,0x313,0x0}, {0x1f61,0x3c9,0x314,0x0}, {0x1f62,0x1f60,0x300,0x0}, {0x1f63,0x1f61,0x300,0x0},
    {0x1f64,0x1f60,0x301,0x0}, {0x1f65,0x1f61,0x301,0x0}, {0x1f66,0x1f60,0x342,0x0}, {0x1f67,0x1f61,0x342,0x0},
    {0x1f68,0x3a9,0x313,0x0}, {0x1f69,0x3a9,0x314,0x0}, {0x1f6a,0x1f68,0x300,0x0}, {0x1f6b,0x1f69,0x300,0x0},
    {0x1f6c,0x1f68,0x301,0x0}, {0x1f6d,0x1f69,0x301,0x0}, {0x1f6e,0x1f68,0x342,0x0}, {0x1f6f,0x1f69,0x342,0x0},
    {0x1f70,0x3b1,0x300,0x0}, {0x1f71,0x3ac,0x0,0x0}, {0x1f72,0x3b5,0x300,0x0}, {0x1f73,0x3ad,0x0,0x0},
    {0x1f74,0x3b7,0x300,0x0}, {0x1f75,0x3ae,0x0,0x0}, {0x1f76,0x3b9,0x300,0x0}, {0x1f77,0x3af,0x0,0x0},
    {0x1f78,0x3bf,0x300,0x0}, {0x1f79,0x3cc,0x0,0x0}, {0x1f7a,0x3c5,0x300,0x0}, {0x1f7b,0x3cd,0x0,0x0},
    {0x1f7c,0x3c9,0x300,0x0}, {0x1f7d,0x3ce,0x0,0x0}, {0x1f80,0x1f00,0x345,0x0}, {0x1f81,0x1f01,0x345,0x0},
    {0x1f82,0x1f02,0x345,0x0}, {0x1f83,0x1f03,0x345,0x0}, {0x1f84,0x1f04,0x345,0x0}, {0x1f85,0x1f05,0x345,0x0},
    {0x1f86,0x1f06,0x345,0x0}, {0x1f87,0x1f07,0x345,0x0}, {0x1f88,0x1f08,0x345,0x0}, {0x1f89,0x1f09,0x345,0x0},
    {0x1f8a,0x1f0a,0x345,0x0}, {0x1f8b,0x1f0b,0x345,0x0}, {0x1f8c,0x1f0c,0x345,0x0}, {0x1f8d,0x1f0d,0x345,0x0},
    {0x1f8e,0x1f0e,0x345,0x0}, {0x1f8f,0x1f0f,0x345,0x0}, {0x1f90,0x1f20,0x345,0x0}, {0x1f91,0x1f21,0x345,0x0},
    {0x1f92,0x1f22,0x345,0x0}, {0x1f93,0x1f23,0x345,0x0}, {0x1f94,0x1f24,0x345,0x0}, {0x1f95,0x1f25,0x345,0x0},
    {0x1f96,0x1f26,0x345,0x0}, {0x1f97,0x1f27,0x345,0x0}, {0x1f98,0x1f28,0x345,0x0}, {0x1f99,0x1f29,0x345,0x0},
    {0x1f9a,0x1f2a,0x345,0x0}, {0x1f9b,0x1f2b,0x345,0x0}, {0x1f9c,0x1f2c,0x345,0x0}, {0x1f9d,0x1f2d,0x345,0x0},
    {0x1f9e,0x1f2e,0x345,0x0}, {0x1f9f,0x1f2f,0x345,0x0}, {0x1fa0,0x1f60,0x345,0x0}, {0x1fa1,0x1f61,0x345,0x0},
    {0x1fa2,0x1f62,0x345,0x0}, {0x1fa3,0x1f63,0x345,0x0}, {0x1fa4,0x1f64,0x345,0x0}, {0x1fa5,0x1f65,0x345,0x0},
    {0x1fa6,0x1f66,0x345,0x0}, {0x1fa7,0x1f67,0x345,0x0}, {0x1fa8,0x1f68,0x345,0x0}, {0x1fa9,0x1f69,0x345,0x0},
    {0x1faa,0x1f6a,0x345,0x0}, {0x1fab,0x1f6b,0x345,0x0}, {0x1fac,0x1f6c,0x345,0x0}, {0x1fad,0x1f6d,0x345,0x0},
    {0x1fae,0x1f6e,0x345,0x0}, {0x1faf,0x1f6f,0x345,0x0}, {0x1fb0,0x3b1,0x306,0x0}, {0x1fb1,0x3b1,0x304,0x0},
    {0x1fb2,0x1f70,0x345,0x0}, {0x1fb3,0x3b1,0x345,0x0}, {0x1fb4,0x3ac,0x345,0x0}, {0x1fb6,0x3b1,0x342,0x0},
    {0x1fb7,0x1fb6,0x345,0x0}, {0x1fb8,0x391,0x306,0x0}, {0x1fb9,0x391,0x304,0x0}, {0x1fba,0x391,0x300,0x0},
    {0x1fbb,0x386,0x0,0x0}, {0x1fbc,0x391,0x345,0x0}, {0x1fbe,0x3b9,0x0,0x0}, {0x1fc1,0xa8,0x342,0x0},
    {0x1fc2,0x1f74,0x345,0x0}, {0x1fc3,0x3b7,0x345,0x0}, {0x1fc4,0x3ae,0x345,0x0}, {0x1fc6,0x3b7,0x342,0x0},
    {0x1fc7,0x1fc6,0x345,0x0}, {0x1fc8,0x395,0x300,0x0}, {0x1fc9,0x388,0x0,0x0}, {0x1fca,0x397,0x300,0x0},
    {0x1fcb,0x389,0x0,0x0}, {0x1fcc,0x397,0x345,0x0}, {0x1fcd,0x1fbf,0x300,0x0}, {0x1fce,0x1fbf,0x301,0x0},
    {0x1fcf,0x1fbf,0x342,0x0}, {0x1fd0,0x3b9,0x306,0x0}, {0x1fd1,0x3b9,0x304,0x0}, {0x1fd2,0x3ca,0x300,0x0},
    {0x1fd3,0x390,0x0,0x0}, {0x1fd6,0x3b9,0x342,0x0}, {0x1fd7,0x3ca,0x342,0x0}, {0x1fd8,0x399,0x306,0x0},
    {0x1fd9,0x399,0x304,0x0}, {0x1fda,0x399,0x300,0x0}, {0x1fdb,0x38a,0x0,0x0}, {0x1fdd,0x1ffe,0x300,0x0},
    {0x1fde,0x1ffe,0x301,0x0}, {0x1fdf,0x1ffe,0x342,0x0}, {0x1fe0,0x3c5,0x306,0x0}, {0x1fe1,0x3c5,0x304,0x0},
    {0x1fe2,0x3cb,0x300,0x0}, {0x1fe3,0x3b0,0x0,0x0}, {0x1fe4,0x3c1,0x313,0x0}, {0x1fe5,0x3c1,0x314,0x0},
    {0x1fe6,0x3c5,0x342,0x0}, {0x1fe7,0x3cb,0x342,0x0}, {0x1fe8,0x3a5,0x306,0x0}, {0x1fe9,0x3a5,0x304,0x0},
    {0x1fea,0x3a5,0x300,0x0}, {0x1feb,0x38e,0x0,0x0}, {0x1fec,0x3a1,0x314,0x0}, {0x1fed,0xa8,0x300,0x0},
    {0x1fee,0x385,0x0,0x0}, {0x1fef,0x60,0x0,0x0}, {0x1ff2,0x1f7c,0x345,0x0}, {0x1ff3,0x3c9,0x345,0x0},
    {0x1ff4,0x3ce,0x345,0x0}, {0x1ff6,0x3c9,0x342,0x0}, {0x1ff7,0x1ff6,0x345,0x0}, {0x1ff8,0x39f,0x300,0x0},
    {0x1ff9,0x38c,0x0,0x0}, {0x1ffa,0x3a9,0x300,0x0}, {0x1ffb,0x38f,0x0,0x0}, {0x1ffc,0x3a9,0x345,0x0},
    {0x1ffd,0xb4,0x0,0x0}, {0x2000,0x2002,0x0,0x0}, {0x2001,0x2003,0x0,0x0}, {0x2126,0x3a9,0x0,0x0},
    {0x212a,0x4b,0x0,0x0}, {0x212b,0xc5,0x0,0x0}, {0x219a,0x2190,0x338,0x0}, {0x219b,0x2192,0x338,0x0},
    {0x21ae,0x2194,0x338,0x0}, {0x21cd,0x21d0,0x338,0x0}, {0x21ce,0x21d4,0x338,0x0}, {0x21cf,0x21d2,0x338,0x0},
    {0x2204,0x2203,0x338,0x0}, {0x2209,0x2208,0x338,0x0}, {0x220c,0x220b,0x338,0x0}, {0x2224,0x2223,0x338,0x0},
    {0x2226,0x2225,0x338,0x0}, {0x2241,0x223c,0x338,0x0}, {0x2244,0x2243,0x338,0x0}, {0x2247,0x2245,0x338,0x0},
    {0x2249,0x2248,0x338,0x0}, {0x2260,0x3d,0x338,0x0}, {0x2262,0x2261,0x338,0x0}, {0x226d,0x224d,0x338,0x0},
    {0x226e,0x3c,0x338,0x0}, {0x226f,0x3e,0x338,0x0}, {0x2270,0x2264,0x338,0x0}, {0x2271,0x2265,0x338,0x0},
    {0x2274,0x2272,0x338,0x0}, {0x2275,0x2273,0x338,0x0}, {0x2278,0x2276,0x338,0x0}, {0x2279,0x2277,0x338,0x0},
    {0x2280,0x227a,0x338,0x0}, {0x2281,0x227b,0x338,0x0}, {0x2284,0x2282,0x338,0x0}, {0x2285,0x2283,0x338,0x0},
    {0x2288,0x2286,0x338,0x0}, {0x2289,0x2287,0x338,0x0}, {0x22ac,0x22a2,0x338,0x0}, {0x22ad,0x22a8,0x338,0x0},
    {0x22ae,0x22a9,0x338,0x0}, {0x22af,0x22ab,0x338,0x0}, {0x22e0,0x227c,0x338,0x0}, {0x22e1,0x227d,0x338,0x0},
    {0x22e2,0x2291,0x338,0x0}, {0x22e3,0x2292,0x338,0x0}, {0x22ea,0x22b2,0x338,0x0}, {0x22eb,0x22b3,0x338,0x0},
    {0x22ec,0x22b4,0x338,0x0}, {0x22ed,0x22b5,0x338,0x0}, {0x2329,0x3008,0x0,0x0}, {0x232a,0x3009,0x0,0x0},
    {0x2adc,0x2add,0x338,0x0}, {0x304c,0x304b,0x3099,0x0}, {0x304e,0x304d,0x3099,0x0}, {0x3050,0x304f,0x3099,0x0},
    {0x3052,0x3051,0x3099,0x0}, {0x3054,0x3053,0x3099,0x0}, {0x3056,0x3055,0x3099,0x0}, {0x3058,0x3057,0x3099,0x0},
    {0x305a,0x3059,0x3099,0x0}, {0x305c,0x305b,0x3099,0x0}, {0x305e,0x305d,0x3099,0x0}, {0x3060,0x305f,0x3099,0x0},
    {0x3062,0x3061,0x3099,0x0}, {0x3065,0x3064,0x3099,0x0}, {0x3067,0x3066,0x3099,0x0}, {0x3069,0x3068,0x3099,0x0},
    {0x3070,0x306f,0x3099,0x0}, {0x3071,0x306f,0x309a,0x0}, {0x3073,0x3072,0x3099,0x0}, {0x3074,0x3072,0x309a,0x0},
    {0x3076,0x3075,0x3099,0x0}, {0x3077,0x3075,0x309a,0x0}, {0x3079,0x3078,0x3099,0x0}, {0x307a,0x3078,0x309a,0x0},
    {0x307c,0x307b,0x3099,0x0}, {0x307d,0x307b,0x309a,0x0}, {0x3094,0x3046,0x3099,0x0}, {0x309e,0x309d,0x3099,0x0},
    {0x30ac,0x30ab,0x3099,0x0}, {0x30ae,0x30ad,0x3099,0x0}, {0x30b0,0x30af,0x3099,0x0}, {0x30b2,0x30b1,0x3099,0x0},
    {0x30b4,0x30b3,0x3099,0x0}, {0x30b6,0x30b5,0x3099,0x0}, {0x30b8,0x30b7,0x3099,0x0}, {0x30ba,0x30b9,0x3099,0x0},
    {0x30bc,0x30bb,0x3099,0x0}, {0x30be,0x30bd,0x3099,0x0}, {0x30c0,0x30bf,0x3099,0x0}, {0x30c2,0x30c1,0x3099,0x0},
    {0x30c5,0x30c4,0x3099,0x0}, {0x30c7,0x30c6,0x3099,0x0}, {0x30c9,0x30c8,0x3099,0x0}, {0x30d0,0x30cf,0x3099,0x0},
    {0x30d1,0x30cf,0x309a,0x0}, {0x30d3,0x30d2,0x3099,0x0}, {0x30d4,0x30d2,0x309a,0x0}, {0x30d6,0x30d5,0x3099,0x0},
    {0x30d7,0x30d5,0x309a,0x0}, {0x30d9,0x30d8,0x3099,0x0}, {0x30da,0x30d8,0x309a,0x0}, {0x30dc,0x30db,0x3099,0x0},
    {0x30dd,0x30db,0x309a,0x0}, {0x30f4,0x30a6,0x3099,0x0}, {0x30f7,0x30ef,0x3099,0x0}, {0x30f8,0x30f0,0x3099,0x0},
    {0x30f9,0x30f1,0x3099,0x0}, {0x30fa,0x30f2,0x3099,0x0}, {0x30fe,0x30fd,0x3099,0x0}, {0xf900,0x8c48,0x0,0x0},
    {0xf901,0x66f4,0x0,0x0}, {0xf902,0x8eca,0x0,0x0}, {0xf903,0x8cc8,0x0,0x0}, {0xf904,0x6ed1,0x0,0x0},
    {0xf905,0x4e32,0x0,0x0}, {0xf906,0x53e5,0x0,0x0}, {0xf907,0x9f9c,0x0,0x0}, {0xf908,0x9f9c,0x0,0x0},
    {0xf909,0x5951,0x0,0x0}, {0xf90a,0x91d1,0x0,0x0}, {0xf90b,0x5587,0x0,0x0}, {0xf90c,0x5948,0x0,0x0},
    {0xf90d,0x61f6,0x0,0x0}, {0xf90e,0x7669,0x0,0x0}, {0xf90f,0x7f85,0x0,0x0}, {0xf910,0x863f,0x0,0x0},
    {0xf911,0x87ba,0x0,0x0}, {0xf912,0x88f8,0x0,0x0}, {0xf913,0x908f,0x0,0x0}, {0xf914,0x6a02,0x0,0x0},
    {0xf915,0x6d1b,0x0,0x0}, {0xf916,0x70d9,0x0,0x0}, {0xf917,0x73de,0x0,0x0}, {0xf918,0x843d,0x0,0x0},
    {0xf919,0x916a,0x0,0x0}, {0xf91a,0x99f1,0x0,0x0}, {0xf91b,0x4e82,0x0,0x0}, {0xf91c,0x5375,0x0,0x0},
    {0xf91d,0x6b04,0x0,0x0}, {0xf91e,0x721b,0x0,0x0}, {0xf91f,0x862d,0x0,0x0}, {0xf920,0x9e1e,0x0,0x0},
    {0xf921,0x5d50,0x0,0x0}, {0xf922,0x6feb,0x0,0x0}, {0xf923,0x85cd,0x0,0x0}, {0xf924,0x8964,0x0,0x0},
    {0xf925,0x62c9,0x0,0x0}, {0xf926,0x81d8,0x0,0x0}, {0xf927,0x881f,0x0,0x0}, {0xf928,0x5eca,0x0,0x0},
    {0xf929,0x6717,0x0,0x0}, {0xf92a,0x6d6a,0x0,0x0}, {0xf92b,0x72fc,0x0,0x0}, {0xf92c,0x90ce,0x0,0x0},
    {0xf92d,0x4f86,0x0,0x0}, {0xf92e,0x51b7,0x0,0x0}, {0xf92f,0x52de,0x0,0x0}, {0xf930,0x64c4,0x0,0x0},
    {0xf931,0x6ad3,0x0,0x0}, {0xf932,0x7210,0x0,0x0}, {0xf933,0x76e7,0x0,0x0}, {0xf934,0x8001,0x0,0x0},
    {0xf935,0x8606,0x0,0x0}, {0xf936,0x865c,0x0,0x0}, {0xf937,0x8def,0x0,0x0}, {0xf938,0x9732,0x0,0x0},
    {0xf939,0x9b6f,0x0,0x0}, {0xf93a,0x9dfa,0x0,0x0}, {0xf93b,0x788c,0x0,0x0}, {0xf93c,0x797f,0x0,0x0},
    {0xf93d,0x7da0,0x0,0x0}, {0xf93e,0x83c9,0x0,0x0}, {0xf93f,0x9304,0x0,0x0}, {0xf940,0x9e7f,0x0,0x0},
    {0xf941,0x8ad6,0x0,0x0}, {0xf942,0x58df,0x0,0x0}, {0xf943,0x5f04,0x0,0x0}, {0xf944,0x7c60,0x0,0x0},
    {0xf945,0x807e,0x0,0x0}, {0xf946,0x7262,0x0,0x0}, {0xf947,0x78ca,0x0,0x0}, {0xf948,0x8cc2,0x0,0x0},
    {0xf949,0x96f7,0x0,0x0}, {0xf94a,0x58d8,0x0,0x0}, {0xf94b,0x5c62,0x0,0x0}, {0xf94c,0x6a13,0x0,0x0},
    {0xf94d,0x6dda,0x0,0x0}, {0xf94e,0x6f0f,0x0,0x0}, {0xf94f,0x7d2f,0x0,0x0}, {0xf950,0x7e37,0x0,0x0},
    {0xf951,0x964b,0x0,0x0}, {0xf952,0x52d2,0x0,0x0}, {0xf953,0x808b,0x0,0x0}, {0xf954,0x51dc,0x0,0x0},
    {0xf955,0x51cc,0x0,0x0}, {0xf956,0x7a1c,0x0,0x0}, {0xf957,0x7dbe,0x0,0x0}, {0xf958,0x83f1,0x0,0x0},
    {0xf959,0x9675,0x0,0x0}, {0xf95a,0x8b80,0x0,0x0}, {0xf95b,0x62cf,0x0,0x0}, {0xf95c,0x6a02,0x0,0x0},
    {0xf95d,0x8afe,0x0,0x0}, {0xf95e,0x4e39,0x0,0x0}, {0xf95f,0x5be7,0x0,0x0}, {0xf960,0x6012,0x0,0x0},
    {0xf961,0x7387,0x0,0x0}, {0xf962,0x7570,0x0,0x0}, {0xf963,0x5317,0x0,0x0}, {0xf964,0x78fb,0x0,0x0},
    {0xf965,0x4fbf,0x0,0x0}, {0xf966,0x5fa9,0x0,0x0}, {0xf967,0x4e0d,0x0,0x0}, {0xf968,0x6ccc,0x0,0x0},
    {0xf969,0x6578,0x0,0x0}, {0xf96a,0x7d22,0x0,0x0}, {0xf96b,0x53c3,0x0,0x0}, {0xf96c,0x585e,0x0,0x0},
    {0xf96d,0x7701,0x0,0x0}, {0xf96e,0x8449,0x0,0x0}, {0xf96f,0x8aaa,0x0,0x0}, {0xf970,0x6bba,0x0,0x0},
    {0xf971,0x8fb0,0x0,0x0}, {0xf972,0x6c88,0x0,0x0}, {0xf973,0x62fe,0x0,0x0}, {0xf974,0x82e5,0x0,0x0},
    {0xf975,0x63a0,0x0,0x0}, {0xf976,0x7565,0x0,0x0}, {0xf977,0x4eae,0x0,0x0}, {0xf978,0x5169,0x0,0x0},
    {0xf979,0x51c9,0x0,0x0}, {0xf97a,0x6881,0x0,0x0}, {0xf97b,0x7ce7,0x0,0x0}, {0xf97c,0x826f,0x0,0x0},
    {0xf97d,0x8ad2,0x0,0x0}, {0xf97e,0x91cf,0x0,0x0}, {0xf97f,0x52f5,0x0,0x0}, {0xf980,0x5442,0x0,0x0},
    {0xf981,0x5973,0x0,0x0}, {0xf982,0x5eec,0x0,0x0}, {0xf983,0x65c5,0x0,0x0}, {0xf984,0x6ffe,0x0,0x0},
    {0xf985,0x792a,0x0,0x0}, {0xf986,0x95ad,0x0,0x0}, {0xf987,0x9a6a,0x0,0x0}, {0xf988,0x9e97,0x0,0x0},
    {0xf989,0x9ece,0x0,0x0}, {0xf98a,0x529b,0x0,0x0}, {0xf98b,0x66c6,0x0,0x0}, {0xf98c,0x6b77,0x0,0x0},
    {0xf98d,0x8f62,0x0,0x0}, {0xf98e,0x5e74,0x0,0x0}, {0xf98f,0x6190,0x0,0x0}, {0xf990,0x6200,0x0,0x0},
    {0xf991,0x649a,0x0,0x0}, {0xf992,0x6f23,0x0,0x0}, {0xf993,0x7149,0x0,0x0}, {0xf994,0x7489,0x0,0x0},
    {0xf995,0x79ca,0x0,0x0}, {0xf996,0x7df4,0x0,0x0}, {0xf997,0x806f,0x0,0x0}, {0xf998,0x8f26,0x0,0x0},
    {0xf999,0x84ee,0x0,0x0}, {0xf99a,0x9023,0x0,0x0}, {0xf99b,0x934a,0x0,0x0}, {0xf99c,0x5217,0x0,0x0},
    {0xf99d,0x52a3,0x0,0x0}, {0xf99e,0x54bd,0x0,0x0}, {0xf99f,0x70c8,0x0,0x0}, {0xf9a0,0x88c2,0x0,0x0},
    {0xf9a1,0x8aaa,0x0,0x0}, {0xf9a2,0x5ec9,0x0,0x0}, {0xf9a3,0x5ff5,0x0,0x0}, {0xf9a4,0x637b,0x0,0x0},
    {0xf9a5,0x6bae,0x0,0x0}, {0xf9a6,0x7c3e,0x0,0x0}, {0xf9a7,0x7375,0x0,0x0}, {0xf9a8,0x4ee4,0x0,0x0},
    {0xf9a9,0x56f9,0x0,0x0}, {0xf9aa,0x5be7,0x0,0x0}, {0xf9ab,0x5dba,0x0,0x0}, {0xf9ac,0x601c,0x0,0x0},
    {0xf9ad,0x73b2,0x0,0x0}, {0xf9ae,0x7469,0x0,0x0}, {0xf9af,0x7f9a,0x0,0x0}, {0xf9b0,0x8046,0x0,0x0},
    {0xf9b1,0x9234,0x0,0x0}, {0xf9b2,0x96f6,0x0,0x0}, {0xf9b3,0x9748,0x0,0x0}, {0xf9b4,0x9818,0x0,0x0},
    {0xf9b5,0x4f8b,0x0,0x0}, {0xf9b6,0x79ae,0x0,0x0}, {0xf9b7,0x91b4,0x0,0x0}, {0xf9b8,0x96b8,0x0,0x0},
    {0xf9b9,0x60e1,0x0,0x0}, {0xf9ba,0x4e86,0x0,0x0}, {0xf9bb,0x50da,0x0,0x0}, {0xf9bc,0x5bee,0x0,0x0},
    {0xf9bd,0x5c3f,0x0,0x0}, {0xf9be,0x6599,0x0,0x0}, {0xf9bf,0x6a02,0x0,0x0}, {0xf9c0,0x71ce,0x0,0x0},
    {0xf9c1,0x7642,0x0,0x0}, {0xf9c2,0x84fc,0x0,0x0}, {0xf9c3,0x907c,0x0,0x0}, {0xf9c4,0x9f8d,0x0,0x0},
    {0xf9c5,0x6688,0x0,0x0}, {0xf9c6,0x962e,0x0,0x0}, {0xf9c7,0x5289,0x0,0x0}, {0xf9c8,0x677b,0x0,0x0},
    {0xf9c9,0x67f3,0x0,0x0}, {0xf9ca,0x6d41,0x0,0x0}, {0xf9cb,0x6e9c,0x0,0x0}, {0xf9cc,0x7409,0x0,0x0},
    {0xf9cd,0x7559,0x0,0x0}, {0xf9ce,0x786b,0x0,0x0}, {0xf9cf,0x7d10,0x0,0x0}, {0xf9d0,0x985e,0x0,0x0},
    {0xf9d1,0x516d,0x0,0x0}, {0xf9d2,0x622e,0x0,0x0}, {0xf9d3,0x9678,0x0,0x0}, {0xf9d4,0x502b,0x0,0x0},
    {0xf9d5,0x5d19,0x0,0x0}, {0xf9d6,0x6dea,0x0,0x0}, {0xf9d7,0x8f2a,0x0,0x0}, {0xf9d8,0x5f8b,0x0,0x0},
    {0xf9d9,0x6144,0x0,0x0}, {0xf9da,0x6817,0x0,0x0}, {0xf9db,0x7387,0x0,0x0}, {0xf9dc,0x9686,0x0,0x0},
    {0xf9dd,0x5229,0x0,0x0}, {0xf9de,0x540f,0x0,0x0}, {0xf9df,0x5c65,0x0,0x0}, {0xf9e0,0x6613,0x0,0x0},
    {0xf9e1,0x674e,0x0,0x0}, {0xf9e2,0x68a8,0x0,0x0}, {0xf9e3,0x6ce5,0x0,0x0}, {0xf9e4,0x7406,0x0,0x0},
    {0xf9e5,0x75e2,0x0,0x0}, {0xf9e6,0x7f79,0x0,0x0}, {0xf9e7,0x88cf,0x0,0x0}, {0xf9e8,0x88e1,0x0,0x0},
    {0xf9e9,0x91cc,0x0,0x0}, {0xf9ea,0x96e2,0x0,0x0}, {0xf9eb,0x533f,0x0,0x0}, {0xf9ec,0x6eba,0x0,0x0},
    {0xf9ed,0x541d,0x0,0x0}, {0xf9ee,0x71d0,0x0,0x0}, {0xf9ef,0x7498,0x0,0x0}, {0xf9f0,0x85fa,0x0,0x0},
    {0xf9f1,0x96a3,0x0,0x0}, {0xf9f2,0x9c57,0x0,0x0}, {0xf9f3,0x9e9f,0x0,0x0}, {0xf9f4,0x6797,0x0,0x0},
    {0xf9f5,0x6dcb,0x0,0x0}, {0xf9f6,0x81e8,0x0,0x0}, {0xf9f7,0x7acb,0x0,0x0}, {0xf9f8,0x7b20,0x0,0x0},
    {0xf9f9,0x7c92,0x0,0x0}, {0xf9fa,0x72c0,0x0,0x0}, {0xf9fb,0x7099,0x0,0x0}, {0xf9fc,0x8b58,0x0,0x0},
    {0xf9fd,0x4ec0,0x0,0x0}, {0xf9fe,0x8336,0x0,0x0}, {0xf9ff,0x523a,0x0,0x0}, {0xfa00,0x5207,0x0,0x0},
    {0xfa01,0x5ea6,0x0,0x0}, {0xfa02,0x62d3,0x0,0x0}, {0xfa03,0x7cd6,0x0,0x0}, {0xfa04,0x5b85,0x0,0x0},
    {0xfa05,0x6d1e,0x0,0x0}, {0xfa06,0x66b4,0x0,0x0}, {0xfa07,0x8f3b,0x0,0x0}, {0xfa08,0x884c,0x0,0x0},
    {0xfa09,0x964d,0x0,0x0}, {0xfa0a,0x898b,0x0,0x0}, {0xfa0b,0x5ed3,0x0,0x0}, {0xfa0c,0x5140,0x0,0x0},
    {0xfa0d,0x55c0,0x0,0x0}, {0xfa10,0x585a,0x0,0x0}, {0xfa12,0x6674,0x0,0x0}, {0xfa15,0x51de,0x0,0x0},
    {0xfa16,0x732a,0x0,0x0}, {0xfa17,0x76ca,0x0,0x0}, {0xfa18,0x793c,0x0,0x0}, {0xfa19,0x795e,0x0,0x0},
    {0xfa1a,0x7965,0x0,0x0}, {0xfa1b,0x798f,0x0,0x0}, {0xfa1c,0x9756,0x0,0x0}, {0xfa1d,0x7cbe,0x0,0x0},
    {0xfa1e,0x7fbd,0x0,0x0}, {0xfa20,0x8612,0x0,0x0}, {0xfa22,0x8af8,0x0,0x0}, {0xfa25,0x9038,0x0,0x0},
    {0xfa26,0x90fd,0x0,0x0}, {0xfa2a,0x98ef,0x0,0x0}, {0xfa2b,0x98fc,0x0,0x0}, {0xfa2c,0x9928,0x0,0x0},
    {0xfa2d,0x9db4,0x0,0x0}, {0xfa2e,0x90de,0x0,0x0}, {0xfa2f,0x96b7,0x0,0x0}, {0xfa30,0x4fae,0x0,0x0},
    {0xfa31,0x50e7,0x0,0x0}, {0xfa32,0x514d,0x0,0x0}, {0xfa33,0x52c9,0x0,0x0}, {0xfa34,0x52e4,0x0,0x0},
    {0xfa35,0x5351,0x0,0x0}, {0xfa36,0x559d,0x0,0x0}, {0xfa37,0x5606,0x0,0x0}, {0xfa38,0x5668,0x0,0x0},
    {0xfa39,0x5840,0x0,0x0}, {0xfa3a,0x58a8,0x0,0x0}, {0xfa3b,0x5c64,0x0,0x0}, {0xfa3c,0x5c6e,0x0,0x0},
    {0xfa3d,0x6094,0x0,0x0}, {0xfa3e,0x6168,0x0,0x0}, {0xfa3f,0x618e,0x0,0x0}, {0xfa40,0x61f2,0x0,0x0},
    {0xfa41,0x654f,0x0,0x0}, {0xfa42,0x65e2,0x0,0x0}, {0xfa43,0x6691,0x0,0x0}, {0xfa44,0x6885,0x0,0x0},
    {0xfa45,0x6d77,0x0,0x0}, {0xfa46,0x6e1a,0x0,0x0}, {0xfa47,0x6f22,0x0,0x0}, {0xfa48,0x716e,0x0,0x0},
    {0xfa49,0x722b,0x0,0x0}, {0xfa4a,0x7422,0x0,0x0}, {0xfa4b,0x7891,0x0,0x0}, {0xfa4c,0x793e,0x0,0x0},
    {0xfa4d,0x7949,0x0,0x0}, {0xfa4e,0x7948,0x0,0x0}, {0xfa4f,0x7950,0x0,0x0}, {0xfa50,0x7956,0x0,0x0},
    {0xfa51,0x795d,0x0,0x0}, {0xfa52,0x798d,0x0,0x0}, {0xfa53,0x798e,0x0,0x0}, {0xfa54,0x7a40,0x0,0x0},
    {0xfa55,0x7a81,0x0,0x0}, {0xfa56,0x7bc0,0x0,0x0}, {0xfa57,0x7df4,0x0,0x0}, {0xfa58,0x7e09,0x0,0x0},
    {0xfa59,0x7e41,0x0,0x0}, {0xfa5a,0x7f72,0x0,0x0}, {0xfa5b,0x8005,0x0,0x0}, {0xfa5c,0x81ed,0x0,0x0},
    {0xfa5d,0x8279,0x0,0x0}, {0xfa5e,0x8279,0x0,0x0}, {0xfa5f,0x8457,0x0,0x0}, {0xfa60,0x8910,0x0,0x0},
    {0xfa61,0x8996,0x0,0x0}, {0xfa62,0x8b01,0x0,0x0}, {0xfa63,0x8b39,0x0,0x0}, {0xfa64,0x8cd3,0x0,0x0},
    {0xfa65,0x8d08,0x0,0x0}, {0xfa66,0x8fb6,0x0,0x0}, {0xfa67,0x9038,0x0,0x0}, {0xfa68,0x96e3,0x0,0x0},
    {0xfa69,0x97ff,0x0,0x0}, {0xfa6a,0x983b,0x0,0x0}, {0xfa6b,0x6075,0x0,0x0}, {0xfa6d,0x8218,0x0,0x0},
    {0xfa70,0x4e26,0x0,0x0}, {0xfa71,0x51b5,0x0,0x0}, {0xfa72,0x5168,0x0,0x0}, {0xfa73,0x4f80,0x0,0x0},
    {0xfa74,0x5145,0x0,0x0}, {0xfa75,0x5180,0x0,0x0}, {0xfa76,0x52c7,0x0,0x0}, {0xfa77,0x52fa,0x0,0x0},
    {0xfa78,0x559d,0x0,0x0}, {0xfa79,0x5555,0x0,0x0}, {0xfa7a,0x5599,0x0,0x0}, {0xfa7b,0x55e2,0x0,0x0},
    {0xfa7c,0x585a,0x0,0x0}, {0xfa7d,0x58b3,0x0,0x0}, {0xfa7e,0x5944,0x0,0x0}, {0xfa7f,0x5954,0x0,0x0},
    {0xfa80,0x5a62,0x0,0x0}, {0xfa81,0x5b28,0x0,0x0}, {0xfa82,0x5ed2,0x0,0x0}, {0xfa83,0x5ed9,0x0,0x0},
    {0xfa84,0x5f69,0x0,0x0}, {0xfa85,0x5fad,0x0,0x0}, {0xfa86,0x60d8,0x0,0x0}, {0xfa87,0x614e,0x0,0x0},
    {0xfa88,0x6108,0x0,0x0}, {0xfa89,0x618e,0x0,0x0}, {0xfa8a,0x6160,0x0,0x0}, {0xfa8b,0x61f2,0x0,0x0},
    {0xfa8c,0x6234,0x0,0x0}, {0xfa8d,0x63c4,0x0,0x0}, {0xfa8e,0x641c,0x0,0x0}, {0xfa8f,0x6452,0x0,0x0},
    {0xfa90,0x6556,0x0,0x0}, {0xfa91,0x6674,0x0,0x0}, {0xfa92,0x6717,0x0,0x0}, {0xfa93,0x671b,0x0,0x0},
    {0xfa94,0x6756,0x0,0x0}, {0xfa95,0x6b79,0x0,0x0}, {0xfa96,0x6bba,0x0,0x0}, {0xfa97,0x6d41,0x0,0x0},
    {0xfa98,0x6edb,0x0,0x0}, {0xfa99,0x6ecb,0x0,0x0}, {0xfa9a,0x6f22,0x0,0x0}, {0xfa9b,0x701e,0x0,0x0},
    {0xfa9c,0x716e,0x0,0x0}, {0xfa9d,0x77a7,0x0,0x0}, {0xfa9e,0x7235,0x0,0x0}, {0xfa9f,0x72af,0x0,0x0},
    {0xfaa0,0x732a,0x0,0x0}, {0xfaa1,0x7471,0x0,0x0}, {0xfaa2,0x7506,0x0,0x0}, {0xfaa3,0x753b,0x0,0x0},
    {0xfaa4,0x761d,0x0,0x0}, {0xfaa5,0x761f,0x0,0x0}, {0xfaa6,0x76ca,0x0,0x0}, {0xfaa7,0x76db,0x0,0x0},
    {0xfaa8,0x76f4,0x0,0x0}, {0xfaa9,0x774a,0x0,0x0}, {0xfaaa,0x7740,0x0,0x0}, {0xfaab,0x78cc,0x0,0x0},
    {0xfaac,0x7ab1,0x0,0x0}, {0xfaad,0x7bc0,0x0,0x0}, {0xfaae,0x7c7b,0x0,0x0}, {0xfaaf,0x7d5b,0x0,0x0},
    {0xfab0,0x7df4,0x0,0x0}, {0xfab1,0x7f3e,0x0,0x0}, {0xfab2,0x8005,0x0,0x0}, {0xfab3,0x8352,0x0,0x0},
    {0xfab4,0x83ef,0x0,0x0}, {0xfab5,0x8779,0x0,0x0}, {0xfab6,0x8941,0x0,0x0}, {0xfab7,0x8986,0x0,0x0},
    {0xfab8,0x8996,0x0,0x0}, {0xfab9,0x8abf,0x0,0x0}, {0xfaba,0x8af8,0x0,0x0}, {0xfabb,0x8acb,0x0,0x0},
    {0xfabc,0x8b01,0x0,0x0}, {0xfabd,0x8afe,0x0,0x0}, {0xfabe,0x8aed,0x0,0x0}, {0xfabf,0x8b39,0x0,0x0},
    {0xfac0,0x8b8a,0x0,0x0}, {0xfac1,0x8d08,0x0,0x0}, {0xfac2,0x8f38,0x0,0x0}, {0xfac3,0x9072,0x0,0x0},
    {0xfac4,0x9199,0x0,0x0}, {0xfac5,0x9276,0x0,0x0}, {0xfac6,0x967c,0x0,0x0}, {0xfac7,0x96e3,0x0,0x0},
    {0xfac8,0x9756,0x0,0x0}, {0xfac9,0x97db,0x0,0x0}, {0xfaca,0x97ff,0x0,0x0}, {0xfacb,0x980b,0x0,0x0},
    {0xfacc,0x983b,0x0,0x0}, {0xfacd,0x9b12,0x0,0x0}, {0xface,0x9f9c,0x0,0x0}, {0xfad2,0x3b9d,0x0,0x0},
    {0xfad3,0x4018,0x0,0x0}, {0xfad4,0x4039,0x0,0x0}, {0xfad8,0x9f43,0x0,0x0}, {0xfad9,0x9f8e,0x0,0x0},
    {0xfb1d,0x5d9,0x5b4,0x0}, {0xfb1f,0x5f2,0x5b7,0x0}, {0xfb2a,0x5e9,0x5c1,0x0}, {0xfb2b,0x5e9,0x5c2,0x0},
    {0xfb2c,0xfb49,0x5c1,0x0}, {0xfb2d,0xfb49,0x5c2,0x0}, {0xfb2e,0x5d0,0x5b7,0x0}, {0xfb2f,0x5d0,0x5b8,0x0},
    {0xfb30,0x5d0,0x5bc,0x0}, {0xfb31,0x5d1,0x5bc,0x0}, {0xfb32,0x5d2,0x5bc,0x0}, {0xfb33,0x5d3,0x5bc,0x0},
    {0xfb34,0x5d4,0x5bc,0x0}, {0xfb35,0x5d5,0x5bc,0x0}, {0xfb36,0x5d6,0x5bc,0x0}, {0xfb38,0x5d8,0x5bc,0x0},
    {0xfb39,0x5d9,0x5bc,0x0}, {0xfb3a,0x5da,0x5bc,0x0}, {0xfb3b,0x5db,0x5bc,0x0}, {0xfb3c,0x5dc,0x5bc,0x0},
    {0xfb3e,0x5de,0x5bc,0x0}, {0xfb40,0x5e0,0x5bc,0x0}, {0xfb41,0x5e1,0x5bc,0x0}, {0xfb43,0x5e3,0x5bc,0x0},
    {0xfb44,0x5e4,0x5bc,0x0}, {0xfb46,0x5e6,0x5bc,0x0}, {0xfb47,0x5e7,0x5bc,0x0}, {0xfb48,0x5e8,0x5bc,0x0},
    {0xfb49,0x5e9,0x5bc,0x0}, {0xfb4a,0x5ea,0x5bc,0x0}, {0xfb4b,0x5d5,0x5b9,0x0}, {0xfb4c,0x5d1,0x5bf,0x0},
    {0xfb4d,0x5db,0x5bf,0x0}, {0xfb4e,0x5e4,0x5bf,0x0},
};
// Vong U: dau nguyen am Indic Mc/Mn lop ket hop 0 (no vong T
// ghi ro: U+1CE1/U+A8FF/vowel sign cac he Indic) cung la dau
// to hop: mo coi dau ten/sau khoang trang bi chan, sau chu goc
// giu nguyen, so legacy bo qua. Mien doi chieu unicodedata:
// category Mc/Mn va combining=0 trong khoi Indic
// U+0900..U+0D7F + Vedic U+1CE1/U+1CF7 + Devanagari Ext
// U+A8FF (181 codepoint, gom U+0A51/U+0B55 da co tu vong T).
bool isIndicVowelClassZero(unsigned int cp) {
    return (cp >= 0x0900 && cp <= 0x0903) || (cp >= 0x093a && cp <= 0x093b) || (cp >= 0x093e && cp <= 0x094c)
           || (cp >= 0x094e && cp <= 0x094f) || (cp >= 0x0955 && cp <= 0x0957) || (cp >= 0x0962 && cp <= 0x0963)
           || (cp >= 0x0981 && cp <= 0x0983) || (cp >= 0x09be && cp <= 0x09c4) || (cp >= 0x09c7 && cp <= 0x09c8)
           || (cp >= 0x09cb && cp <= 0x09cc) || cp == 0x09d7 || (cp >= 0x09e2 && cp <= 0x09e3)
           || (cp >= 0x0a01 && cp <= 0x0a03) || (cp >= 0x0a3e && cp <= 0x0a42) || (cp >= 0x0a47 && cp <= 0x0a48)
           || (cp >= 0x0a4b && cp <= 0x0a4c) || cp == 0x0a51 || (cp >= 0x0a70 && cp <= 0x0a71)
           || cp == 0x0a75 || (cp >= 0x0a81 && cp <= 0x0a83) || (cp >= 0x0abe && cp <= 0x0ac5)
           || (cp >= 0x0ac7 && cp <= 0x0ac9) || (cp >= 0x0acb && cp <= 0x0acc) || (cp >= 0x0ae2 && cp <= 0x0ae3)
           || (cp >= 0x0afa && cp <= 0x0aff) || (cp >= 0x0b01 && cp <= 0x0b03) || (cp >= 0x0b3e && cp <= 0x0b44)
           || (cp >= 0x0b47 && cp <= 0x0b48) || (cp >= 0x0b4b && cp <= 0x0b4c) || (cp >= 0x0b55 && cp <= 0x0b57)
           || (cp >= 0x0b62 && cp <= 0x0b63) || cp == 0x0b82 || (cp >= 0x0bbe && cp <= 0x0bc2)
           || (cp >= 0x0bc6 && cp <= 0x0bc8) || (cp >= 0x0bca && cp <= 0x0bcc) || cp == 0x0bd7
           || (cp >= 0x0c00 && cp <= 0x0c04) || (cp >= 0x0c3e && cp <= 0x0c44) || (cp >= 0x0c46 && cp <= 0x0c48)
           || (cp >= 0x0c4a && cp <= 0x0c4c) || (cp >= 0x0c62 && cp <= 0x0c63) || (cp >= 0x0c81 && cp <= 0x0c83)
           || (cp >= 0x0cbe && cp <= 0x0cc4) || (cp >= 0x0cc6 && cp <= 0x0cc8) || (cp >= 0x0cca && cp <= 0x0ccc)
           || (cp >= 0x0cd5 && cp <= 0x0cd6) || (cp >= 0x0ce2 && cp <= 0x0ce3) || cp == 0x0cf3
           || (cp >= 0x0d00 && cp <= 0x0d03) || (cp >= 0x0d3e && cp <= 0x0d44) || (cp >= 0x0d46 && cp <= 0x0d48)
           || (cp >= 0x0d4a && cp <= 0x0d4c) || cp == 0x0d57 || (cp >= 0x0d62 && cp <= 0x0d63)
           || cp == 0x1ce1 || cp == 0x1cf7 || cp == 0xa8ff;
}
bool isCombiningMark(unsigned int cp) {
    return (cp >= 0x0300 && cp <= 0x036f)
           || (cp >= 0x0483 && cp <= 0x0489)
           // Vong R: dau Hebrew/Arabic/Indic/Tibetan/kana la phan
           // cua phan ra chuan toan BMP, dau mo coi dau ten/sau
           // khoang trang cung bi chan nhu dau Latin.
           // Vong S: dau accent Hebrew U+0591..U+05AF + dau Arabic
           // U+0610..U+061A (no vong R ghi ro) cung la dau to hop:
           // mo coi dau ten/sau khoang trang bi chan, khoa trung
           // ten sap xep theo lop ket hop chuan o combiningClass.
           || (cp >= 0x0591 && cp <= 0x05af)
           || (cp >= 0x0610 && cp <= 0x061a)
           || (cp >= 0x05b0 && cp <= 0x05bd) || cp == 0x05bf
           || (cp >= 0x05c1 && cp <= 0x05c2)
           || (cp >= 0x05c4 && cp <= 0x05c7)
           || (cp >= 0x064b && cp <= 0x065f) || cp == 0x0670
           || (cp >= 0x06d6 && cp <= 0x06dc)
           || (cp >= 0x06df && cp <= 0x06e4)
           || (cp >= 0x06e7 && cp <= 0x06e8)
           || (cp >= 0x06ea && cp <= 0x06ed)
           // Vong T: dau Arabic Extended-B U+0898..U+089F +
           // Extended-A U+08CA..U+08E1/U+08E3..U+08FF (U+08E2
           // la format Cf da chan rieng) va dau stress Indic
           // Devanagari U+0951..U+0954/Bengali U+09FE/Gurmukhi
           // U+0A51/Oriya U+0B55/Vedic U+1CD0..U+1CE8 (tru
           // U+1CE1 Mc)/U+1CED/
           // U+1CF4/U+1CF8..U+1CF9/Devanagari Ext U+A8E0..U+A8F1
           // (no vong S ghi ro) cung la dau to hop: mo coi dau
           // ten/sau khoang trang bi chan, khoa trung ten sap
           // xep lop ket hop chuan, so legacy bo qua.
           || (cp >= 0x0898 && cp <= 0x089f)
           || (cp >= 0x08ca && cp <= 0x08e1)
           || (cp >= 0x08e3 && cp <= 0x08ff)
           || cp == 0x093c || cp == 0x09bc || cp == 0x0a3c
           || cp == 0x0b3c || cp == 0x0c56 || cp == 0x0dca
           || (cp >= 0x0951 && cp <= 0x0954) || cp == 0x09fe
           || cp == 0x0a51 || cp == 0x0b55
           || (cp >= 0x0f71 && cp <= 0x0f84)
           || cp == 0x3099 || cp == 0x309a
           || (cp >= 0x1ab0 && cp <= 0x1aff)
           || (cp >= 0x1cd0 && cp <= 0x1cd2)
           || (cp >= 0x1cd4 && cp <= 0x1ce0)
           || (cp >= 0x1ce2 && cp <= 0x1ce8) || cp == 0x1ced
           || cp == 0x1cf4 || (cp >= 0x1cf8 && cp <= 0x1cf9)
           || (cp >= 0xa8e0 && cp <= 0xa8f1)
           || (cp >= 0x1dc0 && cp <= 0x1dff)
           || (cp >= 0x20d0 && cp <= 0x20ff)
           || isIndicVowelClassZero(cp)
           || (cp >= 0xfe20 && cp <= 0xfe2f);
}
// Lop ket hop chuan cua dau Latin/tieng Viet: cham/cedilla duoi
// (220/202) dung truoc dau tren (230), horn (216) truoc ca hai;
// dau phu khac mac dinh 230 nhu phan lon dau tren.
int combiningClass(unsigned int cp) {
    if (!isCombiningMark(cp)) return 0;
    if (cp == 0x0488 || cp == 0x0489
        || isIndicVowelClassZero(cp)) return 0; // lop ket hop 0
    // Vong T: lop ket hop chuan Arabic Extended/Indic stress/
    // Vedic (mac dinh 230 o cuoi cho dau con lai): open tanwin
    // 27/28/29 nhu tanwin thuong, dau duoi chu 220, Vedic
    // visarga/svarita midline lop 1 overlay.
    if (cp == 0x08f0) return 27;
    if (cp == 0x08f1) return 28;
    if (cp == 0x08f2) return 29;
    if (cp == 0x1cd4 || (cp >= 0x1ce2 && cp <= 0x1ce8)) return 1;
    if ((cp >= 0x0899 && cp <= 0x089b)
        || (cp >= 0x08cf && cp <= 0x08d3) || cp == 0x08e3
        || cp == 0x08e6 || cp == 0x08e9
        || (cp >= 0x08ed && cp <= 0x08ef) || cp == 0x08f6
        || cp == 0x08f9 || cp == 0x08fa || cp == 0x0952
        || (cp >= 0x1cd5 && cp <= 0x1cd9)
        || (cp >= 0x1cdc && cp <= 0x1cdf) || cp == 0x1ced)
        return 220;
    // Vong R: lop ket hop chuan cua dau Hebrew/Arabic/Indic/
    // Tibetan/kana (mac dinh 230 o cuoi cho dau con lai).
    if (cp == 0x093c || cp == 0x09bc || cp == 0x0a3c || cp == 0x0b3c) return 7;
    if (cp == 0x3099 || cp == 0x309a) return 8;
    if (cp == 0x0dca || cp == 0x0f84) return 9;
    if (cp == 0x05b0) return 10;
    if (cp == 0x05b1) return 11;
    if (cp == 0x05b2) return 12;
    if (cp == 0x05b3) return 13;
    if (cp == 0x05b4) return 14;
    if (cp == 0x05b5) return 15;
    if (cp == 0x05b6) return 16;
    if (cp == 0x05b7) return 17;
    if (cp == 0x05b8 || cp == 0x05c7) return 18;
    if (cp == 0x05b9 || cp == 0x05ba) return 19;
    if (cp == 0x05bb) return 20;
    if (cp == 0x05bc) return 21;
    if (cp == 0x05bd) return 22;
    if (cp == 0x05bf) return 23;
    if (cp == 0x05c1) return 24;
    if (cp == 0x05c2) return 25;
    if (cp == 0x064b) return 27;
    if (cp == 0x064c) return 28;
    if (cp == 0x064d) return 29;
    if (cp == 0x064e || cp == 0x0618) return 30;
    if (cp == 0x064f || cp == 0x0619) return 31;
    if (cp == 0x0650 || cp == 0x061a) return 32;
    if (cp == 0x0651) return 33;
    if (cp == 0x0652) return 34;
    if (cp == 0x0670) return 35;
    if (cp == 0x0c56) return 91;
    if (cp == 0x0f71) return 129;
    if (cp == 0x0f72 || cp == 0x0f7a || cp == 0x0f7b || cp == 0x0f7c || cp == 0x0f7d || cp == 0x0f80) return 130;
    if (cp == 0x0f74) return 132;
    // Vong S: dau accent Hebrew duoi chu lop 220, Yetiv/Dehi
    // 222, Zinor 228; accent con lai + Arabic U+0610..U+0617
    // mac dinh 230 o cuoi.
    if (cp == 0x059a || cp == 0x05ad) return 222;
    if (cp == 0x05ae) return 228;
    if (cp == 0x0591 || cp == 0x0596 || cp == 0x059b
        || (cp >= 0x05a2 && cp <= 0x05a7) || cp == 0x05aa
        || cp == 0x05c5 || cp == 0x0655 || cp == 0x0656 || cp == 0x065c || cp == 0x065f || cp == 0x06e3 || cp == 0x06ea || cp == 0x06ed) return 220;
    if (cp >= 0x0334 && cp <= 0x0338) return 1; // overlay
    if (cp == 0x0321 || cp == 0x0322 || cp == 0x0327
        || cp == 0x0328 || cp == 0x1dd0)
        return 202;
    if (cp == 0x031b) return 216; // horn tieng Viet
    if ((cp >= 0x0316 && cp <= 0x0319)
        || (cp >= 0x031c && cp <= 0x0320)
        || (cp >= 0x0323 && cp <= 0x0326)
        || (cp >= 0x0329 && cp <= 0x0333)
        || cp == 0x0339 || cp == 0x033a || cp == 0x033c
        || cp == 0x0347 || cp == 0x0348
        || cp == 0x034d || cp == 0x034e
        || cp == 0x0353 || cp == 0x0354 || cp == 0x0356
        || (cp >= 0x1ab5 && cp <= 0x1aba) || cp == 0x1abd
        || cp == 0x1abe || (cp >= 0x1abf && cp <= 0x1ac0)
        || cp == 0x1ac3 || cp == 0x1ac4 || cp == 0x1aca
        || cp == 0x1dc2 || cp == 0x1dca || cp == 0x1dcf
        || cp == 0x1df9 || cp == 0x1dfd || cp == 0x1dff
        || cp == 0x20e8 || (cp >= 0x20ec && cp <= 0x20ef)
        || (cp >= 0xfe27 && cp <= 0xfe2d))
        return 220;
    if (cp == 0x0315 || cp == 0x031a || cp == 0x0358) return 232;
    if (cp == 0x0345) return 240;
    return 230;
}
juce::String slotNameKey(const juce::String& text) {
    const auto norm = normalizedSlotName(text);
    juce::String collapsed;
    bool lastSpace = false;
    for (int i = 0; i < norm.length(); ++i) {
        const auto ch = norm[i];
        if (ch == ' ') {
            if (!lastSpace) collapsed += ch;
            lastSpace = true;
        } else {
            collapsed += norm.substring(i, i + 1);
            lastSpace = false;
        }
    }
    std::vector<unsigned int> cps;
    std::function<void(unsigned int, int)> appendDecomposed =
        [&](unsigned int cp, int depth) {
        // Vong R (dong bo Menu R): am tiet Hangul phan ra thuat
        // toan thanh jamo, ten dung san trung chuoi jamo mat thuong.
        if (cp >= 0xac00 && cp <= 0xd7a3) {
            const unsigned int s = cp - 0xac00;
            cps.push_back(0x1100 + s / 588);
            cps.push_back(0x1161 + (s % 588) / 28);
            if (s % 28 != 0) cps.push_back(0x11a7 + s % 28);
            return;
        }
        const CanonicalDecomp* found = nullptr;
        if (depth < 8) {
            size_t lo = 0;
            size_t hi = sizeof(kCanonicalDecomp)
                        / sizeof(kCanonicalDecomp[0]);
            while (lo < hi) {
                const size_t mid = (lo + hi) / 2;
                if (kCanonicalDecomp[mid].cp < cp) lo = mid + 1;
                else hi = mid;
            }
            if (lo < sizeof(kCanonicalDecomp)
                         / sizeof(kCanonicalDecomp[0])
                && kCanonicalDecomp[lo].cp == cp)
                found = &kCanonicalDecomp[lo];
        }
        if (found == nullptr) {
            cps.push_back(cp);
            return;
        }
        for (auto part : found->part)
            if (part != 0) appendDecomposed(part, depth + 1);
    };
    for (int i = 0; i < collapsed.length(); ++i)
        appendDecomposed((unsigned int) collapsed[i], 0);
    // Sap xep on dinh dau to hop theo lop ket hop trong tung cum
    // sau chu goc, khong vuot qua chu goc/khoang trang.
    for (size_t i = 1; i < cps.size(); ++i) {
        // Vong T/U: dau lop ket hop 0 (U+0488, stress
        // U+0A51/U+0B55, nguyen am Indic Mc/Mn) la starter,
        // khong sap xep vuot qua dau truoc no.
        if (!isCombiningMark(cps[i]) || combiningClass(cps[i]) == 0)
            continue;
        size_t j = i;
        while (j > 0 && isCombiningMark(cps[j - 1])
               && combiningClass(cps[j - 1]) > combiningClass(cps[j])) {
            std::swap(cps[j - 1], cps[j]);
            --j;
        }
    }
    juce::String out;
    for (auto cp : cps)
        out += juce::String::charToString((juce::juce_wchar) cp);
    return out;
}
// Ten o chua dau to hop mo coi dau ten/sau khoang trang (vong P,
// dong bo AudioTypes/Capture/Menu P): khong co chu goc de bam,
// hien nhu rong/dau cham vong ma chon duoc; tieng Viet decomposed
// sau chu goc van hop le.
bool slotNameHasOrphanCombining(const juce::String& text) {
    const auto norm = normalizedSlotName(text);
    for (int i = 0; i < norm.length(); ++i) {
        if (!isCombiningMark((unsigned int) norm[i])) continue;
        if (i == 0 || norm[i - 1] == ' ' || norm[i - 1] == '\t')
            return true;
    }
    return false;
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
        || slotNameHasOrphanCombining(name.toString())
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
    // Vong T: id/friendly fullwidth tho bi tu choi nhu cfg
    // WASAPI/WinMM S, khong luu snapshot khong khop identity.
    if (hasFullwidthCodePoint(dev.getProperty("inputId", "").toString())
        || hasFullwidthCodePoint(dev.getProperty("outputId", "").toString())
        || hasFullwidthCodePoint(dev.getProperty("friendlyIn", "").toString())
        || hasFullwidthCodePoint(dev.getProperty("friendlyOut", "").toString()))
        return bad("device fullwidth id/friendly");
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
        if (hasFullwidthCodePoint(
                eng.getProperty("deviceId" + es, "").toString()))
            return bad("engines deviceId fullwidth");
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
        // Vong S: dau bang fullwidth U+FF1D dan tu web/Excel cung
        // la dau phan cach khoa/gia tri nhu '=' ASCII (lay dau
        // phan cach dau tien ke ca hai dang).
        int eq = -1;
        for (int i = 0; i < line.length(); ++i)
            if (line[i] == '=' || line[i] == 0xff1d) { eq = i; break; }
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
        // Vong S: khoa fullwidth ("Ｄｒｉｖｅｒ"/"Ｉｎ１Ｃａｌ")
        // chuan hoa ASCII qua normalizedSlotName truoc khi so
        // khoa da biet; khoa trung hai dang lay gia tri sau cung
        // nhu khoa trung ASCII.
        const auto key = normalizedSlotName(
            line.substring(keyBegin, keyEnd));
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
// Format vo hinh/VS/noncharacter moi mat phang (mien vong O):
// trong so legacy thi bo qua, trong ten/id hasControlChars chan.
bool isFormatCodePoint(unsigned int cp) {
    // Vong R: surrogate le/qua U+10FFFF trong so legacy bo qua nhu
    // format vo hinh (Stage5 R), ten/id thi hasControlChars chan.
    return (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff
           || cp == 0x00ad || cp == 0x034f || cp == 0x061c
           || (cp >= 0x0600 && cp <= 0x0605) || cp == 0x06dd
           || cp == 0x070f || cp == 0x0890 || cp == 0x0891
           || cp == 0x08e2 || cp == 0x110bd || cp == 0x110cd
           || (cp >= 0x13430 && cp <= 0x1343f)
           || cp == 0x115f || cp == 0x1160
           || cp == 0x17b4 || cp == 0x17b5
           || (cp >= 0x180b && cp <= 0x180f)
           || (cp >= 0x200b && cp <= 0x200f)
           || (cp >= 0x2028 && cp <= 0x202e)
           || (cp >= 0x2060 && cp <= 0x206f)
           || cp == 0x2800 || cp == 0x3164
           || (cp >= 0xfe00 && cp <= 0xfe0f) || cp == 0xfeff
           || cp == 0xffa0 || (cp >= 0xfff0 && cp <= 0xfffc)
           || (cp >= 0xfdd0 && cp <= 0xfdef)
           || (cp & 0xfffe) == 0xfffe
           || (cp >= 0x1bca0 && cp <= 0x1bca3)
           || (cp >= 0x1d173 && cp <= 0x1d17a)
           || cp == 0xe0001 || (cp >= 0xe0020 && cp <= 0xe00ff)
           || (cp >= 0xe0100 && cp <= 0xe01ef);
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
    // Bo format vo hinh/VS/noncharacter con sot khoi so
    // (hasControlChars chan o ten/id, o so thi bo qua): vong O
    // quet codepoint UTF-8 that ke ca astral (tag/VS U+E00xx/
    // U+E01xx dan tu tai lieu), khong chi BMP nhu vong N. Chuoi
    // JUCE hop le nen giai ma thang, byte la giu nguyen de vong
    // quet so duoi chan.
    {
        const auto utf8 = t.toUTF8();
        const auto* p = (const unsigned char*) utf8.getAddress();
        const size_t n = utf8.sizeInBytes() - 1;
        juce::String kept;
        for (size_t i = 0; i < n;) {
            const unsigned char c = p[i];
            unsigned int cp = c;
            size_t len = 1;
            if ((c & 0xe0) == 0xc0) { cp = c & 0x1f; len = 2; }
            else if ((c & 0xf0) == 0xe0) { cp = c & 0x0f; len = 3; }
            else if ((c & 0xf8) == 0xf0) { cp = c & 0x07; len = 4; }
            if (i + len > n) {
                kept += juce::String::fromUTF8((const char*) (p + i), (int) (n - i));
                break;
            }
            for (size_t k = 1; k < len; ++k)
                cp = (cp << 6) | (p[i + k] & 0x3f);
            // Vong S: dau to hop dan kem so ("2,5" + dau Hebrew
            // accent/Latin) bo qua nhu format vo hinh dong bo
            // Stage5/Capture S, khong chan ca so Cal.
            if (!isFormatCodePoint(cp) && !isCombiningMark(cp))
                appendCodePointUtf8(kept, cp);
            i += len;
        }
        t = kept;
    }
    if (t.isEmpty()) return false;
    // Cua an toan khi nap (CI279): Cal khong lo ve so chu so/
    // exponent bi chan tai cua parse, khong tran inf roi lot qua
    // kiem mien -50..150 o nguoi goi; so Cal that ngan.
    int i = 0;
    if (t[i] == '+' || t[i] == '-') ++i;
    bool digit = false; int digits = 0;
    while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
        digit = true; ++digits; ++i;
    }
    if (i < t.length() && t[i] == '.') {
        ++i;
        while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
            digit = true; ++digits; ++i;
        }
    }
    if (!digit || digits > 18) return false;
    if (i < t.length() && (t[i] == 'e' || t[i] == 'E')) {
        ++i;
        if (i < t.length() && (t[i] == '+' || t[i] == '-')) ++i;
        bool expDigit = false; int expVal = 0;
        while (i < t.length() && juce::CharacterFunctions::isDigit(t[i])) {
            expDigit = true;
            expVal = expVal * 10 + (t[i] - '0');
            if (expVal > 308) return false;
            ++i;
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
    // Vong O: khoang trang Unicode o bien/trong gia tri chuan hoa
    // ve dau cach thuong + trim that, placeholder "(...)" sau
    // NBSP khong lot, id/friendly khong giu NBSP o bien lam Main
    // lookup khong ra.
    out = normalizedSlotName(it->second);
    return out.isNotEmpty()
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
        // Vong N/O: trung ten so tren khoa chuan hoa khoang trang
        // Unicode + gom khoang trang lien tiep, "Dan cuoi" NBSP
        // hay hai dau cach khong gia mao ten dau cach thuong.
        const auto nm = slotNameKey(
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
    // Ban sao sau qua JSON: sua device khong cham snapshot nen cua
    // Main (DynamicObject dung chung), ke ca khi nhap that bai giua
    // chung.
    auto snap = juce::JSON::parse(juce::JSON::toString(baseSnapshot));
    // CI280: snapshot Stage4 (nhom da co nhung thieu truong moi/
    // so rac ngoai mien) duoc nang cap: dien mac dinh truong thieu
    // trong nhom da co, kep so rac vao mien, bo truong la cu. Thieu
    // han mot nhom (vd Generator, nhan cu) van bi tu choi o
    // validate duoi, khong bia ca nhom.
    if (snap.isObject() && snap.getDynamicObject() != nullptr) {
        auto* snapObj = snap.getDynamicObject();
        auto clampNum = [](juce::DynamicObject* o, const juce::String& k,
                           double lo, double hi, double def) {
            auto v = o->getProperty(k);
            double d = (v.isDouble() || v.isInt() || v.isInt64())
                           && std::isfinite((double)v)
                       ? (double)v : def;
            o->setProperty(k, d < lo ? lo : d > hi ? hi : d);
        };
        auto clampInt = [&](juce::DynamicObject* o, const juce::String& k,
                            int lo, int hi, int def) {
            auto v = o->getProperty(k);
            double d = (v.isDouble() || v.isInt() || v.isInt64())
                           && std::isfinite((double)v)
                       ? std::floor((double)v) : def;
            o->setProperty(k, (int)(d < lo ? lo : d > hi ? hi : d));
        };
        auto fixBool = [](juce::DynamicObject* o, const juce::String& k,
                          bool def) {
            if (!o->getProperty(k).isBool()) o->setProperty(k, def);
        };
        auto fixStr = [](juce::DynamicObject* o, const juce::String& k,
                         int maxLen, const juce::String& def) {
            auto v = o->getProperty(k);
            if (!v.isString() || v.toString().length() > maxLen
                || hasControlChars(v.toString())
                || hasFullwidthCodePoint(v.toString()))
                o->setProperty(k, def);
        };
        auto dropUnknown = [](juce::DynamicObject* o,
                              const std::vector<juce::String>& allowed) {
            auto& props = o->getProperties();
            std::vector<juce::String> drop;
            for (int i = 0; i < props.size(); ++i) {
                const auto name = props.getName(i).toString();
                if (std::find(allowed.begin(), allowed.end(), name)
                    == allowed.end())
                    drop.push_back(name);
            }
            for (auto& name : drop) o->removeProperty(name);
        };
        dropUnknown(snapObj, {"savedAt", "device", "engines", "tabs",
                              "ui", "generator", "spl"});
        if (snapObj->hasProperty("savedAt"))
            fixStr(snapObj, "savedAt", 64, "");
        if (auto* d = snap.getProperty("device", juce::var())
                          .getDynamicObject()) {
            std::vector<juce::String> keys = {
                "backend", "rate", "buffer", "inputId", "outputId",
                "friendlyIn", "friendlyOut", "loopback",
                "activeOutputPreset", "ioIncomplete"};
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
            dropUnknown(d, keys);
            clampInt(d, "backend", 1, 4, 4);
            clampInt(d, "rate", 1, 3, 2);
            clampInt(d, "buffer", 1, 4, 3);
            fixStr(d, "inputId", 256, "");
            fixStr(d, "outputId", 256, "");
            if (d->hasProperty("friendlyIn"))
                fixStr(d, "friendlyIn", 256, "");
            if (d->hasProperty("friendlyOut"))
                fixStr(d, "friendlyOut", 256, "");
            fixBool(d, "loopback", false);
            clampInt(d, "activeOutputPreset", 0, 8, 0);
            fixBool(d, "ioIncomplete", true);
            for (int c = 0; c < 8; ++c) {
                const juce::String cs(c);
                fixStr(d, "inChanName" + cs, 64, "In" + cs);
                fixBool(d, "inChanUse" + cs, c < 2);
                clampNum(d, "calOffsetCh" + cs, -50, 150, 0);
            }
            for (int c = 0; c < 2; ++c) {
                const juce::String cs(c);
                fixStr(d, "outChanName" + cs, 64,
                       c == 0 ? "Left" : "Right");
                fixBool(d, "outChanUse" + cs, true);
                clampNum(d, "trimDb" + cs, -60, 12, 0);
            }
            for (int c = 0; c < 9; ++c)
                if (d->hasProperty("outputPreset" + juce::String(c)))
                    fixStr(d, "outputPreset" + juce::String(c), 256, "");
            if (d->getProperty("inputId").toString().isEmpty()
                || d->getProperty("outputId").toString().isEmpty())
                d->setProperty("ioIncomplete", true);
        }
        if (auto* e = snap.getProperty("engines", juce::var())
                          .getDynamicObject()) {
            std::vector<juce::String> keys = {"specCount", "tfCount",
                                              "selected"};
            for (int i = 0; i < 4; ++i)
                for (auto* base : {"delayMs", "bands", "phaseBands",
                                   "avg", "enabled", "meaCh", "refCh",
                                   "specBands", "deviceId", "specName",
                                   "specColor", "specChan", "specWeight",
                                   "specAvg", "specFft", "tfName",
                                   "tfColor", "traceDbOffset",
                                   "specRunning", "tfRunning",
                                   "tfTopMode"})
                    keys.push_back(juce::String(base) + juce::String(i));
            dropUnknown(e, keys);
            clampInt(e, "specCount", 0, 4, 1);
            clampInt(e, "tfCount", 0, 4, 1);
            const int specN = (int)e->getProperty("specCount");
            const int tfN = (int)e->getProperty("tfCount");
            clampInt(e, "selected", 0,
                     juce::jmax(0, juce::jmax(specN, tfN) - 1), 0);
            auto fixOneOf = [&](const juce::String& k,
                                std::initializer_list<int> allowed,
                                int def) {
                auto v = e->getProperty(k);
                int iv = (v.isDouble() || v.isInt())
                             && std::isfinite((double)v)
                         ? (int)std::floor((double)v) : def;
                bool ok = false;
                for (int a : allowed) ok = ok || iv == a;
                e->setProperty(k, ok ? iv : def);
            };
            for (int i = 0; i < 4; ++i) {
                const juce::String es(i);
                clampNum(e, "delayMs" + es, -100, 100, 0);
                fixOneOf("bands" + es, {3, 6, 12, 24, 48}, 6);
                fixOneOf("phaseBands" + es, {3, 6, 12, 24, 48}, 12);
                fixOneOf("specBands" + es, {3, 6, 12, 24, 48}, 48);
                fixOneOf("avg" + es, {0, 1, 2, 4, 6, 8, 16, 32, 64}, 16);
                fixOneOf("specAvg" + es,
                         {-1, 1, 2, 4, 8, 16, 32, 64}, 4);
                fixBool(e, "enabled" + es, true);
                clampInt(e, "meaCh" + es, 0, 7, 0);
                clampInt(e, "refCh" + es, 0, 7, 1);
                clampInt(e, "specChan" + es, 0, 7, 0);
                clampInt(e, "specColor" + es, 0, 3, i);
                clampInt(e, "tfColor" + es, 0, 3, i);
                clampInt(e, "specWeight" + es, 0, 4, 0);
                fixOneOf("specFft" + es, {4096, 8192, 16384, 32768},
                         8192);
                clampNum(e, "traceDbOffset" + es, -60, 60, 0);
                fixBool(e, "specRunning" + es, false);
                fixBool(e, "tfRunning" + es, false);
                if (e->hasProperty("tfTopMode" + es))
                    clampInt(e, "tfTopMode" + es, 0, 2, 0);
                if (e->hasProperty("deviceId" + es))
                    fixStr(e, "deviceId" + es, 512, "");
                if (e->hasProperty("specName" + es))
                    fixStr(e, "specName" + es, 64, "Spec" + es);
                if (e->hasProperty("tfName" + es))
                    fixStr(e, "tfName" + es, 64, "TF" + es);
            }
            // Mea/Ref/Use nhat quan cho engine da khai.
            if (auto* d = snap.getProperty("device", juce::var())
                              .getDynamicObject()) {
                for (int i = 0; i < 4; ++i) {
                    const juce::String es(i);
                    if (i < tfN) {
                        int mea = (int)e->getProperty("meaCh" + es);
                        int ref = (int)e->getProperty("refCh" + es);
                        if (mea == ref) {
                            ref = (mea + 1) % 8;
                            e->setProperty("refCh" + es, ref);
                        }
                        d->setProperty("inChanUse" + juce::String(mea),
                                       true);
                        d->setProperty("inChanUse" + juce::String(ref),
                                       true);
                    }
                    if (i < specN)
                        d->setProperty(
                            "inChanUse"
                                + juce::String(
                                      (int)e->getProperty("specChan" + es)),
                            true);
                }
            }
        }
        if (auto* t = snap.getProperty("tabs", juce::var())
                          .getDynamicObject()) {
            std::vector<juce::String> keys = {"count", "active"};
            for (int i = 0; i < 9; ++i)
                for (auto* base : {"name", "tfView", "showData",
                                   "showCtrl", "mode"})
                    keys.push_back(juce::String(base) + juce::String(i));
            dropUnknown(t, keys);
            clampInt(t, "count", 1, 9, 1);
            clampInt(t, "active", 0,
                     (int)t->getProperty("count") - 1, 0);
            for (int i = 0; i < 9; ++i) {
                const juce::String ts(i);
                if (i < (int)t->getProperty("count")) {
                    fixStr(t, "name" + ts, 64,
                           "Tab " + juce::String(i + 1));
                    if (t->getProperty("name" + ts).toString()
                            .trim().isEmpty())
                        t->setProperty("name" + ts,
                                       "Tab " + juce::String(i + 1));
                    fixBool(t, "tfView" + ts, false);
                    fixBool(t, "showData" + ts, true);
                    fixBool(t, "showCtrl" + ts, true);
                    clampInt(t, "mode" + ts, 0, 2, 0);
                }
            }
        }
        if (auto* u = snap.getProperty("ui", juce::var())
                          .getDynamicObject()) {
            std::vector<juce::String> keys = {
                "mode", "tfView", "showData", "showCtrl", "showTab",
                "showCommand", "showMeters", "lightSkin", "dbTop",
                "dbBottom", "fMin", "fMax", "tfMagTop", "tfMagBottom",
                "showSpectro", "showArchived", "peakHold"};
            for (int i = 0; i < 2; ++i)
                keys.push_back("specFrameType" + juce::String(i));
            for (int i = 0; i < 3; ++i) {
                keys.push_back("tfFrameType" + juce::String(i));
                keys.push_back("tfSlotVisible" + juce::String(i));
            }
            dropUnknown(u, keys);
            clampInt(u, "mode", 0, 2, 0);
            for (auto* k : {"tfView", "showData", "showCtrl",
                            "lightSkin"})
                fixBool(u, k, false);
            for (auto* k : {"showTab", "showCommand", "showMeters",
                            "showSpectro", "showArchived", "peakHold"})
                if (u->hasProperty(k)) fixBool(u, k, false);
            clampNum(u, "dbTop", -60, 30, -12);
            clampNum(u, "dbBottom", -140, 30, -96);
            if ((double)u->getProperty("dbBottom")
                > (double)u->getProperty("dbTop") - 6) {
                u->setProperty("dbTop", -12.0);
                u->setProperty("dbBottom", -96.0);
            }
            clampNum(u, "fMin", 10, 19999, 20);
            clampNum(u, "fMax", 0, 40000, 20000);
            if ((double)u->getProperty("fMax")
                <= (double)u->getProperty("fMin") * 2) {
                u->setProperty("fMin", 20.0);
                u->setProperty("fMax", 20000.0);
            }
            clampNum(u, "tfMagTop", -40, 40, 18);
            clampNum(u, "tfMagBottom", -40, 40, -18);
            if ((double)u->getProperty("tfMagTop")
                <= (double)u->getProperty("tfMagBottom")) {
                u->setProperty("tfMagTop", 18.0);
                u->setProperty("tfMagBottom", -18.0);
            }
            for (int i = 0; i < 2; ++i)
                if (u->hasProperty("specFrameType" + juce::String(i)))
                    clampInt(u, "specFrameType" + juce::String(i),
                             0, 1, i);
            const int tfPane[3][4] = {{0, 3, 4, -1}, {1, 5, 6, 2},
                                      {2, 5, 1, 6}};
            for (int i = 0; i < 3; ++i) {
                const juce::String k = "tfFrameType" + juce::String(i);
                if (u->hasProperty(k)) {
                    auto v = u->getProperty(k);
                    int iv = v.isInt() ? (int)v : i;
                    bool ok = false;
                    for (int a : tfPane[i]) ok = ok || iv == a;
                    u->setProperty(k, ok ? iv : i);
                }
                if (u->hasProperty("tfSlotVisible" + juce::String(i)))
                    fixBool(u, "tfSlotVisible" + juce::String(i), true);
            }
        }
        if (auto* g = snap.getProperty("generator", juce::var())
                          .getDynamicObject()) {
            dropUnknown(g, {"type", "freq", "levelDb", "mask",
                            "wavPath"});
            clampInt(g, "type", 0, 7, 0);
            clampNum(g, "freq", 10, 20000, 1000);
            clampNum(g, "levelDb", -60, 0, -48);
            clampInt(g, "mask", 1, 3, 3);
            fixStr(g, "wavPath", 1024, "");
            if ((int)g->getProperty("type") == 5
                && g->getProperty("wavPath").toString().trim().isEmpty())
                g->setProperty("type", 0);
        }
        if (auto* sp = snap.getProperty("spl", juce::var())
                           .getDynamicObject()) {
            dropUnknown(sp, {"weight", "fast", "calOffset"});
            clampInt(sp, "weight", 0, 2, 0);
            fixBool(sp, "fast", false);
            clampNum(sp, "calOffset", -50, 150, 0);
        }
    }
    // Snapshot nen sau nang cap phai hop le nguyen ven truoc khi de
    // legacy len: validate dung validateSlotEntry nhu mot o that.
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty("name", "legacy-base");
        entry->setProperty("snapshot", snap);
        juce::String baseError;
        if (!validateSlotEntry(juce::var(entry), 0, &baseError)) {
            if (error)
                *error = juce::String::fromUTF8(
                             "Snapshot nền không hợp lệ, không nhập cfg cũ: ")
                         + baseError;
            return false;
        }
    }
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
        const auto d = normalizedSlotName(driverIt->second);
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
    // (txt 8 kenh moi hon) ghi de tung kenh, da khai ma hong thi
    // ve 0 dung kenh do. CI280: Cal khong lo (parse duoc nhung
    // ngoai -50..150 rat xa, vd 1e300) bi kep vao bien thay vi
    // bo qua/chan ca ban nang cap; Cal sai vua (999, nhan cu) van
    // bo qua giu nen, chuoi khong lo ve so chu so van bi chan o
    // cua parse nhu nhan cu.
    // CI284: Cal khong lo bi tu choi (giu nen), khong kep vao
    // bien; InNCal hop le o duoi van ap tung kenh.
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
        if (it == kv.end()
            || normalizedSlotName(it->second).isEmpty())
            continue;
        double v = 0;
        const bool parsed = legacyCfgParseNum(it->second, v);
        if (parsed && (v < -1000.0 || v > 1000.0))
            continue; // Cal khong lo tung kenh: tu choi, giu nen
        dev->setProperty("calOffsetCh" + juce::String(c),
                         parsed && v >= -50.0 && v <= 150.0 ? v
                             : 0.0);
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
    outSnapshot = cloneVarDeep(snap);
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
            // Vong O: load cuu o dung cung khoa trung ten voi
            // validate(), khong cuu hai o trung khoa roi lan luu
            // sau validate ca root that bai.
            const auto nm = slotNameKey(
                s.getProperty("name", "").toString());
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
    // Tao lai state rieng cho lan khoi phuc nay: ban tra ve sua
    // truong nao chi doi dung truong do o ban sao, o luu va o khac
    // giu nguyen gia tri cu.
    return cloneVarDeep(s.getProperty("snapshot", juce::var()));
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
    // Cong link CI280 truoc khoa/don tmp/ghi byte nao: link thoat
    // khoi thu muc chua link, file chinh hardlink, .bak/corrupt
    // link thoat hoac hardlink deu tu choi, dich/inode giu nguyen.
    // Link nam trong thu muc chua link van ghi vao dich that theo
    // nhan cu (thay nguyen tu tren duong link se pha link).
    {
        auto bakGate = file_.getSiblingFile(bakSiblingName(file_));
        auto corruptGate =
            file_.getSiblingFile(corruptSiblingName(file_));
        const auto effGate = effectiveDestFile(file_);
        // CI284: luu qua symlink/.bak symlink ghi vao dich that,
        // link con nguyen; chi hardlink dung chung moi tu choi.
        if (hardlinkCount(effGate) > 1
            || hardlinkCount(effectiveDestFile(bakGate)) > 1
            || hardlinkCount(effectiveDestFile(corruptGate)) > 1) {
            if (error)
                *error = juce::String::fromUTF8(
                    "Đường lưu configs qua symlink/hardlink bị từ chối, "
                    "file đích giữ nguyên");
            return false;
        }
        // CI287: khong chan ban hong khong giai ma o cong nay.
        // Cong CI284 doi ban sao corrupt giong het co san moi cho
        // luu, nhung lan dau chua co ban sao nao nen khong bao gio
        // tao duoc ban sao (ga-trung), keo theo pruneStaleTmp sau
        // khoa khong bao gio chay. Duong corrupt o duoi da sao
        // nguyen byte truoc khi ghi de, ban sao giong het thi dung
        // lai khong sinh timestamped moi, sao loi thi dung luu.
    }
    const auto destFile = effectiveDestFile(file_);
    ConfigFileLock lock(destFile);
    if (!lock.locked()) {
        if (error)
            *error = juce::String::fromUTF8(
                "configs.json đang được tiến trình khác giữ, chưa lưu");
        return false;
    }
    pruneStaleTmp(destFile);
    // CI290/CI291: dich chinh la node link chua giai duoc (treo
    // hoac toi file that) thi ghi tai cho qua link o duoi tao/
    // cap nhat file dich, link con nguyen; thay nguyen tu tren
    // duong link pha link. Link toi thiet bi/khong thuong khac
    // van chan; link vong lap ghi qua link loi mo file, bao loi
    // khong pha link.
    // CI292: file_ la node link thi ghi/nap/doc lai qua chinh
    // node link de he thong giai dich that, khong phu thuoc
    // duong dich parse tu payload (effectiveDestFile) co dung
    // hay khong; destFile van giu cho khoa/tmp/.bak canh dich.
    const bool originalLinkNode = isLinkNode(file_);
    const auto writeDest = originalLinkNode ? file_ : destFile;
    const bool danglingLink = isDanglingLinkNode(writeDest);
    // CI293: cong non-regular xet tren dich hieu dung, khong
    // xet tren chinh node link: pathExistsNonRegular(node) bao
    // 1 ca khi dich treo chua co lan khi chuoi 12 nac toi file
    // that (hoi quy CI292), chan saveSlot truoc khi ghi. Node
    // link giai duoc sang dich khac node thi chi chan khi dich
    // do la thiet bi/khong thuong that; dich treo chua co thi
    // ghi qua node tao dich. Vong lap/khong giai duoc dich
    // (eff trung node, khong treo) van bi cong chan, link giu
    // nguyen. Ghi qua node khi file_ la node link va cong qua.
    const auto effDest = effectiveDestFile(file_);
    const bool linkResolvedElsewhere =
        originalLinkNode
        && normalizedPathKey(effDest)
               != normalizedPathKey(file_);
    const bool linkGateBlocked =
        originalLinkNode
        && !danglingLink
        && (!linkResolvedElsewhere
            || pathExistsNonRegular(effDest));
    const bool writeThroughLink =
        originalLinkNode ? !linkGateBlocked
                         : (danglingLink
                            || (isLinkNode(writeDest)
                                && writeDest.existsAsFile()
                                && !pathExistsNonRegular(
                                       writeDest)));
    // CI294: link (ke ca chuoi 12 nac) giai duoc toi file that
    // dang co va chung minh cung danh tinh file voi dich hieu
    // dung thi thay nguyen tu dung file that do nhu truoc
    // CI292, moi nac link giu nguyen; ghi tai cho qua node dau
    // chuoi la duong duy nhat con khac ban xanh truoc CI292.
    // Khong chung minh duoc danh tinh (link treo dich chua co,
    // parse payload lech) thi van ghi qua node de he thong tu
    // giai dich, khong thay nham file khac.
    const bool atomicResolvedDest =
        originalLinkNode && !danglingLink && linkResolvedElsewhere
        && effDest.existsAsFile() && !pathExistsNonRegular(effDest)
        && sameFileIdentity(effDest, writeDest);
    if (writeDest.isDirectory()
        || (originalLinkNode
                ? linkGateBlocked
                : (pathExistsNonRegular(writeDest)
                   && !danglingLink))) {
        if (error)
            *error = juce::String::fromUTF8(
                "configs.json không phải file thường, không ghi đè");
        return false;
    }
    // Vong M: nap dung dich da khoa/giai link, link bi doi giua
    // luc giai va nap khong lam luu dua tren document cua file khac.
    // Link treo chua co dich: document rong nhu lan luu dau,
    // load() bao corrupt vi node reparse chua giai duoc.
    // Chi link treo moi document rong; link toi file that chua
    // giai duoc van nap qua link de khong xoa cac o con lai.
    auto doc = danglingLink
                   ? ConfigSnapshotStore::Document()
                   : ConfigSnapshotStore(writeDest).load();
    if (danglingLink) doc.root = emptyRoot();
    auto root = doc.root;
    auto* entry = new juce::DynamicObject();
    entry->setProperty("name", trimmedName.isEmpty()
                                   ? juce::String::fromUTF8("Cấu hình ")
                                         + juce::String(slot + 1)
                                   : trimmedName);
    entry->setProperty("snapshot", cloneVarDeep(snapshot));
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
    juce::File corruptBackup;
    bool corruptBackupReady = false;
    if (doc.corrupt && writeDest.existsAsFile()) {
        auto backup = destFile.getSiblingFile(corruptSiblingName(destFile));
        // So nguyen byte theo doan, khong doc het vao RAM tran
        // 64 MiB: ban hong qua 64 MiB giong het ban sao cu khong
        // sinh them file corrupt-<thoi gian> moi lan luu (vong Q;
        // truoc day ca hai qua tran thi sameBackup luon false).
        const bool sameBackup = !sameEffectivePath(backup, destFile)
            && backup.existsAsFile()
            && filesEqualStreaming(backup, writeDest);
        bool backedUp = sameBackup;
        // CI289: ban sao chinh khac noi dung thi lan luu hong truoc
        // da sinh ban timestamped; lan sau ban hong giong het phai
        // dung lai ban timestamped do, khong sinh them moi lan luu.
        // Ban cu chi so voi configs.corrupt.json nen moi lan luu
        // lai sinh mot timestamped moi (FAIL CI288).
        if (!backedUp) {
            const auto corruptStem = truncatedFileName(
                destFile.getFileNameWithoutExtension(), 190);
            for (auto cand : destFile.getParentDirectory()
                     .findChildFiles(juce::File::findFiles, false,
                                     corruptStem + ".corrupt*.json")) {
                if (!sameEffectivePath(cand, destFile)
                    && cand.existsAsFile()
                    && filesEqualStreaming(cand, writeDest)) {
                    backup = cand;
                    backedUp = true;
                    break;
                }
            }
        }
        if (!backedUp && !backup.existsAsFile())
            backedUp = atomicCopyDurable(writeDest, backup);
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
            backedUp = atomicCopyDurable(writeDest, backup, true);
            if (!backedUp && !backup.exists()) break; // loi that, khong thu mu
        }
        if (!backedUp) {
            if (error)
                *error = juce::String::fromUTF8(
                    "Không sao lưu được configs.json hỏng, không ghi đè");
            return false;
        }
        corruptBackup = backup;
        corruptBackupReady = true;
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
    // CI294: node link treo ton tai nhu node reparse nen
    // existsAsFile() true du dich that chua co (DIAG CI293:
    // dangling=1 nhung chet o sao luu .bak tu dich chua co).
    // Luu qua link treo la lan luu dau: chua co file cu de
    // sao .bak, rollback cung theo nghia chua co dich.
    // Cong .bak alias o duoi van chay truoc va van chan.
    const bool hadDest = !danglingLink && writeDest.existsAsFile();
    // Byte goc truoc khi ghi de rollback dung nguyen byte ke ca khi
    // ban cu hong/khong giai ma duoc (priorText rong): rollback bang
    // text rong se xoa mat ban hong goc. Qua tran sao chep thi
    // priorBytesOk=false va rollback khong ghi de mu.
    juce::MemoryBlock priorBytes;
    const bool priorBytesOk = !hadDest
        || readFileBytesCapped(writeDest, 64 * 1024 * 1024, priorBytes);
    const bool bakAliasDest = sameEffectivePath(bak, writeDest);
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
        if (!atomicCopyDurable(atomicResolvedDest ? destFile : writeDest, bak)) {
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
        if (!hadDest) {
            if (writeThroughLink) {
                // Xoa file dich vua tao qua link, khong xoa link:
                // dich da co thi giai link ra dich that roi xoa
                // do; khong giai duoc thi giu link va bao rollback
                // chua tron thay vi xoa nham node link.
                juce::File linkTarget;
                if (linkTargetIfSymlink(writeDest, linkTarget)
                    && linkTarget != writeDest)
                    return !linkTarget.existsAsFile()
                           || linkTarget.deleteFile();
                const auto created = effectiveDestFile(writeDest);
                if (created != writeDest)
                    return !created.existsAsFile()
                           || created.deleteFile();
                return !writeDest.existsAsFile();
            }
            return !writeDest.existsAsFile() || writeDest.deleteFile();
        }
        juce::MemoryBlock currentBytes;
        if (priorBytesOk
            && readFileBytesCapped(writeDest, 64 * 1024 * 1024, currentBytes)
            && currentBytes == priorBytes)
            return true; // thay file that bai, dich chua bi dung toi
        if (priorBytesOk) {
            // CI291: dich la node link chua giai duoc thi khoi
            // phuc ghi qua link, thay nguyen tu se pha link.
            if (writeThroughLink && !atomicResolvedDest) {
                if (!writeBytesInPlace(writeDest, priorBytes))
                    return false;
                juce::MemoryBlock restoredBytes;
                const bool ok = readFileBytesCapped(
                                    writeDest, 64 * 1024 * 1024,
                                    restoredBytes)
                                && restoredBytes == priorBytes;
                if (ok) flushParentDirectory(writeDest);
                return ok;
            }
            bool restored = false;
            for (int attempt = 0; attempt < 8 && !restored; ++attempt) {
                auto restoreTmp = uniqueSiblingTmp(destFile, "restore");
                const auto result = writeBytesDurable(
                    restoreTmp, priorBytes.getData(), priorBytes.getSize(),
                    true);
                if (result == WriteResult::exists) continue;
                restored = result == WriteResult::ok
                           && replaceFileDurable(restoreTmp, atomicResolvedDest ? destFile : writeDest);
                if (!restored && result == WriteResult::ok)
                    restoreTmp.deleteFile();
                break;
            }
            juce::MemoryBlock restoredBytes;
            if (restored
                && readFileBytesCapped(writeDest, 64 * 1024 * 1024, restoredBytes)
                && restoredBytes == priorBytes) {
                flushParentDirectory(writeDest);
                return true;
            }
        }
        // Khong doc duoc byte goc vao RAM (qua tran 64 MiB/khoa):
        // khoi phuc theo doan tu ban sao corrupt vua sao (ban cu
        // hong) hoac .bak (ban cu tot), khong giu file moi hong
        // tren dia chi vi byte goc qua lon de doc vao RAM.
        if (doc.corrupt)
            return corruptBackupReady
                   && atomicCopyDurable(corruptBackup,
                                        atomicResolvedDest ? destFile
                                                           : writeDest);
        return bakReady
               && atomicCopyDurable(bak, atomicResolvedDest ? destFile
                                                            : writeDest);
    };
    // CI290: link treo ghi tai cho qua link (tao dich, link con
    // nguyen) thay vi thay nguyen tu tren duong link pha link;
    // tmp da ghi + validate o tren, xoa tmp sau khi ghi xong.
    const auto writtenUtf8 = written.toUTF8();
    const bool replaced = atomicResolvedDest
        ? replaceFileDurable(tmp, destFile)
        : writeThroughLink
              ? writeBytesInPlace(
                    writeDest,
                    juce::MemoryBlock(writtenUtf8.getAddress(),
                                      writtenUtf8.sizeInBytes() - 1))
              : replaceFileDurable(tmp, destFile);
    if (writeThroughLink && !atomicResolvedDest) tmp.deleteFile();
    if (!replaced) {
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
    flushParentDirectory(writeDest);
    juce::String readBack;
    const bool readOk = readConfigText(writeDest, readBack);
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

// Fix277: xem hop dong o ConfigSnapshot.h. Chi neo duong dan tuong
// doi vao thu muc du an, giu nguyen ten file (cham/an) tung ky tu.
juce::String resolveConfigSnapshotPath(const juce::String& projectDir,
                                       const juce::String& userPath) {
    const auto user = userPath.trim();
    if (user.isEmpty()) return {};
    const auto c0 = user[0];
    const bool absolute = c0 == '/' || c0 == '\\'
        || (user.length() >= 2 && user[1] == ':'
            && ((c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z')));
    if (absolute) return user;
    auto dir = projectDir.trim();
    if (dir.isEmpty()) return user;
    while (dir.length() > 1
           && (dir[dir.length() - 1] == '/'
               || dir[dir.length() - 1] == '\\')
           && !(dir.length() == 3 && dir[1] == ':'))
        dir = dir.dropLastCharacters(1);
    return dir + "/" + user;
}

bool ConfigSnapshotSession::restore(const ConfigSnapshotStore& store,
                                    const juce::String& newPath) {
    const auto doc = store.load();
    if (doc.corrupt) return false; // giu nguyen current + path dang dung
    // Tao lai state tu ban sao sau, khong dung chung object voi
    // document vua nap: ap/sua current khong tron vao ban goc.
    current = cloneVarDeep(doc.root);
    path = newPath;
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
        if (linkTarget.createSymbolicLink(linkFile, true)) {
            ConfigSnapshotStore linkStore(linkFile);
            // CI292: tach 4 dieu kien con + DIAG (khong PASS/
            // FAIL) de log chi dung diem do neu van FAIL; nhan
            // va y nghia check giu nguyen.
            log += "DIAG link eff="
                   + effectiveDestFile(linkFile).getFileName()
                   + " node=" + juce::String(isLinkNode(linkFile) ? 1 : 0)
                   + " dangling="
                   + juce::String(isDanglingLinkNode(linkFile) ? 1 : 0)
                   + " nonreg="
                   + juce::String(pathExistsNonRegular(linkFile) ? 1 : 0)
                   + " juceLink="
                   + juce::String(linkFile.isSymbolicLink() ? 1 : 0)
                   + "\n";
            const bool savedLink = linkStore.saveSlot(
                0, "QuaLink", sampleSnapshot("link-in", 0), &error);
            const bool linkOk = linkFile.isSymbolicLink();
            const bool targetOk = linkTarget.existsAsFile();
            const auto loadedName = ConfigSnapshotStore::slotName(
                linkStore.load().root, 0);
            log += "DIAG link saved=" + juce::String(savedLink ? 1 : 0)
                   + " link=" + juce::String(linkOk ? 1 : 0)
                   + " target=" + juce::String(targetOk ? 1 : 0)
                   + " loaded=" + loadedName
                   + " error=" + error + "\n";
            check(juce::String::fromUTF8("lưu qua symlink ghi vào đích, link còn nguyên"),
                  savedLink && linkOk && targetOk
                      && loadedName == "QuaLink");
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
        if (bakTarget.createSymbolicLink(bakLink, true)) {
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
        if (realDir.createSymbolicLink(linkDir, true)) {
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
        if (store.file().createSymbolicLink(bakAlias, true)) {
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
        if (store.file().createSymbolicLink(corruptAlias, true)) {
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
        if (dir.getChildFile("to-tien-that")
                .createSymbolicLink(linkAncestor, true)) {
            ConfigSnapshotStore ancestorStore(
                linkAncestor.getChildFile("sub")
                    .getChildFile("configs.json"));
            check(juce::String::fromUTF8("lưu qua symlink thư mục tổ tiên vào đích thật"),
                  ancestorStore.saveSlot(0, "ToTien",
                                         sampleSnapshot("ancestor-in", 0),
                                         &error)
                      && linkAncestor.isSymbolicLink()
                      && realSub.getChildFile("configs.json").existsAsFile()
#if !defined(_WIN32)
                      // CI289 fixture: .lock chi co o POSIX flock;
                      // Windows khoa bang named mutex, khong tao
                      // file .lock nen dieu kien nay khong bao gio
                      // dung tren Windows du luu qua link dung.
                      && realSub.getChildFile("configs.json.lock")
                             .existsAsFile()
#endif
                      );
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
                  // CI287 fixture: In1Cal ap calOffsetCh0 (nhu
                  // In2Cal->ch1, In3Cal->ch2 o ca tren), Cal
                  // khong lo bi tu choi nen ch1 giu nen 2.5.
                  && (double) legacyOut.getProperty("device", juce::var())
                             .getProperty("calOffsetCh0", -999.0) == 3.0
                  && (double) legacyOut.getProperty("device", juce::var())
                             .getProperty("calOffsetCh1", -999.0) == 2.5);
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
            if (!chainHead.createSymbolicLink(link, true)) {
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
        // Vong O sua ca kiem vong N: sau cac lan file hong root da
        // reset, phai luu ten goc truoc thi ten NBSP moi trung that.
        check(juce::String::fromUTF8("lưu tên ô gốc trước ca trùng khoảng trắng"),
              store.saveSlot(4, juce::String::fromUTF8("Dàn cưới"),
                             sampleSnapshot("dup-base", 0), &error));
        check(juce::String::fromUTF8("tên ô trùng khoảng trắng Unicode bị từ chối"),
              !store.saveSlot(5, juce::String::fromUTF8("Dàn\xc2\xa0" "cưới"),
                              sampleSnapshot("dup-in", 0), &error));
        juce::var legacyN;
        check(juce::String::fromUTF8("cfg legacy Cal dấu trừ Unicode áp đúng"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  sampleSnapshot("legacy-n", 0),
                  juce::String::fromUTF8("In1Cal=\xe2\x88\x92" "2,5\n"),
                  legacyN, &error)
                  && (double) legacyN.getProperty("device", juce::var())
                             .getProperty("calOffsetCh0", 999.0) == -2.5);
    }
    {   // Vong O: format Menu O bi tu choi, trung ten hai dau
        // cach/dau to hop dung dau bi chan, so legacy tag astral
        // parse dung.
        auto fmtO = sampleSnapshot("fmt-o", 0);
        fmtO.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("Mic\xe1\x85\x9fGia"));
        check(juce::String::fromUTF8("hangul filler U+115F trong friendlyIn bị từ chối"),
              !store.saveSlot(4, "FormatO", fmtO, &error));
        check(juce::String::fromUTF8("tên ô trùng hai dấu cách bị từ chối"),
              !store.saveSlot(5, juce::String::fromUTF8("Dàn  cưới"),
                              sampleSnapshot("dup-o", 0), &error));
        check(juce::String::fromUTF8("tên ô bắt đầu dấu tổ hợp bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("\xcc\x80" "Dàn"),
                              sampleSnapshot("comb-o", 0), &error));
        juce::var legacyO;
        check(juce::String::fromUTF8("cfg legacy Cal tag astral áp đúng"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  sampleSnapshot("legacy-o", 0),
                  juce::String::fromUTF8("In1Cal=2\xf3\xa0\x81\xa1,5\n"),
                  legacyO, &error)
                  && (double) legacyO.getProperty("device", juce::var())
                             .getProperty("calOffsetCh0", 999.0) == 2.5);
    }
    {   // Vong P: toan tu vo hinh U+2061 bi tu choi, dau to hop
        // mo coi sau khoang trang bi chan, ten precomposed trung
        // decomposed, so legacy toan tu vo hinh parse dung.
        auto fmtP = sampleSnapshot("fmt-p", 0);
        fmtP.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("Mic\xe2\x81\xa1Gia"));
        check(juce::String::fromUTF8("toán tử vô hình U+2061 trong friendlyIn bị từ chối"),
              !store.saveSlot(4, "FormatP", fmtP, &error));
        check(juce::String::fromUTF8("tên ô dấu tổ hợp mồ côi sau khoảng trắng bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("Dan \xcc\x80" "cuoi"),
                              sampleSnapshot("comb-p", 0), &error));
        check(juce::String::fromUTF8("tên ô decomposed trùng precomposed bị từ chối"),
              !store.saveSlot(5, juce::String::fromUTF8("Da\xcc\x80n cu\xcc\x9bo\xcc\x9b\xcc\x81i"),
                              sampleSnapshot("dup-p", 0), &error));
        juce::var legacyP;
        check(juce::String::fromUTF8("cfg legacy Cal toán tử vô hình áp đúng"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  sampleSnapshot("legacy-p", 0),
                  juce::String::fromUTF8("In1Cal=2\xe2\x81\xa1,5\n"),
                  legacyP, &error)
                  && (double) legacyP.getProperty("device", juce::var())
                             .getProperty("calOffsetCh0", 999.0) == 2.5);
    }
    {   // Vong Q: format Cf con sot bi tu choi, ten Greek
        // decomposed trung precomposed, so legacy format Cf
        // parse dung. JSON trung khoa/escape hong kiem o stub
        // replica + load file hong duoi day.
        auto fmtQ = sampleSnapshot("fmt-q", 0);
        fmtQ.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("Mic\xd8\x80Gia"));
        check(juce::String::fromUTF8("format Cf U+0600 trong friendlyIn bị từ chối"),
              !store.saveSlot(4, "FormatQ", fmtQ, &error));
        check(juce::String::fromUTF8("lưu tên ô Greek precomposed"),
              store.saveSlot(8, juce::String::fromUTF8("\xce\xac"),
                             sampleSnapshot("greek-q", 0), &error));
        check(juce::String::fromUTF8("tên ô Greek decomposed trùng precomposed bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("\xce\xb1\xcc\x81"),
                              sampleSnapshot("dup-q", 0), &error));
        juce::var legacyQ;
        check(juce::String::fromUTF8("cfg legacy Cal format Cf áp đúng"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  sampleSnapshot("legacy-q", 0),
                  juce::String::fromUTF8("In1Cal=2\xd8\x80,5\n"),
                  legacyQ, &error)
                  && (double) legacyQ.getProperty("device", juce::var())
                             .getProperty("calOffsetCh0", 999.0) == 2.5);
    }
    {   // Vong R: ten Hangul dung san trung chuoi jamo, Hebrew/
        // kana precomposed trung decomposed (phan ra toan BMP).
        check(juce::String::fromUTF8("lưu tên ô Hangul dựng sẵn"),
              store.saveSlot(5, juce::String::fromUTF8("\xea\xb0\x81"),
                             sampleSnapshot("hangul-r", 0), &error));
        check(juce::String::fromUTF8("tên ô jamo trùng Hangul dựng sẵn bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8(
                                  "\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8"),
                              sampleSnapshot("dup-r", 0), &error));
        check(juce::String::fromUTF8("lưu tên ô Hebrew dựng sẵn"),
              store.saveSlot(6, juce::String::fromUTF8("\xef\xac\xaa"),
                             sampleSnapshot("hebrew-r", 0), &error));
        check(juce::String::fromUTF8("tên ô Hebrew decomposed trùng bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("\xd7\xa9\xd7\x81"),
                              sampleSnapshot("dup-r2", 0), &error));
        check(juce::String::fromUTF8("lưu tên ô kana dựng sẵn"),
              store.saveSlot(7, juce::String::fromUTF8("\xe3\x81\x8c"),
                             sampleSnapshot("kana-r", 0), &error));
        check(juce::String::fromUTF8("tên ô kana decomposed trùng bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8(
                                  "\xe3\x81\x8b\xe3\x82\x99"),
                              sampleSnapshot("dup-r3", 0), &error));
    }
    {   // Vong S: ten o fullwidth trung ASCII, dau accent Hebrew/
        // Arabic mo coi bi chan, cfg legacy khoa/dau bang/gia tri
        // fullwidth + dau to hop trong so Cal doc dung.
        check(juce::String::fromUTF8("lưu tên ô fullwidth"),
              store.saveSlot(4, juce::String::fromUTF8("\xef\xbc\xa1"),
                             sampleSnapshot("fullwidth-s", 0), &error));
        check(juce::String::fromUTF8("tên ô ASCII trùng fullwidth bị từ chối"),
              !store.saveSlot(5, "A",
                              sampleSnapshot("dup-s", 0), &error));
        check(juce::String::fromUTF8("tên ô bắt đầu dấu accent Hebrew bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("\xd6\x91" "Dan"),
                              sampleSnapshot("comb-s", 0), &error));
        check(juce::String::fromUTF8("tên ô dấu Arabic mồ côi sau khoảng trắng bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("Dan \xd8\x90" "cuoi"),
                              sampleSnapshot("comb-s2", 0), &error));
        juce::var legacyS;
        check(juce::String::fromUTF8("cfg legacy fullwidth Driver/id/Cal áp đúng"),
              ConfigSnapshotStore::importLegacyCfgV0630(
                  sampleSnapshot("legacy-s", 0),
                  juce::String::fromUTF8(
                      "\xef\xbc\xa4\xef\xbd\x92\xef\xbd\x89\xef\xbd\x96\xef\xbd\x85\xef\xbd\x92\xef\xbc\x9d\xef\xbc\xa1\xef\xbc\xb3\xef\xbc\xa9\xef\xbc\xaf\n"
                      "\xef\xbc\xa1\xef\xbd\x93\xef\xbd\x89\xef\xbd\x8f\xef\xbc\xa4\xef\xbd\x92\xef\xbd\x89\xef\xbd\x96\xef\xbd\x85\xef\xbd\x92\xef\xbc\x9d\xef\xbc\xa6\xef\xbd\x8f\xef\xbd\x83\xef\xbd\x95\xef\xbd\x93\xef\xbd\x92\xef\xbd\x89\xef\xbd\x94\xef\xbd\x85\n"
                      "\xef\xbc\xa9\xef\xbd\x8e\xef\xbc\x91\xef\xbc\xa3\xef\xbd\x81\xef\xbd\x8c\xef\xbc\x9d\xef\xbc\x8d\xef\xbc\x92\xef\xbc\x8c\xef\xbc\x95\xd6\x91\n"),
                  legacyS, &error)
                  && (int) legacyS.getProperty("device", juce::var())
                                 .getProperty("backend", 0) == 4
                  && legacyS.getProperty("device", juce::var())
                             .getProperty("inputId", "").toString()
                         == "asio:Focusrite"
                  && (double) legacyS.getProperty("device", juce::var())
                                      .getProperty("calOffsetCh0", 999.0)
                         == -2.5);
    }
    {   // Vong T: dau Arabic Extended/Indic stress mo coi bi
        // chan, id/friendly fullwidth tho trong snapshot bi tu
        // choi (cfg legacy fullwidth van chuan hoa o vong S).
        check(juce::String::fromUTF8("tên ô bắt đầu dấu Arabic Extended bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("\xe0\xa3\x8a" "Dan"),
                              sampleSnapshot("comb-t", 0), &error));
        check(juce::String::fromUTF8("tên ô dấu Indic stress mồ côi sau khoảng trắng bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("Dan \xe0\xa5\x91" "cuoi"),
                              sampleSnapshot("comb-t2", 0), &error));
        auto fwFriendly = sampleSnapshot("fw-t", 0);
        fwFriendly.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("friendlyIn",
                          juce::String::fromUTF8("\xef\xbc\xa1" "SIO"));
        check(juce::String::fromUTF8("friendlyIn fullwidth trong snapshot bị từ chối"),
              !store.saveSlot(4, "FwT", fwFriendly, &error));
        auto fwId = sampleSnapshot("fw-t2", 0);
        fwId.getProperty("device", juce::var()).getDynamicObject()
            ->setProperty("inputId",
                          juce::String::fromUTF8("asio\xef\xbc\x9a" "Focusrite"));
        check(juce::String::fromUTF8("inputId fullwidth trong snapshot bị từ chối"),
              !store.saveSlot(4, "FwT2", fwId, &error));
        auto fwDev = sampleSnapshot("fw-t3", 0);
        fwDev.getProperty("engines", juce::var()).getDynamicObject()
            ->setProperty("deviceId0",
                          juce::String::fromUTF8("\xef\xbc\xa1" "SIO"));
        check(juce::String::fromUTF8("deviceId engine fullwidth trong snapshot bị từ chối"),
              !store.saveSlot(4, "FwT3", fwDev, &error));
    }
    {   // Vong U: dau nguyen am Indic Mc/Mn lop 0 mo coi bi
        // chan, sau chu goc van hop le.
        check(juce::String::fromUTF8("tên ô bắt đầu dấu nguyên âm Indic bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("\xe0\xa4\xbe" "Dan"),
                              sampleSnapshot("comb-u", 0), &error));
        check(juce::String::fromUTF8("tên ô dấu Vedic Mc mồ côi sau khoảng trắng bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("Dan \xe1\xb3\xa1" "cuoi"),
                              sampleSnapshot("comb-u2", 0), &error));
        check(juce::String::fromUTF8("tên ô dấu Devanagari Ext Mn mồ côi sau khoảng trắng bị từ chối"),
              !store.saveSlot(4, juce::String::fromUTF8("Dan \xea\xa3\xbf" "cuoi"),
                              sampleSnapshot("comb-u3", 0), &error));
        check(juce::String::fromUTF8("tên ô chữ gốc kèm dấu nguyên âm Indic hợp lệ"),
              store.saveSlot(3, juce::String::fromUTF8("\xe0\xa4\x95\xe0\xa4\xbe"),
                             sampleSnapshot("comb-u4", 0), &error));
    }
    {   // Fix277: khoi phuc/file loi khong ghi de dang dung, duong
        // dan tuong doi neo thu muc du an, ten cham/an giu nguyen.
        // Store rieng sach, khong phu thuoc trang thai cuoi cua store.
        auto fixDir = dir.getChildFile("fix277");
        fixDir.createDirectory();
        ConfigSnapshotStore fixStore(fixDir.getChildFile("configs.json"));
        ConfigSnapshotSession session;
        const bool seeded =
            fixStore.saveSlot(0, "DangDung",
                              sampleSnapshot("fix277-in", 0), &error)
            && session.restore(fixStore, "D:/DuAn/configs.json")
            && ConfigSnapshotStore::slotName(session.current, 0)
                   == "DangDung";
        const auto keptRoot = juce::JSON::toString(session.current);
        // File dang dung bi hong: khoi phuc loi giu nguyen hien tai.
        fixDir.getChildFile("configs.json")
            .replaceWithText("{hong phai json");
        check("config snapshot: khoi phuc loi giu nguyen cau hinh hien tai",
              seeded
                  && !session.restore(fixStore, "D:/DuAn/configs.json")
                  && session.path == "D:/DuAn/configs.json"
                  && juce::JSON::toString(session.current) == keptRoot
                  && ConfigSnapshotStore::slotName(session.current, 0)
                         == "DangDung");
        const auto badFile = fixDir.getChildFile("configs-hong.json");
        badFile.replaceWithText("{hong phai json");
        const auto badBytes = badFile.loadFileAsString();
        ConfigSnapshotStore badStore(badFile);
        check("config snapshot: file loi khong ghi de snapshot dang dung",
              !session.restore(badStore, "D:/DuAn/configs-hong.json")
                  && session.path == "D:/DuAn/configs.json"
                  && juce::JSON::toString(session.current) == keptRoot
                  && badFile.loadFileAsString() == badBytes);
        check("config snapshot: duong dan tuong doi neo theo thu muc du an",
              resolveConfigSnapshotPath("D:/DuAn", "snap/configs.json")
                      == "D:/DuAn/snap/configs.json"
                  && resolveConfigSnapshotPath("D:/DuAn/", "configs.json")
                         == "D:/DuAn/configs.json"
                  && resolveConfigSnapshotPath("D:/DuAn", "E:/Khac/c.json")
                         == "E:/Khac/c.json");
        check("config snapshot: ten file co dau cham giu nguyen",
              resolveConfigSnapshotPath("D:/DuAn", "configs.2026.json")
                      == "D:/DuAn/configs.2026.json"
                  && resolveConfigSnapshotPath("D:/DuAn", "a.b.c")
                         == "D:/DuAn/a.b.c");
        check("config snapshot: ten file an giu nguyen",
              resolveConfigSnapshotPath("D:/DuAn", ".configs.json")
                      == "D:/DuAn/.configs.json"
                  && resolveConfigSnapshotPath("D:/DuAn", ".hidden")
                         == "D:/DuAn/.hidden");
    }
    dir.deleteRecursively();
    log += allOk ? "SELFTEST PASS config-snapshot\n" : "SELFTEST FAIL config-snapshot\n";
    return allOk;
}

} // namespace mn
