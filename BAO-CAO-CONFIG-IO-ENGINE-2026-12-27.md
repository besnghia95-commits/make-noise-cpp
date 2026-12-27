# Báo cáo Config / I-O / Engine — 2026-12-27

Chưa CI, chưa Bé Yêu duyệt, chưa test Windows/UMC204HD/loa thật.

## Đã sửa theo ảnh Nguyen
1. **Menu Config** đúng thứ tự/phím: Manage Configurations... (mờ — chưa có nhiều cấu hình), I-O Config... alt+A, Measurement Config... alt+G, SPL Config... ctrl+shift+E, Command Bar Config..., New Spectrum... ctrl+S, New Spectrum Avg... ctrl+shift+S, New TF... ctrl+T, New TF Avg... ctrl+shift+T, New Tab, Duplicate Tab, Delete Tab (mờ khi 1 tab), Move Tab (mờ khi 1 tab), Amplitude Calibration... New mờ khi đủ 4 engine. Mọi mục bấm được chạy thật (Measurement/SPL/Command Bar mở đúng chỗ chỉnh; Amplitude Calibration nhập Cal Offset thật vào SPL).
2. **I-O Config** hộp giữa màn 860×620, 2 tab Input/Output:
   - Bảng thiết bị Use / API : Driver Name / Friendly Name / Status, tick chọn thiết bị vào/ra thật (một thiết bị chung: tick vào tự chọn cùng thiết bị ra nếu có, đổi backend theo thiết bị, mở thiết bị khi chưa chạy), Refresh/Remove, chọn API/rate/buffer trên đầu hộp.
   - Input: bảng kênh Use/Ch/Channel Name/Friendly Name/Cal. Offset/Mic Correction Curve/Level meter sống, Clear Settings/Calibrate/Close. Nhấp đôi ô sửa Friendly/Cal; nhấp đôi Mic Correction bật/tắt curve thật.
   - Output: bảng kênh Use/Ch/Channel Name/Friendly Name/Trim (Trim áp thật vào tín hiệu phát trong AudioEngine), Output Preset Manager Slot/Preset Name 0–8 Delete/Make Active/Store, Enable Make Noise Loopback (Ref phải = tín hiệu phát gốc, áp thật), Clear Settings/Reset Trims/Close.
   - Friendly Name/tên kênh/Cal/Trim/Use/preset/loopback lưu settings.
3. **New Spectrum Measurement** panel nhỏ giữa màn Name/Device/Ch, Create + / Create & Close; mở từ Config ctrl+S, ctrl+shift+S (Avg: specAvg 16) và + Spectrum Engine ở Ctrl. Tạo thẻ engine Ctrl Spectrum: chấm màu, tên, nút ▶/■, vạch mức sống, viền hồng khi chọn; bấm thẻ chọn engine, bấm ▶ chạy/dừng hiển thị engine (chạy thật engine đo nếu chưa chạy).
4. **TF View** Lin/Phase/Magnitude giữ đúng ảnh; Ctrl Transfer Function gọn như Spectrum: Averaging Depth (1/2/4/**6**/8/16/32, mặc định engine mới 6), ▶ ■ ❚❚, Track (Delay Tracking thật)/⏱/⚙, thẻ TF engine, + TF Engine. **New TF Measurement** Name/Device/Mea Ch/Ref Ch Create +/Create & Close; mở Config ctrl+T, ctrl+shift+T (Avg 16) và + TF Engine.
5. Số Spectrum/TF engine tách riêng (mỗi loại tối đa 4), lưu settings; phím ctrl+S/T không còn tăng engine mù mà mở panel New.

## Selftest
Thêm dòng PASS Config/I-O/engine trong `graphPaintPerfSelfTest` (GraphPaint.cpp). Kiểm tra tĩnh ngoặc cân bằng. Chưa CI nên chưa khẳng định exe/ảnh/đạt.

## File parent tải GitHub
`Source/MainComponent.cpp`, `Source/MainComponent.h`, `Source/MenuBuilder.cpp`, `Source/MenuBuilder.h`, `Source/AudioEngine.cpp`, `Source/AudioEngine.h`, `Source/GraphPaint.cpp`, báo cáo này.

## Giới hạn
- Manage Configurations mờ như ảnh (chưa có nhiều cấu hình đặt tên).
- Meter Level trong I-O cập nhật theo mức lúc mở hộp (không poll engine sống trong hộp).
- Chưa test Windows/UMC204HD/loa thật, DPI thật.
