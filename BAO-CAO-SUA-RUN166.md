# Báo cáo sửa run166 — ô mức -48 dB Generator trống

Trạng thái: đã sửa mã trong `stage1-clean`, **chưa tải GitHub, chưa CI,
chưa Bé Yêu duyệt lại, chưa test Windows/UMC204HD/loa thật**. Không ghi
số run/digest/exe/PASS của vòng CI sau tại đây.

## Nguyên nhân thật

Ảnh run166 (vd `screenshot-dpi150-dark.png`): hàng Generator giữa có
nút − và + nhưng khoảng giữa trống. `genLevelEditor` có text `-48 dB`,
có `setBounds` và `setVisible(true)` trong `resized()`, nhưng **chưa
bao giờ được `ctrlContent.addAndMakeVisible(...)`** — component không
có parent thì không được vẽ, dù bounds/màu đúng. Cùng lỗi ở
`genFreqEditor`, `genPlayButton`, `genWavButton` (chỉ hiện ở bố cục
Ctrl không gọn).

## Cách sửa

- `Source/MainComponent.cpp`: thêm `genFreqEditor`, `genLevelEditor`,
  `genPlayButton`, `genWavButton` vào danh sách
  `ctrlContent.addAndMakeVisible(...)`. Trong `applySkin()` gọi
  `mn::ui::styleGenLevelEditor(genLevelEditor, lightSkin)` sau
  `applySkinToTree` (tránh font/màu editor chung ghi đè).
- `Source/UiTheme.h/.cpp`: thêm `styleGenLevelEditor` — skin Tối chữ
  trắng nền `0xff282d31` viền `0xff9aa3ab`; skin Sáng chữ
  `0xff11151a` nền trắng viền `0xff5b6670`; font Segoe UI 14 đậm, căn
  giữa, lề 2px, sửa được (`setReadOnly(false)`), text trống thì đặt
  lại `-48 dB`, `setVisible(true)`.

## Selftest (`Source/GraphPaint.cpp`)

Thêm dòng run166 kiểm component thật cả 2 skin: có parent, visible,
không read-only, text đúng `-48 dB`, rộng ≥87px (DPI150), màu nền/chữ
đúng từng skin và tương phản (nền ≠ chữ). Chỉ PASS thật khi CI chạy.

## Kỳ vọng CI để đối chiếu (chưa phải kết quả)

- Ảnh DPI100/125/150 Sáng/Tối: giữa nút − và + thấy ô `-48 dB` rõ chữ
  (trắng trên nền tối / đen trên nền trắng), không trống, không `...`.
- Selftest có dòng PASS run166, không FAIL.

## Giới hạn

Ảnh DPI mô phỏng global scale, chưa máy Windows thật; chưa test sửa
mức/−/+ phát thật trên UMC204HD/loa; SPL tương đối chưa calibrator;
Auto Align vẫn khoan.
