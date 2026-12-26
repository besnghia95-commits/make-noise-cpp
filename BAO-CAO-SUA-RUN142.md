# Báo cáo sửa 3 điểm KHÔNG ĐẠT Bé Yêu run142

Chưa CI. Chờ CI + ảnh AutoPEQ/GiaoThoa/SubMap DPI150 tối/sáng trình Bé Yêu.

## 1. Hộp AutoPEQ/GiaoThoa/SubMap DPI150 không tràn đáy
- Nguyên nhân: `fitDialogSize` chỉ trừ 124px, chiều cao mong muốn 720–760.
- Sửa: trừ 168px (title + taskbar + lề đáy); mong muốn AutoPEQ 660, SubMap/GiaoThoa 680.
- GiaoThoa đồ thị nhường, info đáy ≥64px. AutoPEQ hàng nút 28px khi hộp thấp, info ≥32px.

## 2. SubMap checkbox/Stack/Heatmap không cắt
- Checkbox Đảo hiện "Đ…" vì cột hẹp + chữ cạnh ô tick: bỏ chữ cạnh checkbox (tiêu đề cột Đảo/Stack và Đảo stack đã ghi rõ), giữ R.
- Canvas 46%→42% bề ngang, cột Đảo/Stack tỉ lệ riêng; ô Stack cao 24px (20px khi >4 sub), font ô sub/stack 13.5, placeholder ms/dB.
- Chú thích Heatmap/Polar/3D bị ellipsis cắt "…": tắt ellipsis, xuống dòng trong dải 44/32px.

## 3. AutoPEQ ô PEQ chữ không cắt dọc
- Nguyên nhân: hàng PEQ 17px, ô cao ~13px, font 15, placeholder dài.
- Sửa: hàng PEQ tối thiểu 24px (đồ thị nhường còn ≥30px khi hộp thấp), font ô 13.5, placeholder Hz/dB/Q (tiêu đề cột đã ghi đầy đủ).

## Selftest
- Thêm dòng PASS run142 ngân sách hộp DPI150/hàng PEQ-Stack ≥24 trong `graphPaintPerfSelfTest`.
- Kiểm tra tĩnh: ngoặc nhọn cân bằng MainComponent/GraphPaint, mô phỏng ngân sách hộp thấp. Chưa CI nên chưa khẳng định exe/ảnh/đạt.

## File tải GitHub
`Source/MainComponent.cpp`, `Source/GraphPaint.cpp`, `BAO-CAO-SUA-RUN142.md`
