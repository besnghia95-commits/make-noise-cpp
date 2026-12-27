# Báo cáo sửa run163 — ô mức Signal Generator

Trạng thái: đã sửa mã trong `stage1-clean`, **chưa tải GitHub, chưa CI,
chưa Bé Yêu duyệt lại, chưa test Windows/UMC204HD/loa thật**. Báo cáo này
không ghi số run/digest/exe/PASS thật của vòng CI sau; các số đó chỉ ghi
sau khi CI chạy xong và đối chiếu artifact thật.

## Điểm sửa

Ô mức `-48 dB` của Signal Generator hiện rõ, sửa được, và nút −/+ không
cắt thành `...` ở DPI100/125/150.

## Nguyên nhân

Bố cục cũ dồn loại tín hiệu + ô mức + nút −/+ vào một hàng Ctrl hẹp:
ở DPI150 (Ctrl rộng 176, vùng nội dung `w=150`) ô mức chỉ rộng 39px
(26%), nút − rộng 15px, nút + chỉ 13px, nên `-48 dB` và dấu `+` bị cắt
thành `...`.

## Cách sửa (`Source/MainComponent.cpp`)

Signal Generator tách thành 3 hàng, mỗi hàng cao 27px ở Ctrl gọn:

1. Hàng 1: ô loại tín hiệu trọn chiều rộng Ctrl (148px DPI150,
   168px DPI100/125) — hiện rõ Noise/Pink Sweep, không regress điểm
   run161.
2. Hàng 2: nút − 20% (30px DPI150, 34px DPI100/125) + ô mức sửa được
   58% (87px DPI150, 98px DPI100/125) + nút + 20% (28px DPI150,
   32px DPI100/125). Nút − dùng dấu trừ thật `−`, tooltip
   "Giảm/Tăng mức phát 1 dB", bấm vẫn bước đúng 1 dB và áp ngay khi
   đang phát như cũ.
3. Hàng 3: Output 52% + Bật/Tắt Pink 46% như cũ.

Ô mức là `TextEditor` sửa được thật: `setReadOnly(false)`, chữ căn
giữa, lề trong 2px, font đậm 14, tooltip ghi rõ bấm vào sửa số,
Enter áp dụng, giới hạn −60 đến −6 dB. Enter/mất tiêu điểm vẫn qua
`applyGen` như cũ (kẹp −60…−6 dB, cập nhật Generator và nhãn RMS/peak).

Thêm một hàng làm tổng chiều cao Ctrl 1 engine ở DPI150 từ ~328px lên
~357px, vẫn dưới chiều cao Ctrl ~404px nên không chồng/cuộn; nhiều
engine thì Ctrl cuộn dọc thật như cũ.

## Selftest (`Source/GraphPaint.cpp`)

Thêm 1 dòng kiểm tra run163: loại tín hiệu ≥148px DPI150, nút −/+ ≥30/28px
DPI150, ô mức ≥87px DPI150 và ≥98px DPI100, tổng Ctrl 1 engine
357 ≤ 404. Dòng này chỉ PASS thật khi CI chạy selftest — chưa khẳng
định kết quả tại đây.

## Kỳ vọng CI để đối chiếu (chưa phải kết quả)

- Ảnh `screenshot-dpi100/125/150-dark/light.png` và
  `screenshot-spectrum-dpi100/125/150-dark/light.png`: Signal Generator
  3 hàng; ô loại tín hiệu hiện rõ "Noise", hàng giữa thấy trọn dấu `−`,
  ô `-48 dB`, dấu `+` (không `...`), hàng dưới "Output" + "Bật Pink"
  không cắt/chồng.
- Selftest log có thêm dòng PASS run163 và không dòng FAIL nào.
- Số ảnh theo workflow hiện tại (72 ảnh) trừ khi workflow đổi;
  `screenshot-count.txt` của CI là số thật để đối chiếu.

## Bổ sung: chữ I-O skin sáng

Dòng "Một thiết bị chung • nhấp đôi ô để sửa" trong I-O Config nằm
ngoài tabs, trên nền dialog: skin sáng nền sáng nhưng Label mặc định
chữ trắng nên không đọc được. Đã đổi màu chữ theo skin khi mở dialog
(`Source/MainComponent.cpp`, `showIoConfig`): skin sáng dùng
`mn::ui::lightText` (0xff11151a), skin tối giữ chữ trắng. Không đổi
font/vị trí dòng này và không đổi phần Signal Generator vừa sửa.
Kỳ vọng CI: ảnh `screenshot-ioinput/iooutput-dpi150-light.png` đọc rõ
dòng trên chữ đen trên nền sáng; ảnh tối chữ trắng như cũ.

## Giới hạn

Ảnh DPI là mô phỏng global scale, không phải DPI Windows/per-monitor/
máy thật. Chưa test sửa mức/−/+ trên Windows + UMC204HD + loa thật,
SPL tương đối chưa calibrator. Auto Align vẫn khoan theo lệnh Nguyen,
không thuộc vòng này.
