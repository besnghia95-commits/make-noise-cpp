# Dựng lại giao diện/logic giống Suite — 2026-12-27

Chưa CI bản này, chưa Bé Yêu duyệt, chưa test Windows/UMC204HD/loa thật. Không logo/asset hãng; giữ logo Make Noise V sóng biển.

## Đã có từ các vòng trước, giữ nguyên
- Spectrum: 1 khung RTA đầy, RTA▼/Spectrograph, 1/48 Oct, Level (dB)/Frequency (Hz), tam giác trái, + trái-dưới, bánh răng phải-dưới, thanh cam trống khi không rê.
- TF: Lin/Phase/Magnitude, trục Level %/Time ms, Phase deg, Level dB/Coherence %, Oct từng khung, X đóng khung giãn khung còn lại.
- Data: tiêu đề theo view, ☰, tìm kiếm trên, Session Data/No Data, trace, ⓘ/🗑 đáy; hamburger/chuột phải trace thật.
- Ctrl: Real Time/Impulse/SPL, readout 0.0 dBFS Peak/Max/None-A-C, Averaging Depth, ▶■❚❚/Track/⏱⚙, thẻ engine, + Spectrum/TF Engine, View/Timer, Signal Generator đáy Noise/−48 dB/On/Output/−/+.
- Config đúng thứ tự/phím; I-O Config 2 tab Input/Output bảng Use/API/Friendly/Status, kênh/Cal/Mic Correction/Level, Trim/Preset/Loopback; New Spectrum/TF panel Name/Device/Ch/Mea/Ref Create +/Create & Close.
- Menu File/Config/Options/View/Command/Window/Help, dropdown, phím tắt chính.

## Sửa gộp vòng này
1. Impulse/SPL không còn Data/Ctrl dài cuộn kiểu cũ: mọi mode dùng Data/Ctrl gọn Suite, tiêu đề Data/Ctrl đổi Impulse/SPL/Transfer Function/Spectrum.
2. SPL ẩn Command Bar như Suite; Impulse/SPL không vẽ RTA/TF phía dưới nữa; Impulse nhãn Lin/Level (%)/Time (ms).
3. Meters/status không đè vùng view nữa (meter ở I-O/readout).
4. I-O Config Level meter sống: poll peak vào 1/2 10 lần/giây khi hộp mở.
5. Measurement Config, SPL Config, Command Bar Config là hộp thoại giữa màn thật, chỉnh Averaging/Oct/FFT, Weighting/Fast-Slow, hiện/ẩn Command/Data/Ctrl/Tab.
6. Manage Configurations bật thật: 9 ô lưu/nạp cấu hình mode/TF, lưu settings.
7. Chuột phải thẻ Spectrum/TF engine: Đổi tên/Xóa engine thật (giữ tối thiểu 1).

## Selftest
Thêm dòng PASS Suite toàn màn trong GraphPaint. Kiểm tra tĩnh ngoặc cân bằng MainComponent/GraphPaint/MenuBuilder. PASS thật chờ CI.

## File parent tải GitHub khi CI trước xong
`Source/MainComponent.cpp`, `Source/MainComponent.h`, `Source/GraphPaint.cpp`, `Source/MenuBuilder.cpp`, báo cáo này.

## Giới hạn còn lại
- Manage Configurations mới lưu mode/TF, chưa snapshot toàn bộ thiết bị/engine/tab.
- Impulse vẫn IR suy từ TF, chưa IR trực tiếp sweep/MLS.
- SPL tương đối, chưa calibrator/SPL tuyệt đối; chưa Setup/ký số/giấy phép JUCE-ASIO/khóa key.
- Chưa ảnh exe thật vòng này, chưa DPI/per-monitor máy Nguyen, chưa UMC204HD/loa thật.
