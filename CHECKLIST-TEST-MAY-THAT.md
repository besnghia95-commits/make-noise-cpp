# CHECKLIST TEST MÁY THẬT — MAKE NOISE C++ 0.9.0 (Giai đoạn 9)

Mục đích: đóng các điều kiện "phê duyệt có điều kiện" còn lại của
Giai đoạn 0–9 trên máy Windows + UMC204HD + loa thật của Nguyen.
Mỗi mục ghi: Đạt / Không đạt / Ghi chú (số đo, ảnh chụp). Đường âm
thanh nào chưa test thì vẫn là phê duyệt có điều kiện riêng đường đó,
không suy ra từ đường khác.

An toàn trước mọi test phát tiếng: giảm gain loa/ampli xuống thấp,
Pink mặc định −48 dBFS, không tự phát khi mở app. Không tắt
antivirus, không bấm Cho phép/Allow để chạy bản chưa ký số — nếu
Defender/SmartScreen chặn, ghi lại nguyên văn thông báo và dừng mục đó.

## A. Mở app / giao diện

- [ ] Exe tên `Make Noise.exe`, icon V sóng biển trên file/taskbar,
      tiêu đề cửa sổ "Make Noise", trong app "MAKE NOISE 0.9.0",
      logo V sóng biển góc phải thanh tab.
- [ ] DPI Windows thật 100% / 125% / 150% (kể cả per-monitor nếu có
      2 màn): không cắt chữ/nút, Data/Ctrl cuộn được, hộp Auto PEQ/
      SubMap/Giao Thoa vừa màn.
- [ ] Skin Sáng/Tối (Ctrl+Shift+X): chữ đọc rõ cả hai, đồ thị đen.
- [ ] Phím tắt Alt+P Auto PEQ, Alt+M SubMap, Alt+X Giao Thoa mở đúng
      hộp; gõ chữ trong ô nhập không bị cướp phím.
- [ ] Đóng/mở lại: settings, trace Capture, Mic Correction
      (`mic-correction.csv` cạnh exe) khôi phục đúng.

## B. Bốn đường âm thanh (test riêng từng đường)

Rig chuẩn: UMC204HD, Mic INPUT 1 (ECM8000, +48V tắt khi cắm/rút),
MAIN OUT L → loa, MAIN OUT R vòng về INPUT 2 Ref, 48000 Hz.

Với mỗi đường WinMM / WASAPI Shared / WASAPI Exclusive / ASIO:

- [ ] Liệt kê đúng UMC204HD, mở thiết bị, Chạy: meter In1/In2 nhảy,
      Frames tăng, Xrun = 0 trong 5 phút đo Pink −48 dBFS.
- [ ] Spectrum/RTA nhảy đúng khi phát Pink; Spectrograph chạy.
- [ ] TF Magnitude/Phase/Coherence ổn định; loopback điện (Out→In
      trực tiếp, ngắt loa): Mag ≈ 0 dB, Phase ≈ 0°, Coherence ≈ 100%.
- [ ] Tìm độ trễ cho số lặp lại được (±0,1 ms giữa 3 lần).
- [ ] Rút USB khi đang chạy: báo lỗi rõ, không treo/crash; cắm lại,
      Mở thiết bị lại nhận đúng UMC204HD.
- [ ] Đổi buffer 128/256/512/1024: ghi độ trễ/xrun từng mức.

## C. Đo loa thật

- [ ] Find Delay loa full: ghi ms + mét (nhiệt độ phòng), so với bản
      PowerShell đã duyệt (5,46 ms lần đo 2026-12-24) cùng vị trí mic.
- [ ] Capture TF 4 vị trí mic; Auto PEQ (Flat/House/Target CSV):
      nhập tay DSP, đo lại, sai số RMS giảm như dự đoán; vị trí nào
      xấu đi có cảnh báo.
- [ ] Giao Thoa Sub–Full: Auto Phase gợi ý delay/đảo cực khớp tai
      nghe + TF sau nhập tay; Auto X-over gợi ý slope/fc hợp lý.
- [ ] Chống hú: tạo hú có kiểm soát ở gain thấp, dấu Hz hiện đúng
      tần số, notch đề xuất nhập tay làm hết hú.
- [ ] SubMap: xếp sub theo gợi ý, đo TF kiểm chứng vùng khán giả.
- [ ] SPL: so với máy đo SPL cầm tay/calibrator nếu có, ghi Cal
      Offset chốt; chưa calibrator thì ghi rõ SPL tương đối.
- [ ] Generator đủ 8 dạng ở mức thấp; WAV 44,1 kHz nạp vào phát
      đúng cao độ (đã resample 48 kHz); Sweep one-shot tự Capture.
- [ ] Oscilloscope Mea/Ref đồng bộ; Polarity đúng/ngược khi đảo dây
      có chủ ý.
- [ ] Mic Correction: nạp file hiệu chuẩn ECM8000/ECM PRO, RTA/TF
      dịch đúng đường cong; tắt thì về nguyên.
- [ ] MTW/Group Delay/Phase Unwrap/Coherence blanking/Delay
      Tracking: số đọc hợp lý trên TF loa thật, cursor TF đủ
      Hz/Mag/Phase/Coh/GD.
- [ ] Import CSV trace từ phần mềm khác (nếu có file mẫu): vào
      Capture đúng hình dạng.

## D. Hiệu năng máy thật

- [ ] CPU/RAM khi đo 4 engine + Spectrograph (Task Manager), máy yếu
      nhất dự định dùng: ghi % CPU, MB RAM, có giật hình không.
- [ ] Thời gian mở app tới khi bấm được; đổi tab/mode không khựng.

## E. Chưa làm — không test, không hứa với khách

- Setup cài đặt khách, khóa key MNLIC2 nối bản C++, ký số
  exe/Setup, chốt giấy phép JUCE (AGPLv3 hoặc JUCE Licence) và ASIO
  trước bán: **chưa làm**. Bản hiện tại là exe CI chưa ký số, chưa
  sẵn sàng giao khách/bán.
- IR sweep trực tiếp/RT60/STI, SPL tuyệt đối khi chưa calibrator,
  đa stream nhiều soundcard khác clock: ngoài phạm vi hiện tại.
