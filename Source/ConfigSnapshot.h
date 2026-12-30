#pragma once
#include <JuceHeader.h>

// Manage Configurations: 9 o snapshot toan bo (thiet bi/engine/tab/
// Generator/SPL/skin) luu rieng configs.json trong thu muc du lieu
// chuan "Make Noise" (cung settings.json/autosave/runtime.log cua
// Main), khong chen vao schema settings chat che (SettingsStore dem
// dung so truong). Ban cu tung luu o "MakeNoise/configs.json":
// defaultFile() sao chep nguyen byte sang cho moi khi cho moi chua
// co file, KHONG xoa/dich ban cu; ca hai cung co thi ban moi thang,
// ban cu giu nguyen khong dung toi.
// File hong: khong ghi de mu, bao loi; luu qua file tam duy nhat +
// flush xuong dia (FlushFileBuffers tren Windows) + thay file nguyen
// tu (MoveFileEx REPLACE_EXISTING|WRITE_THROUGH) + doc lai kiem tra.
// Vong F: khoa lien tien trinh khi luu/di tru (hai instance khong
// ghi de mat o cua nhau), di tru mang theo .bak/corrupt cu khi dich
// chua co (khong ghi de), nap co tran 4 MiB + BOM UTF-8/UTF-16.
// Vong G: doc co tran that su tung doan + UTF-8/UTF-16 chat (surrogate
// le/overlong bao corrupt), sao chep co tran 64 MiB, POSIX ghi fsync/
// thay no-replace bang link/flush thu muc, rollback dung nguyen byte
// goc ke ca ban hong, di tru ban phu ke ca dich da co/file chinh cu
// da mat, don tmp mo coi qua 1 ngay duoi khoa.
// Vong H: ghi tmp loi that khong thu mu/de tmp do dang (trung ten moi
// thu lai), link no-replace thanh cong khong bao loi oan vi unlink,
// don ca tmp corrupt/corrupt-<thoi gian>, codepoint astral khong bi
// cat 16-bit tren Windows, so ban corrupt nguyen byte + timestamped
// khong ghi de, doc phat hien file bi cat ngan giua luc doc, mac
// dinh chi di tru khi thieu file/ban phu that.
// Vong I: quet hinh dang JSON truoc parse (long >64/thua du lieu sau
// object bao corrupt, khong tran stack/khong nuot rac), ghi qua
// symlink vao dich that khong pha link, doc POSIX chi file thuong
// (FIFO khong treo), ban phu di tru loi thi canh bao qua error du
// file chinh xong, ky tu C1/bidi/BOM giua chuoi bi tu choi, legacy
// ASIO tien to hoa chuan hoa + InNCal rong giu nen.
// Vong J: giai chuoi symlink file + thu muc cha, sao .bak/corrupt
// qua symlink ghi dich link, dich FIFO/thiet bi bi tu choi khong
// thay node, doc POSIX mo fd O_NONBLOCK+fstat chong khe thay FIFO,
// khoa .lock khong theo symlink, ten tmp/.bak/corrupt cat theo
// byte khong vuot tran 255, di tru khoa ca ban cu + mang corrupt
// timestamped + canh bao ban phu tich luy, lan chay dau khong co
// ban cu thi khong khoa/quet tmp moi lan mo.
// Vong K: giai symlink moi thu muc to tien, .bak/corrupt alias tro
// ve chinh dich khong tinh la ban sao luu doc lap, ten .lock cat
// byte khong vuot tran 255, zero-width/U+2028/U+2029/U+2060 bi tu
// choi nhu C1/bidi, ten o tho khong lo chan truoc trim, cfg legacy
// chi giu khoa that su doc.
// Vong L: .bak/corrupt hardlink ve dich cung khong tinh ban sao doc
// lap (file index/inode), duong dan .. / . chuan hoa khi so/khoa,
// ten o/truong la/gia tri cfg legacy khong lo chan truoc trim/quet,
// quet thu muc don tmp/di tru co tran, nguon copy non-regular bi
// tu choi truoc khi doc.
// Vong M: format vo hinh con sot (U+00AD/U+061C/U+180E/U+206A..
// U+206F/U+FFF9..U+FFFB) bi tu choi, ten truong la chua dieu khien
// khong in nguyen vao loi, chuoi symlink giai toi 40 nac kem chan
// vong lap, file index/inode 0 khong tinh danh tinh, khoa duong
// UNC/drive-relative/dau cham-trang cuoi Windows chuan hoa dung,
// quet corrupt/tmp theo mau rieng khong bi file la che khoi tran,
// luu nap dung dich da khoa/giai link.
// Vong N: format vo hinh mien Main M + variation selector bi tu
// choi nhu AudioTypes/Menu N, ten o toan khoang trang Unicode
// coi rong va trung ten so tren ban chuan hoa khoang trang, so
// cfg legacy dan tu tai lieu (dau tru/gach noi/NBSP/format) parse
// dung, ten truong la cat loi khong dut cap surrogate astral.
// Vong O: format mien Menu/Capture O (Hangul filler U+115F/U+1160,
// object replacement/specials/noncharacter moi mat phang, Mongolian
// VS, U+2065) bi tu choi, khoa trung ten gom khoang trang lien tiep
// dung chung validate/load + ten bat dau dau to hop bi chan, so
// legacy bo format astral, gia tri/Driver legacy chuan hoa khoang
// trang Unicode, sao chep .bak/corrupt/di tru theo doan bo tran
// 64 MiB RAM, ban corrupt da mang khong tinh tran 128, tran quet
// tmp dem file duy nhat, thanh phan duong dan toan cham/trang
// Windows bo khoi khoa.
// Vong P: toan tu vo hinh U+2061..U+2064 bi tu choi/bo khoi so
// legacy nhu Menu P, dau to hop mo coi sau khoang trang trong ten
// o bi chan, khoa trung ten phan ra chuan Latin/tieng Viet
// (precomposed trung decomposed), tran quet tmp/corrupt chi dem
// file cua minh khong bi file la khop mau rong (* / ? trong ten)
// an tran.
// Vong Q: format Cf con sot Menu Q (U+0600..U+0605/U+06DD/U+070F/
// U+0890..U+0891/U+08E2/U+110BD/U+110CD/U+13430..U+1343F) bi tu
// choi/bo khoi so legacy, khoa trung ten phan ra de quy chuan
// Latin/Greek/Cyrillic, JSON trung khoa/escape hong/NUL/surrogate
// le bi bao corrupt truoc parse, ban corrupt lon so trung bang
// streaming va rollback tu ban sao corrupt khi byte goc qua tran
// doc vao RAM.
// Vong R: khoa trung ten phan ra chuan toan BMP (1.486 muc gom
// Arabic/Indic/Tibetan/kana/Hebrew/CJK tuong thich BMP/Ohm/
// Kelvin/Angstrom) + am tiet Hangul phan ra thuat toan thanh jamo
// (dong bo Menu R), dau Hebrew/Arabic/Indic/Tibetan/kana mo coi
// bi chan, surrogate le/qua U+10FFFF trong ten/id bi tu choi va
// bo khoi so legacy. Chi con phan ra astral (7 muc CJK tuong
// thich phan astral) giu nguyen codepoint.
// Vong S: fullwidth U+FF01..U+FF5E chuan hoa ASCII o khoa trung
// ten o + khoa/dau bang/gia tri cfg legacy (Driver/id/friendly/
// Cal), dau accent Hebrew U+0591..U+05AF + Arabic U+0610..U+061A
// mo coi bi chan va sap xep lop ket hop chuan, dau to hop bo
// khoi so legacy nhu format vo hinh.
// Vong T: dau Arabic Extended U+0898..U+089F/U+08CA..U+08FF
// (tru U+08E2 format) + stress Indic U+0951..U+0954/U+09FE/
// U+0A51/U+0B55/Vedic/Devanagari Ext mo coi bi chan, sap xep
// lop ket hop chuan (dau lop 0 khong vuot starter), so legacy
// bo qua; id/friendly/deviceId fullwidth tho trong snapshot
// validate truc tiep bi tu choi nhu cfg WASAPI/WinMM S.
// Vong U: dau nguyen am Indic Mc/Mn lop ket hop 0 (181
// codepoint khoi Indic + U+1CE1/U+1CF7/U+A8FF) mo coi dau
// ten/sau khoang trang bi chan, sau chu goc giu nguyen, la
// starter trong khoa trung ten, so legacy bo qua.
namespace mn {

class ConfigSnapshotStore {
public:
    static constexpr int schemaVersion = 1;
    static constexpr int slotCount = 9;

    explicit ConfigSnapshotStore(juce::File file = defaultFile());
    static juce::File defaultFile();
    // Sao chep configs.json cu (thu muc "MakeNoise") sang dich moi
    // ("Make Noise") chi khi dich chua co va nguon co that: ghi tam
    // + flush + thay nguyen tu + doc lai so byte, nguon giu nguyen.
    // Tra true khi dich da co san hoac sao chep thanh cong; false
    // khi khong co nguon de sao hoac sao chep loi (error ghi ly do,
    // dich khong bi ghi do dang). True kem error khac rong = file
    // chinh xong nhung ban phu .bak/corrupt cu chua mang duoc.
    static bool migrateLegacyConfigsFile(const juce::File& dest,
                                         const juce::File& legacy,
                                         juce::String* error = nullptr);
    juce::File file() const { return file_; }

    // Doc toan bo: root hop le hoac root rong (chua co file). corrupt=true
    // khi file co nhung hong/khong dung schema; error ghi ly do tieng Viet.
    struct Document {
        juce::var root;
        bool exists = false;
        bool corrupt = false;
        juce::String error;
    };
    Document load() const;
    static bool validate(const juce::var& root, juce::String* error = nullptr);
    static juce::var emptyRoot();
    // Slot i (0..8): tra snapshot object hoac var rong neu chua luu.
    static juce::var slotSnapshot(const juce::var& root, int slot);
    static juce::String slotName(const juce::var& root, int slot);
    // Luu snapshot vao slot, giu 8 slot con lai. File cu hong thi sao luu
    // thanh configs.corrupt.json truoc khi ghi ban moi.
    // Nap cau hinh I-O txt v0630 (NghiaRTA-cfg-*.txt) de len snapshot
    // nen Main dang co: chi doi nhom device (id/friendly/ASIO/Driver/
    // Cal), truong thieu/sai bo qua, khong tu Run/phat. Snapshot nen
    // phai hop le; ket qua validate lai truoc khi tra.
    static bool importLegacyCfgV0630(const juce::var& baseSnapshot,
                                     const juce::String& cfgText,
                                     juce::var& outSnapshot,
                                     juce::String* error = nullptr);
    bool saveSlot(int slot, const juce::String& name,
                  const juce::var& snapshot, juce::String* error = nullptr) const;

private:
    juce::File file_;
};


// Fix277 config-snapshot: duong dan snapshot tuong doi neo theo thu
// muc du an (khong theo CWD), ten file co dau cham/file an giu
// nguyen tung ky tu (khong thay/cat phan mo rong, khong tu them
// duoi). Khoi phuc tu file loi giu nguyen cau hinh dang dung va
// duong dan dang dung, khong ghi de snapshot dang dung.
juce::String resolveConfigSnapshotPath(const juce::String& projectDir,
                                       const juce::String& userPath);
struct ConfigSnapshotSession {
    juce::var current;   // root dang dung
    juce::String path;   // duong dan snapshot dang dung
    // Nap/khoi phuc: file hong (corrupt) tra false va giu nguyen
    // current+path; chi file hop le moi thay ca hai cung luc.
    bool restore(const ConfigSnapshotStore& store,
                 const juce::String& newPath);
};

// Tu kiem tra tren thu muc tam: luu/nop 2 slot doc lap, slot trong,
// file hong bao corrupt + giu .corrupt.json, snapshot sai bi tu choi.
bool configSnapshotSelfTest(juce::String& log);

} // namespace mn
