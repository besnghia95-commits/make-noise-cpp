# Báo cáo sửa CI181

## Lỗi
CI181 lỗi biên dịch MSVC tại `Source/AudioTypes.h`: biến mảng tên `generic`. Đây là từ khóa dành riêng của C++/CLI nên MSVC không nhận làm tên biến trong mã này.

## Đã sửa
- Đổi `generic` thành `genericTokens` ở khai báo và vòng kiểm tra token.
- Bổ sung ngoặc `{}` cho vòng lặp token để phần kiểm tra/loại token chung và chèn token hợp lệ cùng nằm trong vòng lặp.
- Không đổi logic ghép thiết bị WinMM/WASAPI/ASIO, danh sách token chung, tên Make Noise/Loopback hay hành vi đo.

## Kiểm tra phía Make
- Grep xác nhận không còn biến `generic`; chỉ còn `genericTokens` tại `Source/AudioTypes.h` dòng 20–21.
- Chưa CI lại, chưa Noise duyệt, chưa test Windows/UMC204HD thật.

## File tải CI
- `Source/AudioTypes.h`
- `BAO-CAO-SUA-CI181.md`
