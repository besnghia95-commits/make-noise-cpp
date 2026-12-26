# Bằng chứng Make Noise C++ (cập nhật 2026-12-26)
Repo riêng tư: besnghia95-commits/make-noise-cpp
CI thành công: GĐ1 run10, GĐ2 run15, GĐ3 run17, GĐ4 run19, GĐ5 run21, GĐ6 run23, GĐ7 run25. GĐ8 đang sửa/trình lại.
SHA-256 exe local: xem sha256sum kèm trình duyệt.
Chưa test Windows/UMC204HD/loa thật; SPL tương đối Cal Offset 0.
JUCE 8.0.12 tạm (9.0.4 jassert CI run3), JUCE_DISABLE_ASSERTIONS=1 còn tồn, giấy phép chưa đóng.
Quay lui: giữ exe Stage1-7 cùng thư mục.

## Giai đoạn 4 gộp sửa lớn (2026-12-26, Nguyen chốt gộp 1 lần)
1. TF: bỏ tfDelayMs chung; delay/Avg/Oct/kênh/bật-tắt/tên/màu/thiết bị riêng từng TF; Find Delay áp TF đang chọn; mở thiết bị chặn TF chọn thiết bị khác clock.
2. Spectrum: specBands riêng từng engine, cột xếp chồng 4 engine, Peak/cursor theo engine chọn, Xoa Peak chỉ engine chọn.
3. Capture: chọn/xóa/ẩn-hiện từng trace, metadata đi cùng trace, vẽ trace đang hiện, chụp đơn vào lịch sử.
4. Session: lưu/nạp tối đa 32 trace thẳng hàng metadata+ẩn/hiện; settings hỏng dùng .bak và báo rõ, hỏng cả hai dùng mặc định không ghi đè.
5. Hiệu năng: engine chọn tính mỗi tick, engine còn lại luân phiên 1/tick giảm tải UI thread. JUCE 8.0.12 tạm + assertions tắt vẫn là nợ, chưa ảnh DPI/số đo máy thật.
6. Máy thật: phê duyệt có điều kiện riêng từng đường tới test bản 100%.

## Gộp sửa lần 2 theo phán quyết run57
Clamp TF theo engineCount; Oct đồng bộ TF+Spectrum; Spectrum Weighting Z/A/C + kênh + Avg riêng; Capture guard idx, chỉ valid, ẩn không vẽ trùng; load khôi phục thiết bị/UI không save giữa load, .bak báo không bị ghi đè, hỏng cả hai sao lưu .corrupt trước ghi; hàng TF tách 2 hàng vừa 1180px; scope không cấp phát trong callback. Thiết bị riêng thật đa stream khác clock chưa làm (chặn mở khác clock), JUCE tạm/assertions/DPI/hiệu năng/máy thật còn điều kiện.

## Gộp sửa lần 3 theo run59
Oct TF/Spectrum tách riêng; specChan/specAvg UI, specName/specColor dùng thật, Avg EMA mọi engine tính, Weighting C công thức chuẩn; CaptureAll hasCapture chỉ khi valid; save history 1 lần, .bak chỉ copy khi settings hợp lệ, slider lưu khi thả; layout giảm cao vừa 828px, meter 1 dòng; scope double-buffer. Đa stream/JUCE/DPI/hiệu năng/máy thật còn điều kiện.

## Gộp sửa lần 4 theo run61
tfAvg không phá Oct TF; specName độc lập, màu load đồng bộ, EMA reset đổi cấu hình; metadata Capture đủ kênh/Oct/Delay/Avg/màu/thiết bị; hàng TF rút gọn vừa 1148, result 28px; scope sequence-lock. Đa stream/JUCE/DPI/hiệu năng/máy thật còn điều kiện.

## Gộp sửa lần 5 theo run63
specName UI sửa riêng; EMA reset Oct/Weighting; meta Capture thêm Coh trung bình + tên màu; .bak kiểm schema engines; slider phím lưu; scopeRef sequence-lock + scopePair cùng buffer. Đa stream/JUCE/DPI/hiệu năng/máy thật còn điều kiện.

## Gộp sửa lần 6 theo run65
specName đồng bộ chọn engine + hiện cursor; meta tên thiết bị đang mở; schema .bak oct/backend/engines; scope bỏ sequence lẻ. Đa stream/JUCE/DPI/hiệu năng/máy thật điều kiện.

## Gộp sửa lần 7 — chốt phạm vi Nguyen 2026-12-26
Nguyen chốt thu hẹp một thiết bị đo chung như .ps1 (Mic/Ref cùng clock); tfDeviceBox khóa 'Thiết bị chung', đa stream ngoài phạm vi. Tên Spectrum hiện trên đồ thị RTA. JUCE/DPI/hiệu năng/máy thật điều kiện test cuối.

## Gộp sửa lần 8 theo run69
Tên Spectrum vẽ sau fillRect hiện trên đồ thị kèm FFT; tfDeviceBox chỉ 'Thiết bị chung'; FFT 8192/16384 chọn thật từng engine, lưu/nạp. JUCE/DPI/hiệu năng/máy thật điều kiện.

## Gộp sửa lần 9 theo run71
fftBox đồng bộ chọn engine; bỏ set tfDeviceBox theo thiết bị cũ; meta ghi thiết bị đang mở theo trạng thái running. JUCE/DPI/hiệu năng/máy thật điều kiện.

## Gộp sửa lần 10 theo run73
Schema .bak đầy đủ engines/oct/backend/rate/buffer/tfDelay/tfName, test logic hỏng/thiếu trường PASS (mô phỏng schema, chưa test file thật trên Windows). Nhãn Hồng/Trắng/vàng có dấu. JUCE/DPI/hiệu năng/máy thật điều kiện.

## Gộp sửa lần 11 theo run75
loadSettings dùng allSchema cho settings/.bak, schema mở rộng Spectrum/Capture/session. Test hỏng thật trên Windows chưa có, ghi điều kiện. JUCE/DPI/hiệu năng/máy thật điều kiện.

## Gộp sửa lần 12 theo run77
Schema bắt buộc trường Spectrum/TF từng engine, kiểm khoảng giá trị. Test hỏng Windows/DPI/hiệu năng/JUCE/máy thật điều kiện.

## Gộp sửa lần 13 theo run79
CI chạy exe --selftest schema good/bad/corrupt, log trong artifact. DPI/hiệu năng/JUCE/máy thật điều kiện.

## Bản sạch stage1-clean (Nguyen chốt giữ lõi đo, dựng lại lớp giao diện/cài đặt)
- Sao chép từ stage1 sang stage1-clean, không ghi đè stage1. Lõi đo giữ nguyên từng byte: SpectrumEngine, TFEngine, AudioEngine, WinMm/Wasapi/AsioBackend, LoopbackAnalyzer, PinkNoise, AudioTypes, Backends (đã đối chiếu cmp).
- Tách module: Source/SettingsStore.h/.cpp (schema, nạp/lưu, .bak, .corrupt, selftest), Source/CaptureStore.h/.cpp (trace hiện tại/từng engine/lịch sử 32, ghi/đọc Capture, kiểm tra CSV). MainComponent chỉ còn giao diện + gom trạng thái UI.
- Schema đầy đủ từng trường/khoảng: schemaVersion=1; engines 1-4, oct/backend/rate/buffer theo số mục ô chọn; từng engine tfDelay -5..15 ms, tfAvg 1-64, tfOct/specBands 3/6/12, tfOn bool, kênh Mea/Ref 0-7, specWeight 0-2, specChan 0-1, specAvg 1/4/16, specFft 8192/16384, tên/màu/thiết bị có giới hạn độ dài; Capture Mag -200..50 dB, Hz tăng dần 0..100000, Phase -360..360, Coherence 0..1, cùng số phần tử; lịch sử đúng captureHistorySize, không trường lạ/thừa (đếm đúng 11+21*4+6*số trace).
- An toàn file: settings hỏng nạp .bak tốt; cả hai hỏng báo corrupt + dùng mặc định; chỉ settings còn hợp lệ mới thành .bak mới nên file hỏng không ghi đè .bak tốt; ghi qua file tạm + kiểm tra lại; root sai schema từ chối lưu, giữ nguyên file hiện tại; file hỏng được sao lưu .corrupt.json trước khi ghi.
- Selftest mở rộng (exe --selftest, CI chạy): schema tốt/thiếu trường/JSON hỏng/ngoài khoảng/trường lạ, lưu-nạp tốt, tạo .bak, settings hỏng+.bak tốt, không ghi đè .bak tốt, cả hai hỏng giữ .corrupt.json, root sai schema không ghi đè. Log từng trường hợp PASS/FAIL trong selftest.log.
- Nhãn tiếng Việt có dấu phần chạm tới: Trễ, Màu, Phổ Z/A/C, Phổ Vào, Trung bình phổ, Con trỏ, SPL tương đối/chưa có calibrator, Đã chụp/Chụp tất cả, hiện/ẩn, thông báo cài đặt hỏng.
- Khung giao diện: giữ bố cục/vị trí/tỉ lệ quen thuộc kiểu Smaart Suite cho quen mắt theo Nguyen yêu cầu; không dùng logo/asset hãng. Bản sạch không đổi vị trí/kích thước điều khiển so với stage1.
- Ảnh thật mỗi giai đoạn: workflow CI có bước chạy exe, chờ 8 giây, chụp màn hình thật bằng PowerShell/System.Drawing lưu artifact screenshot-stage.png kèm screenshot-status.txt. Nếu runner không chụp được hoặc ảnh gần như một màu, status ghi rõ giới hạn; không dùng ảnh minh họa thay ảnh thật.
- Kiểm kê nút/ô chọn (không nút giả):
  - Hoạt động thật: Làm mới thiết bị, Mở thiết bị, Chạy, Dừng, Bật Pink -48, Loopback Pink -24, Phân tích loopback, Golden tự kiểm, Xóa Peak, Tìm độ trễ TF, Chụp TF, Chụp tất cả TF, Xóa trace đã chụp, Xóa trace chọn, Ẩn/Hiện trace, TF bật/tắt, Kiểm tra cực tính; ô chọn backend/rate/buffer/oct/engine/TF/Avg/Trễ/kênh Mea-Ref/màu/tên/Phổ/FFT/trung bình phổ/bộ phát đều nối xử lý thật (input/output/sub dùng khi bấm Mở/SubMap).
  - Tính gợi ý thật từ dữ liệu đo, nhập tay DSP (kết quả ghi rõ, sao chép clipboard): Giao Thoa/Chống hú, SubMap tính delay (ước lượng hình học), Auto PEQ. Chưa tự áp DSP/đo lại.
  - Chưa làm/khóa có ghi rõ: ô Thiết bị TF khóa "Thiết bị chung" theo chốt một thiết bị đo chung, không phải nút bấm được. Ngoài ra không nút nào chỉ hiện chữ mà không tính.
- Giới hạn: chưa CI bản sạch, chưa chạy Windows/UMC204HD/loa thật, chưa có ảnh chụp thật từ runner, DPI/hiệu năng/JUCE tạm 8.0.12 + assertions tắt còn nợ như trước. Settings cũ thiếu schemaVersion sẽ bị coi hỏng và dùng mặc định/.bak theo quy tắc mới.

## Khung giao diện chuẩn Suite (2026-12-26)
- Menu File/Config/Options/View/Command/Window/Help nền #A5A5A5 chữ đen, mọi mục nối chức năng thật; hàng tab Default Tab nền than #202326.
- Data Bar trái và Ctrl Bar phải mỗi bên 10% bề ngang (tối thiểu 96px), cuộn dọc; mọi điều khiển cũ nằm trong hai thanh này, truy cập thật. Vùng giữa readout cam #FFA300 chữ xanh #009B05 cao 32px + đồ thị đen viền trắng; Spectrum View hiện RTA/Spectrograph, TF View hiện Oscilloscope/TF.
- Command Bar dưới 10 nút thật đúng thứ tự hồ sơ: Data Bar/Capture/Capture All/Reset Avg/Spectrum View/TF View/Clear All dB/dB +/dB -/Ctrl Bar, nền #646B70. Reset Avg xóa trung bình phổ/Peak; dB +/- lệch trace TF đang chọn 1dB trong phiên, Clear All dB xóa mọi lệch; không nút giả.
- Màu than #1C2022/#202326, Data #0A0A0A, nút xám #646B70, RTA/readout xanh #009B05; không logo/asset hãng. Kiểm tra tĩnh ngoặc/điều khiển, chưa CI/ảnh thật bản khung này.

## Chuẩn nút/menu/font/phím tắt Suite (2026-12-26)
- SuiteLookAndFeel: Segoe UI 13 menu/tab/Command/nút/combo/popup, nhãn 12, readout 16 đậm; nút bo 3px, hover sáng/nhấn tối/chọn #92969E, tooltip Command/Chạy/Dừng/Pink/Delay. Font gốc Suite chưa kiểm chứng (hồ sơ mục 9) nên không khẳng định giống hệt.
- Kích thước theo hồ sơ: menu 22, tab 29, readout 32, Command 38; Data/Ctrl 10% kẹp 160–220. Ô kênh góc phải-trên RTA, Oct góc phải-dưới RTA/TF; tiêu đề Data/Ctrl theo màn Spectrum/Transfer Function.
- Menu lồng đúng nhà: File lưu/nạp/ASCII/xóa/thoát; Config▸I-O/Measurement/Generator; Options Oct/Weighting/FFT; View thanh/màn/meters/SPL; Command lệnh đo/dB/Auto PEQ/Giao Thoa/SubMap/cực tính/Golden; Window tab/màn; Help phím tắt/giới thiệu. Mọi mục nối xử lý thật, mục đang chọn có tick.
- Phím tắt Suite cho chức năng đã có: B/O/A/U, S/R, T, Space/Shift+Space, V, L, G, Ctrl+S/Ctrl+T thêm engine, Ctrl+↑/↓ + Y/Ctrl+Y lệch dB, E/Shift+E, K, Alt+A/G/N, F1. Không cướp phím khi gõ ô chữ; Space nhường ô chọn.
- Sửa kèm: nạp specColor giữ màu Spectrum đã lưu (không ghi đè bằng tfColor), nhãn SPL có dấu. Đã dựng thật: Impulse I (IR suy từ TF, trống khi chưa TF), SPL Alt+H (A/C/Z+LAeq+Peak tương đối), Peak Hold P, Locked Cursor Ctrl+click/Ctrl+P/Ctrl+X + zoom =/−, Ctrl+=/−, mũi tên, Preset 1–9/Shift+1–9, Skin Sáng/Tối Ctrl+Shift+X, Graph Settings ⚙/Alt+S chỉnh thang thật, Data ☰ sắp xếp/ẩn/hiện/ASCII/xóa + tìm lọc trace, + tab nhớ trạng thái riêng, X đóng/+TF hiện khung TF. Giới hạn: IR chưa FFT dài/RT60/STI, SPL tương đối chưa calibrator, preset/tab trong phiên chưa lưu settings. Lõi đo không đổi; ngoặc cân bằng; chưa CI.

## Gộp sửa run93 (2026-12-26)
- Cửa sổ mặc định 1000×720 vừa 1024×768 không cắt; resize tối thiểu 760×540; bars 140–220px cuộn dọc, menu/tab/Command co giãn theo bề ngang.
- Nhãn nút tiếng Việt trong MainComponent.h bỏ initializer thô (mojibake), đặt bằng String::fromUTF8 trong constructor; cảnh báo thiết bị khác clock đủ dấu.
- Selftest: Capture thêm/chọn/ẩn/hiện/xóa/trần 32/xóa tất cả + lưu-nạp giữ meta/ẩn-hiện; UI/preset/tab/session đồng bộ qua settings; settings cũ thiếu schemaVersion chuyển đổi mặc định giữ dữ liệu, sai khoảng vẫn từ chối; PERF Spectrum/TF compute + validate settings ghi ms vào log.
- Tách Source/UiTheme.h/.cpp (SuiteLookAndFeel + màu Suite) + CMake. Schema thêm UI 14 + tab 9×5 + preset 9×13 trường có kiểm tra khoảng/quan hệ; tổng trường 187+84+6×trace.
- IR giới hạn: suy từ TF, chưa đo trực tiếp sweep/MLS. SPL giới hạn: tương đối dBFS, chưa calibrator, Cal Offset 0.
- Workflow chụp thêm screenshot-light.png qua --lightskin + status riêng. Chưa CI/ảnh thật/DPI/máy thật bản này.

## Gộp sửa run98 (2026-12-26)
- Skin sáng: Data #F2F4F6/Ctrl #E8EAEC/tab #D5DBE1/Command #E8EAEC/nút #F4F6F8/ô trắng/chữ #11151A; applySkin đệ quy nút/nhãn/combo/editor/slider + tiêu đề Data/Ctrl/title; menu xám chữ đen; đồ thị đen giữ nguyên.
- Meter 2 dòng rút gọn font 12, 40px, màu theo skin, không cắt.
- DPI mô phỏng --dpi100/125/150 (Desktop global scale, cửa sổ logic chia scale), workflow chụp screenshot-dpi100/125/150.png + status; giới hạn: không phải DPI Windows thật/per-monitor, chưa máy Nguyen.
- Selftest PERF thêm: CPU time tiến trình (GetProcessTimes), RAM working set (GetProcessMemoryInfo/psapi), khởi động logic (engine prepare+validate x10, không cửa sổ/thiết bị), FPS repaint ước lượng 1000/(Spectrum+TF ms) + ghi timer UI 20Hz/thực tế ≤20/chưa đo repaint thật. Số trên máy CI, chưa máy yếu thật.
- Tách Source/CommandBar.h/.cpp + CMake; MainComponent chỉ gán onClick.
- Nợ: IR suy từ TF chưa sweep/MLS/RT60/STI; SPL tương đối chưa calibrator Cal Offset 0; JUCE 8.0.12 tạm + JUCE_DISABLE_ASSERTIONS=1 + giấy phép chưa đóng; UI thread compute/repaint; chưa Windows/UMC204HD/loa thật. Lõi đo không đổi; chưa CI.

## Gộp sửa run102 (2026-12-26)
- Tách Source/MenuBuilder.h/.cpp (dựng menu từ MenuState + callback id, handleMenuId giữ xử lý cũ) và Source/GraphPaint.h/.cpp (vẽ RTA/Spectrograph/Scope/TF/Impulse/SPL/Locked Cursor/meter từ GraphPaintState); MainComponent 806→683 dòng, paint/showMenu chỉ gom trạng thái. CMake thêm 2 .cpp. Lõi đo không đổi.
- Selftest: graphPaintPerfSelfTest vẽ paintGraphs vào juce::Image offscreen 1000x720 dữ liệu tổng hợp (61 dải, Spectrograph 120 hàng, TF 61 điểm, 4 engine, 8 trace, scope 1024), đo ms/FPS paint Spectrum/TF/Impulse-SPL, đếm màu phân biệt chống ảnh trắng; CPU compute lặp Spectrum+TF 50 khung + tải % 1 lõi ở 20Hz; display latency ước lượng = 25ms chờ timer + compute + paint + buffer giả định 512/48000, ghi rõ không đo màn hình/compositor/driver thật.
- Workflow: chụp 6 ảnh screenshot-dpi{100,125,150}-{dark,light}.png + status từng ảnh (byte/màu mẫu/cảnh báo một màu); DPI mô phỏng global scale, không phải DPI Windows thật/per-monitor.
- Báo cáo có bảng đối chiếu CI/commit/digest/selftest.log/ảnh trình Bé Yêu, điền sau CI không bịa số.
- Nợ: IR suy từ TF chưa sweep/MLS/RT60/STI; SPL tương đối chưa calibrator Cal Offset 0; JUCE 8.0.12 tạm + JUCE_DISABLE_ASSERTIONS=1 + giấy phép chưa đóng; UI thread compute/paint; chưa Windows/UMC204HD/loa/máy yếu thật. Kiểm tra tĩnh ngoặc/YAML đạt; chưa CI.

## Gộp sửa run105 — ảnh DPI dark ra skin sáng (2026-12-26)
- Nguyên nhân: workflow DPI dark không truyền skin, exe nạp uiLightSkin sáng còn lại trong settings từ lần --lightskin trước; loadSettings nạp lại ghi đè arg; saveSettings ghi skin hiển thị nên arg có thể ghi đè sở thích.
- Sửa: Main.cpp parse --darkskin/--lightskin (flag sau cùng thắng) truyền forcedSkinOverride vào MainComponent; uiLightSkin nạp vào persistedLightSkin, lightSkin hiển thị theo override, constructor applyForcedSkin() sau loadSettings, đường thoát sớm loadSettings (không file/cả hai hỏng) cũng áp override; saveSettings ghi skinToPersist() nên arg chụp ảnh không ghi đè settings; preset/menu skin/Ctrl+Shift+X tách sở thích khỏi skin ép.
- Workflow: DPI dark `--darkskin --dpiNNN`, light `--lightskin --dpiNNN` (100/125/150).
- Báo cáo có bảng đối chiếu CI/commit/digest/selftest.log/ảnh trình Bé Yêu, điền sau CI không bịa số.
- Nợ: IR suy từ TF chưa sweep/MLS/RT60/STI; SPL tương đối chưa calibrator Cal Offset 0; JUCE 8.0.12 tạm + JUCE_DISABLE_ASSERTIONS=1 + giấy phép chưa đóng; DPI CI mô phỏng global scale, chưa DPI Windows thật/máy Nguyen/UMC204HD/loa thật. Kiểm tra tĩnh ngoặc/YAML đạt; chưa CI.

## CI run108 + gộp sửa JUCE 9.0.7 (2026-12-26)
- Run108 thành công: artifact MakeNoiseStage1-Windows-Release-x64.zip 3.842.480 byte sha256:4d5dc5fd6f4b0dc8d892e66e20943c3482e14c0cb275424e3771bb30c155307a (tính trên artifact đã tải), exe 7.648.256 byte; selftest PASS settings/capture/session/ui-preset-tab/migration/perf/paint-offscreen (Spectrum 0,36/TF 0,49/validate 0,177/startup logic 0,66 ms, CPU 0,08s, RAM 11,9MB, paint 10,76/20,09/19,31 ms, tải ước lượng 42,2% một lõi 20Hz, display latency ước lượng 56,8ms); 6 ảnh DPI Tối/Sáng đúng skin mô phỏng. Link run cụ thể điền từ trang Actions khi trình, không suy đoán ID.
- Bé Yêu KHÔNG ĐẠT run108: link/log đối chiếu digest, JUCE/giấy phép/assertions, DPI/hiệu năng máy thật, IR/SPL, máy thật điều kiện.
- Sửa: CMakeLists JUCE GIT_TAG 8.0.12 -> 9.0.7 (mới nhất 07/12/2026), bỏ JUCE_DISABLE_ASSERTIONS=1/JUCE_LOG_ASSERTION=0 (assertions mặc định JUCE). Giấy phép song AGPLv3 hoặc JUCE Licence; chưa mua/chưa phát hành thương mại; trước bán chốt AGPLv3 (nghĩa vụ mở nguồn) hoặc Starter miễn phí dưới ngưỡng doanh thu (kiểm tra EULA/ngưỡng khi phát hành), vượt ngưỡng mua Indie/Pro.
- Báo cáo có bảng run mới chờ CI điền link/digest/selftest/ảnh, không bịa số. Nợ: IR suy TF, SPL tương đối Cal Offset 0, DPI mô phỏng, chưa Windows/UMC204HD/loa/máy thật. Kiểm tra tĩnh; chưa CI bản JUCE 9.0.7.
