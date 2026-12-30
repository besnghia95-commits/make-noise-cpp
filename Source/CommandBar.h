#pragma once
#include <JuceHeader.h>
#include <algorithm>
// Command Bar 10 nut chuan Suite, tach khoi MainComponent (run98).
// MainComponent chi gan onClick; bo cuc/ten/tooltip/skin nam tai day.
// Khoi tao skin TOI (applySkin(false) trong constructor); Main goi
// applySkin(lightSkin) sau khi dung de dong bo skin hien tai.
namespace mn::ui {
// B-M11: enum thay magic index buttons[0..9]; thu tu khop mang ten
// trong CommandBar.cpp va handler MainComponent, doi thu tu phai
// doi ca ba noi (selftest doi thu tu nut trong ctrlRepaintSelfTest
// khong phu thuoc thu tu nay).
enum CommandButton : int {
    cmdDataBar = 0, cmdCapture, cmdCaptureAll, cmdResetAvg,
    cmdSpectrumView, cmdTfView, cmdClearAllDb, cmdDbUp, cmdDbDown,
    cmdCtrlBar, cmdButtonCount
};
struct CommandBarLayout {
    int rows = 1;
    int columns = cmdButtonCount;
    int cellWidth = 0;
    int cellHeight = 0;
    bool shortLabels = false;
    bool tinyLabels = false;
};
// Bo cuc thuan tuy de stub kiem chung: khung am/0 khong cho cell am,
// nhan ngan khi o nut hep du 1 hay 2 hang (truoc day 2 hang luon
// nhan day du nen "Capture All" bi cat o cua so hep).
inline CommandBarLayout commandBarLayout(int width, int height) {
    CommandBarLayout out;
    const int w = std::max(0, width - 8);
    const int h = std::max(0, height - 8);
    // Chieu cao <44 px ma chia 2 hang thi o <18 px, chu bi cat doc;
    // giu 1 hang + nhan sieu ngan con doc duoc hon.
    out.rows = (width < 760 && height >= 44) ? 2 : 1;
    out.columns = out.rows == 2 ? 5 : cmdButtonCount;
    out.cellWidth = out.columns > 0 ? w / out.columns : 0;
    out.cellHeight = out.rows > 0 ? h / out.rows : 0;
    out.shortLabels = out.cellWidth < 118;
    out.tinyLabels = out.cellWidth < 56;
    return out;
}
class CommandBar final : public juce::Component {
public:
    CommandBar();
    void resized() override;
    void applySkin(bool light);
    bool isLightSkin() const { return lightSkin; }
    juce::TextButton buttons[cmdButtonCount];
private:
    bool lightSkin = false; // skin khoi tao: toi
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CommandBar)
};
} // namespace mn::ui
