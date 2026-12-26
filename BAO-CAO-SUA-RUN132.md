# Báo cáo sửa KHÔNG ĐẠT rà soát lần cuối 0–9 — CI run132

Phán quyết gốc: `PHAN-QUYET-VAI-B-RA-SOAT-LAN-CUOI-0-9-CI-RUN132.md` (Bé Yêu, KHÔNG ĐẠT). Bản sửa này chưa CI, chưa đạt; trình lại CI mới + ảnh từng màn DPI100/125/150 tối/sáng + selftest hồi quy cho Bé Yêu.

## Nguyên nhân gốc tìm được

1. Cửa sổ chính đặt kích thước logic cố định rồi nhân global scale mô phỏng DPI (150% → tràn màn, Command Bar chìm dưới taskbar). Hộp Auto PEQ/SubMap/Giao Thoa `setSize` 1060–1100×720–760 logic, cùng lỗi.
2. TF: `tfFrameShell` tô đen toàn khung **sau** khi vẽ trục/grid/nhãn nên xóa sạch trục — đúng triệu chứng khung đen trống, dropdown che hint.
3. Thanh cam chữ xanh đậm `0xff006400` thay vì đen đậm như báo cáo ghi.
4. Hint/status/meter một dòng dài, khung hẹp là cắt chữ; nút Del/Dừng/Command Bar nhãn dài trong ô hẹp.

## Đã sửa gộp một lần

- **Cửa sổ chính (`Source/Main.cpp`):** kẹp trong `Display::userArea` (WorkingArea trừ taskbar) chia scale DPI; `moved/resized` tự kẹp lại, không kéo ra ngoài được; resize limits theo vùng làm việc.
- **Hộp thoại (`Source/MainComponent.cpp`):** `fitDialogSize()` kẹp Auto PEQ/SubMap/Giao Thoa/Settings trong WorkingArea trừ taskbar + title ở mọi DPI, căn giữa quanh cửa sổ chính. Layout co theo tỉ lệ (`layoutRow`): hẹp thì xuống 2 hàng (trace 2 cột, hàng nút tách đôi), graph co chiều cao, mọi nút/ô/đóng/xuất luôn thấy; SubMap canvas co 48% bề rộng, cột phải tỉ lệ.
- **TF (`Source/GraphPaint.cpp`):** vẽ shell/nền/trước, trục/grid/nhãn Hz/dB/độ/%/ms vẽ sau không bị xóa; grid/nhãn sáng hơn; tiêu đề khung ghi đơn vị (Lin — Level %/Time ms, Phase (độ), Magnitude — Level dB/Coh %) bỏ nhãn đơn vị đè trục trái; dropdown thu 138→124px, hint lùi dưới dropdown 36px + xuống dòng, không đè chữ.
- **Thanh cam:** chữ đen đậm 22 trên cam, giữ kích thước thanh.
- **Hint/status/meter:** hint rút gọn có chủ đích + wrap; result/status font 14.5 đậm, result cao 42 wrap 2 dòng; meter hẹp <560px tách 3 dòng (Vào 1 / Vào 2 / Ra + trạng thái), vùng meter nới 62px.
- **Nút hẹp:** Data/Ctrl co theo bề rộng (Data 120–180, Ctrl 186–220 khi cửa sổ <900 logic); Del → "Xóa trace" + tooltip; hàng Delay/Chạy/Dừng/Peak bỏ icon khi hẹp, Dừng không cắt; Command Bar nhãn ngắn khi <900 (Data/Cap All/Spectrum/TF/Clear dB/Ctrl), tooltip giữ nguyên.
- **Selftest layout DPI** (trong `graphPaintPerfSelfTest`): WorkingArea 1024×728 trừ taskbar ở 100/125/150% → cửa sổ logic vừa, TF 3 khung + plot không âm/tràn. Chạy cùng selftest hồi quy settings/stage5–9 khi CI.

## Giới hạn / chưa kiểm chứng

- Chưa CI: chưa có exe/ảnh/selftest.log của bản sửa này; DPI vẫn mô phỏng global scale, chưa phải DPI Windows/per-monitor máy Nguyen.
- WorkingArea lấy màn hình chính; đa màn hình khác DPI chưa kiểm chứng.
- Chưa test Windows/UMC204HD/loa thật; chưa nghiệm thu cuối, chưa 100%.

## File parent cần tải GitHub

`Source/Main.cpp`, `Source/MainComponent.cpp`, `Source/GraphPaint.cpp`, `Source/CommandBar.cpp`, `BAO-CAO-SUA-RUN132.md` — chờ CI + selftest + ảnh từng màn DPI100/125/150 tối/sáng rồi trình Bé Yêu gói rà soát lần cuối.
