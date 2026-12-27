# Báo cáo sửa KHÔNG ĐẠT run159 — I-O Config + Ctrl labels/Pink

Chưa tải GitHub, chưa CI, chưa Bé Yêu duyệt lại, chưa test Windows/UMC204HD/loa thật.

## Nguyên nhân
- I-O: bảng thiết bị lấy 34% chiều cao trang, trang DPI150 thấp nên bảng kênh bị ép còn nửa hàng, hàng nút đáy tràn khỏi trang, Calibrate neo giữa đè bảng; Clear/Reset/Loopback nằm ngoài khung nhìn. Note dài bị cắt phải.
- Ctrl: nội dung rộng tới mép viewport, thanh cuộn đè chữ phải (Averaging Depth cắt A do căn phải, Signal Generator cắt N); Bật Pink 38% × cao 23 ở DPI150 nhỏ.

## Sửa (Source/MainComponent.cpp, Source/GraphPaint.cpp)
1. I-O ngân sách cố định: bảng thiết bị co 68–140, Refresh/Remove 32, tên thiết bị 20, bảng kênh đúng header+2 hàng = 68 (đủ 2 kênh trọn hàng), hàng nút đáy 40 luôn trong trang. Tổng tối thiểu 228 ≤ trang DPI150 ~246.
2. Input: Clear Settings + Calibrate cạnh nhau trái-dưới bảng kênh, không đè. Output: Clear Settings + Reset Trims trái-dưới; Preset hiện số hàng trọn (24+n×22), Delete/Make Active/Store rồi Enable Make Noise Loopback dưới preset, luôn trong khung; bảng dài có thanh cuộn vẽ rõ + cuộn chuột sẵn có.
3. Note rút ngắn "Một thiết bị chung • nhấp đôi ô để sửa", font 12, co ngang tối thiểu 0.7; 3 ô API/Rate/Buffer co theo % bề rộng — hết cắt dòng phải.
4. Ctrl chừa 26px thanh cuộn (w=cw-26). Averaging Depth căn trái font 12 co 0.75, ô chọn 38%. Signal Generator căn trái bold 13 co 0.75.
5. Bật/Tắt Pink rộng 42% Ctrl, cao 27 ở DPI150 (genBox 30%, mức -48 dB 24%).

## Selftest
Thêm dòng PASS run159 trong GraphPaint (ngân sách I-O 228≤246, preset trọn hàng, Pink ≥60px cao 27, Avg ≥88px). PASS thật chờ CI.

## Giới hạn
Ảnh DPI mô phỏng; preset 9 slot ở trang thấp hiện ít hàng + thanh cuộn (kéo giãn dialog thấy đủ); chưa Windows/UMC204HD/loa thật, SPL tương đối chưa calibrator.
