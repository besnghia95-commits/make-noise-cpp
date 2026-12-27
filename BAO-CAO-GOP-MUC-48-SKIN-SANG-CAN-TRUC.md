# Báo cáo gộp — ô -48 dB skin Sáng + căn trục Hz/dB

Trạng thái: đã sửa mã trong `stage1-clean`, **chưa tải GitHub, chưa CI,
chưa Bé Yêu duyệt lại, chưa test Windows/UMC204HD/loa thật**. Không ghi
số run/digest/exe/PASS của vòng CI sau tại đây.

## 1. Ô mức -48 dB skin Sáng chữ trắng nền trắng

### Nguyên nhân thật

`styleGenLevelEditor` (run166) đã đặt đúng màu theo skin: Sáng chữ
`0xff11151a` nền trắng, Tối chữ trắng nền `0xff282d31`. Nhưng trong
JUCE, `setColour(TextEditor::textColourId, ...)` chỉ đổi màu chữ **gõ
mới**; chữ "-48 dB" đã có sẵn từ lúc khởi tạo (LookAndFeel chữ trắng)
giữ nguyên màu trắng cũ khi đổi sang skin Sáng → trắng trên trắng,
không thấy. Selftest run166 cũ tạo editor trống rồi mới style nên
không tái hiện được lỗi này (PASS giả so với ảnh thật).

### Cách sửa (`Source/UiTheme.cpp`)

- `styleGenLevelEditor`: sau khi đặt màu/font/text, gọi
  `editor.applyColourToAllText(txt)` để tô lại toàn bộ chữ hiện có
  theo skin mới; placeholder "-48 dB" màu xám đậm khi Sáng; repaint.
- `applySkinToTree`: mọi `TextEditor` cũng `applyColourToAllText(txt)`
  khi đổi skin, tránh cùng lỗi ở các ô nhập khác (tần số, tên engine…).

### Selftest (`Source/GraphPaint.cpp`, dòng run166 tăng cường)

Mô phỏng đúng trình tự thật: editor đã có sẵn "-48 dB" màu của skin
trước (trắng trước khi sang Sáng, đen trước khi sang Tối), rồi mới
`styleGenLevelEditor`. Kiểm thêm **pixel vẽ thật**
(`paintEntireComponent`): skin Sáng phải có >10 pixel chữ đen trên nền
trắng, skin Tối >10 pixel chữ trắng trên nền tối; kèm kiểm cũ
parent/visible/không read-only/text/rộng ≥87px/màu nền-chữ.

## 2. Căn trục Hz/dB — giữ nguyên, không đụng

Phần căn trục đã sửa trước trong `Source/GraphPaint.cpp` được giữ
nguyên trong gói này (chỉ sửa khối selftest run166, không sửa mã vẽ
trục): cùng hàm log Hz cho cột RTA/lưới/tick/tâm nhãn, làm tròn
`lround` thống nhất Hz/dB/trace TF; đủ nhãn
31.5/63/125/250/500/1k/2k/4k/8k/16k ở Spectrum + TF
Phase/Magnitude; nhãn Hz hàng riêng không đè "Frequency (Hz)"; nhãn
dB/Phase/Coherence tâm trùng vạch lưới; Spectrograph cùng bước 12 dB.
Selftest dòng "Can truc Hz/dB Spectrum/TF…" giữ nguyên.

## Kỳ vọng CI để đối chiếu (chưa phải kết quả)

- Ảnh DPI100/125/150 Sáng: giữa nút − và + thấy "-48 dB" **chữ đen
  trên nền trắng** rõ; Tối: chữ trắng nền tối như cũ.
- Ảnh Spectrum/TF: đủ nhãn Hz, tâm nhãn trùng vạch lưới/sóng, nhãn
  dB -12…-96 trùng lưới ngang, không cắt/đè tiêu đề.
- Selftest có dòng PASS run166 (pixel vẽ thật) + PASS căn trục,
  không FAIL.

## File parent tải GitHub

`Source/UiTheme.cpp`, `Source/GraphPaint.cpp`, báo cáo này
(`BAO-CAO-GOP-MUC-48-SKIN-SANG-CAN-TRUC.md`); kèm các file run166
chưa CI nếu chưa tải: `Source/MainComponent.cpp`, `Source/UiTheme.h`,
`BAO-CAO-SUA-RUN166.md`, `BAO-CAO-CAN-TRUC-HZ-DB.md`.

## Giới hạn

Ảnh DPI mô phỏng global scale, chưa máy Windows thật; chưa test sửa
mức/−/+ phát thật trên UMC204HD/loa; SPL tương đối chưa calibrator;
Auto Align vẫn khoan.
