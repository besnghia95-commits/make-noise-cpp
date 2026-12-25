# Make Noise C++ — Giai đoạn 1
Trạng thái: mã nguồn dựng trên Linux, **chưa biên dịch MSVC/Windows, chưa chạy soundcard/loa thật**. Phê duyệt có điều kiện từng đường WinMM/WASAPI Shared/WASAPI Exclusive/ASIO.

## Đã dựng
- JUCE GUI + CMake + C++20, MSVC x64 static CRT, một .exe.
- WinMM tự viết thu/phát PCM16 2 kênh.
- WASAPI tự viết Shared + Exclusive, endpoint ID bền, float32 2 kênh.
- ASIO qua JUCE_ASIO, driver 64-bit; driver 32-bit không nạp trong app 64-bit.
- Meter In1 Mea/In2 Ref RMS+Peak, Out Peak, frames/xrun.
- Pink không tự phát, mặc định -48 dBFS RMS; nút loopback -24 dBFS có cảnh báo ngắt loa.
- Loopback analyzer: tìm Delay tương quan, bù Delay, Magnitude/Phase/Coherence trung bình 100Hz-10kHz, ngưỡng Mag 0±1dB, Phase 0±5°, Coh ≥95%.

## Chưa làm/chưa kiểm chứng
- Chưa biên dịch Windows; lỗi compile có thể còn.
- Chưa nhập io/config cũ, chưa lưu setting (điều kiện dữ liệu cũ nghiệm thu từng loại bằng file mẫu thật).
- Xrun chưa đếm thật từng backend; rút/cắm USB chưa test.
- JUCE 9.0.4 cần kiểm chứng bản vá bảo mật hiện hành + giấy phép từng module trước phát hành; header ASIO theo JUCE, SDK Steinberg không đóng kèm, ký ASIO/nhãn hiệu trước phát hành đóng nguồn.
- Wireframe giao diện đầy đủ chưa duyệt; đây là khung GĐ1 tối thiểu.

## Build Windows
Cần Visual Studio 2022 (Desktop development with C++), CMake 3.24+, Git, internet lần đầu tải JUCE.
```powershell
cd <thư-mục-chứa-CMakeLists.txt>
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```
File chạy: `build\MakeNoiseStage1_artefacts\Release\Make Noise Stage 1.exe` (tên thư mục có thể khác theo JUCE).

## Test từng đường (UMC204HD)
1. Đấu Out L -> In1 Mea, Out R -> In2 Ref bằng dây TRS, ngắt loa.
2. Mở app, chọn đường WinMM/WASAPI Shared/WASAPI Exclusive/ASIO, thiết bị UMC204HD, 48000 Hz, buffer 512.
3. Bấm Mở thiết bị -> Chạy. Meter chưa nhảy khi Pink tắt.
4. Bấm Loopback Pink -24 dBFS, xác nhận đã ngắt loa, chờ 5 giây.
5. Bấm Phân tích loopback, ghi Delay/Magnitude/Phase/Coherence/Mea/Ref từng đường.
6. Đạt: Mag 0±1dB, Phase sau bù 0±5°, Coh ≥95%. Đường nào lỗi ghi nguyên văn thông báo.
7. Rút USB khi đang chạy: ghi app báo gì, có treo không; cắm lại, Làm mới thiết bị, mở lại.

## Bảng đối chiếu 9 nhóm lỗi Bé Yêu (sửa vòng này)
1. Pink L/R: một generator mono, cùng mẫu/seed hai kênh (tương quan 100%).
2. CMake: bỏ PinkNoise.cpp không tồn tại (header-only).
3. Phiếu chốt từng dòng: PHIEU-CHOT.md.
4. Backend: WinMM ID kèm tên, kiểm tra waveOutWrite/xrun/mất thiết bị/latency; WASAPI SetEventHandle+Wait, GetStreamLatency, DATA_DISCONTINUITY=xrun, HRESULT mất thiết bị; ASIO kênh/latency thật từ driver, audioDeviceError=mất thiết bị.
5. Chặn thu/phát khác backend, ASIO khác driver, khác tên thiết bị (khác clock).
6. UI: khóa chọn thiết bị khi đang chạy, Pink/Phân tích chỉ khi chạy, resize limits DIP theo DPI.
7. Analyzer: clear bằng generation không ghi đè ring khi audio chạy, Avg theo segment, goldenSelfTest delay 5ms.
8. Callback không cấp phát: scratch/silence cấp phát trước ở open(), quá khổ tính xrun.
9. Test lỗi thiết bị: rút USB từng đường khi chạy (ghi status/xrun, app không treo), mở thiết bị đã rút (báo lỗi rõ), chọn khác backend/clock (bị chặn), format/rate không hỗ trợ (báo lỗi), buffer nhỏ gây xrun (đếm tăng).
Chưa biên dịch MSVC/Windows, chưa test soundcard thật — phê duyệt có điều kiện từng đường.

## Sửa vòng 3 (kiểm tra tĩnh Linux)
- Comment không còn nuốt khai báo pinkOn/pinkDb và refreshDevices/updateButtons/startTimerHz.
- goldenSelfTest nằm trong namespace mn, có nút "Golden tự kiểm" trên UI; chạy thử Linux stub: Delay 5.00ms, Magnitude 0.00dB, Phase 0.0°, Coherence 100%.
- ASIO listDevices báo tạm 2 vào/2 ra để UI hiện driver; số kênh thật đọc khi mở.
- WinMM chuyển CALLBACK_EVENT + thread riêng, không gọi waveInAddBuffer/waveOutWrite trong callback hệ thống.
- WASAPI: ComPtr reset Release thật, đóng event handle, COM RAII cân bằng, stop đánh thức thread, exclusive thử lại khi buffer không căn chỉnh.
- Analyzer ring có mutex snapshot, push try-lock không chặn audio thread; phân tích/golden chạy thread nền, UI không đơ.
- Chặn khác tên nới theo token tên thiết bị (cùng soundcard khác tên endpoint vẫn mở), khác backend/ASIO khác driver vẫn chặn.
- Phiếu chốt tách từng dòng trong PHIEU-CHOT.md.
- Chưa biên dịch MSVC/Windows thật; WinMM/WASAPI/ASIO vẫn phê duyệt có điều kiện chờ máy Nguyen.

## Vòng ngoài 3 (Nguyen chọn sửa tiếp tới khi có .exe/log)
- WinMM: header đang WHDR_INQUEUE thì bỏ qua + đếm xrun, không waveOutWrite chồng.
- WASAPI/ASIO: callback/thread không ghi statusText (đua UI), chỉ atomic lost/HRESULT.
- Analyzer: phân tích đủ 5 giây (ring 262144 mẫu), kết quả có dropped (mẫu bỏ do try-lock).
- README: bỏ `cd stage1` cứng.
- Biên dịch chéo: xem BUILD-LOG-CROSS.txt (log thật). Chưa có .exe Windows thật thì không ghi là đã có.

## CI Windows (chuẩn bị, chưa chạy — chưa đăng nhập GitHub)
- Workflow: `.github/workflows/build-windows.yml` (trong thư mục stage1): `windows-latest`, CMake + Visual Studio 2022 x64, JUCE tải bằng CMake FetchContent (tag trong CMakeLists.txt), build Release, upload artifact `MakeNoiseStage1-Windows-Release-x64` gồm .exe + `configure.log` + `build.log` (upload cả khi build lỗi để xem log).
- Lưu ý GitHub chỉ nhận workflow ở gốc repo: khi tạo repo, hoặc lấy nội dung stage1 làm gốc repo, hoặc chép file workflow lên `<gốc-repo>/.github/workflows/` và đặt `working-directory` trỏ tới stage1.
- Chưa upload/chưa chạy CI vì máy này chưa đăng nhập GitHub (`gh auth status`: not logged in). Chưa có .exe/log MSVC thật cho tới khi CI chạy hoặc build trên Windows của Nguyen.
- Rủi ro CI có thể lộ: JUCE_ASIO=1 có thể cần ASIO SDK header của Steinberg (không đóng kèm); nếu CI lỗi ở ASIO thì ghi log nguyên văn, không tự tắt ASIO im lặng.

## Sửa vòng 4 khả thi (analyzer)
- `dropped` hiện trong mọi summary (đủ dữ liệu/chưa đủ/không đủ Ref); dropped > 0 thì không ĐẠT ngưỡng GĐ1; prepare/clear đặt dropped về 0.
- Ring tăng 262144 -> 1048576 mẫu (1<<20): đủ 5 giây ở 96kHz (480000) và tới 192kHz (960000), không đọc dữ liệu đã ghi đè.
- Avg 16: 16 segment 8192 mẫu rải đều trên 5 giây, trung bình Sxy/Sxx/Syy; dải tần bước 1/6 Oct (100Hz-10kHz), làm mượt 3 dải kề (Magnitude/Coherence trung bình, Phase trung bình vector đơn vị).
- Kiểm tra Linux stub JUCE: golden Delay 5.00ms, Magnitude 0.00dB, Phase 0.0°, Coherence 100.0%, dropped 0. Chưa biên dịch MSVC/Windows thật.

## Giai đoạn 2 (2026-12-25, test máy thật để sau theo Nguyen)
- Spectrum/RTA 1 engine từ In1 Mea: FFT 8192 Hann, Oct 1/3-1/6-1/12, cột xanh thang -12..-96 dBFS, Peak hold vàng (decay ~4dB/s, nút Xóa Peak).
- Spectrograph 120 hàng, màu theo biên độ. Con trỏ log 20Hz-20kHz hiện Hz/dBFS/Peak.
- SPL tương đối A-weighted, Cal Offset 0, chưa calibrator — không phải SPL tuyệt đối.
- Golden Spectrum: sine 1000Hz peak -20dBFS -> dải đỉnh 1016Hz -23.0dBFS, RMS -23.0, SPL(A) -23.0 (chạy Linux, chưa test Windows/soundcard/loa thật).
- Giữ Giai đoạn 1: WinMM/WASAPI/ASIO, Pink, Loopback. CI run10 GĐ1 ĐẠT CÓ ĐIỀU KIỆN, test 4 đường để sau.
