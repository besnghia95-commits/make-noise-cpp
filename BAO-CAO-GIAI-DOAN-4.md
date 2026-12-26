# Báo cáo Giai đoạn 4 — Make Noise C++ bản sạch

Ngày: 2026-12-26

## Chốt của Nguyen
- Giữ lõi đo, dựng lại lớp giao diện/cài đặt sạch.
- Khung giao diện quen mắt kiểu Suite, không logo/asset hãng.
- Không nút giả, không chức năng giả.
- Mỗi giai đoạn giao 1 ảnh thật.

## Đã làm
- Giữ nguyên lõi Spectrum/TF, driver WinMM/WASAPI/ASIO.
- Tách SettingsStore/CaptureStore riêng.
- Schema cài đặt đầy đủ, .bak khi hỏng, không ghi đè bản tốt.
- Selftest mở rộng, nhãn tiếng Việt có dấu phần chạm tới.
- CI chụp ảnh thật screenshot-stage.png.

## Chưa đạt/chưa kiểm chứng
- Đang CI bản sạch, chưa phán quyết Bé Yêu.
- Chưa Windows/UMC204HD/loa thật, DPI/hiệu năng chưa đo.
- JUCE tạm/assertions còn nợ.
- Ảnh thật chờ CI chụp; chưa có ảnh thì không thay minh họa.

## Khung giao diện chuẩn Suite (2026-12-26)
- Menu File/Config/Options/View/Command/Window/Help nền #A5A5A5 chữ đen, mọi mục nối chức năng thật; hàng tab Default Tab nền than #202326.
- Data Bar trái và Ctrl Bar phải mỗi bên 10% bề ngang (tối thiểu 96px), cuộn dọc; mọi điều khiển cũ nằm trong hai thanh này, truy cập thật. Vùng giữa readout cam #FFA300 chữ xanh #009B05 cao 32px + đồ thị đen viền trắng; Spectrum View hiện RTA/Spectrograph, TF View hiện Oscilloscope/TF.
- Command Bar dưới 10 nút thật đúng thứ tự hồ sơ: Data Bar/Capture/Capture All/Reset Avg/Spectrum View/TF View/Clear All dB/dB +/dB -/Ctrl Bar, nền #646B70. Reset Avg xóa trung bình phổ/Peak; dB +/- lệch trace TF đang chọn 1dB trong phiên, Clear All dB xóa mọi lệch; không nút giả.
- Màu than #1C2022/#202326, Data #0A0A0A, nút xám #646B70, RTA/readout xanh #009B05; không logo/asset hãng. Kiểm tra tĩnh ngoặc/điều khiển, chưa CI/ảnh thật bản khung này.

## Chuẩn engine/logic/font/nút/menu/phím tắt (2026-12-26, Nguyen chốt)
Font thật Suite chưa kiểm chứng trong hồ sơ: dùng Segoe UI Windows — menu/tab/Command/nút/ô chọn/popup 13, nhãn 12, readout 16 đậm, tiêu đề 15 đậm. Nút bo góc 3px, hover sáng, nhấn tối, trạng thái chọn #92969E; tooltip tiếng Việt cho Command Bar/Chạy/Dừng/Pink/Tìm độ trễ. Menu cao 22, tab 29, readout 32, Command Bar 38 (nút ~30) theo hồ sơ; Data/Ctrl 10% kẹp 160–220px để chữ không vỡ ở cửa sổ 1180 (Suite 192px ở 1920). Ô kênh Phổ Vào góc phải-trên khung RTA, ô Oct góc phải-dưới khung RTA/TF như ảnh hồ sơ. Tiêu đề Data/Ctrl đổi Spectrum/Transfer Function theo màn.

| Nút/menu | Chức năng thật | Phím |
|---|---|---|
| Data Bar | Ẩn/hiện thanh trái | B |
| Capture | Chụp TF engine chọn vào lịch sử | Space |
| Capture All | Chụp mọi engine TF | Shift+Space |
| Reset Avg | Xóa trung bình phổ/Spectrograph/Peak | V |
| Spectrum View | Màn RTA/Spectrograph | S (R = Real Time) |
| TF View | Màn Oscilloscope/TF | T |
| Clear All dB / dB + / dB - | Xóa/dời lệch dB trace chọn 1dB | Ctrl+Y / Ctrl+↑ / Ctrl+↓ (Y xóa trace chọn) |
| Ctrl Bar | Ẩn/hiện thanh phải | O |
| File | Lưu/nạp cài đặt, sao chép trace ASCII, xóa trace, Thoát | Alt+F4 |
| Config ▸ I/O | Làm mới/mở thiết bị, chọn backend WinMM/WASAPI/ASIO | Alt+A |
| Config ▸ Measurement | Số engine 1–4, TF bật/tắt, thêm engine | Alt+G, Ctrl+S/Ctrl+T |
| Config ▸ Generator | Pink/Sine/Vuông/Sweep, bật/tắt Pink -48 | Alt+N, G |
| Options | Oct phổ, Weighting Z/A/C, FFT 8192/16384, Reset Avg, Xóa Peak | V |
| View | Data/Ctrl/Tab/Command, Spectrum/TF, Meters, SPL readout | B/O/A/U/S/T/Shift+E/K |
| Command | Capture/All, Reset Avg, Delay Finder, dB trace, Auto PEQ, Giao Thoa/Chống hú, SubMap, cực tính, Golden | Space/Shift+Space/V/L |
| Window | Default Tab, Spectrum, TF | S/T |
| Help | Danh sách phím tắt, giới thiệu | F1 |
| SPL | Hiện SPL tương đối trên readout/Ctrl | K / E |

Phím không cướp khi đang gõ trong ô chữ; Space không cướp khi ô chọn đang focus. Các chức năng này đã dựng thật ở mục bổ sung cuối báo cáo. Lõi đo không đổi. Kiểm tra tĩnh ngoặc đạt; chưa CI/ảnh thật bản này.

## Chức năng bổ sung theo chốt "làm các chức năng chưa có luôn" (2026-12-26)

| Chức năng | Cách dùng thật | Phím |
|---|---|---|
| Impulse Mode | Nút Impulse ở Ctrl Bar; IR suy từ Magnitude/Phase/Coherence TF hiện tại, trục ms, chưa có TF thì trống ghi rõ không bịa số | I |
| SPL Mode riêng | Nút SPL; màn lớn A/C/Z + LAeq phiên + Peak A, tương đối chưa calibrator Cal Offset 0 | Alt+H |
| Peak Hold | Nút chốt Peak Hold ở Ctrl Bar, bật lại xóa đỉnh cũ đo lại | P |
| Locked Cursor/zoom | Ctrl+click đặt khóa Hz, Ctrl+P khóa đỉnh RTA, Ctrl+X xóa; =/− zoom dB, Ctrl+=/− zoom tần số, mũi tên cuộn trục | như cột trái |
| View Preset 1–9 | Lưu/gọi bố cục thật: màn, mode, Data/Ctrl/Tab/Command/Meters, skin, thang dB/tần số; menu View hoặc phím | 1–9 gọi, Shift+1–9 lưu |
| Skin Manager | View ▸ Skin Sáng/Tối đổi màu panel/nút/chữ thật | Ctrl+Shift+X xoay |
| Graph Settings | Nút bánh răng góc phải dưới vùng giữa; hộp thoại chỉnh dB trên/dưới, tần số thấp/cao áp dụng ngay | Alt+S/T/I |
| Data Bar ☰/tìm kiếm | ☰ sắp xếp A-Z/mới nhất, ẩn/hiện tất cả, sao chép ASCII, xóa trace; ô tìm lọc trace theo tên khi gõ, đếm n/tổng | — |
| + thêm tab | Nút + cạnh ô tab tạo tab thật, mỗi tab nhớ màn/mode/Data/Ctrl riêng, chuyển qua lại bằng ô tab | — |
| Đóng khung TF | Nút X góc trái trên khung TF ẩn khung (Oscilloscope full), nút +TF hiện lại | — |

Giới hạn thật: IR là suy từ TF dải Oct hiện tại, chưa phải đo IR FFT dài/RT60/STI như Impulse Mode đầy đủ của Suite; SPL chưa calibrator nên chỉ tương đối; preset/tab lưu trong phiên, chưa ghi settings.json. Lõi đo không đổi. Kiểm tra tĩnh ngoặc đạt; chưa CI/ảnh thật bản này.

## Gộp sửa sau Bé Yêu KHÔNG ĐẠT run93 (2026-12-26)

1. **Cửa sổ vừa 1024×768**: mặc định 1000×720 (trước 1180×860 bị cắt), giới hạn co giãn tối thiểu 760×540, Data/Ctrl Bar kẹp 140–220px (dưới 900px bề ngang tối đa 150px), menu/tab co theo bề ngang, Command Bar chia đều — layout co giãn, bars cuộn dọc không tràn.
2. **Hết mojibake nhãn nút**: mọi nhãn nút tiếng Việt khai báo trong `MainComponent.h` đã bỏ initializer chuỗi thô, đặt trong constructor bằng `juce::String::fromUTF8`. Cảnh báo chọn thiết bị khác clock viết lại đủ dấu.
3. **Selftest mở rộng Capture/session/UI**: lưu-nạp CaptureStore giữ trace/meta/ẩn-hiện; chọn trace hợp lệ/không hợp lệ, ẩn/hiện trace chọn (logic `CaptureStore::toggleVisible/setVisible/visibleCount` tách khỏi UI, test không cần cửa sổ), xóa trace chọn/index sai, trần 32 trace, xóa tất cả; đồng bộ UI mode/skin/thang dB, tab đang chọn/tên tab, View Preset 1, session 2 trace 1 ẩn qua lưu-nạp settings; UI/preset ngoài khoảng bị từ chối. Log PASS/FAIL từng dòng.
4. **Tách UiTheme**: `Source/UiTheme.h/.cpp` chứa SuiteLookAndFeel + hằng màu Suite, đã thêm vào CMake; MainComponent chỉ dùng theme.
5. **Preset/tab/UI lưu settings**: schema mở rộng 14 trường UI + 9 tab×5 + 9 preset×13, kiểm tra kiểu/khoảng/quan hệ (dB trên>dưới, FMax>2×FMin, activeTab<tabCount), đếm trường đúng 187+21×4+6×trace. Settings cũ thiếu schemaVersion/trường mới được chuyển đổi: điền mặc định trường thiếu, giữ nguyên dữ liệu cũ (engines/Capture), giá trị sai khoảng/trường lạ vẫn từ chối; nạp báo rõ đã chuyển đổi.
6. **Giới hạn IR/SPL ghi rõ**: IR suy từ TF hiện tại, chưa phải IR đo trực tiếp sweep/MLS, độ phân giải theo dải TF; SPL A/C/Z tương đối theo dBFS, chưa calibrator, Cal Offset 0, chưa phải SPL tuyệt đối.
7. **Hiệu năng**: selftest đo thời gian compute Spectrum 1/6 Oct FFT8192, TF 1/6 Oct Avg16 (trung bình 10 lần) và validate settings (100 lần), ghi dòng `PERF ... ms/lan` vào selftest.log; số đo trên máy chạy selftest, chưa phải số máy yếu/Windows thật của Nguyen.
8. **Ảnh skin sáng**: workflow CI chụp thêm `screenshot-light.png` bằng exe `--lightskin` + `screenshot-light-status.txt`; runner không chụp được thì status ghi rõ, không ảnh minh họa thay thế.

Lõi đo/driver không đổi. Kiểm tra tĩnh: ngoặc cân bằng, header không còn chuỗi tiếng Việt thô, YAML workflow parse đạt, đếm trường schema khớp. Chưa CI bản gộp này, chưa ảnh thật/DPI/Windows/UMC204HD/loa thật; JUCE 8.0.12 tạm + assertions tắt còn nợ.

## Gộp sửa sau Bé Yêu KHÔNG ĐẠT run98 (2026-12-26)

1. **Skin sáng đọc được**: panel trái Data Bar `#F2F4F6`, Ctrl Bar `#E8EAEC`, tab `#D5DBE1`, Command Bar `#E8EAEC`, nút `#F4F6F8`, ô chọn/ô chữ trắng, chữ `#11151A`; `applySkin` đệ quy mọi nút/nhãn/ô chọn/ô chữ/slider (kể cả ngoài Data/Ctrl), tiêu đề Data/Ctrl/title sáng theo panel, menu giữ xám `#A5A5A5` chữ đen. Đồ thị vẫn đen như Suite.
2. **Meter không cắt**: rút gọn 2 dòng (In1/In2; Out/Frames/Xrun/Pink), font 12, dành 40px trên result, màu chữ theo skin (sáng: chữ tối).
3. **DPI mô phỏng**: exe nhận `--dpi100/--dpi125/--dpi150` (hoặc `--scale125/150`) đặt JUCE Desktop global scale, cửa sổ logic chia theo scale để chụp CI 1024×768 không cắt; workflow chụp `screenshot-dpi100/125/150.png` (kèm `--lightskin`) + status từng mức. **Giới hạn**: đây là phóng toàn cục mô phỏng, không phải DPI Windows thật/per-monitor, chưa kiểm chứng DPI 150% trên máy Nguyen.
4. **Selftest hiệu năng mở rộng**: thêm CPU time tiến trình (GetProcessTimes kernel+user), RAM working set (GetProcessMemoryInfo, link psapi), thời gian khởi động logic (dựng Spectrum/TF engine + prepare + validate settings, trung bình 10 lần, không cửa sổ/thiết bị), FPS repaint ước lượng = 1000/(ms Spectrum+TF compute) kèm ghi rõ timer UI 20Hz nên thực tế ≤20 fps và chưa đo repaint thật. Cách đo ghi ngay trong từng dòng `PERF` của selftest.log; số đo trên máy chạy selftest (CI), chưa phải máy yếu/Windows thật của Nguyen.
5. **Tách lớp UI modular**: `Source/CommandBar.h/.cpp` (10 nút Command Bar: tên/tooltip/bố cục/skin), CMake đã thêm; MainComponent chỉ gán onClick và gọi `commandBar.applySkin/setBounds`, giảm phần giao diện trong MainComponent. Trước đó đã có UiTheme/SettingsStore/CaptureStore.
6. **Nợ ghi rõ**: IR suy từ TF hiện tại, chưa IR đo trực tiếp sweep/MLS/FFT dài/RT60/STI; SPL A/C/Z tương đối dBFS, chưa calibrator, Cal Offset 0, chưa SPL tuyệt đối; JUCE 8.0.12 tạm trái chốt JUCE mới nhất (9.0.4 từng jassert CI run3, nguyên nhân chưa rõ), `JUCE_DISABLE_ASSERTIONS=1` còn tồn, giấy phép JUCE chưa đóng; compute/repaint còn trên UI thread (engine phụ luân phiên), chưa số đo máy yếu thật; chưa Windows/UMC204HD/loa thật, test máy thật dồn bản 100%.

Lõi đo/driver không đổi. Chưa CI bản gộp này, chưa ảnh thật DPI/skin sáng bản này.

## Gộp sửa sau Bé Yêu KHÔNG ĐẠT run102 (2026-12-26)

1. **Tách MenuBuilder**: `Source/MenuBuilder.h/.cpp` dựng toàn bộ menu File/Config/Options/View/Command/Window/Help từ `MenuState` (ảnh chụp trạng thái: mục ô chọn backend/generator/oct/weighting/FFT, engine/mode/skin/thanh/preset), trả id qua callback; `MainComponent::showMenu` chỉ gom trạng thái, `handleMenuId` giữ nguyên xử lý id cũ. Không đổi id/tick/phím tắt menu.
2. **Tách GraphPaint**: `Source/GraphPaint.h/.cpp` vẽ RTA/Spectrograph, Oscilloscope Mea/Ref, TF Magnitude/Phase/trace đã chụp, Impulse/SPL, Locked Cursor, meter 2 dòng từ `GraphPaintState`; `MainComponent::paint` chỉ gom trạng thái rồi gọi `paintGraphs`. Hành vi vẽ giữ nguyên, lõi đo không đổi.
3. **MainComponent giảm rõ**: 806 → 683 dòng. Module UI hiện có: UiTheme, CommandBar, MenuBuilder, GraphPaint + SettingsStore/CaptureStore. CMake đã thêm MenuBuilder.cpp/GraphPaint.cpp.
4. **Selftest repaint thật offscreen**: `graphPaintPerfSelfTest` vẽ `paintGraphs` vào `juce::Image` 1000×720 (dữ liệu tổng hợp ghi rõ: 61 dải RTA, Spectrograph 120 hàng, TF 61 điểm, 4 engine, 8 trace, scope 1024 mẫu), đo ms/lần + FPS paint cho Spectrum (20 lần), TF (20 lần), Impulse/SPL (20 lần), kiểm tra ảnh không trắng (đếm màu phân biệt bước 16px, PASS khi >4). Dòng `PERF Paint offscreen ...` trong selftest.log.
5. **Tải CPU compute lặp**: Spectrum+TF compute liên tục 50 khung, ms/khung, compute+paint ms/khung và tải ước lượng % một lõi CPU ở nhịp UI 20Hz (compute/paint hiện trên UI thread).
6. **Display latency ước lượng, ghi rõ giả định**: chờ timer 20Hz trung bình 25ms + compute + paint + buffer giả định 512 mẫu/48000Hz = 10,67ms. **Không phải đo màn hình thật**: chưa gồm compositor Windows, màn hình, driver; máy thật test cuối bản 100%.
7. **Workflow chụp 6 ảnh DPI**: `screenshot-dpi{100,125,150}-{dark,light}.png` + status từng ảnh (kích thước, byte, số màu mẫu; gần một màu thì cảnh báo rõ). DPI mô phỏng qua Desktop global scale, **không phải DPI Windows thật/per-monitor**, chưa kiểm chứng DPI 150% trên máy Nguyen.

### Bảng đối chiếu trình Bé Yêu (điền sau CI, không bịa số)

| Hạng mục | Bằng chứng phải trình | Trạng thái |
|---|---|---|
| CI run + commit | Link run, commit từng file | Chờ CI bản gộp run102 |
| Artifact/digest | Tên artifact, dung lượng exe, sha256 digest nguyên văn trang run | Chờ CI |
| selftest.log | Dòng PASS/FAIL + `PERF Paint offscreen`, `PERF CPU tai compute lap`, `PERF Display latency UOC LUONG`, dòng tổng `SELFTEST PASS .../paint-offscreen` | Chờ CI chạy exe --selftest |
| Ảnh thật | screenshot-stage.png + screenshot-light.png + 6 ảnh DPI tối/sáng + status từng ảnh | Chờ CI chụp |
| Mã nguồn | MenuBuilder.h/.cpp, GraphPaint.h/.cpp, MainComponent.h/.cpp, SettingsStore.cpp, CMakeLists.txt, workflow | Đã sửa local, kiểm tra tĩnh ngoặc/YAML đạt |

### Nợ ghi rõ
- IR suy từ TF hiện tại, chưa IR đo trực tiếp sweep/MLS/FFT dài/RT60/STI.
- SPL A/C/Z tương đối dBFS, chưa calibrator, Cal Offset 0, chưa SPL tuyệt đối.
- JUCE 8.0.12 tạm trái chốt JUCE mới nhất (9.0.4 từng jassert CI run3, nguyên nhân chưa rõ), `JUCE_DISABLE_ASSERTIONS=1` còn tồn, giấy phép JUCE chưa đóng.
- Compute/paint còn trên UI thread; số hiệu năng selftest trên máy CI, chưa máy yếu/Windows/UMC204HD/loa thật của Nguyen; test máy thật dồn bản 100%.

Lõi đo/driver không đổi. Chưa CI bản gộp này.

## Gộp sửa sau Bé Yêu KHÔNG ĐẠT run105 — ảnh DPI dark ra skin sáng (2026-12-26)

Nguyên nhân: workflow chụp DPI dark chỉ truyền `--dpiNNN`, không ép skin; exe nạp `uiLightSkin` còn lại trong settings từ lần chạy `--lightskin` trước nên ảnh "dark" thực tế là skin sáng. Ngoài ra `loadSettings()` nạp lại (menu File) ghi đè skin đang ép, và `saveSettings()` ghi skin đang hiển thị nên arg chụp ảnh có thể ghi đè sở thích skin trong settings.

Đã sửa:
1. **Exe nhận `--darkskin`/`--lightskin`** (`Source/Main.cpp`): parse flag, cả hai cùng có thì flag sau cùng thắng; truyền override vào `MainComponent(forcedSkinOverride)` (-1 không ép, 0 ép tối, 1 ép sáng).
2. **Load settings không ghi đè arg** (`Source/MainComponent.h/.cpp`): `uiLightSkin` nạp vào `persistedLightSkin` (sở thích đã lưu), skin hiển thị `lightSkin` theo override nếu có; constructor gọi `applyForcedSkin()` sau `loadSettings()`; hai đường thoát sớm của `loadSettings()` (không có file / cả hai file hỏng) cũng áp override. Nạp lại từ menu vẫn giữ skin ép.
3. **Arg không ghi đè settings**: `saveSettings()` ghi `uiLightSkin = skinToPersist()` (sở thích đã lưu khi đang ép), View Preset lưu/gọi và menu Skin Sáng/Tối + Ctrl+Shift+X cũng tách sở thích khỏi skin hiển thị bị ép.
4. **Workflow DPI ép skin hai chiều**: dark chạy `--darkskin --dpiNNN`, light chạy `--lightskin --dpiNNN` cho cả 100/125/150.

### Bảng đối chiếu trình Bé Yêu (điền sau CI, không bịa số)

| Hạng mục | Bằng chứng phải trình | Trạng thái |
|---|---|---|
| CI run + commit | Link run, commit từng file | Chờ CI bản sửa run105 |
| Artifact/digest | Tên artifact, dung lượng exe, sha256 digest nguyên văn trang run | Chờ CI |
| selftest.log | Dòng PASS/FAIL + `PERF Paint offscreen`, `PERF CPU tai compute lap`, `PERF Display latency UOC LUONG`, dòng tổng `SELFTEST PASS .../paint-offscreen` | Chờ CI chạy exe --selftest |
| Ảnh thật | screenshot-stage.png + screenshot-light.png + 6 ảnh DPI tối/sáng (dark phải tối thật) + status từng ảnh | Chờ CI chụp |
| Mã nguồn | Main.cpp, MainComponent.h/.cpp, workflow | Đã sửa local, kiểm tra tĩnh đạt |

### Nợ ghi rõ
- IR suy từ TF hiện tại, chưa IR đo trực tiếp sweep/MLS/FFT dài/RT60/STI.
- SPL A/C/Z tương đối dBFS, chưa calibrator, Cal Offset 0, chưa SPL tuyệt đối.
- JUCE 8.0.12 tạm trái chốt JUCE mới nhất (9.0.4 từng jassert CI run3, nguyên nhân chưa rõ), `JUCE_DISABLE_ASSERTIONS=1` còn tồn, giấy phép JUCE chưa đóng.
- DPI ảnh CI là mô phỏng global scale, không phải DPI Windows thật/per-monitor; chưa Windows/UMC204HD/loa thật của Nguyen, test máy thật dồn bản 100%.

Lõi đo/driver không đổi. Chưa CI bản sửa này.

## Bằng chứng CI run 108 + gộp sửa JUCE/giấy phép/assertions (2026-12-26)

### Đối chiếu run 108 (bản sửa DPI dark run105)
| Hạng mục | Bằng chứng |
|---|---|
| CI run | Run 108 thành công, repo `besnghia95-commits/make-noise-cpp`, trang Actions: https://github.com/besnghia95-commits/make-noise-cpp/actions (link run cụ thể điền từ trang run khi trình, không suy đoán ID) |
| Artifact/digest | `MakeNoiseStage1-Windows-Release-x64.zip` 3.842.480 byte, sha256 tính trên artifact đã tải: `sha256:4d5dc5fd6f4b0dc8d892e66e20943c3482e14c0cb275424e3771bb30c155307a`; exe `Make Noise Stage 8.exe` 7.648.256 byte |
| selftest.log | `SELFTEST PASS settings/capture/session/ui-preset-tab/migration/perf/paint-offscreen`; Spectrum 0,36 ms, TF 0,49 ms, validate 0,177 ms, startup logic 0,66 ms, CPU 0,08 s, RAM 11,9 MB, paint Spectrum 10,76 ms/TF 20,09 ms/Impulse-SPL 19,31 ms, CPU tải ước lượng 42,2% một lõi ở 20Hz, display latency ước lượng 56,8 ms (ghi rõ giả định) |
| Ảnh thật | screenshot-stage.png 62.183 byte, screenshot-light.png 63.862 byte, 6 ảnh DPI100/125/150 Tối/Sáng đúng skin (dark 62.182/64.819/70.795 byte, light 63.850/66.517/72.276 byte), DPI mô phỏng global scale |
| Phán quyết | Bé Yêu KHÔNG ĐẠT run108: còn link/log đối chiếu digest, JUCE/giấy phép/assertions, DPI/hiệu năng máy thật, IR/SPL, máy thật điều kiện |

### Gộp sửa JUCE (chờ CI run mới)
1. **JUCE 9.0.7**: `CMakeLists.txt` FetchContent `GIT_TAG 9.0.7` (bản mới nhất phát hành 07/12/2026), thay JUCE 8.0.12 tạm. JUCE 9.0.4 từng jassert CI run3 là lý do giữ 8.0.12 trước đây; bản 9.0.7 phải qua CI/selftest/ảnh thật mới khẳng định hết.
2. **Assertions mặc định JUCE**: bỏ `JUCE_DISABLE_ASSERTIONS=1` và `JUCE_LOG_ASSERTION=0` khỏi compile definitions; không tắt assertion nữa.
3. **Giấy phép**: JUCE song giấy phép AGPLv3 **hoặc** JUCE Licence. Chưa mua giấy phép, chưa phát hành thương mại. Trước phát hành thương mại phải chốt một đường: AGPLv3 (kèm nghĩa vụ mở mã nguồn theo AGPLv3) hoặc JUCE Licence Starter miễn phí khi doanh thu còn dưới ngưỡng của Starter (kiểm tra EULA/ngưỡng/điều kiện hiển thị hiện hành tại thời điểm phát hành); vượt ngưỡng thì mua Indie/Pro. Chưa chốt đường giấy phép cuối = chưa sẵn sàng bán.
4. Lõi đo/driver không đổi.

### Bảng đối chiếu run mới (điền sau CI, không bịa số)
| Hạng mục | Bằng chứng phải trình | Trạng thái |
|---|---|---|
| CI run + commit | Link run cụ thể, commit CMakeLists/báo cáo/evidence | Chờ CI bản JUCE 9.0.7 |
| Artifact/digest | Tên artifact, dung lượng exe, sha256 digest nguyên văn trang run | Chờ CI |
| selftest.log | Dòng tổng SELFTEST PASS + các dòng PERF | Chờ CI chạy exe --selftest |
| Ảnh thật | screenshot-stage/light + 6 ảnh DPI Tối/Sáng + status | Chờ CI chụp |
| JUCE/assertions | CMakeLists GIT_TAG 9.0.7, không còn JUCE_DISABLE_ASSERTIONS/JUCE_LOG_ASSERTION | Đã sửa local, kiểm tra tĩnh |

### Nợ còn lại
- IR suy từ TF, SPL tương đối chưa calibrator Cal Offset 0.
- DPI CI mô phỏng global scale, chưa DPI Windows/per-monitor/máy Nguyen; hiệu năng máy thật/Windows/UMC204HD/loa thật chưa đo, điều kiện riêng từng đường tới bản 100%.
- Giấy phép JUCE chưa chốt đường cuối/chưa mua; chưa phát hành thương mại.
