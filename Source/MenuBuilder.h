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
// Disabled thật (vòng E/F/G/H/I/J/L/M/N/O/P/Q/R/S): Capture All cần engine CỦA VIEW
// đang xem đang chạy (handler chụp theo view); Capture đơn/Delay
// Finder/Polarity handler dùng engine ĐANG CHỌN nên khi Main nạp
// selEngineIdx (>=0) còn cần engine chọn nằm trong số đã khai của
// view/TF, Capture đơn còn cần thẻ ĐÚNG VIEW đang chạy
// (TF: selEngineRunning; Spectrum: selSpecRunning, Main nạp),
// Delay cần thẻ TF chọn đang chạy, Delay/Polarity cần TF đang chạy
// (tfRunning), Đặt lại trung bình phổ/Peak Hold cần Spectrum đã khai
// (handler chỉ phổ), Xóa Peak handler reset engine đang chọn nên
// còn cần chọn trong Spectrum đã khai, Giao Thoa/
// SubMap luôn mở (chống hú live/mô hình nhập tay không cần Capture TF), dB +/- cần trace
// chọn khớp loại view (selectedTraceMatchesView, Main nạp) HOẶC TF
// đang chọn đã khai, Xóa mọi lệch cần TF đã khai HOẶC trace đang
// chọn (handler xóa mọi offset + capture chọn; riêng Xóa lệch TF
// cần TF đang chọn đã khai), Xuất mọi trace
// chỉ cần hasTrace, Auto PEQ cần trace TF (hasTfTrace), Giao Thoa/
// SubMap luôn mở, File trace chọn cần hasSelectedTrace;
// Tab mới/Duplicate/Delete/Move Tab cần activeTab hợp lệ (handler Main
// truy cập tabs[activeTab] không kiểm, kể cả Tab mới); tab thứ 10+
// hiện dòng disabled báo còn tab ngoài menu (handler chỉ 340-348),
// thiếu tên tab vẫn hiện nhãn dự phòng theo tabCount; khung TF cuối
// cùng đang hiện bị khóa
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
    // Vòng L: engine đang chọn (tfSelBox-1, Main kế nạp kẹp 0..3).
    // -1 = Main chưa nạp: gate Capture đơn/Delay/Polarity giữ hành vi
    // cũ theo engine bất kỳ đang chạy. >=0: Capture đơn chụp đúng
    // engine chọn của view, Delay/Polarity handler dùng engine chọn
    // nên chọn ngoài số TF đã khai thì khóa dù TF khác đang chạy;
    // Capture All vẫn theo engine bất kỳ của view đang chạy.
    int selEngineIdx=-1;
    // Vòng M: thẻ engine đang chọn có đang chạy thật không (Main kế
    // nạp cardRunning[sel] && enabled TF && meters.running). Mặc
    // định true giữ gate vòng L tới khi Main nạp; khóa Capture
    // đơn/Delay khi false (vòng N: kể cả selEngineIdx còn -1, vì
    // false là thông tin thẻ chọn dừng thật), Capture All/Polarity
    // giữ mở.
    bool selEngineRunning=true;
    // Vòng O: thẻ Spectrum đang chọn (cùng chỉ số selEngineIdx) có
    // đang chạy thật không (Main kế nạp specCardRunning[sel] &&
    // meters.running). Capture đơn ở Spectrum View chụp Spectrum
    // engine chọn, không phải TF card cùng chỉ số, nên gate theo
    // trường này; mặc định true giữ gate vòng N tới khi Main nạp.
    bool selSpecRunning=true;
    // Vòng M: trace đang chọn có khớp loại view đang xem không
    // (Main kế nạp kindAt(sel)==(tfView?kindTF:kindSpectrum)).
    // Mặc định true giữ gate vòng L; false + TF đang chọn chưa khai
    // thì dB +/- khóa vì handler chỉ lệch offset TF chưa khai.
    bool selectedTraceMatchesView=true;
    bool tfSlot[3]{true,true,true}; juce::StringArray tabNames; int activeTab=0;
    std::array<bool, 9> presetValid{};
};
juce::PopupMenu buildMenu(int which, const MenuState& st);
// Tự kiểm tra dựng menu (id trùng/tick/disabled/running/trace chọn/
// khung TF cuối/tab rỗng-trùng-duy nhất/which sai/nhãn Việt/phím tắt/
// dB trace không TF/Xuất mọi theo hasTrace/nhãn chỉ phím tắt bị bỏ/
// Capture theo view/Giao Thoa-SubMap mở/Reset phổ/nhãn động duy nhất/
// nhập .trf-.srf không phím tắt giả/Preset chưa lưu-lưu đè/tab thiếu
// tên-tab 10+/nhãn toàn ký tự điều khiển/C1-bidi-BOM/submenu rỗng
// disabled/tab tràn active/hậu tố trùng trần dài/tên khổng lồ cắt
// trần/zero-width-tách dòng/Window Di chuyển tab/chưa có tab-active
// sai báo rõ/Gọi Preset chưa lưu disabled/số đếm cực lớn kẹp miền/
// Capture đơn-Delay-Polarity theo engine chọn/nhãn khoảng trắng quá
// trần quét/Window chưa tab có separator/Help không phím tắt F1 giả/
// nhãn format vô hình/Capture đơn-Delay thẻ chọn dừng/Xóa Peak-dB
// theo engine chọn/trace chọn lệch loại view/selEngineIdx âm hỏng/
// nhãn format Main M-variation selector/thẻ chọn dừng chưa nạp idx/
// nhãn động hậu tố không đụng nhãn gốc/khoảng trắng Unicode/hậu tố
// nhãn dài đổi lượt không treo/format vòng O/dấu tổ hợp đầu nhãn/
// gộp khoảng trắng trong nhãn/Capture Spectrum theo thẻ Spectrum/
// nhãn động đang chọn rỗng có nhãn dự phòng/toán tử vô hình
// U+2061-2064/dấu tổ hợp mồ côi sau khoảng trắng/cụm dấu dài hơn
// trần cắt/tiền tố format dài hơn 1024/nhãn dự phòng động không
// giả mạo nhãn thật/nhãn format Cf còn sót/nhãn precomposed-
// decomposed trùng mặt thường/nhãn NUL/nhãn Greek-Cyrillic-
// Hangul precomposed-decomposed/tiền tố format 9000/dấu tổ hợp
// Hebrew-Arabic-kana mồ côi/nhãn fullwidth trùng ASCII).
// Vòng K: số đếm engine kẹp 0..4, tab kẹp 0..9999; cleanLabel cắt
// trần 1024 ký tự sau trim + vệ sinh zero-width/tách dòng; Window
// thêm Di chuyển tab (311, handler Main đã có) và dòng 349 báo chưa
// có tab/activeTab không hợp lệ; Gọi Preset disabled khi chưa lưu
// Preset nào. Không thêm id mới.
// Vòng L: thêm selEngineIdx (mặc định -1 giữ gate cũ tới khi Main
// nạp tfSelBox-1) cho Capture đơn/Delay/Polarity theo engine chọn;
// cleanLabel cắt 8192 ký tự trước trim để nhãn khổng lồ không bị
// quét/sao chép toàn bộ; Window vệ sinh tên tab một lần dùng lại +
// separator sau dòng chưa có tab; Help bỏ nhãn phím tắt F1 (F1 mở
// menu Help, không mở thẳng danh sách phím tắt).
// Vòng M: cleanLabel vệ sinh thêm format vô hình U+00AD/U+061C/
// U+180E/U+206A-U+206F/U+FFF9-U+FFFB khớp AudioTypes M; thêm
// selEngineRunning + selectedTraceMatchesView (mặc định true giữ
// gate vòng L tới khi Main nạp) cho Capture đơn/Delay thẻ chọn
// dừng và dB +/- trace chọn lệch loại view; Xóa Peak/dB Xóa lệch TF
// theo engine đang chọn đã khai; selEngineIdx âm khác -1 là hỏng,
// khóa gate theo engine chọn thay vì coi như chưa nạp.
// Vòng N: cleanLabel vệ sinh thêm format vô hình miền Main M
// (U+034F/U+17B4/U+17B5/U+2800/U+3164/U+FFA0/U+1BCA0-U+1BCA3/
// U+1D173-U+1D17A/U+E0001/U+E0020-U+E007F) + variation selector
// U+FE00-U+FE0F/U+E0100-U+E01EF + khoảng trắng Unicode;
// selEngineRunning=false khóa Capture đơn/Delay cả khi
// selEngineIdx còn -1; nhãn động Oct/Weighting/FFT hậu tố duy
// nhất không đụng nhãn gốc mục khác, hậu tố nhãn dài/Window đổi
// theo lượt thử không lặp vô hạn khi đụng nhãn gốc có sẵn.
// Vòng O: cleanLabel vệ sinh thêm format miền vòng N/O
// (U+115F/U+1160/U+FFFC/U+FDD0-U+FDEF/xFFFE-xFFFF mọi mặt phẳng/
// tag chưa gán U+E0080-U+E00FF + U+180B-U+180D/U+180F/U+2065/
// U+FFF0-U+FFF8), bỏ dấu tổ hợp đứng đầu nhãn (nhãn toàn dấu
// tổ hợp coi như rỗng), gộp khoảng trắng trong nhãn thành một
// dấu cách, cắt nhãn dài không tách chữ gốc khỏi dấu tổ hợp;
// thêm selSpecRunning cho Capture đơn Spectrum View theo thẻ
// Spectrum đang chọn (không theo TF card cùng chỉ số); nhãn
// động đang chọn rỗng/toàn format/chỉ phím tắt hiện nhãn dự
// phòng "Mục N" có tick thay vì mất dấu đang chọn.
// Vòng P: cleanLabel vệ sinh thêm toán tử vô hình U+2061-U+2064,
// bỏ dấu tổ hợp mồ côi sau khoảng trắng (phân rã sau chữ gốc
// giữ), không cắt trần 1024 trước vệ sinh nên tiền tố format
// dài trong trần quét 8192 không làm mất chữ thật phía sau;
// cắt nhãn cụm chữ+dấu dài hơn trần không còn mỗi "…"; nhãn dự
// phòng động là nhãn sinh ra, không vào tập nhãn gốc nên không
// giả mạo mục thật tên "Mục N" (dự phòng nhận hậu tố duy nhất).
// Vòng Q: cleanLabel vệ sinh thêm NUL U+0000 (vòng lặp C0 cũ bắt
// đầu từ 1) + format Cf còn sót U+0600-U+0605/U+06DD/U+070F/
// U+0890-U+0891/U+08E2/U+110BD/U+110CD/U+13430-U+1343F, bỏ
// surrogate lẻ/quá U+10FFFF; khóa so trùng nhãn động/tên tab
// phân rã chuẩn Latin/tiếng Việt + sắp xếp dấu theo lớp kết hợp
// (bảng 497 mục như ConfigSnapshot vòng P) nên nhãn
// precomposed/decomposed trông giống hệt nhau được coi trùng và
// nhận hậu tố duy nhất, nhãn gốc giữ nguyên dạng.
// Vòng R: khóa so trùng nhãn động/tên tab mở rộng bảng phân rã
// chuẩn 804 mục đồng bộ ConfigSnapshot vòng Q (thêm Greek/
// Cyrillic U+0370-U+04FF + Greek Extended U+1F00-U+1FFF) và
// phân rã đệ quy (U+1FE3 -> U+03B0 -> υ + dấu), thêm phân rã
// thuật toán âm tiết Hangul U+AC00-U+D7A3 thành jamo, lớp kết
// hợp enclosing Cyrillic U+0488/U+0489 = 0; trần quét nhãn
// cleanLabel nâng 8192 -> 65536 ký tự đồng bộ AudioEngine R
// (tiền tố khoảng trắng/format dài hơn 8192 không còn làm nhãn
// thành rỗng/dự phòng oan, quá 65536 vẫn dự phòng/bỏ như cũ).
// Vòng S: cleanLabel bỏ dấu tổ hợp mồ côi Hebrew/Arabic/Indic/
// Tibetan/kana đầu nhãn động/tên tab/sau khoảng trắng đồng bộ
// isCombiningMarkChar AudioTypes S (sau chữ gốc giữ nguyên, cắt
// nhãn không tách cụm chữ+dấu miền này), lớp kết hợp dấu miền
// S trong khóa so trùng đồng bộ ConfigSnapshot R; fullwidth
// U+FF01-U+FF5E chuẩn hoá về ASCII trước trim/vệ sinh/cắt nên
// nhãn/tên tab fullwidth hiện ASCII và trùng nhãn ASCII thì
// nhận hậu tố duy nhất, ngoài miền giữ nguyên codepoint.
// Vòng T: cleanLabel bỏ dấu accent Hebrew U+0591-U+05AF +
// Arabic U+0610-U+061A mồ côi đầu nhãn động/tên tab/sau
// khoảng trắng đồng bộ isCombiningMarkChar AudioTypes T
// (sau chữ gốc/ngoài miền giữ nguyên, cắt nhãn không tách
// cụm), lớp kết hợp dấu accent trong khóa so trùng theo
// chuẩn Unicode (220/222/228, Arabic small 30/31/32).
// Vòng U: cleanLabel bỏ dấu Arabic Extended/Indic stress mồ
// côi đồng bộ AudioTypes U, lớp kết hợp theo chuẩn Unicode
// (0/1/27/28/29/220, còn lại 230).
bool menuBuilderSelfTest(juce::String& log);
void showMenu(int which, juce::Component* target, const MenuState& st,
              std::function<void(int)> onId);
} // namespace mn::ui
