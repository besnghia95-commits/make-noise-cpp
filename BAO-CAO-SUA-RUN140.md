# Báo cáo sửa 4 điểm KHÔNG ĐẠT Bé Yêu run140

Chưa CI. Chờ CI + ảnh từng màn DPI100/125/150 tối/sáng trình Bé Yêu.

## 1. Hint Spectrograph không dropdown che
- Nguyên nhân: hint vẽ căn giữa toàn khung, dropdown loại khung (x+6, rộng ≤104) đè chữ đầu.
- Sửa (`Source/GraphPaint.cpp`): hint bắt đầu x+116, dưới hàng dropdown khi khung ≥64px, nền đen mờ, xuống dòng, chữ cam đậm; rút gọn "Chưa chạy đo" / "Đang chờ tín hiệu trên mức sàn" (dropdown đã ghi Spectrograph).

## 2. Trạng thái không cắt
- Nguyên nhân: dòng meters cuối dùng ellipsis, chữ dài bị cắt "Lỗi đệm …".
- Sửa: khi vùng giữa <700px vẽ 4 dòng (Vào 1 / Vào 2 / Ra đỉnh / Đang-Chưa chạy + Lỗi đệm + Pink), bỏ ellipsis; `MainComponent::resized` chừa 76px đáy khớp 4 dòng.

## 3. Hộp AutoPEQ/GiaoThoa/SubMap DPI150 không tràn đáy
- `fitDialogSize`: trừ 124px (title bar + taskbar) thay 72px, hộp kẹp trong WorkingArea.
- Ngân sách thật: AutoPEQ info ≥44px, GiaoThoa info ≥52px + hàng nút thu theo chiều cao, SubMap chỉ hiện hàng sub đang dùng (4 mặc định; 8 sub hàng 12px), info font 13 khi hộp thấp.
- Mô phỏng hộp DPI150 658×353: AutoPEQ đồ thị 71/hàng 17/info 44; GiaoThoa hàng 29/đồ thị 53/info 52; SubMap 4 sub hàng 22/info 49, 8 sub hàng 12/info 41. Không tràn đáy.

## 4. SubMap ô trên có nhãn, tiêu đề/chú thích/dòng đáy không cắt
- Thêm nhãn thường trực trên ô trên: Số sub / Bố cục / Khoảng cách (m) / Tần số (Hz) / Nhiệt độ (°C) / Khán giả rộng-sâu-cách (m), co ngang 0.55.
- Tiêu đề cột rút gọn X/Y/Z (m), Delay, Gain, Đảo, Stack, font 12.5 co ngang — hết "Ngang …/Dela…".
- Chú thích Heatmap dải đáy 44px, câu rút gọn xuống dòng; dòng info đáy rút gọn, đủ chiều cao như mục 3.

## Selftest
- Thêm dòng PASS run140 hình học hint Spectrograph (6+104<116) + trạng thái 4 dòng ≤76px trong `graphPaintPerfSelfTest`.
- Kiểm tra tĩnh: ngoặc cân bằng GraphPaint/MainComponent, mô phỏng ngân sách hộp DPI150 ở trên. Chưa CI nên chưa khẳng định exe/ảnh/đạt.

## File tải GitHub
`Source/GraphPaint.cpp`, `Source/MainComponent.cpp`, `BAO-CAO-SUA-RUN140.md`
