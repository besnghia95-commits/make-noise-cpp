#pragma once
#include <JuceHeader.h>
#include <array>
#include <functional>
#include <vector>

// Dựng menu File/Config/Options/View/Command/Window/Help tách khỏi
// MainComponent (run102). MenuBuilder chỉ dựng PopupMenu từ MenuState
// (ảnh chụp trạng thái lúc mở menu) và trả id mục chọn qua callback;
// xử lý id vẫn ở MainComponent::handleMenuId. Chỉ mục chạy thật, mục
// đang chọn có tick; không đổi id/hành vi menu cũ.
// Hợp đồng validate (vòng B, B-M05): which chỉ nhận 0..6 (0 File,
// 1 Config, 2 Options, 3 View, 4 Command, 5 Window, 6 Help); which
// ngoài miền trả menu rỗng và showMenu không hiện, không gọi callback,
// không rơi vào Help. Id phải > 0, không trùng trong một lần dựng,
// tên mục rỗng/toàn khoảng trắng bị bỏ (không mục giả); danh sách động
// bị chặn đúng miền handler Main (Oct 130-134, Weighting 140-144,
// FFT 150-153, tab 340-348) nên id không tràn sang nhóm khác.
// Disabled thật (vòng E/F): Capture/Delay Finder/Polarity cần TF engine
// ĐANG CHẠY (tfRunning), Capture All cần ít nhất một engine đang chạy,
// Reset Avg/Peak Hold cần engine đã khai, dB lệch cần TF engine đã khai
// (offset áp trace TF sống, không cần capture), Auto PEQ/Giao Thoa/
// SubMap cần trace TF (hasTfTrace), File trace chọn cần hasSelectedTrace;
// Duplicate/Delete/Move Tab cần activeTab hợp lệ (handler Main truy cập
// tabs[activeTab] không kiểm); khung TF cuối cùng đang hiện bị khóa
// (handler từ chối tắt khung cuối). Bốn trường vòng F mặc định true để
// Main chưa nạp giữ hành vi vòng E; Main khi gộp PHẢI nạp thật:
// specRunning/tfRunning = có thẻ tương ứng đang chạy && meters.running,
// hasSelectedTrace = captureIdxBox chọn trong history,
// hasTfTrace = có capture loại TF. Nhãn tiếng Việt
// có dấu, giữ thuật ngữ Spectrum/TF/SPL/FFT/Weighting/Capture.
// Trường chết backend/gen/engineCount/tfEnabled/pinkOn/traceVisible/
// tabNamesCount đã gỡ: Main khi gộp phải bỏ các dòng nạp tương ứng
// (MainComponent-396d9f35.cpp dòng 4064-4065, 4069, 4072 phần
// engineCount, 4074-4075); giữ nguyên các dòng nạp còn lại.
namespace mn::ui {
// which: hằng số thay số ma thuật ở Main (menuButtons[which]).
enum MenuWhich { kMenuFile=0, kMenuConfig=1, kMenuOptions=2, kMenuView=3,
                 kMenuCommand=4, kMenuWindow=5, kMenuHelp=6, kMenuCount=7 };
struct MenuState {
    std::vector<juce::String> octItems, weightItems, fftItems;
    int octId = 1, weightId = 1, fftId = 1;
    int mode = 0;   // mode: 0 Real Time, 1 Impulse, 2 SPL; ngoài miền: không tick
    int specEngineCount = 1, tfEngineCount = 1, tabCount = 1;
    bool showData = true, showCtrl = true, showTab = true, showCommand = true;
    bool tfView = false, showMeters = true, lightSkin = false;
    bool readoutSpl = false, peakHoldOn = true;
    bool hasTrace=false, showArchived=false, showSpectro=false;
    bool specRunning=true, tfRunning=true;      // vòng F, Main nạp thật
    bool hasSelectedTrace=true, hasTfTrace=true; // vòng F, Main nạp thật
    bool tfSlot[3]{true,true,true}; juce::StringArray tabNames; int activeTab=0;
    std::array<bool, 9> presetValid{};
};
juce::PopupMenu buildMenu(int which, const MenuState& st);
// Tự kiểm tra dựng menu (id trùng/tick/disabled/running/trace chọn/
// khung TF cuối/tab rỗng-trùng/which sai/nhãn Việt/phím tắt).
bool menuBuilderSelfTest(juce::String& log);
void showMenu(int which, juce::Component* target, const MenuState& st,
              std::function<void(int)> onId);
} // namespace mn::ui
