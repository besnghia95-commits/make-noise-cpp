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
    // Kich thuoc nut that sau khe reduced(3, rows==2?2:0) trong
    // resized(): nguong nhan phai tinh tren nut, khong phai cell.
    // Vong F cell 118 cho nut 112 < 118 can cho "Spectrum View".
    int buttonWidth = 0;
    int buttonHeight = 0;
    bool shortLabels = false;
    bool tinyLabels = false;
    bool microLabels = false;
    bool nanoLabels = false;
    bool picoLabels = false;
};
// Nut cao hon muc nay chi keo dai vung bam, chu 15 px nam giua o
// khung cao bat thuong; resized() can giua nut trong cell.
inline constexpr int commandButtonMaxHeightPx = 40;
// Vong M: nguong nhan nano/pico dat ten thay so tran trong layout,
// stub/selftest doi chieu cung mot nguon.
inline constexpr int commandNanoLabelWidthPx = 24;
inline constexpr int commandPicoLabelWidthPx = 16;
// Vong N: nguong nhan ngan/tiny/micro + chia 2 hang dat ten thay
// so tran trong layout (khop buttonShort/Tiny/MicroLabelWidthPx
// cua UiTheme.h; doi mot noi phai doi noi kia, stub doi chieu).
inline constexpr int commandShortLabelWidthPx = 118;
inline constexpr int commandTinyLabelWidthPx = 56;
inline constexpr int commandMicroLabelWidthPx = 36;
inline constexpr int commandTwoRowMaxWidthPx = 760;
inline constexpr int commandTwoRowMinHeightPx = 44;
// Bo cuc thuan tuy de stub kiem chung: khung am/0 khong cho cell am,
// nhan ngan khi o nut hep du 1 hay 2 hang (truoc day 2 hang luon
// nhan day du nen "Capture All" bi cat o cua so hep).
inline CommandBarLayout commandBarLayout(int width, int height) {
    CommandBarLayout out;
    const int w = std::max(0, width - 8);
    const int h = std::max(0, height - 8);
    // Chieu cao <44 px ma chia 2 hang thi o <18 px, chu bi cat doc;
    // giu 1 hang + nhan sieu ngan con doc duoc hon.
    out.rows = (width < commandTwoRowMaxWidthPx
                && height >= commandTwoRowMinHeightPx) ? 2 : 1;
    out.columns = out.rows == 2 ? 5 : cmdButtonCount;
    out.cellWidth = out.columns > 0 ? w / out.columns : 0;
    out.cellHeight = out.rows > 0 ? h / out.rows : 0;
    out.buttonWidth = std::max(0, out.cellWidth - 6);
    out.buttonHeight = std::min(commandButtonMaxHeightPx,
                                std::max(0, out.cellHeight
                                                - (out.rows == 2 ? 4 : 0)));
    out.shortLabels = out.buttonWidth < commandShortLabelWidthPx;
    out.tinyLabels = out.buttonWidth < commandTinyLabelWidthPx;
    out.microLabels = out.buttonWidth < commandMicroLabelWidthPx;
    // Nut <24 px: micro 3 ky tu font 10 van cat; nano toi da 2 ky
    // tu phan biet tung nut (vong L), tooltip giu ten day du.
    out.nanoLabels = out.buttonWidth < commandNanoLabelWidthPx;
    // Vong J: nut <16 px nano "Cap"/"Rst"/"Clr" font 10 van cat
    // (3 ky tu can ~18 px); pico 1 ky tu phan biet tung nut
    // (vong K: D/C/A/R/S/T/X/+/-/O), tooltip giu ten day du.
    out.picoLabels = out.buttonWidth < commandPicoLabelWidthPx;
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
