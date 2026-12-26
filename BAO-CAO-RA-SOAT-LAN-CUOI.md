# Báo cáo rà soát lần cuối — sửa KHÔNG ĐẠT giao diện/chức năng

Ngày: 2026-12-26. Bản: Make Noise C++ `stage1-clean`, tiêu đề **MAKE NOISE 0.9.0**.
CI run126 Spectrum thành công nhưng chưa đủ; bản này gộp sửa lớn, **chưa CI**,
chờ CI mới + selftest hồi quy + ảnh từng màn rồi trình Bé Yêu. Không khẳng định
đạt trước phán quyết và test máy thật của Nguyen.

## Đối chiếu ảnh Nguyen: Suite TF View vs Make Noise cũ

| Hạng mục | Suite (ảnh) | Make Noise cũ | Đã sửa |
|---|---|---|---|
| TF View | 3 khung Lin/Phase/Magnitude | Oscilloscope chiếm trên, 1 khung đen gộp Mag/Phase | 3 khung riêng Lin 24% / Phase 36% / Magnitude còn lại |
| Lin | Level (%) −100..100, Time (ms) −40..+40 | không có | trục/lưới/nhãn đủ, IR suy từ TF, hint khi chưa TF |
| Phase | −180..180°, Frequency (Hz) log | không trục | nhãn 30°, Hz 31.5–16k, unwrap thang tự động |
| Magnitude | Level (dB) trái, Coherence phải, Hz dưới, Oct phải-dưới | chữ tiêu đề bị nút X cắt | dB −18..+18 bước 3, Coh 0–100% phải, Oct trong khung Magnitude |
| Oscilloscope | chọn riêng | luôn chiếm TF | nút **Oscilloscope** bật/tắt riêng; tắt = TF đủ 3 khung |
| Thanh cam | vừa, chữ rõ | chữ xanh nhỏ khó thấy | giữ 36px, chữ đen đậm 19, tương phản cao |
| Font | rõ | nhỏ | nút/combo/menu/popup/editor 15, nhãn 14 đậm, trục 12.5, tiêu đề khung 15 đậm |
| Chữ nội bộ | không | “Giai đoạn 9”, `-inf`, `Frames`, Golden, endpoint | bỏ/thay tiếng Việt: “chưa có tín hiệu”, “Đang/Chưa chạy đo”, “Tự kiểm tra đo”, “thiết bị/driver” |
| Dropdown trống | có nội dung | capture/thiết bị trống | placeholder “Chưa có trace Capture — chụp TF trước”, “Chưa thấy thiết bị thu/phát…” |
| Ctrl/Data | gọn nhóm | nút dài một cột khó tìm | nhóm: Chế độ đo / Thiết bị-I-O / Bộ phát-Cực tính / Công cụ / TF / SPL-Oscilloscope / Nâng cao; Data: Trace đã chụp |
| Logo | — | cắt góc phải | hộp lùi 10px khỏi mép phải (run126), tiêu đề chừa 48px |
| Hộp thoại | nhất quán | nền/font lệch | LookAndFeel mặc định toàn app, nền hộp theo Sáng/Tối, hàng 40px, info 15 |

Spectrum View giữ nguyên run126 (RTA cột xanh trục 46/30, Spectrograph, hint,
crosshair), chỉ tăng cỡ chữ trục 11→12.5.

## Bảng kiểm từng nút / menu / tab

Mọi nút dưới đây có handler thật trong mã; chưa CI nên trạng thái là
“đã nối, chờ CI/ảnh/test máy thật”, không nút giả.

| Khu vực | Nút/mục | Việc thật |
|---|---|---|
| Menu File | Lưu/Nạp cài đặt, Sao chép/Xóa trace, Thoát | settings schema+.bak, clipboard ASCII, xóa trace chọn |
| Menu Config | I/O (làm mới/mở/4 đường), Measurement (1–4 engine, TF bật/tắt, thêm engine), Generator (4 dạng đầu + Pink) | đổi backend/engine/generator thật |
| Menu Options | Spectrum Oct, Weighting, FFT, Đặt lại trung bình, Xóa Peak | áp engine đang chọn |
| Menu View | Data/Ctrl/Tab/Command Bar, Spectrum/TF View, Meters, Preset 1–9 lưu/nạp, Skin Sáng/Tối, Graph Settings, Real Time/Impulse/SPL, SPL readout | ẩn/hiện/đổi màn/preset thật, tick trạng thái |
| Menu Command | Capture/All, Reset Avg, Tìm độ trễ, dB +/−/xóa/Clear All, Peak Hold, Auto PEQ, Giao Thoa/Chống hú, SubMap, Cực tính, Tự kiểm tra đo | handler thật từng mục |
| Menu Window/Help | Default Tab, Spectrum/TF View, Phím tắt F1, Giới thiệu | chuyển màn/hiện hướng dẫn |
| Tab | tab chọn, ô chọn tab, nút + thêm tab | lưu/khôi phục trạng thái từng tab |
| Command Bar | Data Bar, Capture, Capture All, Reset Avg, Spectrum View, TF View, Clear All dB, dB +, dB −, Ctrl Bar | 10 nút thật, tooltip phím tắt |
| Data Bar | ☰ sắp xếp/ẩn/hiện/sao chép/xóa, tìm trace, ô trace, Ẩn/Hiện, Xóa chọn, Xóa đã chụp, trạng thái thiết bị | trace thật; trống hiện placeholder |
| Ctrl Chế độ | Real Time, Impulse, SPL, Peak Hold | đổi mode/đỉnh RTA |
| Ctrl Thiết bị | đường âm thanh, thu, phát, rate, buffer, Làm mới, Mở, Chạy, Dừng | WinMM/WASAPI/ASIO một thiết bị chung |
| Ctrl Bộ phát | Pink −48, Loopback Pink −24 (cảnh báo), Phân tích loopback, Tự kiểm tra, Xóa Peak, dạng/tần số/mức, Phát, Nạp WAV, Cực tính | generator 8 dạng, WAV resample, polarity bù trễ |
| Ctrl Công cụ | Auto PEQ, số sub, SubMap, Giao Thoa/Chống hú | mở hộp thật; Auto PEQ mở cả khi chưa trace kèm hướng dẫn |
| Ctrl TF | Tìm độ trễ, Chụp TF/All, số engine, TF chọn, Avg, TF bật/tắt, trễ ô+thanh trượt, tên TF/Spectrum, màu, thiết bị chung, Phổ Z/A/C, trung bình phổ, FFT, Mea/Ref | áp TF/Spectrum engine đang chọn |
| Ctrl SPL/Scope | SPL Z/A/C, Fast/Slow, Cal Offset, Đặt lại, Xuất log, **Oscilloscope bật/tắt**, timebase, volt, trigger, đóng băng | SPL tương đối, scope riêng |
| Ctrl Nâng cao | Mic Correction nạp/tắt, Import CSV, Coherence blanking, Group Delay, Phase Unwrap, Delay Tracking, MTW bắt đầu/dài/Tính | áp thật lên Spectrum/TF |
| Hộp Auto PEQ | tick trace, target Flat/House/tùy biến/CSV, nạp CSV, Tính, sửa điểm, Áp dụng, Xuất text/CSV, Đóng | before/after dự đoán, nhập tay DSP |
| Hộp SubMap | số/bố cục/mục tiêu, spacing/freq/nhiệt độ/khán giả, Áp bố cục, Arc, Tối ưu, Heatmap/Polar/3D, preset, so A, CSV/báo cáo/PNG, Đóng | mô hình điểm nguồn, nhập tay DSP |
| Hộp Giao Thoa | vị trí mic, nhiệt độ, slope, Phân tích, Auto X-over, Full/Sub/Total, giữ lượt, áp tối ưu, đảo cực, preset, báo cáo, notch CSV, thanh trễ, Đóng | Auto Phase/X-over/chống hú đề xuất |
| Graph Settings | dB trên/dưới, Hz thấp/cao, OK/Hủy | áp thang đồ thị ngay |
| Phím tắt | B/O/A/U/S/T/R/I/P/V/L/G/Y/E/K, Space/Shift+Space, 1–9/Shift+1–9, Alt+P/M/X/H/A/G/N/S, Ctrl+S/T/↑/↓/Y/X/P, =/−, mũi tên, F1 | không cướp khi đang gõ ô chữ |

## Workflow chụp ảnh

Exe nhận `--view=spectrum|tf|scope|impulse|spl|autopeq|submap|giaothoa`
(không ghi settings). Workflow chụp 8 màn × DPI mô phỏng 100/125/150 ×
Tối/Sáng = 48 ảnh `screenshot-<màn>-dpi<NNN>-<dark|light>.png` + status từng
ảnh, ngoài ảnh stage/light/DPI cũ. DPI là JUCE global scale mô phỏng, không
phải DPI Windows/per-monitor máy Nguyen.

## Selftest bổ sung

`graphPaintPerfSelfTest`: layout TF 3 khung (Lin<Phase<Magnitude, trục
52/28, log Hz), vẽ TF chưa dữ liệu Sáng/Tối có trục/lưới/hint không đen
trống; giữ selftest Spectrum run126 + hồi quy settings/stage5–9.

## Kiểm tra tĩnh (chưa CI)

- Ngoặc cân bằng mọi file Source.
- Grep không còn chuỗi hiển thị `Giai đoạn 9 (giữ`, `-inf dBFS`, `Frames `,
  `Golden tự`, `endpoint/driver`.
- Chuỗi tiếng Việt qua `fromUTF8`/`U(...)`; snprintf tự kiểm bọc UTF-8.
- YAML workflow parse được.

## Giới hạn còn lại

Chưa CI/ảnh/exe mới; chưa test Windows/UMC204HD/loa thật, DPI thật
100/125/150 + per-monitor, 4 đường âm thanh, nhập tay DSP đo lại, SPL
calibrator, Setup/ký số/giấy phép/khóa key. Lin/Impulse/MTW suy từ TF dải
Oct, chưa IR sweep trực tiếp/RT60. Chỉ trình Bé Yêu sau CI + ảnh đủ màn.
