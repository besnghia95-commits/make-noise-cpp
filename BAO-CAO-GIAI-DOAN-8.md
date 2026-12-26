# BÁO CÁO GIAI ĐOẠN 8 — GIAO THOA + AUTO X-OVER + CHỐNG HÚ + AUTO ALIGN

Chuẩn tham chiếu: Make Noise PowerShell đã duyệt mới nhất — v0617 Auto
Phase ưu tiên delay nhỏ, v0619 Giao Thoa 4 vị trí mic, v0622 preset
Giao Thoa, v0623 gợi ý slope Auto X-over trong hộp, v0625 Delay
ms↔mét theo nhiệt độ, v0629 chống hú tự chạy khi cột RTA nhảy.
Giai đoạn 7 ĐẠT CÓ ĐIỀU KIỆN run 118, được sang sửa Giai đoạn 8.

**Mọi đề xuất chỉ nhập tay DSP. Không tự mute, không tự ghi DSP,
không tự cắt audio.** Đo lại Tổng bằng TF sau khi nhập để kiểm chứng.

## Phạm vi đã dựng

| Hạng mục | Đã dựng |
|---|---|
| Lượt đo Full/Sub/Total | Hộp Giao Thoa: Đo/Giữ Full, Đo/Giữ Sub, Đo/Giữ Tổng trực tiếp từ TF đang chạy, hoặc chọn trace Capture đã chụp cho từng lượt. Phần mềm **không tự mute** — hướng dẫn ghi rõ tự tắt loa còn lại ở DSP khi đo từng loa. Tổng đo thật so với Tổng dự đoán tại điểm giao trong báo cáo |
| 4 vị trí mic (v0619) | Vị trí mic 1–4, mỗi vị trí đủ Full/Sub/Total; phân tích từng vị trí + delay chung tối ưu tổng điểm có trọng số Coherence; cảnh báo vị trí nào xấu đi với delay chung |
| Điểm giao/phase | Điểm giao \|Full\|=\|Sub\| trong 40–250 Hz chỉ trên vùng Coherence ≥50% (chưa giao thì ghi rõ điểm gần nhất), lệch pha Sub−Full tại điểm giao, Coherence hai loa, đồ thị Full/Sub/Tổng trước/Tổng dự đoán + vạch điểm giao |
| Auto Phase/Auto Align (v0617) | Quét delay thêm vào Sub ±20 ms bước 0,01 ms × đảo cực, điểm cộng hưởng vùng fc/√2–fc·√2 có trọng số Coherence; **ưu tiên delay nhỏ**: trong các ứng viên kém điểm tốt nhất không quá 0,05 dB chọn \|delay\| nhỏ nhất. Delay âm quy về delay Full dương tương đương; kèm đảo cực Sub, cân gain Sub tại điểm giao (kẹp ±6 dB). Kéo thanh delay/đảo cực xem trước Tổng dự đoán ngay |
| Delay ms↔mét (v0625) | Ô nhiệt độ °C, `c = 331,3 + 0,606·T`, báo cáo ghi delay ms và mét tương đương |
| Auto X-over (v0623) | Thử điểm cắt 60–160 Hz × slope 12/18/24/36/48 dB/oct (Linkwitz-Riley bậc chẵn, Butterworth 18), mô hình phức HP cho Full + LP cho Sub cộng phức + quét delay/đảo cực, chọn phẳng nhất vùng fc/2–2fc, hòa thì ưu tiên slope 24/delay nhỏ/fc gần 100 Hz. Slope chọn tay trong hộp cũng có |
| Chống hú tự động (v0626–v0629) | **Tự chạy khi engine/RTA đang chạy**, không cần bật/tắt, không cần mở hộp. Đỉnh hẹp cao hơn lân cận ≥7 dB và hơn nền chung ≥10 dB, bền ≥0,6 s mới xác nhận; Ring-out khi nền sụt nhanh mà đỉnh còn kéo dài; tối đa 8 notch; dấu cột đỏ đúng mức thật + nhãn Hz trên RTA, vạch đỏ + nhãn Hz trên Spectrograph, đường vàng đứt hõm notch **dự đoán chưa áp DSP**; mờ dần và xóa sau 6 s hết hú; notch đề xuất gain/Q + xuất CSV. Không tự cắt audio/ghi DSP |
| Preset/báo cáo (v0622) | Lưu/nạp `giaothoa-preset.txt` (cấu hình + trace 4 vị trí), xuất `giaothoa-bao-cao.txt` + sao chép, xuất `chong-hu-notch.csv` + sao chép |

## Selftest golden (nối vào `--selftest`)

`SELFTEST PASS stage8 giaothoa/autophase/4mic/xover/chonghu/preset/export`

- Full/Sub giao nhau 99,9 Hz, lệch pha −108° (Sub trễ 3 ms) →
  Auto Phase đề xuất **delay Full 2,66 ms** (ưu tiên delay nhỏ, kém
  điểm cộng hưởng tối ưu không quá 0,05 dB), điểm cộng hưởng vùng
  giao −1,51 → 2,82 dB.
- Sub sớm 2,5 ms → delay Sub 2,5 ms; ngược cực → đảo cực Sub với
  delay nhỏ, không dùng delay dài thay thế.
- 4 vị trí mic (Sub trễ 2,8–3,2 ms) → delay chung Full 2,66 ms.
- Delay ms↔mét: 25 °C, 3 ms = 1,039 m, quy đổi hai chiều khớp.
- Auto X-over: Full/Sub phẳng, Sub trễ 2 ms → điểm cắt 100 Hz,
  Linkwitz-Riley 24 dB/oct, bù delay −1,90 ms, phẳng RMS 0,02 dB;
  LR24 tại fc: Full/Sub cùng −6 dB.
- Chống hú: đỉnh hẹp 1002 Hz thoáng qua 0,2 s chưa báo; bền ≥0,6 s
  → dấu Hz + notch −12,0 dB Q29; nền sụt 20 dB đỉnh sụt 3 dB →
  Ring-out; hết hú 6 s dấu xóa; đỉnh rộng của nhạc không báo nhầm.
- Preset lưu/nạp vòng tròn 4 vị trí; báo cáo/CSV ghi rõ nhập tay DSP.

Đã biên dịch/chạy thuật toán bằng stub JUCE tối thiểu trên máy Remy:
PASS toàn bộ như trên. Không thay CI Windows/JUCE thật.

## Bảng trình Bé Yêu (chờ CI điền)

| Mục | Giá trị |
|---|---|
| CI run / link | Chờ CI |
| Artifact digest SHA-256 | Chờ CI |
| selftest.log | Chờ CI (kỳ vọng PASS stage8 như trên) |
| Ảnh thật exe + hộp Giao Thoa + dấu chống hú | Chờ CI |
| Mã | `Source/Stage8.h/.cpp`, hộp Giao Thoa trong `Source/MainComponent.cpp`, dấu hú `Source/GraphPaint.h/.cpp`, `Source/MainComponent.h`, `Source/Main.cpp`, `CMakeLists.txt` |

## Giới hạn ghi rõ

- Chống hú chạy trên dải RTA Oct hiện tại (độ phân giải dải, không
  phải FFT hẹp từng Hz); đỉnh hú nằm giữa hai dải có thể lệch nhãn
  Hz theo tâm dải. Chưa kiểm chứng mic/loa thật, chưa đo độ trễ
  phát hiện trên dàn thật.
- Mô hình X-over analog Linkwitz-Riley/Butterworth; định nghĩa
  slope/Q của DSP thật có thể khác, bắt buộc đo lại sau khi nhập.
- Auto Phase tối ưu trên trace đã đo tại vị trí mic đã chọn; đổi vị
  trí mic/gain/delay DSP xong phải đo lại. Ưu tiên delay nhỏ đánh
  đổi tối đa 0,05 dB điểm cộng hưởng để tránh delay alias dài.
- Preset một file `giaothoa-preset.txt` cạnh exe.
- Chưa Windows/UMC204HD/loa thật; phê duyệt có điều kiện riêng từng
  đường âm thanh + Giao Thoa/chống hú trên dàn thật tới bản 100%.
