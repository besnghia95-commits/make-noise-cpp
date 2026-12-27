# Sửa lỗi CI run152 — 2026-12-27

Chưa CI lại, chưa Bé Yêu duyệt, chưa test Windows/UMC204HD/loa thật.

## Lỗi và cách sửa
1. `MainComponent.h` trùng `trackButton` (nút Delay Tracking nâng cao và nút Track TF Ctrl Bar).
   - Nút nâng cao đổi tên `delayTrackButton`; nút TF giữ `trackButton{"Track"}`.
   - Hai nút đồng bộ trạng thái `delayTracking`, cùng reset DelayTracker khi bật/tắt.
2. `MainComponent.cpp` C3493: callback menu trace/Data dùng lambda cục bộ `U` nhưng không capture.
   - `[this,idx]` → `[this,idx,U]`; `[this,sel]` → `[this,sel,U]`.

## Rà lỗi tương tự
- Quét khai báo thành viên các header: không còn trùng tên thật ngoài trackButton đã sửa.
- Quét lambda `[this...]` và các `auto U=`: các callback còn lại dùng thành viên/biến đã capture; menu Measurement/Command Bar không dùng U trong callback.
- Kiểm tra tĩnh ngoặc nhọn cân bằng toàn bộ Source.

## I-O Config
Không sửa mã/hành vi I-O Config trong vòng này.

## Selftest
Thêm dòng PASS run152 trong `graphPaintPerfSelfTest` (`Source/GraphPaint.cpp`). Đây là kiểm tra hồi quy ghi nhận sửa compile-time; kết quả PASS thật chờ CI chạy selftest.

## File parent tải GitHub
`Source/MainComponent.h`, `Source/MainComponent.cpp`, `Source/GraphPaint.cpp`, `BAO-CAO-SUA-CI-RUN152.md`.
