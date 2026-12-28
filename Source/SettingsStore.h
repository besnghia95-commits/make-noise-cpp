#pragma once
#include <JuceHeader.h>

// Lưu/nạp settings tách khỏi giao diện.
// Quy tắc an toàn file:
// - Chỉ nạp khi schema đầy đủ đúng từng trường và khoảng giá trị.
// - settings.json hỏng/thiếu thì nạp settings.bak.json nếu bản dự phòng tốt.
// - Cả hai hỏng thì báo corrupt, dùng mặc định; lần lưu sau sao lưu file hỏng
//   thành .corrupt.json trước khi ghi, không ghi đè mất dấu vết.
// - Khi lưu, chỉ sao chép settings hiện tại sang .bak nếu nó còn hợp lệ,
//   nên một file hỏng không bao giờ ghi đè lên bản dự phòng tốt.
// - Mọi copy/move đều kiểm kết quả và đọc lại đối chiếu nội dung; ghi qua
//   file tạm tên duy nhất (không cố định, tránh race giữa hai lần lưu),
//   kiểm tra lại schema rồi mới thay file chính, ghi xong đọc lại verify.
// - Bất kỳ bước nào lỗi thì trả false kèm lý do, bản tốt hiện có giữ nguyên
//   (rollback nếu verify sau ghi hỏng). Root không hợp lệ thì từ chối lưu.
namespace mn {

struct SettingsDocument {
    juce::var root;
    bool exists = false;     // có settings.json hoặc settings.bak.json trên đĩa
    bool usedBackup = false; // đã nạp từ settings.bak.json
    bool corrupt = false;    // cả settings lẫn .bak đều không dùng được
    bool migrated = false;   // settings cũ thiếu trường: đã điền mặc định, giữ dữ liệu cũ
    juce::String error;      // lý do hỏng (tiếng Việt) nếu có
};

class SettingsStore {
public:
    static constexpr int schemaVersion = 1;

    explicit SettingsStore(juce::File file = defaultFile());
    static juce::File defaultFile();
    juce::File file() const { return file_; }
    juce::File backupFile() const { return file_.getSiblingFile("settings.bak.json"); }

    static bool validate(const juce::var& root, juce::String* error = nullptr);
    // Chuyển đổi settings cũ (thiếu schemaVersion/trường UI-preset-tab mới):
    // điền mặc định cho trường thiếu, giữ nguyên mọi giá trị đã có; trường lạ
    // hoặc giá trị sai khoảng vẫn bị từ chối. Trả false nếu không chuyển được.
    static bool migrateLegacy(const juce::var& root, juce::var& out, juce::String* error = nullptr);
    SettingsDocument load() const;
    // preserveCorrupt: sao lưu file hỏng thành .corrupt.json trước khi ghi.
    // error (nếu truyền): lý do tiếng Việt khi trả false.
    bool save(const juce::var& root, bool preserveCorrupt,
              juce::String* error = nullptr) const;

private:
    juce::File file_;
};

// Tự kiểm tra trên thư mục tạm: settings tốt, thiếu/hỏng settings + .bak tốt,
// cả hai hỏng, không ghi đè .bak tốt, từ chối root sai schema, mô phỏng
// copy/move lỗi (đích là thư mục, thư mục cha là file) không mất bản tốt.
// Trả về true nếu mọi trường hợp đều đúng; log ghi từng trường hợp.
bool settingsSelfTest(juce::String& log);

} // namespace mn
