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

## Bổ sung run136b (TF DPI150 + hộp công cụ + nhãn ô số)
- TF DPI150: dropdown tối đa 104px ở x+6, tiêu đề bắt đầu x+116 và chỉ vẽ khi khung đủ cao/rộng; hint chỉ vẽ ở khung cao ≥86px, dưới dropdown (top+38), không tràn đáy khung; nhãn trái kẹp trong dải 52px, tự thưa/font nhỏ khi khung thấp; nhãn Hz/ms kẹp trong khung, bỏ nhãn xen kẽ khi hẹp <360px.
- Hộp AutoPEQ/GiaoThoa/SubMap: tính ngân sách chiều cao thật, hàng nút/điểm/sub tự thu, info tối thiểu ~34px, không tràn đáy ở hộp thấp DPI150.
- SubMap: chú thích Heatmap dải nền đen dưới 36px xuống dòng; Polar/3D chú thích dải trên 32px xuống dòng; nhãn Khán giả kẹp trong canvas có nền mờ.
- Ô số có nhãn tiếng Việt thường trực: AutoPEQ House tăng/dưới + hàng đầu Điểm/Tần số/Gain/Q; SubMap hàng đầu Ngang/Sâu/Cao/Delay/Gain/Đảo/Stack + Stack delay/gain; GiaoThoa Nhiệt độ/Delay Sub; Settings Mức/Tần số/Trung bình/Cal/Oct/Trọng số; placeholder/tooltip ô số chính tiếng Việt có đơn vị.
- Selftest thêm dòng PASS run136b hình học dropdown/tiêu đề/hint. Kiểm tra tĩnh ngoặc cân bằng + mô phỏng ngân sách hộp DPI150. Chưa CI.
- File tải thêm: `Source/GraphPaint.cpp`, `Source/MainComponent.cpp`, `BAO-CAO-SUA-RUN136.md`
