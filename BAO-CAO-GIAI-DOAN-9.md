# BÁO CÁO GIAI ĐOẠN 9 — MAKE NOISE C++ (phần còn thiếu kiểm chứng được bằng mã/CI)

Ngày: 2026-12-26. Mã: `stage1-clean/` trên nền Giai đoạn 0–8 ĐẠT CÓ
ĐIỀU KIỆN (run 120). Phạm vi: gộp một lần các hạng mục sót ở mục 4
báo cáo rà soát 0–8 mà kiểm chứng được bằng mã/CI. **Chưa CI** ở thời
điểm viết báo cáo này; bảng trình Bé Yêu ở cuối chờ CI điền
link/digest/selftest/ảnh thật. Lõi đo Spectrum/TF/driver không đổi;
Stage6 chỉ tách target thành hàm để dùng chung Flat/House/CSV.

## 1. Đã dựng (nút/chức năng thật, không nút giả)

| Hạng mục | Cách làm | Kiểm chứng |
|---|---|---|
| MTW | Ô bắt đầu ms + dài ms + nút Tính MTW từ TF: cửa sổ raised-cosine trên IR suy từ TF, DFT 1/6 oct 25 Hz–16 kHz, vẽ magenta trên khung TF | Golden: delta+echo 5 ms, cửa sổ hẹp gợn 0,00 dB, cửa sổ rộng gợn 10,30 dB |
| Mic Correction CSV | Nút nạp CSV/TXT Hz,dB (header/`;`/tab), nội suy log-Hz kẹp hai đầu, áp Spectrum (band+peak, trước smoothing) + TF Magnitude ngay khung tươi; lưu `mic-correction.csv` cạnh exe, tự nạp khi mở, nút Tắt xóa file | Golden parse/nội suy/áp/từ chối thiếu điểm/quá khoảng |
| Target CSV / House tùy biến | Hộp Auto PEQ thêm House tùy biến (ô dB + ô Hz góc, taper 2 octave) và Nạp Target CSV; `runAutoPeqCustom`/`recomputePeqPredictionCustom` dùng chung tối ưu Stage6, tên target vào xuất text/CSV | Golden Target CSV RMS 1,82→0,53 dB, House +4,5 dB <80 Hz RMS giảm |
| Group Delay | Nút bật/tắt vẽ vàng thang −10..+20 ms từ Phase unwrap, sai phân trung tâm theo Hz thật | Golden trễ dư 2 ms đo 2,00 ms (100–1000 Hz) |
| Phase Unwrap | Nút bật/tắt, Phase vẽ unwrap thang tự động min/max | Golden bỏ nhảy ±180° |
| Delay Tracking | Nút bật/tắt: mỗi ~1 s ước lượng trễ còn lại = trung vị Group Delay 100–4 kHz Coherence ≥70%, cổng Coherence ≥50%, nhảy >2 ms giữ (bền 3 mẫu mới khóa lại), làm mượt tau 2 s, chỉnh delay ≤0,05 ms/lần, hiện trôi ms/phút | Golden khóa/giữ Coherence thấp/nhảy đơn/bám trôi/khóa lại |
| Coherence blanking | Ô chọn tắt/<50%/<70%/<90%: Mag/Phase/Group Delay đứt đoạn dưới ngưỡng, nhãn ngưỡng trên khung TF | Golden mặt nạ đúng điểm, tắt hiện hết |
| Cursor TF đầy đủ | Rê chuột khung TF: Hz, Mag, Phase, unwrap, Coherence %, Group Delay, trễ đặt | Mã `tfCursorText`, ảnh CI kiểm chứng vị trí readout |
| Import CSV trace | Nút nạp CSV header Hz/Magnitude/Phase/Coherence (hoặc không header hz,mag[,phase[,coh]]) vào Capture, meta "Import CSV: tên file + giờ"; thiếu Coherence đặt 0 và báo rõ, không bịa | Golden header đầy đủ/thiếu Coh/từ chối rác |
| Logo MAKE NOISE V sóng biển/icon | Logo vector V + sóng vẽ góc phải thanh tab; icon exe `Assets/MakeNoise-icon.png` (logo đã chốt, kèm `.ico`) qua CMake ICON_BIG/ICON_SMALL | Golden hình học logo; icon kiểm chứng trên artifact CI |
| Phím tắt Auto PEQ/SubMap/Giao Thoa | Alt+P / Alt+M / Alt+X, ghi trên nút + trợ giúp F1; không cướp phím khi gõ chữ (luật cũ) | Mã keyPressed, test tay máy thật |
| WAV resample | Nạp WAV resample về rate đang chọn (nội suy tuyến tính + lọc trung bình khi hạ rate), báo rõ "resample về …Hz" | Golden 44,1k→48k giữ 1 kHz/RMS, 96k→48k, cùng rate giữ nguyên |
| Tên app/version khớp | CMake PRODUCT_NAME "Make Noise", project 0.9.0; Main.cpp tên "Make Noise" version "0.9.0"; tiêu đề trong app "MAKE NOISE 0.9.0". Exe đổi tên thành `Make Noise.exe` (workflow CI tìm `*.exe` generic nên không vỡ) | Grep không còn Stage 2/8, 0.1.0/0.8.0 trong mã/CMake |
| Checklist test máy thật | `CHECKLIST-TEST-MAY-THAT.md`: mở app/DPI/skin/phím, 4 đường âm thanh riêng từng đường, đo loa thật, hiệu năng, mục chưa làm | Tài liệu kèm bản giao |

Selftest: `--selftest` chạy thêm `stage9SelfTest`, dòng tổng
`SELFTEST PASS stage9 mtw/mic-correction/target/group-delay/unwrap/delay-tracking/blanking/import-csv/wav-resample/logo`
(19 kiểm tra). Đã biên dịch/chạy Stage6+Stage9 bằng stub JUCE tối
thiểu trên máy Remy: PASS toàn bộ, hồi quy Stage6 RMS 2,86→0,64 dB
không đổi. Không thay CI Windows/JUCE thật.

## 2. Giới hạn ghi rõ (không trình bày như đã xong)

- MTW/Impulse vẫn suy từ TF dải Oct, chưa IR đo trực tiếp
  sweep/MLS FFT dài, chưa RT60/STI.
- Group Delay/Delay Tracking đúng khi trễ dư nhỏ sau Tìm độ trễ;
  bước phase giữa dải Oct >180° thì unwrap alias (vật lý dải Oct),
  đã ghi tooltip. Delay Tracking chỉnh delay thật từng bước nhỏ khi
  bật — tắt nút là dừng, không tự ghi DSP ngoài app.
- Mic Correction chỉ magnitude (file hiệu chuẩn thông dụng), không
  sửa Phase; Capture chụp khi đang bật sẽ chứa đường cong đã áp.
- WAV resample nội suy tuyến tính + lọc trung bình, không phải sinc
  chất lượng cao; resample theo rate đang chọn lúc nạp, đổi rate
  thiết bị sau đó cần nạp lại WAV.
- Import CSV thiếu Coherence đặt 0: Auto PEQ/Giao Thoa sẽ loại vùng
  đó theo cổng Coherence, đúng bản chất không bịa số.
- SPL vẫn tương đối dBFS + Cal Offset, chưa calibrator.
- Chưa test Windows/UMC204HD/loa thật, DPI/hiệu năng máy Nguyen:
  phê duyệt có điều kiện riêng từng đường tới checklist máy thật.

## 3. Chưa làm — ghi rõ, không giả

- **Setup/đóng gói khách: chưa làm.** Chỉ artifact CI exe + log/ảnh.
- **Ký số exe/Setup: chưa làm.** Chưa chứng thư; Defender/
  SmartScreen chưa kiểm chứng; không bảo khách tắt antivirus.
- **Giấy phép: chưa chốt.** JUCE 9.0.7 song AGPLv3 hoặc JUCE
  Licence, chưa mua/chưa phát hành thương mại; ASIO SDK không đóng
  kèm repo. Trước bán phải chốt giấy phép JUCE + ASIO.
- **Khóa key MNLIC2 nối bản C++: chưa làm.**
- Dữ liệu cũ .ps1 (.szs, autosave, preset cũ…), THD/OSHA/NIOSH,
  đa stream khác clock: ngoài phạm vi Giai đoạn 9, giữ nợ cũ.

## 4. Bảng trình Bé Yêu (chờ CI điền)

| Mục | Giá trị |
|---|---|
| Mã | `Source/Stage9.h/.cpp` mới; sửa `Stage6.h/.cpp`, `MainComponent.h/.cpp`, `GraphPaint.h/.cpp`, `Main.cpp`, `CMakeLists.txt`; `Assets/MakeNoise-icon.png/.ico`; báo cáo này + `CHECKLIST-TEST-MAY-THAT.md` |
| CI run/link | Chờ CI |
| Artifact/digest | Chờ CI (exe dự kiến `Make Noise.exe`) |
| Selftest | Chờ CI (kỳ vọng thêm dòng PASS stage9, hồi quy 0–8 không FAIL) |
| Ảnh thật | Chờ CI (kỳ vọng thấy logo tab, tiêu đề 0.9.0, nút Giai đoạn 9 ở Ctrl Bar cuộn xuống) |
| Hiệu năng | Chờ CI selftest PERF |
