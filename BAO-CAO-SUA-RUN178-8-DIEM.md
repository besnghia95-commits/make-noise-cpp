# Sửa 8 điểm Noise run178 — 3 cổng/I-O/engine/selftest

Chưa CI/Noise duyệt/máy thật. CI mới phải kèm commit/run/digest/exe/selftest.log gốc/ảnh I-O + màn chính DPI100/125/150 sáng/tối.

1. Ghép tên: chặn token chung USB/HD/192k/96k/48k/sound/card/interface...; hai ứng viên khớp token hoặc hai tên exact đều chặn mơ hồ, không ghép nhầm khác clock. Selftest thêm USB/HD/192k và mơ hồ XS.
2. Refresh/rút-cắm: giữ trạng thái mất, không nhảy cặp đầu; selectId kiểm backend đang chọn + hướng thu/phát; đổi backend I-O xóa chọn cũ, người dùng tick cặp đúng.
3. Khai I-O khi đang chạy: cấu hình đổi thì dừng, mở cổng mới, chạy lại; bấm Chạy cũng so cấu hình chọn với cổng đang mở, khác thì mở lại trước khi chạy.
4. Mở cổng mới hỏng: đóng cũ để tránh Exclusive/ASIO tự chặn, mở thử; hỏng thì mở lại cấu hình cũ và chạy lại nếu trước đó đang chạy, báo đã khôi phục.
5. Xóa engine: Spectrum chỉ dịch trường Spectrum, TF chỉ dịch trường TF; xóa engine cuối loại này không reset loại kia.
6. WASAPI/ASIO danh sách đọc format thật: WASAPI mix channels/Hz/bit, ASIO kênh vào/ra + available sample rates thật; WASAPI Shared bật AUTOCONVERTPCM + SRC_DEFAULT_QUALITY.
7. WinMM Dừng→Chạy: waveOutReset, nạp lại buffer thu DONE, chọn buffer phát không INQUEUE, không ghi đè buffer đang queue.
8. Selftest FAIL trả exit code 1, PASS 0; workflow CI kiểm ExitCode và FAIL trong log. Ảnh/log/commit/digest đúng run mới do bước CI bổ sung, không dùng run178 cũ.

Giới hạn: chưa Windows/XS/UMC204HD từng cổng, rút USB thật, loa/DSP thật.
