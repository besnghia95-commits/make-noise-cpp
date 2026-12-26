# BÁO CÁO GIAI ĐOẠN 6 — AUTO PEQ — MAKE NOISE C++ (bản sạch)

Chuẩn: PowerShell đã duyệt mới nhất (Auto PEQ hoàn thành phạm vi chốt
v0555–v0573, nhập tay DSP). Giai đoạn 5 ĐẠT CÓ ĐIỀU KIỆN run114.
Khung Suite, nút thật, không nút giả. Ảnh thật + CI: chờ CI run mới.

## Đối chiếu phán quyết run23

| # | Lỗi cũ | Đã sửa |
|---|---|---|
| 1 | Chưa Capture vẫn dùng TF live; 1 trace, không chọn, không cảnh báo vị trí xấu đi | Chỉ dùng trace Capture: chưa Capture thì báo chụp TF ở 1–8 vị trí mic trước. Hộp Auto PEQ liệt kê tối đa 8 trace Capture mới nhất, tick chọn từng trace. Gộp theo trọng số Coherence. Sau dự đoán, từng vị trí có RMS trước/sau; vị trí nào RMS tăng >0,2 dB hiện cảnh báo "vị trí xấu đi" kèm số |
| 2 | Chỉ Flat 0 dB | Chọn Target Flat 0 dB hoặc House +6 dB (trầm +6 dB dưới 60 Hz, tap log về 0 ở 250 Hz). Vùng hợp lệ chung: 31,5 Hz–16 kHz, mọi trace chọn đều có dữ liệu, Coherence lân cận (±1 dải 1/6 oct) trung bình và từng dải lân cận ≥50% |
| 3 | Quét thấp→cao 8 đỉnh đầu, Q cố định 2,0, gain gần toàn phần, không mô phỏng chồng lấn, không Coherence lân cận | Tối ưu toàn cục greedy: mỗi vòng thử mọi Hz hợp lệ × Q {0,7;1;1,4;2;2,8;4;6;8} × gain biến thiên (0,5/0,7/0,85/1,0 nghịch đảo phần dư, kẹp −12…+3 dB, tổng boost ≤3,5 dB), chọn điểm giảm cost nhiều nhất; cost phạt boost để ưu tiên cut. Sau đó lặp tinh chỉnh tọa độ 3 vòng dịch Hz/Q/gain từng điểm. Đáp ứng PEQ mô phỏng biquad peaking RBJ chính xác tại 48 kHz, cộng chồng lấn thật. Trọng số Coherence lân cận trong gộp trace và cost |
| 4 | Không before/after, không sửa/bật-tắt, không sai số | Đồ thị trong hộp: trắng = trước (gộp trace), xanh = sau dự đoán, cam = target, chỉ vẽ vùng hợp lệ. Sai số RMS lệch target trước/sau + lệch lớn nhất + RMS từng vị trí. 8 hàng điểm sửa Hz/gain/Q và bật/tắt từng điểm, nút Áp dụng sửa điểm tính lại dự đoán/sai số/cảnh báo ngay |
| 5 | Chỉ copy 1 dòng text | Xuất text `auto-peq.txt` và CSV `auto-peq.csv` (cột hz,gain_db,q,enable,target,trace) + sao chép clipboard. Ghi rõ chỉ đề xuất nhập tay DSP, không tự ghi DSP; đo lại sau khi nhập |
| 6 | Chưa golden nhiều trace/Coherence thấp/đỉnh chồng/House, chưa bằng chứng CI | Selftest golden Stage6 (chờ CI): 3 trace vị trí khác nhau đỉnh chồng 100/140 Hz, RMS sau giảm rõ; Coherence thấp tại 300 Hz không đặt điểm 220–420 Hz; House +6 đúng target và RMS giảm; tắt hết điểm dự đoán về before; CSV đủ cột; không Capture bị từ chối. Dòng tổng `SELFTEST PASS stage6 auto-peq multi-trace/target/overlap/coherence/export` |
| 7 | Nợ GĐ4/5, máy thật | GĐ4 đạt có điều kiện run110C, GĐ5 đạt có điều kiện run114, JUCE 9.0.7 assertions bật, giấy phép chưa mua/chưa bán. Auto PEQ trên hệ loa thật phê duyệt có điều kiện riêng tới test bản 100% và đo lại sau nhập DSP |

## Kiểm tra ngoài CI đã làm

Thuật toán Stage6 biên dịch và chạy selftest bằng stub JUCE tối thiểu
trên máy Remy: PASS toàn bộ, golden Flat 4 điểm RMS 2,86 -> 0,64 dB.
Đây không thay CI Windows/JUCE thật.

## Bảng trình Bé Yêu (điền sau CI, không bịa số)

| Mục | Giá trị |
|---|---|
| CI run/link | Chờ CI |
| Artifact/digest sha256 | Chờ CI |
| selftest.log GOLDEN stage6 | Chờ CI |
| Ảnh thật hộp Auto PEQ before/after | Chờ CI |
| CSV mẫu | Chờ CI (xuất từ hộp Auto PEQ) |
| Hiệu năng | Chờ CI (PERF trong selftest.log) |

## Giới hạn ghi rõ

- Chỉ đề xuất PEQ nhập tay vào DSP/vang số; không tự ghi, không tự áp.
  Sau khi nhập phải đo lại TF kiểm chứng, dự đoán không thay đo thật.
- Mô phỏng PEQ peaking RBJ 48 kHz; DSP thật có thể khác định nghĩa Q
  (Q/bandwidth) và sample rate, cần đối chiếu khi nhập.
- House +6 là đường target cố định chọn được, chưa vẽ target tự do/nhập CSV.
- Tối đa 8 trace Capture mới nhất trong hộp; trace cũ hơn không chọn được
  ở bản này. Vùng hợp lệ cần mọi trace chồng dải và Coherence đủ.
- Chưa test Windows/UMC204HD/loa thật; phê duyệt có điều kiện từng đường
  tới bản 100%.
