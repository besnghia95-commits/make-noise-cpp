#pragma once
#include <JuceHeader.h>

// Manage Configurations: 9 o snapshot toan bo (thiet bi/engine/tab/
// Generator/SPL/skin) luu rieng configs.json canh settings.json, khong
// chen vao schema settings chat che (SettingsStore dem dung so truong).
// File hong: khong ghi de mu, bao loi; luu qua file tam + kiem tra lai.
namespace mn {

class ConfigSnapshotStore {
public:
    static constexpr int schemaVersion = 1;
    static constexpr int slotCount = 9;

    explicit ConfigSnapshotStore(juce::File file = defaultFile());
    static juce::File defaultFile();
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
    bool saveSlot(int slot, const juce::String& name,
                  const juce::var& snapshot, juce::String* error = nullptr) const;

private:
    juce::File file_;
};

// Tu kiem tra tren thu muc tam: luu/nop 2 slot doc lap, slot trong,
// file hong bao corrupt + giu .corrupt.json, snapshot sai bi tu choi.
bool configSnapshotSelfTest(juce::String& log);

} // namespace mn
