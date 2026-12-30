#pragma once
#include <JuceHeader.h>
#include "TFEngine.h"
#include <vector>
#include <limits>

// Lưu trữ Capture tách khỏi giao diện: trace hiện tại, trace từng engine,
// lịch sử tối đa 32 trace và việc ghi/đọc các trường Capture trong settings.
// Nguyen 2026-12-28: Capture Spectrum va Capture TF la hai loai rieng —
// chup o Spectrum chi hien tren RTA, chup o TF chi hien tren TF View,
// khong chong len nhau. Moi capture co mau rieng + offset dB rieng.
namespace mn {
class CaptureStore {
public:
    static constexpr int maxHistory = 32;
    enum Kind { kindSpectrum = 0, kindTF = 1 };
    static constexpr int numColours = 8;
    // Bang mau capture: khac cot RTA live xanh #009B05 va duong TF live
    // (lime/cam/magenta/trang, Phase cyan) de phan biet dong bang/live.
    static juce::Colour captureColour(int colourIndex);
    static juce::String captureColourName(int colourIndex);
    static juce::String kindLabel(int kind); // "[Spectrum]" / "[TF]"

    TFFrame current;
    TFFrame perEngine[4];
    juce::String meta[4];
    std::vector<TFFrame> history;
    std::vector<juce::String> histMeta;
    std::vector<bool> histVisible;
    std::vector<int> histKind;      // Kind tung capture, song song history
    std::vector<int> histColour;    // 0..numColours-1
    std::vector<double> histOffset; // lech dB rieng tung capture
    std::vector<double> histDelayMs; // Delay luc chup (TF); NaN = khong biet/file cu
    std::vector<juce::String> histStamp; // 'yyyy-MM-dd HH:mm:ss' luc chup; rong = file cu
    bool hasCapture = false;
    // So trace/engine hong bi bo qua o readFrom gan nhat (0 = sach).
    int lastReadSkipped = 0;

    // colourIndex < 0: tu chon mau ke tiep chua dung nhieu nhat.
    // false: frame toan NaN/Hz hong bi chan, khong vao lich su.
    // Inf trong Mag/Phase/Coh bi doi thanh NaN (khoang trong).
    bool addToHistory(const TFFrame& frame, const juce::String& frameMeta,
                      int kind = kindTF, int colourIndex = -1,
                      double delayMs = std::numeric_limits<double>::quiet_NaN(),
                      const juce::String& stamp = {});
    void eraseHistory(int index);
    // Logic chon/an-hien trace tach khoi UI de selftest duoc khong can cua so.
    bool isValidIndex(int index) const { return index >= 0 && index < (int)history.size(); }
    bool toggleVisible(int index);          // false neu index sai
    bool setVisible(int index, bool visible);
    int visibleCount() const;
    void clearAll();

    int kindAt(int index) const;            // mac dinh TF cho du lieu cu
    int colourAt(int index) const;
    double offsetAt(int index) const;
    bool setOffset(int index, double offsetDb); // kep -60..60, false neu index sai
    // Capture co duoc ve o view nay khong: Spectrum View chi kindSpectrum,
    // TF View chi kindTF. Day la cho loc chong chong cheo Spectrum/TF.
    bool shownInView(int index, bool tfView) const;
    std::vector<int> indicesForView(bool tfView) const;
    int countKind(int kind) const;
    // Dong bo do dai cac mang song song (du lieu cu thieu truong -> mac dinh).
    void syncParallel();

    // Ghi captureMeta/captureMag/.../histMag/.../histKind/... vào object settings.
    void writeTo(juce::DynamicObject& obj) const;
    // Đọc lại từ object settings đã qua kiểm tra schema.
    void readFrom(const juce::var& root);

    // Phiên .szs đúng định dạng PowerShell v0630:
    // Trace;FrequencyHz;LevelDb;Color;PhaseDeg;CoherencePct;TfMag;DelayMs;Stamp
    // Điểm Magnitude NaN (khoảng trống Sweep) ghi LevelDb rỗng để nạp lại
    // không cắt điểm/dịch lưới Hz. Offset/ẩn chỉ ghi thêm 2 trường cuối
    // OffsetDb;Visible khi khác mặc định, file thường giữ nguyên dạng cũ.
    // Nạp lỗi/không trace hợp lệ thì giữ nguyên history hiện tại.
    juce::String serializeSessionSzs() const;
    bool parseSessionSzs(const juce::String& text,
                         juce::String* error = nullptr);
    // Lưu phiên atomic durable (chuỗi symlink/mọi thư mục tổ
    // tiên link ghi vào đích thật, link còn nguyên, .bak cạnh
    // đích thật, đích/.bak không phải file thường hoặc .bak
    // hardlink trùng đích bị từ chối): khóa liên
    // tiến trình theo đường dẫn đích chuẩn hoá (..///. cùng khóa,
    // Windows bỏ chấm/trắng cuối thành phần, C: khác C:/)
    // (named mutex hash đôi/flock, chờ 5 giây), validate cấu trúc +
    // snapshot nạp lại đủ trace/điểm/tên/stamp/Mag/Hz/Phase/Coh/
    // loại/màu/offset/ẩn/Delay và ≤64 MB, tmp duy nhất CREATE_NEW/
    // O_EXCL (trùng tên mới thử tên khác, lỗi đĩa dừng ngay) ghi +
    // flush/fsync, .bak nguyên tử đọc lại so byte, thay đích
    // MoveFileExW WRITE_THROUGH/rename (không khoảng trống mất
    // file), đọc lại đích so byte đúng kích thước ban đầu. Phiên
    // rỗng (header) nạp lại thành Data Bar rỗng. load: đọc fd
    // trần 64 MB chỉ file thường (POSIX O_NONBLOCK+fstat), UTF-8
    // chặt/UTF-16 BOM ghép
    // surrogate (C1/zero-width/tách dòng/bidi/BOM/format vô hình
    // kể cả tag/shorthand/variation selector/noncharacter trên
    // U+FFFF/Mongolian VS/U+2065/specials U+FFF0-U+FFF8/toán tử
    // vô hình U+2061-U+2064/format Cf còn sót U+0600-U+0605/
    // U+06DD/U+070F/U+0890-U+0891/U+08E2/U+110BD/U+110CD/
    // U+13430-U+1343F/surrogate lẻ giữa chuỗi bị chặn (cặp
    // surrogate hợp lệ ghép thành ký tự thật vẫn nạp); tên/stamp khoảng trắng Unicode chuẩn hoá
    // thành trắng thường, dấu tổ hợp mồ côi thành trắng, tiếng
    // Việt phân rã giữ, cắt trần không tách cụm chữ+dấu), mất
    // file chính thì khôi phục .bak có cảnh báo (không leo thang
    // .bak.bak), file chính hỏng thì báo lỗi không tự nạp .bak.
    bool saveSessionSzsAtomic(const juce::File& file,
                              juce::String* error = nullptr) const;
    bool loadSessionSzsFile(const juce::File& file,
                            juce::String* error = nullptr);
    // Một trace .trf (TF) / .srf (Spectrum): cùng hàng .szs của đúng một
    // trace; nạp thì THÊM vào history (đầy 32 đẩy trace cũ nhất, có
    // cảnh báo), sai loại/nhiều trace/lỗi giữ nguyên history.
    // Tương thích định dạng hãng chưa chứng minh, chỉ tự mở lại bản này.
    juce::String serializeTraceFile(int index) const;
    bool parseTraceFile(const juce::String& text, int expectedKind,
                        juce::String* error = nullptr);
    // CSV trace đúng dạng Main export: "# tên" + Hz,Magnitude_dB,
    // Phase_deg,Coherence; NaN/Mag ngoài dải ghi ô rỗng giữ điểm.
    // Nạp thêm từng khối trace, nhận cả CSV Excel vi-VN (';' ngoài
    // ngoặc kép + thập phân phẩy/nhóm nghìn 1.000,5, trường ngoặc
    // kép chứa dấu phân cách/"" thoát, dấu trừ/khoảng trắng
    // Unicode trong số; ';' trong ngoặc của CSV dấu phẩy không
    // đổi loại), khối quá 32 bỏ cả dữ liệu không gộp vào khối
    // cuối, header cột (kể cả bọc ngoặc kép Excel/đệm khoảng
    // trắng Unicode) sau dữ liệu mở khối mới không tên.
    juce::String serializeTraceCsv(int index) const;
    bool parseTraceCsv(const juce::String& text, int kind,
                       juce::String* error = nullptr);

    // Kiểm tra một bộ 4 chuỗi CSV Mag/Hz/Phase/Coh: rỗng hết (nếu allowEmpty)
    // hoặc cùng số phần tử, số hữu hạn và trong khoảng vật lý của từng đại lượng.
    static bool validateFrameStrings(const juce::String& mag, const juce::String& hz,
                                     const juce::String& phase, const juce::String& coh,
                                     bool allowEmpty, juce::String* error = nullptr);
    static juce::String joinCsv(const std::vector<double>& values, int decimals);
    static std::vector<double> splitCsv(const juce::String& text);
};
// Selftest Capture Spectrum/TF: dong bang khong doi theo live, loc theo
// view, an/hien/xoa, offset, luu-nap round-trip giu loai/mau/offset.
// Vong S: dau to hop Hebrew/Arabic/Indic/Tibetan/kana mo coi sach
// ten/so, fullwidth U+FF01-U+FF5E chuan hoa ASCII o ten/so/header/
// dau phan cach CSV + .szs. Vong T: dau accent Hebrew
// U+0591-U+05AF + Arabic U+0610-U+061A, vong U: dau Arabic
// Extended/Indic stress cung mien dau to hop (mo coi sach
// ten/stamp, sau chu goc giu, cat tran khong tach cum, trong
// so CSV/.szs bo qua).
bool captureKindSelfTest(juce::String& log);
}
