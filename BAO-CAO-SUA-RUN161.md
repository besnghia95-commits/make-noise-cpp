# Báo cáo sửa 3 điểm run161 — I-O Loopback + ô loại tín hiệu Generator

Trạng thái thật lúc viết: **chưa tải GitHub, chưa có CI mới, chưa Bé Yêu duyệt lại,
chưa test Windows/UMC204HD/loa thật.** Báo cáo này không ghi số run CI tiếp theo,
digest, kích thước exe hay selftest PASS thật vì các số đó chỉ có sau khi CI chạy;
parent bổ sung các số thật từ CI khi trình Bé Yêu.

## 3 điểm bị bác ở run161 và nguyên nhân

1. **I-O Output không thấy Enable Make Noise Loopback trong ảnh.**
   Trang I-O ở DPI150 chỉ cao ~210px logic (dialog 860×620 bị kẹp WorkingArea),
   ngân sách cũ cần 228px nên tràn trang: bảng preset 2 hàng (68) + hàng nút (36)
   đã vượt phần dưới (~90px), Loopback bị đẩy ra ngoài khung. Báo cáo run159 ghi
   "Loopback luôn trong khung / preset 2 hàng trọn" là **không khớp ảnh CI run161**
   — đính chính tại đây, không dùng lại khẳng định đó.
2. **Ô loại tín hiệu Signal Generator hiện "..." ở DPI100/150 sáng/tối.**
   Ô chọn chỉ rộng 30% Ctrl (45px DPI150, 51px DPI100) nên chữ "Noise" bị rút
   thành "..." dù tên đã ngắn.
3. **Báo cáo chưa khớp CI.** Sửa bằng cách ghi trạng thái thật ở đầu báo cáo này
   và chỉ nêu kỳ vọng kiểm chứng ở mục dưới, không nêu kết quả chưa có.

## Sửa (Source/MainComponent.cpp, Source/GraphPaint.cpp)

1. I-O ngân sách theo chiều cao trang thật: bảng thiết bị co tới header+1 hàng
   (46px, cuộn chuột xem tiếp), Refresh/Remove 32, tên thiết bị 20, phần dưới
   Input 104 (bảng kênh 68 + nút 36), Output 110. Tổng DPI150:
   46+32+20+110 = 208 ≤ 210.
2. Output: **Enable Make Noise Loopback neo đáy vùng preset**, hàng
   Delete/Make Active/Store ngay trên, bảng preset lấy phần còn lại trọn hàng
   (tối thiểu header+1 hàng 46px + cuộn, kéo giãn dialog hiện thêm hàng tới 9).
   Loopback nằm trong khung ở mọi chiều cao trang.
3. Signal Generator thành 2 hàng ở Ctrl gọn:
   - Hàng 1: ô loại tín hiệu 50% Ctrl (75px DPI150, 85px DPI100/125),
     mức "-48 dB" 26%, nút −/+ mức mỗi nút 10%.
   - Hàng 2: Output 52%, Bật/Tắt Pink 46% (67px DPI150), cao 27px DPI150.
   Tên loại tín hiệu rút ngắn vừa ô: Noise/White/Sine/Vuông/Sweep log/WAV/
   Pink Sweep/SMPTE; chi tiết đầy đủ (Vuông cảnh báo, Sweep log 10s one-shot,
   Pink Sweep 10s, SMPTE 60Hz+7kHz) ghi ở tooltip ô chọn. Thứ tự/id giữ nguyên
   nên settings cũ không đổi nghĩa.
4. Lấy chỗ cho hàng Generator thứ 2 ở Ctrl DPI150: gap 3→2, readout 50→44,
   tiêu đề 18→16, Averaging 22→20, thẻ engine 34→30. Tổng hàng Ctrl 1 engine
   ~328px ≤ 404px, không cuộn, không chồng.

## Selftest

Thêm 1 dòng kiểm tra run161 trong GraphPaint (ngân sách I-O 208≤210, preset
46+32+32=110, ô loại tín hiệu ≥75px DPI150/≥85px DPI100, Bật Pink ≥66px,
tổng Ctrl ≤404). Dòng này chỉ PASS thật khi CI chạy selftest — chưa khẳng định
kết quả tại đây.

## Kỳ vọng CI để đối chiếu (chưa phải kết quả)

- Workflow hiện tại chụp 72 ảnh (stage 1 + light 1 + DPI 6 + từng màn 48 +
  dialog/menu 16); vòng sửa này không đổi workflow nên kỳ vọng vẫn 72 ảnh,
  `screenshot-count.txt` của CI là số thật để đối chiếu.
- Ảnh `screenshot-iooutput-dpi150-dark/light.png`: thấy trọn dòng
  "Enable Make Noise Loopback" dưới Delete/Make Active/Store.
- Ảnh `screenshot-dpi100/150-dark/light.png` và
  `screenshot-spectrum-dpi100/150-dark/light.png`: ô loại tín hiệu hiện rõ
  "Noise" (không "..."), "-48 dB", "Output", "Bật Pink" không cắt.
- Selftest log có thêm dòng PASS run161 và không dòng FAIL nào.

## Giới hạn

Ảnh DPI là mô phỏng global scale, không phải DPI Windows/per-monitor/máy thật.
Bảng thiết bị/preset ở trang thấp hiện ít hàng + cuộn chuột. Chưa test
Windows/UMC204HD/loa thật WinMM/WASAPI/ASIO, SPL tương đối chưa calibrator.
