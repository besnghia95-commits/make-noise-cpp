# Căn trục Hz/dB Spectrum/TF — 2026-12-27

Yêu cầu Nguyen: "Căn các số của cột hz và cột db chuẩn theo dãi sóng nhé".

## Lỗi trước
- Nhãn Hz Spectrum hộp cao 32 căn giữa đè tiêu đề Frequency (Hz) ở 500.
- TF/Spectrum hẹp bỏ nhãn Hz xen kẽ (63/250/1k/4k mất), nhãn còn lại khó đối chiếu sóng.
- Nhãn dB trên/dưới bị kẹp hộp nên tâm chữ lệch vạch lưới -12/-96, Phase/Magnitude tương tự.
- Tọa độ Hz/dB cắt phần thập phân (truncation) lệch tới 1px, lưới/nhãn/sóng không cùng làm tròn.
- Spectrograph chỉ 3 nhãn dB, nhãn giữa có thể lệch giá trị thật.

## Sửa (Source/GraphPaint.cpp)
- Cùng một hàm log Hz cho cột RTA, lưới chính/phụ, tick, tâm nhãn; làm tròn lround.
- Hiện đủ 31.5/63/125/250/500/1k/2k/4k/8k/16k, bề rộng nhãn theo khoảng octave, font nhỏ khi hẹp, tick dưới khung đúng vạch.
- Nhãn Hz hàng riêng, Frequency (Hz) hàng dưới không đè.
- Nhãn dB tâm hộp trùng vạch ngang, không kẹp lệch; Spectrograph cùng bước 12 dB RTA.
- TF Phase/Magnitude lưới phụ octave, trace/lưới/nhãn cùng lround; nhãn Phase/dB/Coh tâm trùng vạch.
- Selftest thêm dòng PASS căn trục (chờ CI xác nhận).

## Chưa kiểm chứng
Chưa CI/Bé Yêu/máy thật lúc viết; chờ CI hiện tại xong mới tải gói này. Ảnh DPI100/125/150 Sáng/Tối phải soi đủ nhãn Hz, tâm nhãn trùng vạch, dB -12..-96 trùng lưới, không cắt/đè.
