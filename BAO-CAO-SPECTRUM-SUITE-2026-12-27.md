# Đối chiếu Spectrum View Make Noise vs Suite — 2026-12-27

Ảnh gốc Nguyen: `workspace/user/media_library/image/image-4d28730f.png` (Make Noise),
`workspace/user/media_library/image/image-7b2eae9c.png` (Suite). Chưa CI, chưa Bé Yêu duyệt.

## Sai → đã sửa

| # | Make Noise cũ (hình 1) | Suite (hình 2) | Đã sửa |
|---|---|---|---|
| 1 | RTA 68% + Spectrograph 32% chiếm màn | Một khung RTA lớn đầy vùng giữa | Mặc định 1 khung đầy; Spectrograph chọn ở dropdown RTA▼ (thay khung) hoặc nút **+** góc trái-dưới thêm khung dưới, X đóng lại |
| 2 | Thanh cam có chữ "Con trỏ: rê chuột trên RTA" | Thanh cam trống | Trống khi không rê; rê mới hiện Hz/dB/Peak; rời chuột xóa chữ |
| 3 | Chữ cam giữa khung "Chưa mở thiết bị…", "FFT8192", hộp RTA▼/Phổ Vào 1, 1/3 Oct | Khung đen trống, RTA▼ nhỏ không hộp, 1/48 Oct▼ góc phải-dưới | Bỏ hint/FFT/Phổ Vào khỏi khung; RTA▼ trong suốt chữ trắng; Oct mặc định **1/48** (thêm 1/24, giữ 1/12/1/6/1/3), hộp tối nhỏ phải-dưới. Settings cũ tự chuyển 1/48 một lần (`suiteSpectrumV2`) |
| 4 | Trục chỉ "Hz", số dB sát khung | Level (dB) dọc trái, Frequency (Hz) dưới giữa, tam giác trắng mép trái | Dải trục trái 54px/dưới 34px, Level (dB) xoay dọc, Frequency (Hz) giữa, 2 tam giác trắng tại −30/−66 dB; kéo dải trái vẫn đổi thang dB |
| 5 | Data Bar: nút to Ẩn/Hiện/Xóa, trạng thái thiết bị, tìm kiếm giữa | Spectrum + ☰, tìm kiếm trên, Session Data/No Data, icon đáy | Gọn đúng thứ tự; ẩn/hiện/xóa mọi trace vào menu ☰; đáy có ⓘ thông tin trace + 🗑 xóa trace chọn; ô chọn trace nhỏ trên hàng icon |
| 6 | Ctrl Bar dài cuộn: I-O, 4 engine, Pink, Peak Hold… | Real Time/Impulse/SPL, 0.0 dBFS Peak/Max/None, Spectrum Averaging Depth, icon ▶■❚❚/⏱⚙, + Spectrum Engine, View/Timer, Signal Generator đáy | Bố cục gọn neo đáy, không cuộn ở Spectrum; readout số lớn 34px + dBFS Peak/Max + None/A/C (trọng số thật); Averaging Depth None/4/16/64 thật; ▶ chạy ■ dừng ❚❚ tạm dừng hiển thị (engine vẫn chạy, tooltip ghi rõ) ⏱ đồng hồ đo ⚙ cài đặt đồ thị; + Spectrum Engine thêm thật tối đa 4 (đủ 4 thì mờ); View ẩn/hiện Data, Timer hiện đồng hồ |
| 7 | Generator nằm giữa Ctrl, "Pink", nút Bật Pink dài | Signal Generator đáy: Noise, −48 dB, On, Output, −/+ | Noise/White/Sine/Vuông/Sweep/WAV…; mức −48 dB sửa được; On/Off thật (không tự phát, cần engine chạy); Output/Output L/Output R định tuyến kênh phát thật trong AudioEngine (lưu settings); −/+ chỉnh mức ±1 dB thật |
| 8 | I-O + status + meters + dòng SPL chiếm màn chính | Không có trên màn chính | Bỏ khỏi Spectrum (meters/result/status ẩn); I-O vào **Config → I/O Config** hộp thoại thật (đường âm thanh/thu/phát/rate/buffer/làm mới/mở/trạng thái, Alt+A); TF View giữ Ctrl đầy đủ như cũ |
| 9 | Menu nút rộng đều, tab + ô chọn tab + MAKE NOISE 0.9.0 + logo cắt | Menu chữ gọn, Default Tab nhỏ | Menu cao 22px rộng theo chữ; tab cao 26px: Default Tab (bấm chuyển tab khi có nhiều tab) + nút +; bỏ ô chọn tab/tiêu đề thừa; logo V giữ góc phải không cắt |
| 10 | Bánh răng đè góc đồ thị | Bánh răng phải-dưới ngoài khung, + trái-dưới | ⚙ ở dải trục dưới góc phải; + trái-dưới |

Giữ nguyên: Command Bar dưới, chức năng thật (không nút giả), tiếng Việt ở tooltip/hộp thoại/menu,
TF/Impulse/SPL/AutoPEQ/SubMap/Giao Thoa không đổi bố cục, skin Sáng/Tối (RTA▼/Oct/readout giữ tương phản).

## Selftest thêm
- Layout Suite 1920×1040: menu 22/tab 26/Data 160–190/Ctrl 196–214/Command 36/đồ thị >1400px.
- Trục 54/34 + log Hz; khung chưa mở thiết bị đen trống + crosshair Sáng/Tối.
- RTA 1/48 Oct tính thật >300 dải (SpectrumEngine nhận 3/6/12/24/48; settings validation/default cập nhật).

## File đã sửa (parent tải GitHub)
`Source/MainComponent.cpp`, `Source/MainComponent.h`, `Source/GraphPaint.cpp`, `Source/GraphPaint.h`,
`Source/MenuBuilder.cpp`, `Source/UiTheme.cpp`, `Source/AudioEngine.cpp`, `Source/AudioEngine.h`,
`Source/SpectrumEngine.cpp`, `Source/SpectrumEngine.h`, `Source/SettingsStore.cpp`,
`BAO-CAO-SPECTRUM-SUITE-2026-12-27.md`.

## Chưa kiểm chứng
Chưa CI/biên dịch, chưa ảnh exe thật DPI100/125/150 Sáng/Tối, chưa Bé Yêu phán, chưa test
Windows/UMC204HD/loa thật (đặc biệt Output L/R, tạm dừng hiển thị, 1/48 Oct trên tín hiệu thật).
