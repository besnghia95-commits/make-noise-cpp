# Báo cáo Giai đoạn 4 — Make Noise C++ bản sạch

Ngày: 2026-12-26

## Chốt của Nguyen
- Giữ lõi đo, dựng lại lớp giao diện/cài đặt sạch.
- Khung giao diện quen mắt kiểu Suite, không logo/asset hãng.
- Không nút giả, không chức năng giả.
- Mỗi giai đoạn giao 1 ảnh thật.

## Đã làm
- Giữ nguyên lõi Spectrum/TF, driver WinMM/WASAPI/ASIO.
- Tách SettingsStore/CaptureStore riêng.
- Schema cài đặt đầy đủ, .bak khi hỏng, không ghi đè bản tốt.
- Selftest mở rộng, nhãn tiếng Việt có dấu phần chạm tới.
- CI chụp ảnh thật screenshot-stage.png.

## Chưa đạt/chưa kiểm chứng
- Đang CI bản sạch, chưa phán quyết Bé Yêu.
- Chưa Windows/UMC204HD/loa thật, DPI/hiệu năng chưa đo.
- JUCE tạm/assertions còn nợ.
- Ảnh thật chờ CI chụp; chưa có ảnh thì không thay minh họa.

## Khung giao diện chuẩn Suite (2026-12-26)
- Menu File/Config/Options/View/Command/Window/Help nền #A5A5A5 chữ đen, mọi mục nối chức năng thật; hàng tab Default Tab nền than #202326.
- Data Bar trái và Ctrl Bar phải mỗi bên 10% bề ngang (tối thiểu 96px), cuộn dọc; mọi điều khiển cũ nằm trong hai thanh này, truy cập thật. Vùng giữa readout cam #FFA300 chữ xanh #009B05 cao 32px + đồ thị đen viền trắng; Spectrum View hiện RTA/Spectrograph, TF View hiện Oscilloscope/TF.
- Command Bar dưới 10 nút thật đúng thứ tự hồ sơ: Data Bar/Capture/Capture All/Reset Avg/Spectrum View/TF View/Clear All dB/dB +/dB -/Ctrl Bar, nền #646B70. Reset Avg xóa trung bình phổ/Peak; dB +/- lệch trace TF đang chọn 1dB trong phiên, Clear All dB xóa mọi lệch; không nút giả.
- Màu than #1C2022/#202326, Data #0A0A0A, nút xám #646B70, RTA/readout xanh #009B05; không logo/asset hãng. Kiểm tra tĩnh ngoặc/điều khiển, chưa CI/ảnh thật bản khung này.

## Chuẩn engine/logic/font/nút/menu/phím tắt (2026-12-26, Nguyen chốt)
Font thật Suite chưa kiểm chứng trong hồ sơ: dùng Segoe UI Windows — menu/tab/Command/nút/ô chọn/popup 13, nhãn 12, readout 16 đậm, tiêu đề 15 đậm. Nút bo góc 3px, hover sáng, nhấn tối, trạng thái chọn #92969E; tooltip tiếng Việt cho Command Bar/Chạy/Dừng/Pink/Tìm độ trễ. Menu cao 22, tab 29, readout 32, Command Bar 38 (nút ~30) theo hồ sơ; Data/Ctrl 10% kẹp 160–220px để chữ không vỡ ở cửa sổ 1180 (Suite 192px ở 1920). Ô kênh Phổ Vào góc phải-trên khung RTA, ô Oct góc phải-dưới khung RTA/TF như ảnh hồ sơ. Tiêu đề Data/Ctrl đổi Spectrum/Transfer Function theo màn.

| Nút/menu | Chức năng thật | Phím |
|---|---|---|
| Data Bar | Ẩn/hiện thanh trái | B |
| Capture | Chụp TF engine chọn vào lịch sử | Space |
| Capture All | Chụp mọi engine TF | Shift+Space |
| Reset Avg | Xóa trung bình phổ/Spectrograph/Peak | V |
| Spectrum View | Màn RTA/Spectrograph | S (R = Real Time) |
| TF View | Màn Oscilloscope/TF | T |
| Clear All dB / dB + / dB - | Xóa/dời lệch dB trace chọn 1dB | Ctrl+Y / Ctrl+↑ / Ctrl+↓ (Y xóa trace chọn) |
| Ctrl Bar | Ẩn/hiện thanh phải | O |
| File | Lưu/nạp cài đặt, sao chép trace ASCII, xóa trace, Thoát | Alt+F4 |
| Config ▸ I/O | Làm mới/mở thiết bị, chọn backend WinMM/WASAPI/ASIO | Alt+A |
| Config ▸ Measurement | Số engine 1–4, TF bật/tắt, thêm engine | Alt+G, Ctrl+S/Ctrl+T |
| Config ▸ Generator | Pink/Sine/Vuông/Sweep, bật/tắt Pink -48 | Alt+N, G |
| Options | Oct phổ, Weighting Z/A/C, FFT 8192/16384, Reset Avg, Xóa Peak | V |
| View | Data/Ctrl/Tab/Command, Spectrum/TF, Meters, SPL readout | B/O/A/U/S/T/Shift+E/K |
| Command | Capture/All, Reset Avg, Delay Finder, dB trace, Auto PEQ, Giao Thoa/Chống hú, SubMap, cực tính, Golden | Space/Shift+Space/V/L |
| Window | Default Tab, Spectrum, TF | S/T |
| Help | Danh sách phím tắt, giới thiệu | F1 |
| SPL | Hiện SPL tương đối trên readout/Ctrl | K / E |

Phím không cướp khi đang gõ trong ô chữ; Space không cướp khi ô chọn đang focus. Các chức năng này đã dựng thật ở mục bổ sung cuối báo cáo. Lõi đo không đổi. Kiểm tra tĩnh ngoặc đạt; chưa CI/ảnh thật bản này.

## Chức năng bổ sung theo chốt "làm các chức năng chưa có luôn" (2026-12-26)

| Chức năng | Cách dùng thật | Phím |
|---|---|---|
| Impulse Mode | Nút Impulse ở Ctrl Bar; IR suy từ Magnitude/Phase/Coherence TF hiện tại, trục ms, chưa có TF thì trống ghi rõ không bịa số | I |
| SPL Mode riêng | Nút SPL; màn lớn A/C/Z + LAeq phiên + Peak A, tương đối chưa calibrator Cal Offset 0 | Alt+H |
| Peak Hold | Nút chốt Peak Hold ở Ctrl Bar, bật lại xóa đỉnh cũ đo lại | P |
| Locked Cursor/zoom | Ctrl+click đặt khóa Hz, Ctrl+P khóa đỉnh RTA, Ctrl+X xóa; =/− zoom dB, Ctrl+=/− zoom tần số, mũi tên cuộn trục | như cột trái |
| View Preset 1–9 | Lưu/gọi bố cục thật: màn, mode, Data/Ctrl/Tab/Command/Meters, skin, thang dB/tần số; menu View hoặc phím | 1–9 gọi, Shift+1–9 lưu |
| Skin Manager | View ▸ Skin Sáng/Tối đổi màu panel/nút/chữ thật | Ctrl+Shift+X xoay |
| Graph Settings | Nút bánh răng góc phải dưới vùng giữa; hộp thoại chỉnh dB trên/dưới, tần số thấp/cao áp dụng ngay | Alt+S/T/I |
| Data Bar ☰/tìm kiếm | ☰ sắp xếp A-Z/mới nhất, ẩn/hiện tất cả, sao chép ASCII, xóa trace; ô tìm lọc trace theo tên khi gõ, đếm n/tổng | — |
| + thêm tab | Nút + cạnh ô tab tạo tab thật, mỗi tab nhớ màn/mode/Data/Ctrl riêng, chuyển qua lại bằng ô tab | — |
| Đóng khung TF | Nút X góc trái trên khung TF ẩn khung (Oscilloscope full), nút +TF hiện lại | — |

Giới hạn thật: IR là suy từ TF dải Oct hiện tại, chưa phải đo IR FFT dài/RT60/STI như Impulse Mode đầy đủ của Suite; SPL chưa calibrator nên chỉ tương đối; preset/tab lưu trong phiên, chưa ghi settings.json. Lõi đo không đổi. Kiểm tra tĩnh ngoặc đạt; chưa CI/ảnh thật bản này.
