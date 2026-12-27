# Checklist nút / menu / tab / phím — Make Noise C++ (run156)

Đối chiếu mã thật `Source/MenuBuilder.cpp`, `Source/CommandBar.cpp`,
`Source/MainComponent.cpp` ngày 2026-12-27. Chưa CI/Bé Yêu duyệt bản run156,
chưa test Windows/UMC204HD/loa thật — checklist này không phải nghiệm thu.

## Menu trên (7 nút)
- [ ] File: Import Trace CSV (Ctrl+O), Export Trace (Ctrl+E), Export All,
  Lưu/Nạp cài đặt, Copy ASCII (Ctrl+D), Đổi tên (F2), Xóa trace (Delete), Thoát.
- [ ] Config: Manage Configurations..., I-O Config... (Alt+A),
  Measurement Config... (Alt+G), SPL Config... (Ctrl+Shift+E),
  Command Bar Config..., New Spectrum... (Ctrl+S), New Spectrum Avg...
  (Ctrl+Shift+S), New TF... (Ctrl+T), New TF Avg... (Ctrl+Shift+T),
  New/Duplicate/Delete/Move Tab, Amplitude Calibration...
  - Manage Configurations: **chưa snapshot toàn bộ thiết bị/engine/tab**,
    chỉ lưu mode + Spectrum/TF (ghi ngay trong menu).
- [ ] Options: Spectrum Oct, Weighting, FFT, Reset Avg (V), Xóa Peak,
  Peak Hold (P), Hiện Spectrograph, Hiện trace Archive, Graph Settings (Alt+S).
- [ ] View: Data Bar (B), Ctrl Bar (O), Tab Bar (A), Command Bar (U),
  Spectrum View (S), TF View (T), Input Meters (Shift+E), View Preset 1–9,
  Skin Sáng/Tối, Graph Settings, Real Time (R)/Impulse (I)/SPL (Alt+H),
  SPL readout (K), khung Spectrograph, khung TF Lin/Phase/Magnitude.
- [ ] Command: Capture (Space), Capture All (Shift+Space), Reset Avg (V),
  Delay Finder (L), dB +/− (Ctrl+↑/↓), Clear All dB (Ctrl+Y), Peak Hold (P),
  Auto PEQ (Alt+P), Giao Thoa/Chống hú (Alt+X), SubMap (Alt+M),
  Kiểm tra cực tính, Tự kiểm tra đo.
- [ ] Window: danh sách tab (tick tab đang mở), New/Duplicate/Delete Tab,
  Spectrum/TF View.
- [ ] Help: Phím tắt (F1), Hướng dẫn nhanh, Giới thiệu Make Noise.

## Tab
- [ ] Nút tab hiện tên tab đang mở; nút `+` thêm tab (tối đa 9).
- [ ] Config/Window: New, Duplicate, Delete (mờ khi 1 tab), Move Tab.
- [ ] Đổi tab giữ Spectrum/TF, Data/Ctrl, mode của tab đó.

## Data Bar (trái)
- [ ] Tiêu đề theo màn (Spectrum/Transfer Function/Impulse/SPL) + nút ☰:
  Import/Export/Sort/Hide/Show/Show Archived/New Folder/Archive/Delete All.
- [ ] Ô tìm kiếm lọc trace; Session Data; cây trace; chuột phải trace:
  Info/Rename/Average/Recapture/Color/Save As CSV/Copy/Hide/Move/Archive/Delete.
- [ ] Ô chọn trace cuối Data đồng bộ ô trace trên đồ thị; ⓘ Info; 🗑 Delete (xác nhận).

## Ctrl Bar (phải)
- [ ] Real Time / Impulse / SPL; readout đen chữ xanh + None▼ + dBFS Peak/Max.
- [ ] Averaging Depth (Spectrum/TF riêng); ▶ chạy / ■ dừng / ❚❚ tạm dừng;
  Track (TF), hẹn giờ, bánh răng Graph Settings.
- [ ] Thẻ engine: chấm màu, tên, ▶/■, vạch mức, viền chọn; chuột phải đổi tên/xóa;
  `+ Spectrum Engine` / `+ TF Engine` mở panel New (tối đa 4 mỗi loại).
- [ ] View / Timer; Signal Generator: Noise▼, mức −48 dB, Bật/Tắt Pink,
  Output▼, −/+ mức. Pink không tự phát, mặc định −48 dBFS.
- [ ] Nhiều engine: Ctrl cuộn dọc, không chồng Signal Generator.

## Đồ thị / Command Bar
- [ ] Spectrum: RTA▼/Spectrograph, ô trace phải-trên, 1/48 Oct▼, bánh răng,
  `+` mở Spectrograph, tam giác trái kéo thang dB, trục Level (dB)/Frequency (Hz).
- [ ] TF: 3 khung Lin/Phase/Magnitude, dropdown từng khung, X đóng khung,
  ô trace khung Lin, TF Oct▼, bánh răng; đóng hết mở lại bằng +TF/View.
- [ ] Command Bar 10 nút: Data Bar, Capture, Capture All, Reset Avg,
  Spectrum View, TF View, Clear All dB, dB +, dB −, Ctrl Bar (2 hàng DPI150;
  ẩn ở SPL Mode).

## Phím tắt bổ sung
- [ ] Alt+N: mở Ctrl, nhảy tới Generator. G: Bật/Tắt Pink. H: ẩn/hiện trace.
- [ ] 1–9: View Preset; Shift+1–9: lưu preset. +/−: thang dB; ←/→: dải Hz;
  ↑/↓: dời thang dB; Ctrl+P: khóa cursor đỉnh; Ctrl+X: bỏ khóa.
- [ ] Đang gõ trong ô chữ thì phím tắt không cướp phím.

## Ảnh CI (tổng thống nhất 72)
- stage 1 + light 1 + DPI100/125/150 tối/sáng 6 +
  8 màn (Spectrum/TF/Scope/Impulse/SPL/AutoPEQ/SubMap/GiaoThoa) × 3 DPI × 2 skin = 48 +
  8 dialog/menu (I-O Input, I-O Output, New Spectrum, New TF, menu Config,
  menu Data, menu chuột phải trace, Graph Settings) × DPI150 × 2 skin = 16.
- DPI là mô phỏng global scale, không phải DPI Windows thật/per-monitor.
