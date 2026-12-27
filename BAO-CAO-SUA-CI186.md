# Báo cáo sửa CI186 — LNK2019 DEVPKEY_Device_Parent

## Lỗi
CI186 (run `52082521421`, commit `a08efad`) biên dịch qua nhưng lỗi link:
`WasapiBackend.obj : error LNK2019: unresolved external symbol DEVPKEY_Device_Parent`
rồi `fatal error LNK1120: 1 unresolved externals`. Không có exe, selftest/screenshot bị bỏ qua, artifact chỉ có `build.log`.

Nguyên nhân: `devpkey.h` chỉ khai báo `DEVPKEY_*` dạng `extern` khi chưa định nghĩa `INITGUID` trước khi include; symbol chỉ được định nghĩa (selectany) trong TU có `INITGUID`. `Source/WasapiBackend.cpp` include `devpkey.h` không kèm `INITGUID` nên linker không tìm thấy `DEVPKEY_Device_Parent` dùng trong `deviceIdentity()`.

## Đã sửa
- `Source/WasapiBackend.cpp`: bọc `#define INITGUID` / `#include <devpkey.h>` / `#undef INITGUID`, kèm comment giải thích vì sao.
- Không đổi logic identity WASAPI (parent instance id, dự phòng `PKEY_Device_InstanceId`), ghép thiết bị, format/autoconvert hay hành vi đo. Không thêm thư viện link mới.
- Grep xác nhận chỉ TU này include `devpkey.h`/`INITGUID` trong `Source/`, nên không trùng định nghĩa DEVPKEY giữa các TU (selectany cũng tự gộp nếu có).

## Kiểm tra phía Make
- Cân bằng ngoặc `Source/WasapiBackend.cpp`: `{}` 106/106, `()` 472/472, `[]` 13/13.
- Chưa CI lại, chưa Noise duyệt, chưa test Windows/XS/UMC204HD thật. CI mới phải kèm commit/run/digest/exe/selftest.log gốc/ảnh đúng run mới; identity WASAPI parent vẫn cần máy thật xác nhận.

## File tải CI
- `Source/WasapiBackend.cpp`
- `BAO-CAO-SUA-CI186.md`
