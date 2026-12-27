# Báo cáo 3 cổng WinMM / WASAPI / ASIO — một thiết bị chung

Ngày: 2026-12-27. Trạng thái: mã đã sửa local, **chưa CI Windows, chưa Noise duyệt, chưa test máy thật UMC204HD** — chưa gọi là full máy thật.

## Lỗi thật đã bắt và sửa

1. **Ghép thu/phát khác clock**: I-O tick thu WinMM/WASAPI vẫn giữ phát của backend cũ; đổi backend trong I-O giữ index cũ nên mở lỗi/không mở. Nay `findPairedDevice` ghép cùng soundcard: ASIO cùng driver; WinMM/WASAPI cùng backend + tên khớp (Line (UMC204HD) ↔ Speakers (UMC204HD)); tên chung chung Microphone/Speakers không tự ghép.
2. **Làm mới nhảy thiết bị**: refresh chọn ASIO cuối danh sách / thu-phát đầu danh sách bất kể lựa chọn cũ. Nay giữ lựa chọn theo id qua làm mới/rút-cắm, mặc định cặp cùng clock đầu tiên, trạng thái ghi số thu/phát của backend đang chọn.
3. **Sửa tên/trim/preset trong I-O mở lại thiết bị** mỗi lần apply. Nay chỉ mở lại khi thiết bị/backend/tốc độ/bộ đệm đổi.
4. **Rút USB không báo**: `deviceLost` có trong backend nhưng không ai đọc, đèn/sóng đóng băng, Pink vẫn bật. Nay timer kiểm tra, tự đóng, báo rõ: cắm lại → Làm mới thiết bị → Mở thiết bị → Chạy. WASAPI lỗi GetBuffer/GetNextPacketSize/padding/render đều đặt lost và dừng vòng; WinMM hỏi vị trí khi timeout + lỗi AddBuffer/Write; ASIO `audioDeviceError`/dừng ngoài ý muốn đặt lost kèm lỗi driver.
5. **WASAPI chỉ float32**: Exclusive nhiều soundcard chỉ nhận int nên mở hụt. Nay thử float32 → int32 → int24(trong 32) → int16, Shared dùng mix format Windows nếu đúng 2 kênh/đúng Hz, chuyển đổi mẫu thật hai chiều. Bộ đệm theo lựa chọn người dùng (trước cố định 3/10 ms), Exclusive periodicity = buffer duration theo yêu cầu event-callback, prefill im lặng trước Start, lỗi HRESULT kèm gợi ý (thiết bị bị giữ Exclusive, đặt Hz trong Windows).
6. **WinMM mở nham sau rút/cắm**: index đổi thứ tự có thể mở thiết bị khác. Nay đối chiếu index + tên, lệch thì báo làm mới. Lỗi mở kèm mã/chữ MMRESULT, dọn event/handle khi mở thu hỏng (trước rò event).
7. **ASIO giả định 2/2 và đúng Hz**: nay kiểm tra kênh thật ≥2 vào/2 ra, tốc độ thật của driver phải bằng Hz đã chọn (khác thì báo đổi trong bảng điều khiển hãng, không đo sai), Start kiểm tra `isPlaying`.
8. **Mở sai làm mất thiết bị đang đo tốt**: kiểm tra tốc độ/bộ đệm/kênh/backend/cùng clock trước khi đóng thiết bị cũ; mở hỏng dọn backend nửa vời, không Start được.

## Selftest mới (`audioBackendSelfTest`, chạy cùng `--selftest`)

- Ghép WinMM/WASAPI/ASIO cùng UMC204HD hai chiều, không ghép chéo backend, không ghép tên chung chung, index sai bị từ chối.
- Mở khác backend / khác thiết bị-clock / sai Hz bị chặn và không để backend nửa vời; Chạy khi chưa mở báo lỗi; đóng hai lần an toàn.
- Liệt kê thật WinMM/WASAPI Shared/Exclusive/ASIO, ghi `INFO thiết bị WinMM=… WASAPI Shared=… WASAPI Exclusive=… ASIO=…` vào selftest.log; CI không soundcard thì số 0 vẫn PASS phần liệt kê, không bịa là đã đo thật.

## File đã sửa

`Source/AudioTypes.h`, `Source/AudioEngine.h`, `Source/AudioEngine.cpp`, `Source/WinMmBackend.cpp`, `Source/WasapiBackend.cpp`, `Source/AsioBackend.cpp`, `Source/MainComponent.cpp`, `Source/Main.cpp`, báo cáo này.

## Chưa kiểm chứng / giới hạn

- Chưa CI/MSVC, chưa ảnh I-O DPI100/125/150 sáng/tối vòng này, chưa Noise phán.
- Chưa Windows/UMC204HD thật: từng cổng WinMM, WASAPI Shared, WASAPI Exclusive, ASIO ở 48000 Hz; đèn Mea1/Ref2 nhảy; Generator phát Out1/2; rút USB giữa lúc chạy phải báo mất và cắm lại mở được; đổi backend trong I-O tự ghép đúng cặp.
- Một thiết bị chung 2 vào/2 ra như đã chốt; đa soundcard khác clock vẫn chặn có chủ ý. ASIO 32-bit không nạp trong app 64-bit. SPL vẫn tương đối Cal Offset 0.
