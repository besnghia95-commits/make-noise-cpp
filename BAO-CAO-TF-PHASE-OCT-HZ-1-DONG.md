# Báo cáo TF Phase Oct riêng + nhãn Hz 1 dòng — 2026-12-27

Trạng thái lúc viết: **đã sửa mã, chưa tải GitHub, chưa CI, chưa Noise duyệt, chưa test Windows/UMC204HD/loa thật**. Không ghi số run/digest/exe/PASS CI chưa có.

## Yêu cầu gốc

- Nguyen hỏi ảnh TF View: “Sao dưới thành 2 dòng?”
- Nguyen: “Phase cũng có lựa chọn oct giống magnitude nhé”
- Giữ căn trục Hz/dB đã sửa: tâm nhãn Hz trùng vạch lưới/sóng, đủ 31.5–16k, không cắt/đè.

## Đã sửa

### 1. Nhãn dưới TF còn 1 dòng

- Phase/Magnitude: bỏ dòng `Frequency (Hz)` thứ hai. Chữ `Hz` nằm cùng hàng với `31.5 63 125 250 500 1k 2k 4k 8k 16k`, ở dải trục trái.
- Lin: bỏ dòng `Time (ms)` thứ hai, chữ `ms` cùng hàng nhãn −40…+40.
- Dải nhãn dưới TF giảm 28px → 20px, vùng sóng cao thêm 8px mỗi khung.
- Không đổi công thức log Hz, tick, tâm nhãn, lưới dọc/ngang, thang dB/Phase/Coherence.

### 2. Phase có Oct riêng, hoạt động thật

- Thêm ô chọn góc phải-dưới khung Phase: `1/3 Oct`, `1/6 Oct`, `1/12 Oct`, giống Magnitude.
- Magnitude đổi nhãn ô chọn từ `TF 1/3`… thành `1/3 Oct`… cho rõ.
- Mặc định Magnitude `1/6 Oct`, Phase `1/12 Oct`.
- Mỗi engine TF lưu riêng `bandsPerOctave` (Magnitude) và `phaseBandsPerOctave` (Phase). Đổi engine thì hai ô chọn đồng bộ đúng engine; đóng/mở app giữ lựa chọn qua `tfPhaseOct0..3` trong settings. Settings cũ thiếu trường được điền mặc định Phase 1/12 qua migration hiện có.
- Lõi đo không giả lập: `TFEngine::computePair` cập nhật trung bình phổ Sxy/Sxx/Syy **một lần**, rồi gom dải Oct riêng cho Magnitude và Phase từ cùng phổ trung bình. Không gọi compute hai lần nên không làm averaging chạy gấp đôi.
- Vẽ Phase, Phase Unwrap, Group Delay và readout con trỏ Phase/unwrap/Group Delay dùng khung Phase Oct riêng. Magnitude/Coherence/Capture giữ khung Magnitude Oct.
- Nếu đổi loại khung: ô Oct Phase chỉ hiện khi có khung Phase đang hiện; ô Oct Magnitude chỉ hiện khi có khung Magnitude đang hiện.

## Kiểm tra phía Make

- Biên dịch và chạy test C++ độc lập cho lõi `TFEngine.cpp` trên Linux: Magnitude 1/6 = **60 điểm**, Phase 1/12 = **120 điểm**, Phase 1/3 = **30 điểm**, Magnitude tính lại vẫn 60 điểm, cả ba khung valid. Đây là kiểm tra logic lõi, không phải CI Windows.
- Thêm selftest vào `GraphPaint.cpp`: dòng PASS kỳ vọng ghi số điểm Mag 1/6, Phase 1/12, Phase 1/3 và Hz 1 dòng. Selftest thật chờ CI.
- Chưa biên dịch toàn app JUCE/MSVC phía Make; cú pháp toàn app chờ CI Windows xác nhận.

## File cần tải GitHub cho CI

- `Source/TFEngine.h`
- `Source/TFEngine.cpp`
- `Source/AudioEngine.h`
- `Source/GraphPaint.h`
- `Source/GraphPaint.cpp`
- `Source/MainComponent.h`
- `Source/MainComponent.cpp`
- `Source/SettingsStore.cpp`
- `BAO-CAO-TF-PHASE-OCT-HZ-1-DONG.md`

Lưu ý: `GraphPaint.cpp`/`MainComponent.cpp` đang chứa cả sửa căn trục, ô −48 dB skin sáng và các sửa trước chưa CI xong tại thời điểm viết; tải bản mới nhất trên đĩa, không ghi đè bằng bản cũ.

## Kỳ vọng sau CI

- Ảnh TF DPI100/125/150 sáng/tối: Phase và Magnitude đều có ô Oct góc phải-dưới, đọc rõ `1/12 Oct`/`1/6 Oct`, không che nhãn 16k.
- Dưới Phase/Magnitude chỉ 1 dòng: `Hz 31.5 63 125 250 500 1k 2k 4k 8k 16k`; Lin chỉ 1 dòng `ms -40 … +40`.
- Tâm nhãn Hz vẫn trùng vạch lưới; dB/Phase/Coherence vẫn trùng lưới ngang.
- Selftest có dòng PASS TF Phase Oct riêng với số điểm 60/120/30.
- Chưa test máy thật nên tối đa đạt có điều kiện mã/CI sau Noise duyệt.

## Bổ sung Oct 1/3–1/48 (Nguyen 2026-12-27)
- RTA đã đủ 1/48,1/24,1/12,1/6,1/3; Magnitude + Phase nay đủ 1/3,1/6,1/12,1/24,1/48, độc lập nhau.
- Lõi TFEngine/SpectrumEngine đã tính thật 3/6/12/24/48 bands/octave; settings validate tfOct/tfPhaseOct {3,6,12,24,48}; đồng bộ chọn engine giữ đúng 1/24,1/48.
- Selftest: TF Mag+Phase cả 5 mức số điểm tăng dần; RTA cả 5 mức số dải tăng dần. Chờ CI/ảnh DPI, chưa máy thật.
