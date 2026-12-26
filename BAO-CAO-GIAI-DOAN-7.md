# BÁO CÁO GIAI ĐOẠN 7 — SUBMAP 2D/3D (gộp sửa theo phán quyết run 25)

Chuẩn tham chiếu: Make Noise PowerShell đã duyệt mới nhất — SubMap Bước 3,
Bước 6 và SubMap 3D Bước 1 đã duyệt. Giai đoạn 6 ĐẠT CÓ ĐIỀU KIỆN run 116,
được sang sửa Giai đoạn 7. Chỉ đề xuất **nhập tay DSP**, không tự ghi DSP.

## Mô hình điểm nguồn (ghi rõ giới hạn)

Mỗi sub là nguồn điểm đẳng hướng:
`p = Σ pol · 10^(gain/20) · exp(−j·k·r − j·2π·f·delay) / r`,
`k = 2πf/c`, `c = 331,3 + 0,606·T` (T = nhiệt độ °C nhập được).
Không mô hình thùng loa, hướng tính thật, phòng, phản xạ, mặt đất, gió.
Kết quả bắt buộc **kiểm chứng lại bằng TF** (Find Delay/Phase/Coherence)
trên hệ sub thật sau khi nhập DSP.

## Arc delay — định nghĩa và dấu

- Điểm tham chiếu: tâm vùng khán giả `(0, audDist + audDepth/2, earZ)`.
- Mặt sóng mục tiêu: sóng cầu đồng pha tại điểm tham chiếu, tức
  `d_i/c + delay_i` bằng nhau cho mọi sub.
- `delay_i = (d_max − d_i)/c ≥ 0`: sub **gần** điểm đích hơn (thường sub
  giữa) nhận delay **lớn** hơn, sub xa nhất delay 0.
- Công thức cũ `(d_i − d_giữa)/c` ngược dấu (delay thêm sub biên vốn đã
  xa hơn) đã bỏ. Golden: 6 sub ngang spacing 1,2 m, 63 Hz — delay biên
  0,000 ms, giữa 0,795 ms, độ đồng pha tại tâm 0,991 → 1,000.

## Bảng đối chiếu lỗi 1–7 phán quyết run 25

| # | Lỗi run 25 | Đã sửa |
|---|---|---|
| 1 | Chỉ 2/4/6/8, spacing/khán giả cố định | 2–8 sub **mọi số lượng**; End-Fired/Cardioid/Ngang/Chồng/Tự do kéo thả từng sub trên heatmap; nhập tọa độ x/y/z từng sub, spacing, vùng khán giả rộng/sâu/cách, tần số, nhiệt độ → vận tốc âm |
| 2 | Không delay/gain/polarity từng sub/stack, preset | Delay/gain/đảo cực từng sub; gán stack L/R từng sub + delay/gain/đảo riêng stack L và R (cộng vào hiệu dụng, CSV ghi cả hai); preset lưu/nạp `submap-preset.txt`, chụp A so sánh %±3dB/std/sau sân khấu |
| 3 | Không heatmap/polar/khán giả/%±3dB/3D | Heatmap màu dB so trung vị khán giả + khung khán giả; polar 72 góc bán kính 15 m; % điểm khán giả trong ±3 dB + lệch chuẩn + mức sau sân khấu + đồng pha tâm; 3D kéo xoay, lăn chuột zoom, vòng sóng lan từ từng sub, khung khán giả |
| 4 | Không auto-optimization, CSV/báo cáo/PNG | Tối ưu tự động hạ tọa độ delay/gain từng sub theo 3 mục tiêu (phủ đều khán giả / giảm sau sân khấu / cân bằng), không làm xấu điểm mục tiêu; xuất `submap.csv`, `submap-bao-cao.txt`, `submap.png` + sao chép |
| 5 | Arc delay chưa định nghĩa/golden dấu | Định nghĩa điểm tham chiếu + mặt sóng mục tiêu + công thức đúng dấu ở trên; golden chứng minh đồng pha tâm 0,991 → 1,000, không lệch thêm |
| 6 | Thiếu golden/bằng chứng CI | Selftest golden hình học/heatmap/audience/preset/export nối vào `--selftest` (dưới); link CI/digest/selftest.log/ảnh thật chờ CI điền |
| 7 | Máy thật | Phê duyệt có điều kiện riêng từng đường tới test bản 100%: bốn đường âm thanh, SubMap trên hệ sub thật, kiểm chứng TF sau nhập DSP |

## Selftest golden (nối vào `--selftest`)

`SELFTEST PASS stage7 submap geometry/arc/heatmap/audience/preset/export`

- c(25 °C) = 346,45 m/s; 2–8 sub mọi số lượng × 4 bố cục; chồng z tăng dần.
- Arc delay đúng dấu + đồng pha tâm (số ở trên).
- End-Fired 4 sub spacing λ/4 tại 63 Hz: trước−sau **22,9 dB**;
  Cardioid cùng điều kiện: **25,6 dB**.
- Heatmap lưới/biên, audience %±3 dB, polar 72 góc (sau 180° thấp hơn trước).
- Stack L delay/gain/polarity hiệu dụng trong CSV; preset lưu/nạp vòng
  tròn, preset sai bị từ chối.
- Auto-optimization từ cấu hình lệch delay/gain: không làm xấu mục tiêu,
  kết quả 80,6% trong ±3 dB, lệch chuẩn 2,47 dB.
- Báo cáo ghi mô hình điểm nguồn + nhập tay DSP.

Đã biên dịch/chạy thuật toán bằng stub JUCE tối thiểu trên máy Remy:
PASS toàn bộ. Không thay CI Windows/JUCE thật.

## Bảng trình Bé Yêu (chờ CI điền)

| Mục | Giá trị |
|---|---|
| CI run / link | Chờ CI |
| Artifact digest SHA-256 | Chờ CI |
| selftest.log | Chờ CI (kỳ vọng PASS stage7 như trên) |
| Ảnh thật exe + hộp SubMap 2D/3D | Chờ CI |
| Mã | `Source/Stage7.h/.cpp`, hộp SubMap trong `Source/MainComponent.cpp`, `Source/Main.cpp`, `CMakeLists.txt` |

## Giới hạn ghi rõ

- Mô hình điểm nguồn đẳng hướng một tần số; chưa quét đa tần số, chưa
  hướng tính thùng thật, chưa phòng/phản xạ/mặt đất.
- Auto-optimization chỉ chỉnh delay/gain (không dời vị trí, không đảo cực).
- Preset một file `submap-preset.txt` cạnh exe; so sánh A/B một mốc.
- Chưa Windows/UMC204HD/hệ sub thật; phê duyệt có điều kiện từng đường
  tới bản 100% + kiểm chứng TF sau nhập DSP.
