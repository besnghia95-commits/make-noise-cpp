# Sửa video 27/12: khai I-O xong engine không chạy, không xóa engine, Run không sóng

## Triệu chứng trong video
- TF có engine sẵn "8678", chuột phải "Xóa engine" bị mờ khi còn 1 engine.
- I-O WinMM tick Input "Headset Microphone (XS SoundCar" + Output
  "Speakers (XS SoundCard)", đóng I-O, bấm ▶ Chạy: đồ thị vẫn
  "Chưa mở thiết bị — bấm Mở thiết bị, rồi Chạy", không cột sóng.

## Gốc lỗi
1. WinMM cắt tên 31 ký tự: thu "...(XS SoundCar" / phát "...(XS SoundCard)".
   Token thu {headset, soundcar}, phát {soundcard} không trùng token nào
   ("xs" bị loại vì ngắn) → `findPairedDevice` trả -1 → một phía bị đặt
   -1 → `onApply` không mở thiết bị, im lặng không báo.
2. Bấm Chạy chỉ gọi `engine.start()`, chưa mở thì lỗi "Chưa mở thiết bị"
   ghi vào status ẩn trong Ctrl cuộn; nút "Mở thiết bị" cũng ẩn trong đó.
3. `openSelected` chặn mở nếu engine sẵn có deviceId cũ khác cổng vừa khai.
4. I-O `onApply` refresh liệt kê lại rồi dùng index cũ, có thể mở nhầm cổng.
5. Xóa engine: count==1 bị mờ; count>1 chỉ giảm count (xóa engine cuối,
   không phải engine được chọn).

## Đã sửa
- `Source/AudioTypes.h`: token ≥2 ký tự, loại "headset", khớp tiền tố token
  ≥4 (soundcar ⊂ soundcard) cho tên WinMM bị cắt.
- `Source/MainComponent.cpp`:
  - ▶ Chạy (và ▶ trên thẻ engine): chưa mở thì tự refresh + mở đúng cổng
    đã khai I-O rồi chạy; lỗi hiện ở cả status + result.
  - Khai cổng mới: mọi engine theo cổng mới, không bị deviceId cũ chặn.
  - I-O apply map thiết bị theo id sau refresh; thiếu cặp thu/phát cùng
    soundcard thì báo rõ câu hướng dẫn, không im lặng.
  - Xóa engine luôn bấm được: xóa đúng engine chọn (dịch settings/tên/màu),
    xóa engine cuối = xóa sạch tên/cài đặt cũ về TF1 mặc định.
- `Source/AudioEngine.cpp`: selftest thêm ghép XS SoundCar/SoundCard hai
  chiều + không ghép nhầm UMC204HD.

## Kiểm tra
- Ngoặc cân bằng 4 file sửa. Chưa CI Windows/Noise duyệt/máy thật XS/UMC204HD.
- CI xong: selftest PASS dòng XS, soi I-O; giao file test: khai XS
  Input+Output → Close → ▶ Chạy thấy cột sóng Spectrum + TF, chuột phải
  engine 8678 → Xóa engine mất tên cũ.
