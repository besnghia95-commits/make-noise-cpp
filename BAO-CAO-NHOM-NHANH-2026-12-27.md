# Báo cáo nhóm chức năng nhanh — Make Noise C++ (2026-12-27)

Chưa CI (GitHub Billing chặn run149/150), chưa Bé Yêu duyệt, chưa test Windows/UMC204HD/loa thật. Không đụng lõi đo.

## Đã có sẵn khi rà
Menu Config đúng ảnh Suite; Spectrum 1 khung RTA + Data/Ctrl gọn; I-O Config 2 tab; New Spectrum/TF + thẻ engine; dropdown RTA/Spectrograph, Lin/Phase/Magnitude, Oct Spectrum/TF; Graph Settings; phím tắt chính; Import CSV; Capture/Capture All.

## Làm ngay trong bản này
1. Menu File: Import/Export/Export All CSV, lưu/nạp cài đặt, Copy/Rename/Delete trace, Thoát; mờ khi chưa có trace.
2. Options: Spectrum Oct/Weighting/FFT tick, Reset Avg, Clear Peak, Peak Hold tick, Spectrograph tick, Show Archived tick, Graph Settings.
3. View: Data/Ctrl/Tab/Command/Spectrum/TF/Meters/Preset/Skin/Graph Settings/Real Time/Impulse/SPL/readout tick; thêm Spectrograph + submenu Khung TF Lin/Phase/Magnitude tick.
4. Command: Capture/Capture All/Reset Avg/Delay/dB±/Clear dB/Peak Hold/Auto PEQ/Giao Thoa/SubMap/Polarity/Selftest kèm phím.
5. Window: danh sách tab thật tick tab đang mở, New/Duplicate/Delete Tab mờ đúng điều kiện, Spectrum/TF View.
6. Help: Phím tắt F1, Hướng dẫn nhanh, Giới thiệu.
7. Data hamburger ☰: Import, Export, Export All, Sort A-Z/mới nhất/cũ nhất, Hide All, Show All, Show Archived tick, New Folder, Archive trace chọn, mở menu trace chọn, Delete All có xác nhận.
8. Chuột phải trace (ô trace/Data tree/trace dropdown trên đồ thị): Info, Rename F2, Average với trace đang hiện cùng lưới Hz (trung bình vector Magnitude/Phase + Coherence, tạo trace mới), Recapture từ TF live, Color Xanh/Cam/Hồng/Trắng, Save As CSV, Copy ASCII Ctrl+D, Hide/Show H, Move to Folder, Archive/Unarchive, Delete có xác nhận.
9. Thư mục trace + Archive lưu settings; Data tree nhóm theo thư mục, trace ẩn ghi "(ẩn)", Archive ẩn khỏi danh sách trừ khi bật Show Archived.
10. Bánh răng Graph Settings ở Spectrum và TF; hộp tab Spectrum/TF/SPL, TF thêm Magnitude trên/dưới thật.
11. Dropdown trace Capture trên đồ thị Spectrum/TF đồng bộ ô trace Data; RTA/Spectrograph/Oct giữ nguyên, khung Spectrograph thứ hai không hiện dropdown khi đang đóng.
12. X đóng từng khung TF Lin/Phase/Magnitude, khung còn lại giãn; +TF mở lại hết; View > Khung TF mở/đóng từng khung. X/+ Spectrograph giữ nguyên.
13. Kéo mép trái thang dB Spectrum (kẹp giới hạn, thả chuột lưu); kéo mép trái Magnitude TF đổi thang dB Magnitude thật, lưu settings.
14. Phím thêm: Ctrl+O Import, Ctrl+E Export, Ctrl+D Copy trace, F2 Rename, Delete xóa có xác nhận, H ẩn/hiện trace. Không cướp phím khi đang gõ chữ.

## Selftest thêm
GraphPaint selftest: dựng thật 7 menu File/Config/Options/View/Command/Window/Help đếm mục; tfSlotAreas đóng Lin thì Phase lên đầu, Magnitude chạm đáy. Chưa chạy CI nên chưa khẳng định PASS.

## Thứ tự còn lại nhanh → chậm
1. Nhanh: CI lại khi Billing mở + ảnh từng màn + Bé Yêu phán; sửa lỗi máy thật Nguyen báo.
2. Nhanh-trung: Measurement/SPL/Command Bar Config hộp đầy đủ như Suite; Manage Configurations nhiều cấu hình.
3. Trung: kéo-thả trace vào thư mục, đổi màu từng trace Capture lưu riêng (hiện Color áp engine tương ứng), Average chọn từng trace.
4. Trung-chậm: test WinMM/WASAPI/ASIO + UMC204HD + loa thật, Pink/loopback/TF/Find Delay, CPU máy yếu.
5. Chậm: IR trực tiếp sweep/MLS, RT60/STI, SPL tuyệt đối khi có calibrator, Setup/ký số/giấy phép JUCE-ASIO/khóa key khi Nguyen yêu cầu.
