# Báo cáo sửa 3 điểm KHÔNG ĐẠT Bé Yêu run136

Chưa CI. Chờ CI + ảnh từng màn DPI100/125/150 tối/sáng trình Bé Yêu.

## 1. Nhãn đồ thị/hint không cắt, không dropdown che
- Dropdown loại khung thu 124→104px; tiêu đề khung rút gọn (Lin: "Level % / Time ms", Magnitude: "Level dB / Coh %", Spectrum chỉ "FFT8192"), bắt đầu sau dropdown, không bị che/cắt.
- Hint trạng thái vẽ trong dải nền đen mờ dưới hàng dropdown, chữ tự nhỏ theo chiều cao khung, xuống dòng trong dải, không chồng dropdown/Oct.
- Nhãn trục tự thưa theo chiều cao khung: Lin <90px chỉ -100/0/100; Phase <110px 4 bước, <170px 6 bước; Magnitude dB bước 9/6/3, Coherence 0/50/100 khi khung thấp. Không còn nhãn chồng nhau ở DPI150.

## 2. Ô tìm trace/trạng thái không cắt
- Nguyên nhân: nội dung panel rộng 190/196px trong khung 104/188px, phải cuộn ngang mới thấy hết, chữ bị cắt ở vị trí đầu.
- Sửa: nội dung vừa đúng bề rộng panel (dataContentW=dataW, ctrlContentW=ctrlW), bỏ cuộn ngang; panel trái hẹp tăng 104→128px, phải 188→176px, đồ thị vẫn ≥340px.
- Placeholder rút "Tìm trace...", font 14.5; nhãn panel/trạng thái/kết quả co ngang tối thiểu 0.6–0.65, không cắt chữ.

## 3. Panel trái/phải thanh cuộn rõ, cuộn tới đáy thấy hết nút
- Chỉ cuộn dọc, thanh cuộn dày 14px, tay cuộn cam #FF8A00 trên rãnh xám, thấy rõ cả Sáng/Tối.
- Nội dung chừa đệm đáy 28px, nút cuối không sát mép, cuộn tới đáy thấy trọn nút.

## Selftest
- Kiểm tra layout DPI100/125/150 + 620x440: nội dung panel bằng bề rộng khung, không cuộn ngang; thêm dòng PASS run136.
- Kiểm tra tĩnh: ngoặc cân bằng GraphPaint/MainComponent. Chưa CI nên chưa khẳng định exe/ảnh/đạt.

## File tải GitHub
`Source/GraphPaint.h`, `Source/GraphPaint.cpp`, `Source/MainComponent.cpp`, `BAO-CAO-SUA-RUN136.md`
