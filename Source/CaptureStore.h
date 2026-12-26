#pragma once
#include <JuceHeader.h>
#include "TFEngine.h"
#include <vector>

// Lưu trữ Capture tách khỏi giao diện: trace hiện tại, trace từng engine,
// lịch sử tối đa 32 trace và việc ghi/đọc các trường Capture trong settings.
namespace mn {
class CaptureStore {
public:
    static constexpr int maxHistory = 32;

    TFFrame current;
    TFFrame perEngine[4];
    juce::String meta[4];
    std::vector<TFFrame> history;
    std::vector<juce::String> histMeta;
    std::vector<bool> histVisible;
    bool hasCapture = false;

    void addToHistory(const TFFrame& frame, const juce::String& frameMeta);
    void eraseHistory(int index);
    // Logic chon/an-hien trace tach khoi UI de selftest duoc khong can cua so.
    bool isValidIndex(int index) const { return index >= 0 && index < (int)history.size(); }
    bool toggleVisible(int index);          // false neu index sai
    bool setVisible(int index, bool visible);
    int visibleCount() const;
    void clearAll();

    // Ghi captureMeta/captureMag/.../histMag/... vào object settings.
    void writeTo(juce::DynamicObject& obj) const;
    // Đọc lại từ object settings đã qua kiểm tra schema.
    void readFrom(const juce::var& root);

    // Kiểm tra một bộ 4 chuỗi CSV Mag/Hz/Phase/Coh: rỗng hết (nếu allowEmpty)
    // hoặc cùng số phần tử, số hữu hạn và trong khoảng vật lý của từng đại lượng.
    static bool validateFrameStrings(const juce::String& mag, const juce::String& hz,
                                     const juce::String& phase, const juce::String& coh,
                                     bool allowEmpty, juce::String* error = nullptr);
    static juce::String joinCsv(const std::vector<double>& values, int decimals);
    static std::vector<double> splitCsv(const juce::String& text);
};
}
