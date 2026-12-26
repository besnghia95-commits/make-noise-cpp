# BÁO CÁO GIAI ĐOẠN 5 — MAKE NOISE C++ (bản sạch)

Chuẩn: PowerShell đã duyệt mới nhất (Nguyen chốt 2026-12-26 đổi chuẩn C++
sang bản đã duyệt mới nhất). Giai đoạn 4 ĐẠT CÓ ĐIỀU KIỆN run110C.
Khung Suite, nút thật, không nút giả. Ảnh thật + CI: chờ CI run mới.

## Đối chiếu phán quyết cũ run21

| # | Lỗi cũ | Đã sửa |
|---|---|---|
| 1 | SPL chỉ A tương đối, Cal Offset cố định 0 | SPL Z/A/C chọn được, Fast 125ms/Slow 1s, Leq/Lmax/Lmin/L10/L50/L90 (histogram 1dB), Cal Offset nhập cộng thật vào mọi số đọc, nút Đặt lại SPL/Leq, nút Xuất log SPL ghi `spl-log.txt` + sao chép. Vẫn ghi rõ tương đối dBFS+Cal Offset, chưa calibrator thì chưa phải dB SPL tuyệt đối |
| 2 | Generator thiếu White/WAV/Pink Sweep/SMPTE, mức peak/RMS lẫn, Square ×0,7 không giải thích, không xác nhận nguy hiểm | 8 dạng: Pink/White/Sine/Vuông/Sweep log/WAV nạp file thật/Pink Sweep/SMPTE 60Hz+7kHz 4:1. Chỉnh tần số + mức RMS dBFS, nhãn peak dự kiến theo crest factor (Sine +3,01, Vuông 0, nhiễu +12). Mức >−24 dBFS hoặc Vuông: hộp cảnh báo xác nhận đã giảm gain loa, Hủy là mặc định |
| 3 | Sweep `sin(2π·f(t)·t)` sai pha, lặp | Pha tích phân từng mẫu `phase += 2π·f(t)/sr`, f log 20→20k trong 10s, one-shot tự dừng, xong giữ Magnitude + tự Capture TF |
| 4 | Scope block cuối 1024, cấp phát/đua callback, không trigger/timebase/volt/cursor/đóng băng | Ring cố định 16384 mẫu/kênh, callback chỉ ghi không cấp phát; trigger cạnh lên mức nhập, timebase 5/20/100ms, volt ±0,1/±0,5/±1,0, nút Đóng băng Scope. Cursor Hz khóa Ctrl+click giữ từ GĐ4 |
| 5 | Polarity trễ 0, không cổng chất lượng | Bù Delay TF đang chọn, cổng chất lượng \|corr\|≥0,5 + RMS đủ lớn mới kết luận cùng/ngược cực, còn lại ghi chưa rõ + hướng dẫn phát Pink/Tìm độ trễ |
| 6 | Nợ GĐ4/JUCE | GĐ4 đạt có điều kiện run110C, JUCE 9.0.7 assertions bật, giấy phép ghi rõ chưa mua/chưa bán |
| 7 | Máy thật | Điều kiện riêng từng đường tới bản 100%: WinMM/WASAPI/ASIO, SPL/Generator/Scope/Polarity trên UMC204HD/loa thật, SPL tuyệt đối khi có calibrator |

## Selftest golden (chờ CI xác nhận)

`--selftest` chạy thêm `stage5SelfTest`: RMS/peak 8 dạng sóng ở
−20 dBFS RMS (Pink Sweep dung sai rộng vì qua bandpass), Sine peak
=RMS+3,01, Square peak=RMS, sweep one-shot đúng 10s rồi im lặng,
SPL A 1kHz −20+Cal94=74, Leq/L50, Z+CalOffset, scope trigger 2 kênh
đồng bộ, polarity bù 5ms đúng/ngược, không bù thì chưa rõ, im lặng
chưa rõ. Dòng tổng: `SELFTEST PASS stage5 generator/spl/sweep/scope/polarity`.

## Sửa golden Pink run112

CI run112 selftest FAIL: Pink RMS −24,87 dBFS thay vì −20. Nguyên nhân:
hằng số cũ `pink.next()/0.33` sai — PinkNoise thô đo được RMS ≈0,19.
Đã chuẩn hóa RMS thật bằng AGC trong Generator (dùng chung Pink và
Pink Sweep): đo RMS trượt tau 250ms, chỉnh gain mềm tau 100ms, kẹp
gain 2–12, khởi tạo theo RMS thô 0,19 để đúng ngay từ mẫu đầu; không
nới dung sai test. Mô phỏng C++ đúng thuật toán (chưa CI): giây đầu
RMS −20,04 dBFS peak −8,26; các giây sau −19,81…−20,18; Pink Sweep
1s đầu −20,20 dBFS. Chờ CI xác nhận golden PASS.

## Bảng trình Bé Yêu (điền sau CI, không bịa số)

| Mục | Giá trị |
|---|---|
| CI run/link | Chờ CI |
| Artifact/digest sha256 | Chờ CI |
| selftest.log GOLDEN stage5 | Chờ CI |
| Ảnh thật Giai đoạn 5 | Chờ CI |
| Hiệu năng | Chờ CI (PERF trong selftest.log) |

## Giới hạn ghi rõ

- SPL tương đối dBFS + Cal Offset nhập tay; chưa calibrator, chưa SPL
  tuyệt đối. Percentile theo histogram 1dB từ lúc đặt lại.
- WAV nạp mono hóa, chuẩn hóa RMS file về mức chọn, phát lặp; chưa
  resample theo sample rate thiết bị (file khác rate sẽ lệch tốc độ).
- Pink Sweep RMS thay đổi theo tần số qua bandpass, ghi rõ dung sai.
- Scope trigger trên kênh Mea; chưa đo máy thật/UMC204HD/loa.
- Chưa test Windows thật; phê duyệt có điều kiện từng đường tới 100%.
