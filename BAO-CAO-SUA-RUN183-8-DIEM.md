# Sửa 8 điểm Noise run183 — 3 cổng/I-O/engine/WASAPI/WinMM/workflow

Chưa CI/Noise duyệt/máy thật. CI mới phải kèm commit/run/digest/exe/selftest.log gốc/ảnh I-O + màn chính DPI100/125/150 sáng/tối đúng run mới, không dùng run183 cũ.

1. **Ghép tên/identity/clock:** một token hãng (Behringer) không ghép; hai model khác (Scarlett 2i2/4i4, UMC204HD/404HD) chặn dù trùng hãng; cần ≥2 token khớp hoặc 1 token model có số (UMC204HD), tên cắt XS SoundCar/SoundCard vẫn ghép. `DeviceInfo.identity`: WinMM `wMid/wPid`, WASAPI parent instance id; khác identity chặn, giống identity ghép đúng clock. Chọn tay qua `open()` kiểm mơ hồ trong danh sách thật (`validateDevicePair`), hai ứng viên khớp là chặn. Selftest thêm 6 ca.
2. **Refresh mất thiết bị:** báo rõ tên thu/phát đã mất + cách cắm lại/Làm mới/chọn lại/Chạy ở status+result, không bị ghi đè; đổi backend chủ động không báo mất, chọn cặp mặc định backend mới.
3. **I-O thiếu cặp khi đang chạy:** dừng engine cũ, báo rõ đã dừng; mở cổng mới hỏng giữ nguyên thông báo lỗi+khôi phục, không ghi đè bằng start thành công; không stop trước khi mở (giữ Pink/khôi phục).
4. **Khôi phục cổng cũ:** giữ Pink/mức/loại Generator/tần số qua đổi cổng và khôi phục; start lại lỗi thì báo kèm; khôi phục hỏng báo cả hai lỗi + hướng dẫn, không im lặng.
5. **Xóa/tạo engine:** xóa dịch đúng loại, dọn slot cuối (delay/Oct/avg/tên/màu/frame/offset), tạo mới reset cấu hình slot, `tfSelBox` kẹp trong engineCount ở sync/xóa.
6. **WASAPI format thật:** danh sách dò `IsFormatSupported` theo backend (Exclusive rate/kênh driver nhận; Shared autoconvert), note ghi rate hỗ trợ; mở thử 2 kênh rồi số kênh mix thật, stride đúng kênh, kênh thừa im lặng; Shared Initialize lại với AUTOCONVERTPCM+SRC khi mix rate/kênh khác (client mới mỗi lần thử), không bắt đổi rate Windows trước.
7. **WinMM buffer:** không xóa WHDR_DONE khi INQUEUE; stop có `waveInReset` trả buffer; không sửa `dwBufferLength` header đã prepare, đệm im lặng phần thiếu.
8. **Workflow selftest:** kiểm exe tồn tại, `Refresh()` lấy ExitCode thật, thiếu selftest.log là đỏ, dòng `^FAIL` là đỏ, không PASS nào là đỏ; exe trả exit 1 khi bất kỳ FAIL.

Kiểm tra phía Make: mô phỏng logic ghép tên 7/7 ca đúng; cân bằng ngoặc các file sửa; grep không còn biến `generic`, không còn sửa `dwBufferLength` ngoài lúc prepare.

Giới hạn: chưa CI Windows/MSVC, chưa Noise duyệt lại, chưa test XS/UMC204HD từng cổng WinMM/WASAPI Shared/Exclusive/ASIO, rút USB thật, loa/DSP thật. Identity WASAPI parent và Exclusive kênh thật cần máy thật xác nhận.

File tải CI: `Source/AudioTypes.h`, `Source/AudioEngine.cpp`, `Source/WinMmBackend.cpp`, `Source/WasapiBackend.cpp`, `Source/MainComponent.cpp`, `Source/MainComponent.h`, `Source/Main.cpp`, `.github/workflows/build-windows.yml`, `BAO-CAO-SUA-RUN183-8-DIEM.md`.
