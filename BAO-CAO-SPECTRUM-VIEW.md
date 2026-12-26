# BÁO CÁO DỰNG LẠI SPECTRUM VIEW CHUẨN SUITE — Make Noise C++

Yêu cầu gốc của anh Nguyen (2026-12-26 23:20 +07): “Dựng lại phần
Spectrum view chuẩn suite coi”. Ảnh máy anh trước khi sửa: RTA đen
trống, Spectrograph dưới trống, chữ trái vỡ dấu, logo góc phải cắt,
readout/cursor chưa rõ. Chuẩn đối chiếu: hồ sơ
`workspace/your_files/smaart-frame/HO-SO-GIAO-DIEN-SMAART-SUITE.md`
(đo ảnh 1920×1040: Data/Ctrl ~10%, giữa ~79,1%, readout cam cao
32px chữ xanh #009B05, khung đồ thị viền trắng, dải nhãn trục trái
~49px, dải nhãn tần số dưới ~33px, cột RTA xanh #009B05 khe đen,
nhãn dB bước 12, nhãn Hz log 31.5–16k, crosshair + readout Hz/dB,
ô chọn kênh phải-trên, Oct phải-dưới, Command Bar 10 nút #646B70).
Không logo/asset hãng.

## Đã sửa gộp một lần

| Điểm trong ảnh máy anh | Cách sửa |
|---|---|
| RTA đen trống, thang trục gần như không nhãn | Khung vẽ RTA lùi dải nhãn trái 46px + dải Hz dưới 30px (`spectrumPlotArea`), nhãn dB bước 12 theo thang đang chọn (mặc định −12…−96), lưới ngang/dọc mờ, nhãn Hz log 31.5/63/125/250/500/1k/2k/4k/8k/16k đúng vị trí log, cột xanh #009B05 theo vị trí log thật của tâm dải (không chia đều chỉ số), khe đen 1px, Peak vàng, tiêu đề “RTA + tên engine + FFT” góc trái-trên |
| Spectrograph dưới trống không ghi lý do | Khung riêng lùi trái 46px/dưới 20px, nhãn dB + Hz, tiêu đề Spectrograph, màu theo mức trong thang dB đang chọn; chưa chạy/chưa có tín hiệu ghi rõ giữa khung |
| Chưa mở thiết bị mà đồ thị trống | Ghi rõ giữa RTA: “Chưa mở thiết bị — chọn soundcard, bấm Mở thiết bị rồi Chạy ở thanh phải” / “Đang dừng đo — bấm Chạy…” / “Đang chạy — chờ dữ liệu phổ đầu tiên”. Cột ở mức sàn không vẽ cột giả |
| Readout/cursor chưa rõ | Readout cam 32px giữ nguyên; rê chuột trên RTA/Spectrograph hiện crosshair dọc+ngang + điểm giao, readout hiện tên engine + Hz/kHz + dBFS + Peak; chưa có dữ liệu vẫn hiện Hz con trỏ + hướng dẫn mở thiết bị; rời chuột xóa crosshair, readout về “Con trỏ: rê chuột trên RTA” |
| Ô Phổ Vào/Oct | Phổ Vào góc phải-trên, Oct góc phải-dưới **trong khung vẽ** (theo `spectrumPlotArea`, khớp pixel cột), vẫn là ô chọn thật đổi kênh/banding như cũ |
| Chữ trái vỡ dấu | Nguyên nhân: chuỗi tiếng Việt thô trong `AudioEngine`/backend/Loopback chưa qua `juce::String::fromUTF8` (trạng thái “Chưa mở thiết bị” hiện mojibake). Đã bọc UTF-8 toàn bộ chuỗi non-ASCII còn sót trong Source (AudioEngine, WinMM/WASAPI/ASIO, LoopbackAnalyzer, CommandBar tooltip, hộp Auto PEQ/SubMap/Giao Thoa, Stage7 báo cáo); rà soát không còn chuỗi thô ngoài `fromUTF8/U(...)` |
| Logo góc phải cắt | Hộp logo lùi 10px khỏi mép phải + 3px trên/dưới, tiêu đề tab chừa 48px phải, nét vẽ không chạm mép cửa sổ |
| Tỉ lệ Data/Ctrl/Command | Giữ tỉ lệ Suite đã có: Data/Ctrl 10% kẹp 140–220px (dưới 900px tối đa 150px), menu 22px, tab 29px, readout 32px, Command Bar 38px 10 nút đúng thứ tự hồ sơ; RTA 68% / Spectrograph phần còn lại của vùng giữa |

Không mất chức năng: mọi nút/ô chọn/phím tắt giữ nguyên (Real
Time/Impulse/SPL, Peak Hold, thiết bị, Generator, Auto PEQ Alt+P,
SubMap Alt+M, Giao Thoa Alt+X, Capture, zoom, Locked Cursor, chống
hú dấu Hz trên RTA/Spectrograph theo thang log mới). Skin Sáng/Tối:
khung đồ thị đen cả hai skin như Suite, nhãn trục đổi màu theo skin,
panel/nút theo skin cũ. DPI: layout theo pixel logic JUCE, ảnh CI
--dpi100/125/150 mô phỏng global scale như trước.

## Selftest bổ sung (trong `graphPaintPerfSelfTest`, chạy qua `--selftest`)

- `PASS Spectrum View layout trục 46/30/20 + log Hz` — kiểm tra
  `spectrumPlotArea/spectroPlotArea` lùi đúng dải trục và
  Hz↔frac log khứ hồi 1000Hz, hai đầu 20Hz/20kHz.
- `PASS Spectrum View chưa mở thiết bị có hint + crosshair, Sáng/Tối`
  — vẽ offscreen trạng thái rỗng + hint + crosshair cả hai skin,
  ảnh nhiều màu (không đen trống một màu).
- Hồi quy paint Spectrum/TF/Impulse/SPL + hiệu năng giữ nguyên.

## Kiểm tra tĩnh đã làm (chưa CI)

- Ngoặc `{}` cân bằng mọi file Source sửa/thêm.
- Grep chuỗi tiếng Việt thô: không còn ngoài `fromUTF8/U(...)`
  (chuỗi nối dòng trong cùng `fromUTF8(...)` là hợp lệ).
- Rà soát tay điểm nối: `MainComponent::paint` truyền
  `engineRunning/spectrumHint/cursor*`, `mouseMove` đọc theo khung
  vẽ mới, `resized` đặt ô chọn theo khung vẽ, logo/title không chồng.

## Bảng trình Bé Yêu — chờ CI điền

| Hạng mục | Giá trị |
|---|---|
| CI run/link | Chờ CI |
| Digest artifact | Chờ CI |
| selftest.log | Chờ CI (kỳ vọng thêm 2 dòng PASS Spectrum View) |
| Ảnh thật tối/sáng/DPI | Chờ CI chụp exe |
| Ảnh máy Nguyen sau sửa | Chờ anh test: mở exe → Spectrum View → Mở thiết bị → Chạy, RTA cột xanh nhảy, Spectrograph có vệt màu |

## Giới hạn ghi rõ

- Chưa CI Windows/JUCE thật trong vòng này, chưa khẳng định exe chạy;
  parent tải lên GitHub rồi CI xác nhận.
- DPI 100/125/150 trong CI là mô phỏng global scale, chưa DPI
  Windows/per-monitor trên máy anh.
- Chưa test UMC204HD/loa thật: cột RTA/Spectrograph trên dàn thật,
  chống hú dấu Hz, hiệu năng máy yếu vẫn phê duyệt có điều kiện
  từng đường tới checklist máy thật.
- Font Segoe UI (font gốc Suite chưa kiểm chứng), không logo/asset hãng.

## File parent cần tải lên GitHub

`Source/GraphPaint.h`, `Source/GraphPaint.cpp`,
`Source/MainComponent.h`, `Source/MainComponent.cpp`,
`Source/CommandBar.cpp`, `Source/AudioEngine.h`,
`Source/AudioEngine.cpp`, `Source/WinMmBackend.cpp`,
`Source/WasapiBackend.cpp`, `Source/AsioBackend.cpp`,
`Source/LoopbackAnalyzer.cpp`, `Source/Stage7.cpp`,
`BAO-CAO-SPECTRUM-VIEW.md`.
