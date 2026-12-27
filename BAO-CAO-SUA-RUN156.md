# Báo cáo sửa KHÔNG ĐẠT run156 — Make Noise C++

Ngày 2026-12-27. Ưu tiên Suite/I-O/phép đo; Auto Align khoan theo lệnh Nguyen.
Chưa tải GitHub, chưa CI lại, chưa Bé Yêu duyệt, chưa test
Windows/UMC204HD/loa thật. PASS thật chờ CI.

## Điểm Bé Yêu bác → cách sửa

1. **DPI150 Spectrum/TF/Impulse: +Engine chồng Signal Generator**
   - Nguyên nhân: Ctrl neo View/Timer/Generator theo đáy (`ch-124/ch-96`)
     trong khi thẻ engine + nút +Engine chảy từ trên xuống; chiều cao logic
     DPI150 (~404) không đủ cho cả hai neo.
   - Sửa: Ctrl chảy dọc một chiều (mode → readout → title → Averaging →
     chạy/dừng → Track/timer/gear → thẻ engine → +Engine → View/Timer →
     Signal Generator → Output), hàng thu gọn khi `ch<460`
     (ngân sách 1 engine 386/404). Nhiều engine: nội dung dài hơn khung
     và cuộn dọc thật, không chồng.
2. **Trace Capture cắt (DPI150 và DPI100/125)**
   - Nhãn rỗng rút `Chưa có trace Capture — chụp TF trước` → `Chưa có trace`.
   - Ô trace trên đồ thị trước đây không được nạp danh sách; nay đồng bộ
     thật với ô trace Data Bar trong `rebuildTraceList()`, bề rộng 138.
3. **Frequency/16k bị che**
   - Bánh răng dời vào trong khung, trái ô Oct (Spectrum và TF Magnitude),
     không còn nằm trên dải nhãn Frequency (Hz)/16k.
4. **TF Lin dropdown chồng Level**
   - Tiêu đề khung TF chừa 148px cho ô trace 138 phải-tren, chỉ vẽ khi
     còn >64px; ô trace Lin rút 170 → 138.
5. **Bật Pink nhỏ/cắt**
   - Nút rộng ~38% Ctrl (≥56px ở Ctrl 176), chữ `Bật Pink`/`Tắt Pink`
     mọi màn; mức −48 dB ở ô bên trái, tooltip ghi đầy đủ −48 dBFS.
     Hàng Generator: Noise 34% / mức 24% / Bật Pink 38%.
6. **SPL sáng cắt Z/dòng Cal**
   - SPL co chữ theo bề rộng khung; hẹp thì C và Z tách dòng, LAeq/Peak A
     tách dòng, dòng `SPL tương đối — chưa calibrator, Cal Offset 0`
     xuống dòng trọn câu (cả tối/sáng, cùng mã vẽ).
7. **Impulse Level chồng Chưa TF**
   - `Level (%)` dời lên trên-trái dưới `Lin`; hint giữa khung có lề,
     xuống dòng, màu cam; không còn đè nhau.
8. **Screenshot mode mới vào CI**
   - Exe nhận `--view=ioinput|iooutput|newspectrum|newtf|menuconfig|
     datamenu|tracemenu|graphsettings`, mở dialog/menu thật sau khi cửa sổ hiện.
   - I-O Config mở đúng tab Input/Output (`showIoConfig(tab)`).
   - Workflow chụp 8 mode × DPI150 mô phỏng × tối/sáng = 16 ảnh +
     `screenshot-count.txt`. **Tổng thống nhất 72 ảnh** =
     stage 1 + light 1 + DPI 6 + 8 màn×3 DPI×2 skin 48 + dialog/menu 16.
9. **Checklist nút/menu/tab/phím**
   - `CHECKLIST-NUT-MENU-TAB-PHIM.md` đối chiếu MenuBuilder/CommandBar/keyPressed.
   - Sửa kèm: Ctrl+Shift+E (SPL Config) trước đây bị Ctrl+E (Export) nuốt
     vì kiểm tra sau; nay kiểm tra trước.
10. **Manage Configurations**
    - Ghi ngay trong menu + dòng kết quả khi lưu:
      **chưa snapshot toàn bộ thiết bị/engine/tab**, chỉ lưu mode + Spectrum/TF.

## Selftest
- Thêm dòng PASS run156 trong `graphPaintPerfSelfTest` (ngân sách Ctrl
  386≤404, Bật Pink ≥56px, ô trace Data ≥112px, tiêu đề Lin còn >64px,
  SPL hẹp vừa chiều cao, tổng ảnh 72). PASS thật chờ CI chạy `--selftest`.

## File đã sửa (parent tải GitHub)
- `Source/MainComponent.cpp`, `Source/MainComponent.h`, `Source/Main.cpp`
- `Source/GraphPaint.cpp`
- `.github/workflows/build-windows.yml`
- `CHECKLIST-NUT-MENU-TAB-PHIM.md`, `BAO-CAO-SUA-RUN156.md`

## Giới hạn còn lại
- Chưa CI/ảnh thật/Bé Yêu duyệt bản này; DPI ảnh là mô phỏng global scale.
- Chưa test Windows/UMC204HD/loa thật WinMM/WASAPI/ASIO; SPL tương đối
  chưa calibrator; Impulse IR suy TF, chưa IR trực tiếp sweep/MLS.
- Manage Configurations chưa snapshot toàn bộ thiết bị/engine/tab.
- Auto Align khoan, không đưa vào vòng này.
