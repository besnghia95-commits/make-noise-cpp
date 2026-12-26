# Báo cáo sửa run144

1. Chú thích Heatmap SubMap: đổi `drawText` một dòng sang `drawFittedText` tối đa 3 dòng trong dải đáy 44px, trọn câu “Heatmap: -12 dB xanh .. +6 dB đỏ so trung vị. Kéo sub để xếp tự do.”
2. Skin Sáng DPI150: `applySkinToTree` trước đây đổi mọi Label sang chữ tối, gồm readout Ctrl nền đen khiến `-- dBFS / chưa chạy đo` khó thấy. Sau khi áp skin, readout luôn nền đen, chữ xanh `#39FF14`, đậm 20, tương phản rõ cả Sáng/Tối.
3. Selftest thêm PASS run144 kiểm tra ngân sách 3 dòng chú thích và màu readout khác màu chữ Skin Sáng.

Chưa CI; chờ ảnh SubMap + Skin Sáng DPI150 và Bé Yêu phán.
