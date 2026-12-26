# Sửa CI run129 + thao tác theo video Nguyen

- Nguyên nhân C2653/C3861: regex bọc UTF-8 biến `return out;`/`return buf;` thành `juce::String::fromUTF8(out/buf)` trong SpectrumEngine/TFEngine (không include JUCE, sai kiểu trả về). Đã trả `out`/`std::string(buf/out)`, rà toàn Source không còn fromUTF8 biến không phải chuỗi.
- Dropdown góc trái-trên từng khung: Spectrum RTA/Spectrograph đổi thật cả khi trùng loại; TF Lin/Phase/Magnitude đổi thật từng khung; lưu settings schema +5 trường có validate/default.
- Rê RTA/Spectrograph: thanh cam chữ xanh đậm 22, Hz/kHz + dBFS + Peak; Oct phải-dưới khung RTA, Phổ Vào phải-trên.
- Rê TF: Lin ms + mét (20°C), Phase/Magnitude Hz + Mag/Phase/unwrap/Coherence/Group Delay/trễ đặt; Oct phải-dưới khung Magnitude.
- Ctrl gọn: Real Time/Impulse/SPL một hàng, readout đen chữ xanh Peak/RMS, Averaging Depth, hàng biểu tượng Delay/Chạy/Dừng/Peak, thẻ kênh Mea/Ref + engine, Generator gọn ngay dưới.
- Data: Session Data + cây trace, chuột phải ô trace mở menu sắp xếp/ẩn/hiện/sao chép/xóa.
- Hộp cài đặt tab Đồ thị/Đo lường/SPL áp thật; SPL màn riêng giữ nguyên; kéo mép trái RTA đổi thang dB; X đóng khung dưới Spectrum giãn đầy, TF X giữ nguyên.
- Menu tick/mờ/phím tắt: bổ sung Alt+P/Alt+X/Alt+M, preset chưa lưu mờ sẵn.
- Giới hạn: chưa CI/máy thật trong vòng này; SPL tương đối chưa calibrator; Lin IR suy TF.
