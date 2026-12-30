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
    // dich khong bi ghi do dang).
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

// Tu kiem tra tren thu muc tam: luu/nop 2 slot doc lap, slot trong,
// file hong bao corrupt + giu .corrupt.json, snapshot sai bi tu choi.
bool configSnapshotSelfTest(juce::String& log);

} // namespace mn
