# TF Engine 2 dòng đèn Mea/Ref — 2026-12-27

Yêu cầu Nguyen: "Phần engine của TF engine có 2 dòng báo đèn 1 của Mea 1 của Ref nhé".

## Đã sửa (chưa CI/Noise duyệt/máy thật)
- `Source/MainComponent.h` — `EngineCard` thêm `dualMeter`, `levelMea/levelRef`, `meaCh/refCh`.
  Khi `dualMeter`: tên engine hàng trên (22px), dưới là 2 dòng đèn:
  nhãn `Mea1`/`Ref2` (theo kênh thật) + vạch mức thang dB −60…0,
  xanh < −12 dB, vàng −12…−3 dB, đỏ > −3 dB (báo clip).
  Spectrum card giữ nguyên 1 vạch như cũ.
- `Source/MainComponent.cpp`
  - `refreshEngineCards()` (timer gọi liên tục): đèn Mea lấy peak đúng kênh
    `meaCh`, đèn Ref lấy peak đúng kênh `refCh` của từng TF engine
    (`inPeakL/inPeakR`); đổi Mea2/Ref1 thì đèn đổi theo; engine tắt đèn về 0.
  - Thẻ TF cao 48px compact DPI150 (56px thường) để chứa tên + 2 dòng đèn
    không chồng/cắt; Spectrum giữ 30/40px. Tổng Ctrl DPI150 1 engine
    ~375 ≤ 404px; nhiều engine thì Ctrl cuộn dọc như cũ.
- `Source/GraphPaint.cpp` — selftest thêm dòng kiểm tra thẻ TF 2 đèn
  (chiều cao, bề rộng vạch ở w=150, thang dB −48→0,2 / −12→0,8).

## Kiểm tra phía Make
- Ngoặc cân bằng MainComponent.h 48/48, MainComponent.cpp 1226/1226,
  GraphPaint.cpp 201/201.
- Chưa biên dịch JUCE/MSVC; chờ CI Windows + soi ảnh TF DPI100/125/150
  sáng/tối thấy 2 dòng Mea/Ref, rồi trình Noise.
- Giới hạn: chưa test Windows/UMC204HD/loa thật; đèn theo peak kênh vào,
  chưa có giữ đỉnh (peak-hold) riêng cho từng đèn.
