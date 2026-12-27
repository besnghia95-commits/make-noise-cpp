# Báo cáo sửa CI172

- Lỗi: `GraphPaint.cpp` selftest Oct dùng `m.magnitudeDb`, nhưng `TFFrame` trong `TFEngine.h` khai báo trường `magDb` (cùng `centerHz`, `phaseDeg`, `coherence`).
- Sửa: đổi `m.magnitudeDb.size()` thành `m.magDb.size()` trong vòng kiểm tra Oct 1/3–1/48 Magnitude/Phase. Không đổi logic đo/hiển thị.
- Kiểm tra: không còn `.magnitudeDb` trong GraphPaint.cpp. Chưa CI lại/Noise duyệt/máy thật.
- Parent tải GitHub: `Source/GraphPaint.cpp`, báo cáo này; CI xong trình Noise.
