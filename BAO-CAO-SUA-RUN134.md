# Báo cáo sửa KHÔNG ĐẠT rà soát lần cuối 0–9 — CI run134

Phán quyết gốc: `PHAN-QUYET-VAI-B-RA-SOAT-LAN-CUOI-0-9-CI-RUN134.md` (Bé Yêu, KHÔNG ĐẠT). Bản sửa này chưa CI, chưa đạt; trình lại CI mới + ảnh từng màn DPI100/125/150 tối/sáng + selftest hồi quy cho Bé Yêu.

## Nguyên nhân gốc

`Display::userArea` của JUCE đã là tọa độ logic theo Desktop global scale. Bản run132 chia scale lần nữa khi kẹp cửa sổ/hộp thoại, nên trên màn CI 1024×768 cửa sổ logic chỉ còn ~655px ở DPI125 và ~455px ở DPI150 — layout thiết kế cho ≥900px bị ép: Ctrl đè đồ thị, dropdown chồng, Command cắt chữ. Kẹp cửa sổ là chưa đủ; phải bỏ chia trùng **và** layout co giãn thật ở kích thước logic nhỏ (DPI150 đúng là 674×477).

## Đã sửa gộp một lần

- **Bỏ chia scale trùng** (`Source/Main.cpp`, `fitDialogSize` trong `Source/MainComponent.cpp`): cửa sổ/hộp thoại kẹp đúng WorkingArea logic; DPI150 cửa sổ 674×477 logic thay vì 455×333.
- **Layout co giãn dùng chung** `mn::ui::computeMainLayout()` (`Source/GraphPaint.h`, MainComponent dùng thật, selftest kiểm tra cùng hàm): đồ thị tối thiểu 340px; DPI150 Data thu 104px (nội dung 190px cuộn ngang), Ctrl 188px (nội dung 196px cuộn ngang), không đè đồ thị; menu/tab/readout thu khi chiều cao <560; Command Bar 2 hàng × 5 nút đủ chữ khi rộng <760.
- **Ctrl/Data cuộn ngang** khi hẹp thay vì cắt chữ; hàng Delay/Chạy/Dừng/Peak xếp 2×2 khi Ctrl <216px (Dừng/Peak đủ chữ cả DPI100); Ctrl mặc định nới 216px.
- **Dropdown/tiêu đề khung** (`Source/GraphPaint.cpp`): tiêu đề RTA/Spectrograph giới hạn bề rộng không chạm dropdown Phổ Vào/Oct; dropdown trái/phải không chồng ở đồ thị ≥340px.
- **Hộp thoại nhỏ**: Auto PEQ/SubMap/Giao Thoa hàng nút/điểm thu chiều cao khi hộp <520px, graph co, info còn chỗ, nút Đóng/xuất luôn thấy.
- **Selftest layout kích thước nhỏ** (`graphPaintPerfSelfTest`): kiểm tra đúng `computeMainLayout` ở 1016×720 / 811×574 / 674×477 / 620×440 — đồ thị ≥340px, graph ≥150px, Data/Ctrl không giao đồ thị, Command đáy khớp + 2 hàng khi hẹp, dropdown không chồng, TF 3 khung + plot >200px.

## Giới hạn / chưa kiểm chứng

- Chưa CI: chưa có exe/ảnh/selftest.log của bản sửa này; DPI vẫn mô phỏng global scale, chưa phải DPI Windows/per-monitor máy Nguyen.
- Data/Ctrl ở DPI150 phải cuộn ngang để thấy hết nội dung — chủ đích thu gọn, không cắt/đè.
- Chưa test Windows/UMC204HD/loa thật; chưa nghiệm thu cuối, chưa 100%.

## File parent cần tải GitHub

`Source/Main.cpp`, `Source/MainComponent.cpp`, `Source/CommandBar.cpp`, `Source/GraphPaint.h`, `Source/GraphPaint.cpp`, `BAO-CAO-SUA-RUN134.md` — chờ CI + selftest + ảnh từng màn DPI100/125/150 tối/sáng rồi trình Bé Yêu gói rà soát lần cuối.
