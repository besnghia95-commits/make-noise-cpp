// WasapiBackend.cpp — successor vòng M (Make Noise C++).
// Nền: ci-vong-l-wasapi/WasapiBackend.cpp fb1353ae
// (2439 dòng / 120566 byte, vòng L format/latency/identity).
// Hợp đồng: Backends.h 8d503f23 vòng M (makeWasapiBackend(bool),
// status/latency/xrun/deviceLost chỉ thiết bị hiện tại),
// AudioTypes.h fa5427be vòng M (IAudioBackend open/openMulti/start/
// stop/close/status/latencyFrames/xruns/deviceLost, identity mạnh
// "wasapi:" + GUID khác 0, bufferFrames 64..8192 lũy thừa 2,
// inputChannelCount 1..8, callback outL/outR stereo, discontinuity).
//
// Sửa các lỗi audit WASAPI v0652:
//  - Hai thread capture/render riêng. Render chờ renderEvent, prefill
//    silence trước Start, không bị packet capture dắt. Mẫu ra do
//    callback sinh ở capture thread đi qua hàng đợi vòng SPSC stereo;
//    queue đầy (overflow) / render đói (underrun) đều đếm xruns +
//    dropped/underrun frames + đặt gap cho block callback kế tiếp,
//    không bỏ mẫu im lặng. Packet capture lớn chia chunk <=8192.
//  - bufferFrames thật: REFERENCE_TIME tính từ cfg.bufferFrames,
//    exclusive giữ aligned-retry, shared periodicity 0. Lưu
//    captureFrames/renderFrames thật từ GetBufferSize, override
//    latencyFrames()/xruns()/deviceLost(), status hiện số thật.
//    latencyFrames() = captureFrames + renderFrames + số frame đang
//    chờ trong queue ra tại thời điểm hỏi (ước tính, không phải đo
//    round-trip phần cứng).
//  - Identity: PKEY_Device_ContainerId (VT_CLSID, GUID 0 bị loại),
//    identity = "wasapi:{guid}". deviceName kiểm vt == VT_LPWSTR.
//  - COM RAII cân bằng: chỉ CoUninitialize khi CoInitializeEx trả
//    S_OK/S_FALSE; RPC_E_CHANGED_MODE không uninit, ghi trạng thái.
//  - IMMNotificationClient thật: endpoint thu/phát bị gỡ/đổi trạng
//    thái khác ACTIVE -> deviceLost=true, hai thread dừng an toàn,
//    unregister khi close. Refcount COM đúng, trạng thái dùng chung
//    qua shared_ptr để callback đến muộn không chạm object đã hủy.
//  - In3-In8: chặn rõ ở open/openMulti (chưa chứng minh ánh xạ kênh
//    vật lý qua WASAPI, cần ASIO); listDevices chỉ khai tối đa
//    In1-In2 / Out1-Out2, ghi giới hạn trong note, không khai kênh giả.
//  - stop/close join hai thread + wake event, không callback sau khi
//    stop() trả về; start() hai lần trả lỗi, không phá trạng thái.
//  - Backend không tự sinh mẫu ngoài silence prefill: Generator chỉ
//    phát khi callback của engine tự điền outL/outR.
//
// Sửa W1-W5 (Noise KHÔNG ĐẠT 31b8b8db):
//  W1 IAudioClient::Reset capture+render sau Stop và trước mỗi
//     restart, kiểm HRESULT; padding còn >0 sau Reset thì từ chối
//     start thay vì phát dữ liệu cũ.
//  W2 generation mỗi open/close, notification callback cũ không
//     markLost lên stream mới (kiểm generation dưới cùng khóa với
//     bump, không còn cửa sổ race giữa matches và markLost).
//  W3 capacity/mask của queue là atomic, allocate công bố capacity
//     cuối cùng bằng release; status()/latencyFrames() đọc occupancy
//     an toàn từ thread bất kỳ kể cả lúc open lại allocate queue.
//  W4 shared underrun cộng frame silence ƯỚC TÍNH theo thời gian
//     đói (steady_clock x sampleRate) vào bộ đếm riêng có nhãn ước
//     tính trong status; exclusive vẫn đếm đúng frame đã chèn.
//  W5 probe capture cả 1 và 2 kênh; sampleRates khai là giao của
//     hai tập rate (DeviceInfo chỉ có một danh sách) nên rate đã
//     hứa mở được cả mono In1 lẫn stereo In1-In2.
//
// Sửa vòng E (status/latency/xrun/deviceLost/openMulti/identity):
//  - validateConfig đủ hợp đồng AudioTypes mới: kind thu/phát phải
//    đúng kind() (Unknown/backend khác không map), rate chỉ
//    44,1/48/96 kHz, kênh yêu cầu <= kênh thật đã khai (mono không
//    mở stereo giả), phát phải stereo, id thu/phát khác nhau và
//    samePhysicalDevice; openMulti ghi đè không còn bypass validate.
//  - In1 trên endpoint stereo mở format stereo rồi chỉ lấy kênh 1
//    theo stride thật, không mở format mono (shared engine có thể
//    downmix L+R thành In1 giả). Mix capture >2 kênh bị chặn rõ
//    (stereo conversion có thể trộn In3-In8 vào In1/In2, cần ASIO);
//    listDevices không hứa rate cho endpoint đó. Rate list chỉ
//    44,1/48/96 và probe đúng format sẽ mở.
//  - Identity chuẩn hóa chữ thường; tên fallback "WASAPI" được gắn
//    đuôi endpoint id để hai endpoint không tên không ghép cặp nhầm.
//    open đối chiếu identity/tên/mix thật của endpoint với cfg và
//    identity thu/phát thật với nhau, lệch thì chặn trước Initialize.
//  - markLost ghi lý do + HRESULT (notification removed/state,
//    endpoint inactive, COM, capture/render lỗi); status hiện lý
//    do, identity đã xác lập hay chưa, capture stall >1 s. Sau
//    close, xruns/deviceLost/counter của thiết bị cũ được xóa
//    (chỉ còn "lỗi gần nhất" trong status), latency=0.
//  - Counter xrun reset TRƯỚC client Start (notification/xrun đúng
//    lúc khởi động không bị xóa), stop xóa queue/primed nên
//    latency/status không giữ frame cũ, latency kẹp int.
//  - Mẫu vào sanitize NaN/inf, mẫu ra limit +/-0.99 trước queue;
//    data/dst null và capture stall đều đếm xrun+gap, không im lặng.
//
// Sửa vòng F (float32 exact/int conversion/GetStreamLatency):
//  - Không còn chỉ float32 exact: thử exact (IsFormatSupported trả
//    đúng S_OK, không nhận closest/S_FALSE) theo thứ tự float32,
//    int32, int24-trong-32 (valid 24, căn trái), int24 đóng gói
//    3 byte, int16 — dạng WAVE_FORMAT_EXTENSIBLE trước, PCM/IEEE
//    thường sau cho driver exclusive không nhận extensible.
//    Conversion decode/encode nằm trong backend, làm tròn tới mẫu
//    nguyên gần nhất, không dither (dither đổi sàn nhiễu đo).
//    Không dùng AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM: engine tự đổi
//    rate/kênh có thể trộn kênh, phá In1 tuyệt đối/Ref thật; format
//    không exact thì báo lỗi rõ thay vì mở gần đúng. listDevices
//    probe cùng danh sách candidate nên rate đã hứa mở được bằng
//    một format exact thật. Status hiện format thu/phát đã mở.
//  - GetStreamLatency sau Initialize cho cả capture/render, đổi
//    REFERENCE_TIME (100 ns) sang frame theo sampleRate, kiểm miền
//    (<=0 hoặc >10 s coi chưa xác lập, không làm open fail vì một
//    số driver không báo). latencyFrames() mỗi phía lấy
//    max(buffer thật, stream latency) rồi cộng queue: stream
//    latency thường đã nằm trong buffer engine cấp nên cộng thẳng
//    cả hai là đếm trùng; phía driver báo latency lớn hơn buffer
//    thì số lớn hơn thắng. Vẫn là ước tính, không phải round-trip
//    phần cứng đo được.
//
//
// Sửa vòng G (format/latency còn lại):
//  - Candidate plain float32 (WAVE_FORMAT_IEEE_FLOAT, cbSize 0) cho
//    driver exclusive từ chối WAVE_FORMAT_EXTENSIBLE; trước đây
//    nhóm plain chỉ có int32/int24/int16 nên float32 exact bị bỏ
//    qua dù driver nhận dạng thường. Không thêm plain
//    int24-trong-32: plain bỏ qua validBits nên căn trái/phải mơ hồ.
//  - Probe S_OK mà Initialize trả AUDCLNT_E_UNSUPPORTED_FORMAT
//    không còn làm open fail ngay: thử candidate exact kế tiếp
//    bằng IAudioClient mới (client đã Initialize lỗi không dùng
//    lại), lỗi khác vẫn fail rõ. Format chỉ công bố vào status
//    sau Initialize thành công.
//  - Channel mask extensible lấy từ mix format khi số bit mask
//    khớp số kênh sẽ mở (endpoint mono không bị ép
//    SPEAKER_FRONT_CENTER nếu mix khai vị trí khác); không khớp
//    thì giữ mask chuẩn mono/stereo như trước.
//  - REFERENCE_TIME cho buffer và đổi GetStreamLatency sang frame
//    đều làm tròn LÊN: latency ước tính/buffer yêu cầu không bị
//    báo thấp hơn giá trị driver/tham số thật (latency dương nhỏ
//    không còn thành 0 frame "đã xác lập").
//  - GetStreamLatency đọc lại sau Start thành công (giữ số cũ nếu
//    lần đọc lại lỗi) để restart không giữ latency của lượt trước.
//  - Snapshot format/latency mỗi phía là một atomic duy nhất
//    (format+extensible đóng gói một mã, stream latency -1 =
//    chưa xác lập) nên status()/latencyFrames() từ thread bất kỳ
//    không đọc cặp known/frames lệch nhau lúc open/close.
//
// Sửa vòng H (format/latency/identity còn lại):
//  - Kênh format capture suy từ mix thật của endpoint, không từ
//    số kênh cfg khai: cfg khai 1 kênh trên endpoint stereo trước
//    đây mở format mono, shared engine downmix L+R thành In1 giả
//    phá In1 tuyệt đối. Nay endpoint stereo luôn mở stereo lấy
//    kênh 1 theo stride; yêu cầu nhiều kênh hơn mix thật thì
//    chặn rõ trước Initialize.
//  - Exclusive duration không ngắn hơn min period của thiết bị
//    (GetDevicePeriod): buffer yêu cầu 64/128 frame dưới min
//    period có thể bị Initialize từ chối dù format exact; nâng
//    duration lên min period, buffer thật vẫn đọc lại
//    GetBufferSize và status hiện yêu cầu/thật riêng.
//  - Friendly name vệ sinh ký tự điều khiển thành khoảng trắng
//    ngay khi đọc (listDevices lẫn đối chiếu lúc open cùng một
//    đường): tên chứa ký tự điều khiển trước đây bị tầng trên
//    loại cả endpoint khỏi danh sách. Tên toàn khoảng trắng/
//    điều khiển về fallback WASAPI + đuôi endpoint id.
//  - validateConfig khớp validDeviceIdIdentity AudioTypes H:
//    id/identity chứa khoảng trắng/ký tự điều khiển, identity
//    tiền tố backend khác (asio:/winmm:) hoặc wasapi: suffix
//    rỗng bị chặn rõ trước khi đóng stream cũ, thay vì qua
//    validate rồi mới fail ở GetDevice/đối chiếu identity.
//
// Sửa vòng I (format/latency/identity còn lại):
//  - validateConfig khớp AudioTypes I: identity tiền tố đã biết
//    dạng hoa (WASAPI:/WinMM:/ASIO:) và GUID toàn 0 bị chặn ở
//    validate thay vì qua rồi lệch đối chiếu identity lúc open;
//    id/identity dài bất thường (>1024) chặn rõ như tầng lọc
//    danh sách, không đưa chuỗi khổng lồ vào GetDevice/status.
//  - Friendly name vệ sinh cả C1 (U+0080-U+009F), bidi
//    override/isolate (U+202A-U+202E/U+2066-U+2069) và BOM giữa
//    chuỗi, kẹp 256 ký tự: tên driver khai chứa ký tự đảo chiều
//    không giả mạo tên endpoint khác trên UI/cfg. Tên fallback
//    WASAPI + đuôi endpoint id cũng vệ sinh cùng đường.
//  - listDevices không phát id endpoint chứa khoảng trắng/ký tự
//    điều khiển/dài bất thường (id đó validate/open đều chặn,
//    tầng trên lọc bỏ cả endpoint không note); render mix >2
//    kênh ghi note chỉ mở stereo Out1/Out2.
//  - Capture stall tính từ lúc Start kể cả chưa packet đầu tiên:
//    trước đây primed=false thì >1 s không packet vẫn status
//    "đang chạy" không stall/xrun/gap. WASAPI capture vẫn giao
//    packet SILENT khi im lặng nên không packet là stall thật.
//  - latencyFrames/status chỉ cộng queue khi đang chạy và chưa
//    mất thiết bị: sau deviceLost queue còn frame cũ sẽ không
//    bao giờ phát, cộng vào là latency stale báo cao giả.
//
// Sửa vòng J (khớp AudioTypes/Backends vòng J):
//  - validateConfig chặn tên cfg chứa ký tự thô C0/DEL/C1/bidi/
//    BOM hoặc dài >1024 (validDeviceIdIdentity vòng J): tên đó
//    không bao giờ khớp tên endpoint đã vệ sinh lúc open, chặn
//    rõ trước khi đóng stream cũ thay vì lệch đối chiếu tên.
//  - Rate cfg đã khai (sampleRates không rỗng) mà không chứa
//    rate chọn thì chặn ở validate: listDevices chỉ hứa rate
//    exact đã probe, mở rate ngoài danh sách đã hứa là hứa giả.
//    Danh sách rỗng = chưa chứng minh, open vẫn chứng minh exact.
//
// Sửa vòng K (khớp AudioTypes/Backends vòng K):
//  - validateConfig chặn danh sách rate đã khai không đúng dạng
//    backend thật ghi ra (validDeclaredRates vòng K): trùng rate,
//    rate ngoài miền sản phẩm 44,1/48/96 kHz, rate không dương
//    hoặc dài >64 — vòng J chỉ kiểm rate chọn có trong danh sách
//    nên cfg khai {48000,48000,22050} vẫn qua validate backend.
//  - validateConfig chặn note cfg chứa ký tự thô/dài >1024
//    (validDeviceIdIdentity vòng K thêm note cùng chuẩn tên/id).
//  - Tên/id/identity/note chứa zero-width (U+200B-U+200F, U+2060)
//    hoặc tách dòng/đoạn (U+2028/U+2029) bị chặn ở validate và
//    vệ sinh thành khoảng trắng khi đọc friendly name: tên driver
//    chứa ký tự vô hình không giả mạo tên khác trên UI/cfg, cfg
//    cũ chứa ký tự đó không lệch đối chiếu tên đã vệ sinh lúc
//    open sau khi stream cũ đã đóng. listDevices không phát id
//    endpoint chứa ký tự vô hình đó.
//
// Sửa vòng L (khớp AudioTypes/Backends vòng L + Main vòng L):
//  - Ký tự format vô hình còn sót U+00AD/U+061C/U+180E/
//    U+206A-U+206F/U+FFF9-U+FFFB vệ sinh thành khoảng trắng khi
//    đọc friendly name và chặn ở validate/validEndpointId như
//    zero-width vòng K; miền còn lại dùng chung
//    isInvisibleOrControlChar AudioTypes L thay bản chép riêng.
//  - validateConfig chặn trước khi đóng stream cũ các cfg không
//    thể mở/khớp endpoint thật: kênh chéo thu/phát ngoài 0..64,
//    thiết bị thu khai >2 kênh (mix >2 trộn In3-In8, cần ASIO),
//    tên cfg >256 ký tự (tên thật đã vệ sinh kẹp 256/fallback
//    ngắn hơn) và endpoint id suffix >1000 (listDevices không
//    phát id dài hơn). Note giữ trần 1024 vì note backend sinh
//    dài hơn tên.
//  - Channel mask stereo chỉ nhận đúng FRONT_LEFT|FRONT_RIGHT
//    của mix; mask stereo vị trí khác (center/back) không còn
//    thành format In1/In2 hay Out1/Out2 giả, giữ mask chuẩn.
//    Mono vẫn giữ một bit vị trí thật của mix.
//  - Candidate plain cùng format đứng trước format thấp hơn
//    dạng extensible: Initialize từ chối float32 extensible đã
//    probe S_OK thì thử float32 plain trước int32 extensible,
//    không hạ độ phân giải khi còn format exact cao hơn.
//  - Buffer thật GetBufferSize >10 giây theo sampleRate là vô
//    lý như stream latency >10 giây, chặn rõ thay vì latency
//    ước tính/queue/scratch phình theo số driver rác. Identity
//    không công bố "wasapi:" khi StringFromGUID2 trả chuỗi rỗng.
//
// Sửa vòng M (format/latency/identity còn lại, khớp Main vòng M):
//  - Ký tự format vô hình Main vòng M đã gom ở sanitize log
//    (U+034F grapheme joiner, U+17B4/U+17B5 Khmer inherent,
//    U+2800 braille blank, U+3164 hangul filler, U+FFA0
//    halfwidth filler, U+1BCA0-U+1BCA3 shorthand format,
//    U+1D173-U+1D17A musical begin/end, U+E0001 language tag,
//    U+E0020-U+E007F tag chars) vệ sinh thành khoảng trắng khi
//    đọc friendly name và chặn ở validate/validEndpointId như
//    format vòng L; AudioTypes vòng M chưa gom miền này vào
//    hasControlChar nên backend vẫn chặn riêng.
//  - Identity chỉ công bố khi StringFromGUID2 trả đúng dạng
//    GUID {8-4-4-4-12 hex} khác GUID 0: chuỗi cụt/thiếu ngoặc/
//    sai dấu gạch/không phải hex trước đây vẫn thành identity
//    "wasapi:..." mạnh giả ở tầng ghép cặp. Cfg identity cũ
//    vẫn đối chiếu exact lúc open, không siết thêm ở validate.
//  - Channel mask mono chỉ giữ một bit vị trí loa đã biết
//    (SPEAKER_* bit 0..17); bit lạ ngoài miền loa (vd bit 31)
//    về FRONT_CENTER chuẩn để probe exact quyết định, không
//    mở format mono vị trí không xác định thành In1 giả.
//  - Duration aligned-retry exclusive: aligned GetBufferSize
//    >10 giây theo sampleRate là số driver rác như buffer thật
//    vòng L, không Initialize lại theo duration hàng chục
//    giây/phình scratch; referenceTimeForFrames trả 0 cho
//    frame >10 giây và caller fail rõ.
//  - Validate chặn trước khi đóng stream cũ các cfg không thể
//    khớp endpoint thật: tên rỗng/toàn khoảng trắng
//    (listDevices luôn phát tên thật hoặc fallback WASAPI),
//    identity chứa khoảng trắng ở bất kỳ vị trí nào (identity
//    thật là "wasapi:{guid}" không khoảng trắng hoặc rỗng),
//    endpoint id suffix không có chữ/số nào (id thật dạng
//    {0.0.x...}.{guid}); listDevices cũng không phát id đó.
//
// Sửa vòng N (format/identity còn lại, khớp Main/Menu/Config
// vòng N + AudioTypes/Backends vòng N):
//  - Ký tự format vô hình Main/Menu/Config vòng N đã gom
//    (variation selector U+FE00-U+FE0F/U+E0100-U+E01EF, hangul
//    filler U+115F/U+1160, object replacement U+FFFC,
//    noncharacter U+FDD0-U+FDEF và xFFFE/xFFFF mọi mặt phẳng,
//    tag chưa gán U+E0080-U+E00FF) vệ sinh thành khoảng trắng
//    khi đọc friendly name và chặn ở validate/validEndpointId
//    như format vòng L/M; AudioTypes vòng N chưa gom miền này
//    vào isInvisibleOrControlChar nên backend vẫn chặn riêng.
//  - Khoảng trắng Unicode (NBSP U+00A0, ogham U+1680,
//    U+2000-U+200A, narrow U+202F, medium U+205F, ideographic
//    U+3000) trong friendly name chuẩn hoá thành khoảng trắng
//    thường khi đọc (tên toàn khoảng trắng Unicode về fallback
//    WASAPI); cfg tên/id/identity chứa khoảng trắng Unicode
//    không thể khớp tên đã vệ sinh/id/identity thật lúc open
//    nên chặn ở validate/validEndpointId trước khi đóng stream
//    cũ, thay vì qua validate rồi lệch đối chiếu.
//
// Sửa vòng O (format/identity còn lại, khớp Main/Menu/Config/
// Capture/AudioTypes vòng O):
//  - Ký tự format vòng O (Mongolian variation selector
//    U+180B-U+180D/U+180F, U+2065 chưa gán, specials
//    U+FFF0-U+FFF8) vệ sinh thành khoảng trắng khi đọc
//    friendly name và chặn ở validate/validEndpointId như
//    format vòng L/M/N; AudioTypes vòng O đã gom miền vòng N
//    vào isInvisibleOrControlChar + khoảng trắng Unicode vào
//    isUnicodeSpaceChar/hasUnicodeSpaceChar nên backend bỏ
//    bản sao cục bộ khoảng trắng Unicode, dùng chung.
//  - Dấu tổ hợp mồ côi (đầu tên/sau khoảng trắng, không chữ
//    gốc để bám) thành khoảng trắng khi đọc friendly name và
//    chặn ở validate/validEndpointId; tiếng Việt phân rã sau
//    chữ gốc giữ nguyên. Cắt tên kẹp 256 không tách cụm
//    chữ+dấu tổ hợp ở biên (lùi cả cụm thay vì đổi chữ).
//  - Khoảng trắng liên tiếp trong friendly name gộp thành một
//    dấu cách khi đọc (tên hai dấu cách giả mạo tên một dấu
//    cách trên UI/cfg); cfg tên chứa khoảng trắng đôi không
//    khớp tên đã gộp lúc open nên chặn ở validate.
//
// Sửa vòng P (identity/format còn lại, khớp AudioTypes/
// Backends/Menu/Config/Main vòng P):
//  - Toán tử vô hình U+2061-U+2064 (function application/
//    invisible times/separator/plus) vệ sinh thành khoảng
//    trắng khi đọc friendly name và chặn ở validate/
//    validEndpointId như format vòng L/M/N/O; AudioTypes vòng
//    P chưa gom miền này (chỉ U+2060/U+2065/U+2066-U+2069/
//    U+206A-U+206F) nên backend vẫn chặn riêng.
//  - AudioTypes vòng P đã gom format vòng O + dấu tổ hợp mồ
//    côi (isCombiningMarkChar/hasOrphanCombiningMark) nên
//    backend bỏ bản sao cục bộ dấu tổ hợp dùng chung (bản sao
//    cũ gây ambiguous hasOrphanCombiningMark với hợp đồng P);
//    dấu mồ côi sau ký tự format thêm của backend vẫn bị chặn
//    vì chính ký tự format đó đã chặn ở validate/id, và khi
//    đọc tên nó thành khoảng trắng trước dấu.
//  - Tên vệ sinh bỏ khoảng trắng đầu/cuối (gồm khoảng trắng
//    sinh từ vệ sinh format/dấu mồ côi đầu tên): tên driver
//    " Line" giả mạo "Line" trên UI mà cfg khác nhau; cfg tên
//    chứa khoảng trắng đầu/cuối không khớp tên đã trim lúc
//    open nên chặn ở validate.
//  - Cụm chữ+dấu tổ hợp dài hơn trần cắt 256 không lùi cả
//    cụm về rỗng/fallback: chỉ lùi khi còn nội dung thật phía
//    trước, cụm chiếm trọn trần thì giữ phần đã cắt như
//    cutLabel Menu vòng P.
//
// Sửa vòng Q (identity/format còn lại, khớp AudioTypes/
// Menu/Config/Stage7/Main vòng Q):
//  - Format Cf còn sót toàn miền Cf Unicode Menu/Config/
//    Stage7/Main vòng Q đã gom (U+0600-U+0605, U+06DD,
//    U+070F, U+0890-U+0891, U+08E2, U+110BD, U+110CD,
//    U+13430-U+1343F) vệ sinh thành khoảng trắng khi đọc
//    friendly name và chặn ở validate/validEndpointId như
//    format vòng L/M/N/O/P; AudioTypes vòng Q đã gom toán tử
//    vô hình U+2061-U+2064 vào isInvisibleOrControlChar
//    (backend giữ miền này ở isExtraFormatChar vô hại trùng)
//    nhưng chưa gom miền Cf còn sót nên backend chặn riêng.
//  - Surrogate lẻ U+DB80-U+DBFF/U+DC00-U+DFFF và codepoint
//    quá U+10FFFF (Menu vòng Q) vệ sinh thành khoảng trắng
//    khi đọc và chặn ở validate/validEndpointId: tên/id/
//    identity/note chứa chúng không phải chuỗi Unicode hợp
//    lệ, không khớp tên đã vệ sinh lúc open.
//
// Sửa vòng R (identity/trim còn lại, khớp AudioTypes/Backends/
// Config/Stage7/Main vòng R; xếp sau Main.cpp vòng R):
//  - Kế thừa sửa C2275 CI259 (Noise 275e5d68, PR #22): hai chỗ
//    explicit template argument phải viết std::min<UINT32>(...)
//    và std::min<uint32_t>(...) không ngoặc quanh tên hàm;
//    dạng (std::min)<...> MSVC đọc thành cast nên lỗi C2275.
//    Nền vòng Q đã đúng dạng này ở cả hai chỗ tương ứng, vòng R
//    giữ nguyên và rà không còn (std::min)</(std::max)< nào;
//    (std::max)(...) không explicit template vẫn giữ để chặn
//    macro max của windows.h khi NOMINMAX đến muộn.
//  - Identity siết GUID exact ở validate backend: identity
//    không rỗng chỉ nhận "wasapi:{8-4-4-4-12 hex}" khác GUID 0
//    (hex hoa vẫn nhận, đối chiếu lower-case lúc open như cũ).
//    Suffix wasapi: không phải GUID ("wasapi:{container-A}"),
//    thiếu ngoặc/cụt, identity legacy không tiền tố và tiền tố
//    backend khác đều không thể khớp identity backend phát ra
//    (rỗng hoặc wasapi:{guid} thường) nên chặn ở validate
//    trước khi đóng stream cũ; cfg cũ dạng này phải Làm mới/
//    chọn lại I-O. AudioTypes vòng R vẫn chưa siết ở
//    strongIdentity/validDeviceIdIdentity (fixture tầng trên
//    còn wasapi:{container-A}) nên backend chặn riêng.
//  - Dấu tổ hợp Hebrew/Arabic/Indic/Tibetan/kana đồng bộ miền
//    isCombiningMark Config/Stage7/Main vòng R (AudioTypes
//    vòng R chưa gom): dấu mồ côi đầu tên/sau khoảng trắng vệ
//    sinh thành khoảng trắng khi đọc friendly name và chặn ở
//    validate/validEndpointId (tên/id/identity/note); sau chữ
//    gốc giữ nguyên như dấu Latin, cắt trần 256 không tách
//    cụm chữ+dấu. Trim tên/identity vòng P/Q giữ nguyên.
//
// Sửa vòng S (dấu accent/fullwidth còn lại, khớp Config/Stage7/
// Main/AudioEngine vòng S; xếp sau Main.cpp vòng S):
//  - Dấu accent Hebrew U+0591-U+05AF + Arabic U+0610-U+061A
//    (nợ vòng R ghi rõ chưa xét) vào miền dấu tổ hợp backend:
//    mồ côi đầu tên/sau khoảng trắng vệ sinh thành khoảng
//    trắng khi đọc friendly name và chặn ở validate/
//    validEndpointId (tên/id/identity/note) như dấu vòng R;
//    sau chữ gốc giữ nguyên, cắt trần 256 không tách cụm.
//  - Fullwidth U+FF01-U+FF5E chuẩn hoá về ASCII khi đọc
//    friendly name (đồng bộ cleanText AudioEngine vòng S: tên
//    listed fullwidth khớp tên ASCII trong identity exact);
//    cfg tên/id/identity/note còn fullwidth không khớp được
//    tên đã chuẩn hoá/id/identity ASCII thật nên chặn ở
//    validate/validEndpointId trước khi đóng stream cũ.
//    Ngoài miền U+FF5F giữ nguyên. Kế thừa C2275 vòng R:
//    std::min<UINT32>/std::min<uint32_t> không ngoặc quanh
//    tên hàm, (std::max)(...) giữ chặn macro windows.h.
//
// Sửa vòng T (dấu Arabic Extended/Indic stress, khớp Config/
// Stage7/Main vòng T; xếp sau Main.cpp vòng T):
//  - Dấu Arabic Extended-B U+0898-U+089F, Extended-A
//    U+08CA-U+08E1/U+08E3-U+08FF (U+08E2 format Cf chặn riêng)
//    + Indic stress Devanagari U+0951-U+0954/Bengali U+09FE/
//    Gurmukhi U+0A51/Oriya U+0B55/Vedic (trừ U+1CE1 Mc) +
//    Devanagari Ext U+A8E0-U+A8F1 vào miền dấu tổ hợp backend:
//    mồ côi đầu tên/sau khoảng trắng vệ sinh thành khoảng
//    trắng khi đọc friendly name và chặn ở validate/
//    validEndpointId (tên/id/identity/note) như dấu vòng S;
//    sau chữ gốc giữ nguyên, cắt trần 256 không tách cụm.
//    Kế thừa C2275: std::min<UINT32>/std::min<uint32_t> không
//    ngoặc quanh tên hàm, (std::max)(...) giữ chặn macro.
//
// CHƯA biên dịch
// CHƯA biên dịch trên Windows, CHƯA test soundcard/loa thật. Chỉ dùng
// API WASAPI/COM chuẩn: IMMNotificationClient,
// PKEY_Device_ContainerId, IMMDevice::GetState, StringFromGUID2,
// IAudioClient::Reset (flush buffer + reset vị trí stream, chỉ gọi
// khi stream đã Stop theo tài liệu Microsoft).
#include "Backends.h"
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX // chan macro min/max cua windows.h pha std::max
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>
#ifndef WAVE_FORMAT_PCM
#define WAVE_FORMAT_PCM 1
#endif
#ifndef WAVE_FORMAT_IEEE_FLOAT
#define WAVE_FORMAT_IEEE_FLOAT 3
#endif
#ifndef AUDCLNT_E_UNSUPPORTED_FORMAT
#define AUDCLNT_E_UNSUPPORTED_FORMAT ((HRESULT)0x88890008)
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"avrt.lib")
namespace mn {
namespace {

juce::String U(const char* text) { return juce::String::fromUTF8(text); }

template<class T> struct ComPtr {
    T* p = nullptr;
    ComPtr() = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ~ComPtr() { reset(); }
    void reset() { if (p) { p->Release(); p = nullptr; } }
    T** put() { reset(); return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// COM RAII cân bằng cho một thread. Chỉ CoUninitialize khi chính lần
// CoInitializeEx này thành công (S_OK hoặc S_FALSE đều phải cân bằng
// bằng một CoUninitialize). RPC_E_CHANGED_MODE nghĩa là thread đã ở
// apartment khác: COM vẫn dùng được qua apartment đó nhưng tuyệt đối
// không được CoUninitialize phần không phải của mình.
struct ComInit {
    HRESULT hr;
    bool owns;
    ComInit()
        : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)),
          owns(hr == S_OK || hr == S_FALSE) {}
    ComInit(const ComInit&) = delete;
    ComInit& operator=(const ComInit&) = delete;
    ~ComInit() { if (owns) CoUninitialize(); }
    bool usable() const { return owns || hr == RPC_E_CHANGED_MODE; }
    bool changedMode() const { return hr == RPC_E_CHANGED_MODE; }
};

// StringFromGUID2 trả số ký tự gồm null cuối. Vòng M: chỉ đúng
// dạng GUID {8-4-4-4-12 hex} (38 ký tự + null = written 39)
// khác GUID 0 mới công bố identity; chuỗi cụt/sai dạng vẫn là
// suffix thật ở tầng ghép cặp nên thành identity mạnh giả.
bool guidTextUsable(const wchar_t* buf, int written) {
    if (buf == nullptr || written != 39) return false;
    if (buf[0] != L'{' || buf[37] != L'}' || buf[38] != L'\0')
        return false;
    bool anyNonZero = false;
    for (int i = 1; i < 37; ++i) {
        wchar_t c = buf[i];
        if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (c != L'-') return false;
            continue;
        }
        bool hex = (c >= L'0' && c <= L'9')
            || (c >= L'a' && c <= L'f')
            || (c >= L'A' && c <= L'F');
        if (!hex) return false;
        if (c != L'0') anyNonZero = true;
    }
    return anyNonZero;
}
// Vòng R: dạng GUID exact cho suffix identity cfg (chuỗi
// juce::String, duyệt codepoint). Cùng chuẩn guidTextUsable:
// {8-4-4-4-12 hex} khác GUID 0; hex hoa/thường đều nhận vì
// đối chiếu identity lúc open hạ lower-case cả hai phía.
bool guidSuffixUsable(const juce::String& suffix) {
    if (suffix.length() != 38) return false;
    bool anyNonZero = false;
    int i = 0;
    for (auto ch : suffix) {
        int c = (int)ch;
        if (i == 0 || i == 37) {
            if (c != (i == 0 ? '{' : '}')) return false;
        } else if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (c != '-') return false;
        } else {
            bool hex = (c >= '0' && c <= '9')
                || (c >= 'a' && c <= 'f')
                || (c >= 'A' && c <= 'F');
            if (!hex) return false;
            if (c != '0') anyNonZero = true;
        }
        ++i;
    }
    return i == 38 && anyNonZero;
}
bool isZeroGuid(const GUID& g) {
    return g.Data1 == 0 && g.Data2 == 0 && g.Data3 == 0
        && g.Data4[0] == 0 && g.Data4[1] == 0 && g.Data4[2] == 0
        && g.Data4[3] == 0 && g.Data4[4] == 0 && g.Data4[5] == 0
        && g.Data4[6] == 0 && g.Data4[7] == 0;
}

// Vòng H: vệ sinh friendly name ngay khi đọc. Ký tự điều khiển
// (kể cả tab/xuống dòng driver khai) thành khoảng trắng; tên còn
// lại toàn khoảng trắng thì rỗng để caller dùng fallback WASAPI +
// đuôi endpoint id. Không trim tên sạch: đối chiếu cfg lúc open
// phải khớp đúng tên đã liệt kê.
// Vòng L: miền AudioTypes L (C0/DEL + C1 + zero-width/tách dòng
// + bidi + BOM) dùng chung isInvisibleOrControlChar; backend
// chặn/vệ sinh thêm ký tự format vô hình Main vòng L đã gom ở
// sanitize log (soft hyphen, Arabic letter mark, Mongolian
// vowel separator, format cũ U+206A-U+206F, interlinear
// annotation) vì chúng cũng giả mạo tên endpoint khác.
bool isExtraFormatChar(uint32_t cp) {
    // Vòng M thêm miền Main vòng M: grapheme joiner, Khmer
    // inherent, braille blank, hangul/halfwidth filler,
    // shorthand/musical format, language/tag chars.
    // Vòng N thêm miền Main/Menu/Config vòng N: variation
    // selector, hangul filler U+115F/U+1160, object
    // replacement, noncharacter (U+FDD0-U+FDEF, xFFFE/xFFFF
    // mọi mặt phẳng), tag chưa gán tới U+E00FF (AudioTypes
    // vòng O đã gom miền này, giữ ở đây vô hại trùng).
    // Vòng O thêm miền Main/Menu/Config/Capture vòng O:
    // Mongolian variation selector, U+2065, specials.
    // Vòng P thêm toán tử vô hình U+2061-U+2064 (Menu/Config/
    // Main vòng P); AudioTypes vòng P đã gom miền vòng O,
    // giữ ở đây vô hại trùng.
    // Vòng Q thêm format Cf còn sót (Menu/Config/Stage7/Main
    // vòng Q) + surrogate lẻ/quá U+10FFFF; AudioTypes vòng Q
    // đã gom toán tử vô hình, chưa gom miền Cf này.
    return (cp >= 0x0600 && cp <= 0x0605) || cp == 0x06dd
        || cp == 0x070f || (cp >= 0x0890 && cp <= 0x0891)
        || cp == 0x08e2 || cp == 0x110bd || cp == 0x110cd
        || (cp >= 0x13430 && cp <= 0x1343f)
        || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff
        || cp == 0x00ad || cp == 0x034f || cp == 0x061c
        || cp == 0x115f || cp == 0x1160
        || cp == 0x17b4 || cp == 0x17b5 || cp == 0x180e
        || (cp >= 0x180b && cp <= 0x180d) || cp == 0x180f
        || (cp >= 0x2061 && cp <= 0x2065)
        || (cp >= 0xfff0 && cp <= 0xfff8)
        || (cp >= 0x206a && cp <= 0x206f)
        || cp == 0x2800 || cp == 0x3164 || cp == 0xffa0
        || cp == 0xfffc
        || (cp >= 0xfdd0 && cp <= 0xfdef)
        || (cp <= 0x10ffff && (cp & 0xfffe) == 0xfffe)
        || (cp >= 0xfe00 && cp <= 0xfe0f)
        || (cp >= 0xfff9 && cp <= 0xfffb)
        || (cp >= 0x1bca0 && cp <= 0x1bca3)
        || (cp >= 0x1d173 && cp <= 0x1d17a)
        || cp == 0xe0001
        || (cp >= 0xe0020 && cp <= 0xe00ff)
        || (cp >= 0xe0100 && cp <= 0xe01ef);
}
// Vòng N/O: khoảng trắng Unicode không phải khoảng trắng
// thường trong đối chiếu cfg/id/identity exact; friendly name
// chuẩn hoá về khoảng trắng thường khi đọc, cfg chứa chúng
// không khớp được tên đã vệ sinh/id/identity thật. Dùng chung
// isUnicodeSpaceChar/hasUnicodeSpaceChar AudioTypes vòng O.
bool isDeviceNameControl(uint32_t cp) {
    return isInvisibleOrControlChar((int)cp)
        || isExtraFormatChar(cp);
}
// Ký tự format thêm hasControlChar (AudioTypes L) chưa gom:
// cfg chứa chúng không khớp tên đã vệ sinh lúc open.
bool hasExtraFormatChar(const juce::String& s) {
    for (auto ch : s)
        if (isExtraFormatChar((uint32_t)ch)) return true;
    return false;
}
// Vòng R: dấu tổ hợp Hebrew/Arabic/Indic/Tibetan/kana đồng bộ
// miền isCombiningMark Config/Stage7/Main vòng R; AudioTypes
// vòng R isCombiningMarkChar chưa gom miền này nên backend
// xét thêm tại nguồn như format Cf vòng Q. Vòng S thêm dấu
// accent Hebrew U+0591-U+05AF + Arabic U+0610-U+061A đồng bộ
// Config/Stage7/Main vòng S (nợ vòng R ghi rõ chưa xét).
// Vòng T thêm dấu Arabic Extended-B U+0898-U+089F, Extended-A
// U+08CA-U+08E1/U+08E3-U+08FF (U+08E2 format Cf chặn riêng) +
// Indic stress Devanagari U+0951-U+0954/Bengali U+09FE/
// Gurmukhi U+0A51/Oriya U+0B55/Vedic U+1CD0-U+1CD2/
// U+1CD4-U+1CE0/U+1CE2-U+1CE8/U+1CED/U+1CF4/U+1CF8-U+1CF9
// (trừ U+1CE1 Mc chưa xét) + Devanagari Ext U+A8E0-U+A8F1
// đồng bộ Config/Stage7/Main vòng T.
bool isExtraCombiningMarkChar(uint32_t cp) {
    return (cp >= 0x0591 && cp <= 0x05af)
        || (cp >= 0x0610 && cp <= 0x061a)
        || (cp >= 0x0898 && cp <= 0x089f)
        || (cp >= 0x08ca && cp <= 0x08e1)
        || (cp >= 0x08e3 && cp <= 0x08ff)
        || (cp >= 0x0951 && cp <= 0x0954) || cp == 0x09fe
        || cp == 0x0a51 || cp == 0x0b55
        || (cp >= 0x1cd0 && cp <= 0x1cd2)
        || (cp >= 0x1cd4 && cp <= 0x1ce0)
        || (cp >= 0x1ce2 && cp <= 0x1ce8) || cp == 0x1ced
        || cp == 0x1cf4 || (cp >= 0x1cf8 && cp <= 0x1cf9)
        || (cp >= 0xa8e0 && cp <= 0xa8f1)
        || (cp >= 0x05b0 && cp <= 0x05bd) || cp == 0x05bf
        || (cp >= 0x05c1 && cp <= 0x05c2)
        || (cp >= 0x05c4 && cp <= 0x05c7)
        || (cp >= 0x064b && cp <= 0x065f) || cp == 0x0670
        || (cp >= 0x06d6 && cp <= 0x06dc)
        || (cp >= 0x06df && cp <= 0x06e4)
        || (cp >= 0x06e7 && cp <= 0x06e8)
        || (cp >= 0x06ea && cp <= 0x06ed)
        || cp == 0x093c || cp == 0x09bc || cp == 0x0a3c
        || cp == 0x0b3c || cp == 0x0c56 || cp == 0x0dca
        || (cp >= 0x0f71 && cp <= 0x0f84)
        || cp == 0x3099 || cp == 0x309a;
}
bool isAnyCombiningMarkChar(uint32_t cp) {
    return isCombiningMarkChar((int)cp)
        || isExtraCombiningMarkChar(cp);
}
// Dấu mồ côi xét cả miền vòng R; dấu sau ký tự format thêm
// cũng mồ côi vì ký tự format đó vệ sinh thành khoảng trắng
// khi đọc (và tự nó đã bị chặn ở validate/id).
// Endpoint id thật là ASCII {0.0.x...}.{guid}: dấu tổ hợp ở
// bất kỳ vị trí nào cũng không khớp id đã liệt kê.
bool hasAnyCombiningMark(const juce::String& s) {
    for (auto ch : s)
        if (isAnyCombiningMarkChar((uint32_t)ch)) return true;
    return false;
}
bool hasOrphanAnyCombiningMark(const juce::String& s) {
    bool atStartOrSpace = true;
    for (auto ch : s) {
        uint32_t cp = (uint32_t)ch;
        if (isAnyCombiningMarkChar(cp) && atStartOrSpace)
            return true;
        atStartOrSpace = cp == ' ' || cp == '\t' || cp == '\r'
            || cp == '\n' || isUnicodeSpaceChar((int)cp)
            || isInvisibleOrControlChar((int)cp)
            || isExtraFormatChar(cp);
    }
    return false;
}
// Vòng O/P: dấu tổ hợp mồ côi đầu chuỗi/sau khoảng trắng
// không có chữ gốc để bám, hiện như rỗng/dấu chấm vòng mà vẫn
// chọn được; sau chữ gốc là tiếng Việt phân rã thật, giữ.
// Dùng chung isCombiningMarkChar/hasOrphanCombiningMark
// AudioTypes vòng P (bản sao cục bộ vòng O gây ambiguous).
// Vòng S: fullwidth U+FF01-U+FF5E chuẩn hoá về ASCII đồng bộ
// cleanText AudioEngine vòng S; cfg còn fullwidth không khớp
// tên đã chuẩn hoá/id/identity ASCII thật.
// Vòng T: AudioTypes vòng T đã có mn::hasFullwidthChar/
// isFullwidthChar cùng chuẩn; bản sao cục bộ vòng S gây
// ambiguous khi gộp lineage T (stub T bắt được) nên bỏ bản
// sao, dùng chung helper AudioTypes. Chuẩn hoá từng ký tự
// giữ helper cục bộ tên riêng tránh trùng overload.
bool isFullwidthCp(uint32_t cp) {
    return cp >= 0xff01 && cp <= 0xff5e;
}
juce::String sanitizeDeviceName(const juce::String& raw) {
    // Đệm codepoint (trần 256) để gộp khoảng trắng và lùi cụm
    // chữ+dấu ở biên cắt mà không quét chuỗi driver khổng lồ.
    uint32_t buf[256];
    int count = 0;
    int scanned = 0;
    bool truncated = false;
    bool nextIsCombining = false;
    for (auto c : raw) {
        if (++scanned > 8192) break; // tên thô khổng lồ không quét hết
        uint32_t cp = (uint32_t)c;
        if (isFullwidthCp(cp)) cp -= 0xfee0; // vòng S: về ASCII
        if (count >= 256) {
            truncated = true;
            nextIsCombining = isAnyCombiningMarkChar(cp);
            break;
        }
        bool space = isDeviceNameControl(cp)
            || isUnicodeSpaceChar((int)cp) || cp == ' '
            || cp == '\t' || cp == '\r' || cp == '\n'
            || (isAnyCombiningMarkChar(cp)
                && (count == 0 || buf[count - 1] == ' '));
        if (space) {
            // Gộp khoảng trắng liên tiếp thành một dấu cách.
            if (count == 0 || buf[count - 1] != ' ')
                buf[count++] = ' ';
        } else {
            buf[count++] = cp;
        }
    }
    if (truncated && nextIsCombining) {
        // Cắt đúng trước dấu tổ hợp của chữ cuối: lùi cả cụm
        // chữ+dấu thay vì giữ chữ mất dấu thành chữ khác.
        // Vòng P: cụm chiếm trọn trần (lùi xong không còn nội
        // dung thật) thì giữ phần đã cắt thay vì về rỗng/
        // fallback như cutLabel Menu vòng P.
        int retreat = count;
        while (retreat > 0
               && isAnyCombiningMarkChar(buf[retreat - 1]))
            --retreat;
        if (retreat > 0 && buf[retreat - 1] != ' ') --retreat;
        bool anyLeft = false;
        for (int i = 0; i < retreat; ++i)
            if (buf[i] != ' ') anyLeft = true;
        if (anyLeft) count = retreat;
    }
    // Vòng P: bỏ khoảng trắng đầu/cuối (gồm khoảng trắng sinh
    // từ vệ sinh format/dấu mồ côi đầu tên) để tên driver
    // " Line" không giả mạo "Line" trên UI/cfg.
    int start = 0;
    while (start < count && buf[start] == ' ') ++start;
    while (count > start && buf[count - 1] == ' ') --count;
    juce::String out;
    bool anyNonSpace = false;
    for (int i = start; i < count; ++i) {
        if (buf[i] != ' ') anyNonSpace = true;
        out += juce::String::charToString((int)buf[i]);
    }
    return anyNonSpace ? out : juce::String();
}
// Tên fallback khi không đọc được friendly name: đuôi endpoint id
// vệ sinh cùng đường để hai endpoint cùng fallback không ghép
// nhầm và đuôi id chứa ký tự đảo chiều không giả mạo tên.
juce::String fallbackDeviceName(const juce::String& endpointId) {
    juce::String tail = sanitizeDeviceName(
        endpointId.getLastCharacters(12));
    return tail.trim().isEmpty()
               ? juce::String("WASAPI")
               : juce::String("WASAPI [") + tail + "]";
}
// Endpoint id listDevices phát ra phải mở được: khoảng trắng/ký
// tự điều khiển/dài bất thường là id validate chặn và tầng trên
// lọc bỏ cả endpoint, nên không phát ngay từ backend.
bool hasAsciiAlnum(const juce::String& s) {
    for (auto ch : s) {
        int c = (int)ch;
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')
            || (c >= 'A' && c <= 'Z'))
            return true;
    }
    return false;
}
bool validEndpointId(const juce::String& endpointId) {
    // Vòng M: id thật dạng {0.0.x...}.{guid} luôn có chữ/số;
    // id toàn dấu câu là id giả GetDevice không mở được.
    return endpointId.isNotEmpty() && endpointId.length() <= 1000
        && hasAsciiAlnum(endpointId)
        && !endpointId.containsAnyOf(" \t\r\n")
        && !hasUnicodeSpaceChar(endpointId)
        && !hasControlChar(endpointId)
        && !hasExtraFormatChar(endpointId)
        && !hasFullwidthChar(endpointId)
        && !hasAnyCombiningMark(endpointId);
}

// Đọc friendly name + ContainerId từ cùng một property store.
// Name chỉ nhận khi vt == VT_LPWSTR và pwszVal khác null.
// Identity chỉ nhận khi vt == VT_CLSID, puuid khác null và GUID khác 0;
// không đọc được thì identity để rỗng (ghép cặp dựa tên, mơ hồ bị chặn
// ở tầng trên), không bịa GUID.
void readDeviceProps(IMMDevice* dev, juce::String& name,
                     juce::String& identity) {
    name = "WASAPI";
    identity = {};
    ComPtr<IPropertyStore> store;
    if (FAILED(dev->OpenPropertyStore(STGM_READ, store.put()))) return;
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &v))
        && v.vt == VT_LPWSTR && v.pwszVal != nullptr
        && v.pwszVal[0] != L'\0') {
        juce::String clean = sanitizeDeviceName(juce::String(v.pwszVal));
        if (clean.isNotEmpty()) name = clean;
    }
    PropVariantClear(&v);
    PropVariantInit(&v);
    if (SUCCEEDED(store->GetValue(PKEY_Device_ContainerId, &v))
        && v.vt == VT_CLSID && v.puuid != nullptr
        && !isZeroGuid(*v.puuid)) {
        wchar_t buf[64] = {};
        if (guidTextUsable(buf, StringFromGUID2(*v.puuid, buf, 64)))
            identity = ("wasapi:" + juce::String(buf)).toLowerCase();
    }
    PropVariantClear(&v);
}

// [queue-begin]
// Hàng đợi vòng SPSC mẫu ra stereo: producer duy nhất là capture
// thread (đẩy outL/outR callback đã sinh), consumer duy nhất là
// render thread. Chỉ số head/tail tăng đơn điệu, capacity lũy thừa 2.
// push trả số frame bị bỏ vì queue đầy (caller đếm xrun/gap, không bỏ
// im lặng); popInterleaved trả số frame thật đã chép.
//
// W3 hợp đồng thread: capacity/mask/head/tail đều atomic.
// occupancy() an toàn từ thread bất kỳ, kể cả khi open lại đang
// allocate queue (nó không chạm data). allocate()/reset() chỉ gọi
// khi producer+consumer đã dừng; allocate hạ capacity về 0 trước,
// dựng data/mask/head/tail, rồi mới công bố capacity bằng release
// nên occupancy() đồng thời chỉ thấy 0 hoặc capacity hoàn chỉnh,
// không thấy trạng thái nửa vời và không data race.
struct StereoSpscQueue {
    std::vector<float> data;
    std::atomic<uint32_t> capacity{0};
    std::atomic<uint32_t> mask{0};
    std::atomic<uint64_t> head{0};
    std::atomic<uint64_t> tail{0};

    void allocate(uint32_t capacityPow2) {
        capacity.store(0, std::memory_order_release);
        data.assign((size_t)capacityPow2 * 2, 0.0f);
        mask.store(capacityPow2 - 1, std::memory_order_relaxed);
        head.store(0, std::memory_order_relaxed);
        tail.store(0, std::memory_order_relaxed);
        capacity.store(capacityPow2, std::memory_order_release);
    }
    // Chỉ gọi khi cả hai thread đã dừng (open/start trước khi chạy).
    void reset() {
        head.store(0, std::memory_order_relaxed);
        tail.store(0, std::memory_order_relaxed);
    }
    uint32_t occupancy() const {
        uint32_t cap = capacity.load(std::memory_order_acquire);
        if (cap == 0) return 0;
        uint64_t used = tail.load(std::memory_order_acquire)
                      - head.load(std::memory_order_acquire);
        return used > cap ? cap : (uint32_t)used;
    }
    // Producer (capture thread) duy nhất.
    uint32_t push(const float* left, const float* right,
                  uint32_t frames) {
        uint32_t cap = capacity.load(std::memory_order_acquire);
        if (cap == 0) return frames;
        uint32_t m = mask.load(std::memory_order_relaxed);
        uint64_t t = tail.load(std::memory_order_relaxed);
        uint64_t h = head.load(std::memory_order_acquire);
        uint64_t used = t - h;
        uint32_t space = used >= cap ? 0 : cap - (uint32_t)used;
        uint32_t n = frames < space ? frames : space;
        for (uint32_t i = 0; i < n; ++i) {
            size_t idx = (size_t)((t + i) & m) * 2;
            data[idx] = left[i];
            data[idx + 1] = right[i];
        }
        tail.store(t + n, std::memory_order_release);
        return frames - n;
    }
    // Consumer (render thread) duy nhất.
    uint32_t popInterleaved(float* dst, uint32_t frames) {
        uint32_t cap = capacity.load(std::memory_order_acquire);
        if (cap == 0 || frames == 0) return 0;
        uint32_t m = mask.load(std::memory_order_relaxed);
        uint64_t h = head.load(std::memory_order_relaxed);
        uint64_t t = tail.load(std::memory_order_acquire);
        uint64_t avail = t - h;
        uint32_t n = avail < frames ? (uint32_t)avail : frames;
        if (n == 0) return 0;
        uint32_t first = cap - (uint32_t)(h & m);
        if (first > n) first = n;
        std::memcpy(dst, &data[(size_t)(h & m) * 2],
                    (size_t)first * 2 * sizeof(float));
        if (n > first)
            std::memcpy(dst + (size_t)first * 2, &data[0],
                        (size_t)(n - first) * 2 * sizeof(float));
        head.store(h + n, std::memory_order_release);
        return n;
    }
};
// [queue-end]

// Trạng thái dùng chung giữa backend, hai thread audio và callback
// notification của Windows. shared_ptr giữ event handle + atomic sống
// tới khi callback notification đến muộn (nếu có) kết thúc, kể cả khi
// backend đã close/hủy. Event tạo một lần, dùng lại qua các lần
// open/close, chỉ đóng khi shared state bị hủy hẳn.
struct WasapiShared {
    std::atomic<bool> running{false};
    std::atomic<bool> lost{false};
    std::atomic<bool> gapPending{false};
    std::atomic<uint64_t> xruns{0};
    // Lý do mất thiết bị gần nhất cho status(): mã LostReason ở dưới
    // + HRESULT đi kèm (0 nếu không có). Giữ qua close để status
    // hiện "lỗi gần nhất" trong khi deviceLost()/xruns() của thiết
    // bị đã đóng trả false/0 đúng hợp đồng Backends vòng E.
    std::atomic<int> lastLostReason{0};
    std::atomic<int> lastLostHr{0};
    std::atomic<bool> captureStalled{false};
    // W2: generation tăng mỗi lần close (open lại dùng generation
    // mới). stateMutex serialize bump generation với kiểm tra
    // generation của notification callback trong markLostIfGeneration
    // nên callback cũ đã qua matches() vẫn không markLost được lên
    // stream mới. Khóa chỉ giữ trong thao tác ngắn trên atomic/event.
    std::mutex stateMutex;
    uint64_t generation = 0;
    HANDLE captureEvent = nullptr;
    HANDLE renderEvent = nullptr;
    ~WasapiShared() {
        if (captureEvent) CloseHandle(captureEvent);
        if (renderEvent) CloseHandle(renderEvent);
    }
    void wakeBoth() {
        if (captureEvent) SetEvent(captureEvent);
        if (renderEvent) SetEvent(renderEvent);
    }
};

// Đánh dấu mất thiết bị/lỗi stream: dừng hai thread an toàn bằng cờ +
// wake event. Không join, không gọi Stop từ đây (notification thread
// của Windows và thread audio đều không được làm việc đó); owner gọi
// stop()/close() từ thread UI để join và Stop client.
enum LostReason {
    LostNone = 0, LostDeviceRemoved, LostDeviceState, LostInactive,
    LostCom, LostCapture, LostRender, LostReset, LostThread,
    // CI277: callback nem ngoai le / thread audio loi / format
    // (rate/kenh) doi giua chung deu dung an toan + bao ro, khong
    // thoat ngoai le khoi thread (terminate) hay chay tiep format cu.
    LostCallback, LostFormatChange
};

void markLostLocked(const std::shared_ptr<WasapiShared>& shared,
                    bool countXrun, int reason = LostInactive,
                    HRESULT hr = S_OK) {
    bool wasLost = shared->lost.exchange(true);
    if (!wasLost) {
        shared->lastLostReason.store(reason);
        shared->lastLostHr.store((int)hr);
    }
    if (countXrun && !wasLost) shared->xruns.fetch_add(1);
    shared->gapPending.store(true);
    shared->running.store(false);
    shared->wakeBoth();
}

void markLost(const std::shared_ptr<WasapiShared>& shared,
              bool countXrun, int reason = LostInactive,
              HRESULT hr = S_OK) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    markLostLocked(shared, countXrun, reason, hr);
}

juce::String lostReasonText(int reason) {
    switch (reason) {
        case LostDeviceRemoved: return U("endpoint bị gỡ");
        case LostDeviceState: return U("endpoint đổi trạng thái khác ACTIVE");
        case LostInactive: return U("endpoint không còn ACTIVE");
        case LostCom: return U("không khởi tạo được COM trên thread audio");
        case LostCapture: return U("lỗi capture stream");
        case LostRender: return U("lỗi render stream");
        case LostReset: return U("Reset buffer trước Start lỗi");
        case LostThread: return U("không tạo được thread audio");
        case LostCallback:
            return U("callback audio lỗi, đã dừng an toàn");
        case LostFormatChange:
            return U("format/rate/kênh thiết bị đổi giữa chừng, "
                     "đã dừng an toàn");
        default: return U("lỗi stream");
    }
}

// W2: chỉ markLost khi generation của notification client vẫn là
// generation hiện hành. Kiểm tra + markLost nằm trong cùng một lần
// giữ stateMutex với bumpGeneration nên không có cửa sổ race.
bool markLostIfGeneration(const std::shared_ptr<WasapiShared>& shared,
                          uint64_t expectedGeneration,
                          bool countXrun, int reason = LostInactive) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    if (shared->generation != expectedGeneration) return false;
    markLostLocked(shared, countXrun, reason);
    return true;
}

uint64_t currentGeneration(const std::shared_ptr<WasapiShared>& shared) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    return shared->generation;
}

void bumpGeneration(const std::shared_ptr<WasapiShared>& shared) {
    std::lock_guard<std::mutex> lock(shared->stateMutex);
    ++shared->generation;
}

// IMMNotificationClient thật. Refcount COM chuẩn: tạo với ref=1 thuộc
// backend, enumerator AddRef khi Register, backend deactivate +
// Unregister + Release khi close. Callback chỉ chạm atomic/event của
// shared state và id bất biến đặt trước khi Register, không chạm
// backend, nên callback đến muộn sau close vẫn an toàn.
class DeviceNotificationClient final : public IMMNotificationClient {
public:
    DeviceNotificationClient(std::shared_ptr<WasapiShared> sharedState,
                             juce::String captureEndpointId,
                             juce::String renderEndpointId,
                             uint64_t streamGeneration)
        : shared(std::move(sharedState)),
          captureId(std::move(captureEndpointId)),
          renderId(std::move(renderEndpointId)),
          generation(streamGeneration) {}

    void deactivate() { active.store(false); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                             void** ppv) override {
        if (ppv == nullptr) return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown))
            || IsEqualIID(riid, __uuidof(IMMNotificationClient))) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return refCount.fetch_add(1) + 1;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG left = refCount.fetch_sub(1) - 1;
        if (left == 0) delete this;
        return left;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(
            LPCWSTR pwstrDeviceId, DWORD dwNewState) override {
        if (matches(pwstrDeviceId) && dwNewState != DEVICE_STATE_ACTIVE)
            markLostIfGeneration(shared, generation, true, LostDeviceState);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(
            LPCWSTR pwstrDeviceId) override {
        if (matches(pwstrDeviceId))
            markLostIfGeneration(shared, generation, true,
                                 LostDeviceRemoved);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(
            EDataFlow, ERole, LPCWSTR) override {
        return S_OK; // đổi thiết bị mặc định không làm mất endpoint đã mở
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(
            LPCWSTR pwstrDeviceId, const PROPERTYKEY key) override {
        // CI277: PKEY_AudioEngine_DeviceFormat doi = rate/kenh/
        // format endpoint doi giua chung. Stream da mo exact format
        // cu khong con dung su that: markLost dung an toan, bao ro,
        // khong chay tiep tren format khac im lang. So GUID thu
        // cong de khong phu thuoc ten hang trong SDK.
        const GUID& g = key.fmtid;
        bool deviceFormat = key.pid == 0
            && g.Data1 == 0xf19f064d && g.Data2 == 0x082c
            && g.Data3 == 0x4e27 && g.Data4[0] == 0xbc
            && g.Data4[1] == 0x73 && g.Data4[2] == 0x68
            && g.Data4[3] == 0x82 && g.Data4[4] == 0xa1
            && g.Data4[5] == 0xbb && g.Data4[6] == 0x8e
            && g.Data4[7] == 0x4c;
        if (deviceFormat && matches(pwstrDeviceId))
            markLostIfGeneration(shared, generation, true,
                                 LostFormatChange);
        return S_OK;
    }

private:
    bool matches(LPCWSTR pwstrDeviceId) const {
        if (!active.load() || pwstrDeviceId == nullptr) return false;
        juce::String id(pwstrDeviceId);
        return id == captureId || id == renderId;
    }
    std::atomic<ULONG> refCount{1};
    std::atomic<bool> active{true};
    std::shared_ptr<WasapiShared> shared;
    juce::String captureId, renderId;
    uint64_t generation; // W2: bất biến, đặt trước khi Register
};

uint32_t queueCapacityFor(int bufferFrames, uint32_t captureFrames,
                          uint32_t renderFrames) {
    uint64_t want = 16384;
    want = (std::max)(want, (uint64_t)bufferFrames * 4);
    want = (std::max)(want,
                    ((uint64_t)captureFrames + (uint64_t)renderFrames) * 2);
    uint32_t cap = 16384;
    while (cap < want && cap < 131072) cap <<= 1;
    return cap;
}

// [sample-format-begin]
// Format mẫu exact backend tự conversion. containerBits là bề rộng
// chứa trong buffer WASAPI, validBits là độ phân giải thật: int24
// trong container 32 căn trái (bit hợp lệ ở phía MSB, 8 bit thấp
// bằng 0 theo WAVE_FORMAT_EXTENSIBLE), int24 đóng gói là 3 byte
// little-endian. Chỉ format IsFormatSupported trả đúng S_OK mới
// được mở; closest/S_FALSE là engine sẽ conversion rate/kênh và bị
// từ chối để không trộn In1/In2 hay đổi rate im lặng.
enum class WasapiSampleFormat {
    Unknown = 0, Float32, Int32, Int24In32, Int24Packed, Int16
};
struct SampleFormatSpec {
    WasapiSampleFormat format;
    int containerBits;
    int validBits;
    bool extensible;
};
// Vòng L: extensible trước plain trong cùng một format, nhưng
// plain của format cao hơn đứng trước extensible của format
// thấp hơn. Probe S_OK mà Initialize từ chối float32
// extensible thì thử float32 plain trước khi hạ xuống int32.
constexpr SampleFormatSpec kSampleFormatCandidates[] = {
    {WasapiSampleFormat::Float32,     32, 32, true},
    // Vòng G: plain float32 cho driver exclusive từ chối
    // extensible. Không có plain int24-trong-32 vì plain bỏ qua
    // validBits, căn trái/phải không chứng minh được.
    {WasapiSampleFormat::Float32,     32, 32, false},
    {WasapiSampleFormat::Int32,       32, 32, true},
    {WasapiSampleFormat::Int32,       32, 32, false},
    {WasapiSampleFormat::Int24In32,   32, 24, true},
    {WasapiSampleFormat::Int24Packed, 24, 24, true},
    {WasapiSampleFormat::Int24Packed, 24, 24, false},
    {WasapiSampleFormat::Int16,       16, 16, true},
    {WasapiSampleFormat::Int16,       16, 16, false},
};
int sampleBytes(const SampleFormatSpec& spec) {
    return spec.containerBits / 8;
}
const char* sampleFormatName(WasapiSampleFormat format) {
    switch (format) {
        case WasapiSampleFormat::Float32: return "float32";
        case WasapiSampleFormat::Int32: return "int32";
        case WasapiSampleFormat::Int24In32: return "int24-trong-32";
        case WasapiSampleFormat::Int24Packed: return "int24-dong-goi";
        case WasapiSampleFormat::Int16: return "int16";
        default: return "chưa xác lập";
    }
}
int channelMaskBitCount(DWORD mask) {
    int n = 0;
    while (mask != 0) {
        n += (int)(mask & 1u);
        mask >>= 1;
    }
    return n;
}
// Vòng G: mask extensible theo mix format thật khi số bit khớp số
// kênh sẽ mở (endpoint mono có thể khai FRONT_LEFT thay vì
// FRONT_CENTER; ép center làm probe/Initialize bị từ chối oan).
// Vòng L: stereo chỉ nhận đúng FRONT_LEFT|FRONT_RIGHT; mask hai
// bit vị trí khác (center/back...) mở thành kênh không phải
// In1/In2 hay Out1/Out2 tuyệt đối nên giữ mask chuẩn để probe
// exact quyết định. Mono giữ một bit vị trí thật bất kỳ.
DWORD channelMaskForFormat(int channels, DWORD mixMask) {
    // Vòng M: bit mono phải là vị trí loa SPEAKER_* đã biết
    // (bit 0..17); bit lạ ngoài miền loa về mask chuẩn.
    if (channels == 1 && mixMask != 0
        && (mixMask & ~0x3ffffu) == 0
        && channelMaskBitCount(mixMask) == 1)
        return mixMask;
    return channels == 1
        ? (DWORD)SPEAKER_FRONT_CENTER
        : (DWORD)(SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
}
// Mã snapshot format một atomic: enum ở bit thấp, extensible ở
// bit 16. status() đọc một lần không thấy cặp format/cờ lệch nhau
// lúc open/close đổi trạng thái.
constexpr int kFormatExtensibleBit = 16;
int encodeFormatCode(const SampleFormatSpec& spec) {
    return (int)spec.format | (spec.extensible ? kFormatExtensibleBit : 0);
}
WasapiSampleFormat decodeFormatCode(int code) {
    return (WasapiSampleFormat)(code & ~kFormatExtensibleBit);
}
bool formatCodeExtensible(int code) {
    return (code & kFormatExtensibleBit) != 0;
}
WAVEFORMATEXTENSIBLE makeWaveFormat(const SampleFormatSpec& spec,
                                    int channels, int sampleRate,
                                    DWORD mixMask = 0) {
    WAVEFORMATEXTENSIBLE f{};
    const bool isFloat = spec.format == WasapiSampleFormat::Float32;
    f.Format.wFormatTag = spec.extensible
        ? (WORD)WAVE_FORMAT_EXTENSIBLE
        : (WORD)(isFloat ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM);
    f.Format.nChannels = (WORD)channels;
    f.Format.nSamplesPerSec = (DWORD)sampleRate;
    f.Format.wBitsPerSample = (WORD)spec.containerBits;
    f.Format.nBlockAlign = (WORD)(channels * sampleBytes(spec));
    f.Format.nAvgBytesPerSec =
        f.Format.nSamplesPerSec * f.Format.nBlockAlign;
    f.Format.cbSize = spec.extensible ? 22 : 0;
    f.Samples.wValidBitsPerSample = (WORD)spec.validBits;
    f.dwChannelMask = channelMaskForFormat(channels, mixMask);
    f.SubFormat = isFloat ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT
                          : KSDATAFORMAT_SUBTYPE_PCM;
    return f;
}
// Decode một mẫu little-endian (WASAPI trên Windows x64) sang float
// chuẩn hóa [-1, 1). Đọc từng byte/memcpy, không cast con trỏ chưa
// căn chỉnh (int24 đóng gói lệch 3 byte). Mẫu float NaN/inf giữ
// nguyên ở đây, caller sanitize như trước.
float decodeSample(const BYTE* src, const SampleFormatSpec& spec) {
    switch (spec.format) {
        case WasapiSampleFormat::Float32: {
            float v = 0.0f;
            std::memcpy(&v, src, sizeof(v));
            return v;
        }
        case WasapiSampleFormat::Int32: {
            int32_t v = 0;
            std::memcpy(&v, src, sizeof(v));
            return (float)((double)v / 2147483648.0);
        }
        case WasapiSampleFormat::Int24In32: {
            int32_t raw = 0;
            std::memcpy(&raw, src, sizeof(raw));
            return (float)((double)(raw >> 8) / 8388608.0);
        }
        case WasapiSampleFormat::Int24Packed: {
            int32_t v = (int32_t)src[0] | ((int32_t)src[1] << 8)
                      | ((int32_t)src[2] << 16);
            if (v & 0x800000) v -= 0x1000000;
            return (float)((double)v / 8388608.0);
        }
        case WasapiSampleFormat::Int16: {
            int16_t v = 0;
            std::memcpy(&v, src, sizeof(v));
            return (float)((double)v / 32768.0);
        }
        default:
            return 0.0f;
    }
}
int64_t quantizeSample(float value, double scale,
                       int64_t lo, int64_t hi) {
    if (!std::isfinite(value)) return 0;
    double clamped = (std::max)(-1.0, (std::min)(1.0, (double)value));
    double q = std::llround(clamped * scale);
    if (q < (double)lo) return lo;
    if (q > (double)hi) return hi;
    return (int64_t)q;
}
// Encode một mẫu float (caller đã limit +/-0.99, ở đây vẫn kẹp
// miền nguyên) sang format đích, làm tròn gần nhất, không dither.
void encodeSample(BYTE* dst, float value,
                  const SampleFormatSpec& spec) {
    switch (spec.format) {
        case WasapiSampleFormat::Float32: {
            float v = std::isfinite(value) ? value : 0.0f;
            std::memcpy(dst, &v, sizeof(v));
            break;
        }
        case WasapiSampleFormat::Int32: {
            int32_t v = (int32_t)quantizeSample(
                value, 2147483648.0, -2147483648ll, 2147483647ll);
            std::memcpy(dst, &v, sizeof(v));
            break;
        }
        case WasapiSampleFormat::Int24In32: {
            int32_t v = (int32_t)(quantizeSample(
                value, 8388608.0, -8388608ll, 8388607ll) << 8);
            std::memcpy(dst, &v, sizeof(v));
            break;
        }
        case WasapiSampleFormat::Int24Packed: {
            uint32_t u = (uint32_t)quantizeSample(
                value, 8388608.0, -8388608ll, 8388607ll) & 0xffffffu;
            dst[0] = (BYTE)(u & 0xffu);
            dst[1] = (BYTE)((u >> 8) & 0xffu);
            dst[2] = (BYTE)((u >> 16) & 0xffu);
            break;
        }
        case WasapiSampleFormat::Int16: {
            int16_t v = (int16_t)quantizeSample(
                value, 32768.0, -32768ll, 32767ll);
            std::memcpy(dst, &v, sizeof(v));
            break;
        }
        default:
            std::memset(dst, 0, (size_t)sampleBytes(spec));
            break;
    }
}
// REFERENCE_TIME (đơn vị 100 ns) -> frame, làm tròn LÊN (vòng G):
// latency dương không thành 0 frame và ước tính không báo thấp
// hơn driver báo. Trả -1 khi chưa xác lập: giá trị <=0,
// sampleRate sai, hoặc >10 giây (driver báo vô lý, không đưa vào
// latency ước tính). latency <= 1e8 và sampleRate <= 96000 theo
// validate nên tích vừa int64, không cần số thực.
int64_t streamLatencyToFrames(REFERENCE_TIME latency, int sampleRate) {
    if (latency <= 0 || sampleRate <= 0) return -1;
    if (latency > 100000000ll) return -1; // >10 s
    return (latency * (int64_t)sampleRate + 9999999ll) / 10000000ll;
}
// Frame yêu cầu -> REFERENCE_TIME, làm tròn LÊN (vòng G) để
// duration gửi Initialize không ngắn hơn bufferFrames đã yêu cầu
// (vd 64 frame @44,1 kHz = 14512,47 -> 14513, không phải 14512).
REFERENCE_TIME referenceTimeForFrames(int64_t frames, int sampleRate) {
    if (frames <= 0 || sampleRate <= 0) return 0;
    // Vòng M: frame >10 giây là buffer aligned driver rác như
    // validBufferFrames vòng L; trả 0 để caller fail rõ thay
    // vì Initialize theo duration hàng chục giây.
    if (frames > (int64_t)sampleRate * 10ll) return 0;
    return (REFERENCE_TIME)((frames * 10000000ll + sampleRate - 1)
                            / sampleRate);
}
// Vòng L: buffer thật quá 10 giây là số driver vô lý như stream
// latency >10 giây ở trên; chặn thay vì latency ước tính hàng
// chục giây và queue/scratch phình theo buffer rác. Buffer yêu
// cầu tối đa 8192 frame, exclusive min period hợp lý <=1 giây.
bool validBufferFrames(uint32_t frames, int sampleRate) {
    return frames > 0 && sampleRate > 0
        && (int64_t)frames <= (int64_t)sampleRate * 10ll;
}
// Vòng H: kênh format capture theo mix thật, không theo cfg khai.
// mix >2 bị chặn ở caller (trộn In3-In8); ở đây trả 0 khi mix
// không dùng được hoặc yêu cầu vượt mix thật. Endpoint stereo
// luôn mở 2 kênh kể cả chỉ yêu cầu In1 (lấy kênh 1 theo stride,
// không downmix mono); endpoint mono mở 1 kênh.
int captureFormatChannelsFor(int mixChannels, int requestedChannels) {
    if (mixChannels < 1 || mixChannels > 2) return 0;
    if (requestedChannels < 1 || requestedChannels > mixChannels)
        return 0;
    return mixChannels;
}
// Vòng H: duration exclusive không ngắn hơn min period thiết bị
// báo (GetDevicePeriod). minPeriod vô lý (<=0 hoặc >1 s) thì giữ
// duration yêu cầu như trước, Initialize fail rõ nếu driver từ
// chối thay vì tự nâng theo số rác.
REFERENCE_TIME exclusiveDurationFor(REFERENCE_TIME requested,
                                    REFERENCE_TIME minPeriod) {
    if (minPeriod <= 0 || minPeriod > 10000000ll) return requested;
    return requested < minPeriod ? minPeriod : requested;
}
// Latency hiệu dụng một phía: stream latency thường đã nằm trong
// buffer engine cấp, cộng cả hai là đếm trùng; lấy số lớn hơn.
uint64_t effectiveSideLatency(uint32_t bufferFrames,
                              int64_t streamLatencyFrames) {
    uint64_t stream = streamLatencyFrames > 0
        ? (uint64_t)streamLatencyFrames : 0;
    return std::max<uint64_t>((uint64_t)bufferFrames, stream);
}
// Vòng I: queue chỉ tính vào latency khi đang chạy và chưa mất
// thiết bị. Sau deviceLost frame trong queue không bao giờ phát;
// sau stop queue đã reset. Cộng frame stale là latency báo cao giả.
uint32_t queueOccupancyForLatency(bool running, bool lost,
                                  uint32_t occupancy) {
    return running && !lost ? occupancy : 0;
}
// Vòng I: stall khi >1 s không packet, tính cả trước packet đầu
// tiên (WASAPI vẫn giao packet SILENT khi im lặng).
bool captureStallDue(int64_t ageMs) { return ageMs > 1000; }
// [sample-format-end]

} // namespace

class WasapiBackend final : public IAudioBackend {
public:
    explicit WasapiBackend(bool ex)
        : exclusive(ex), shared(std::make_shared<WasapiShared>()) {}
    ~WasapiBackend() override { close(); }

    BackendKind kind() const override {
        return exclusive ? BackendKind::WasapiExclusive
                         : BackendKind::WasapiShared;
    }

    std::vector<DeviceInfo> listDevices() override {
        std::vector<DeviceInfo> out;
        ComInit com;
        if (!com.usable()) return out;
        {
            ComPtr<IMMDeviceEnumerator> en;
            if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),
                                        nullptr, CLSCTX_ALL,
                                        IID_PPV_ARGS(en.put()))))
                return out;
            for (auto flow : {eCapture, eRender}) {
                ComPtr<IMMDeviceCollection> col;
                if (FAILED(en->EnumAudioEndpoints(
                        flow, DEVICE_STATE_ACTIVE, col.put())))
                    continue;
                UINT count = 0;
                if (FAILED(col->GetCount(&count))) continue;
                for (UINT i = 0; i < count; ++i) {
                    ComPtr<IMMDevice> dev;
                    if (FAILED(col->Item(i, dev.put()))) continue;
                    LPWSTR rawId = nullptr;
                    if (FAILED(dev->GetId(&rawId)) || rawId == nullptr
                        || rawId[0] == L'\0') {
                        if (rawId) CoTaskMemFree(rawId);
                        continue; // không bịa id rỗng
                    }
                    if (!validEndpointId(juce::String(rawId))) {
                        CoTaskMemFree(rawId);
                        continue; // id không mở được, không phát giả
                    }
                    DeviceInfo d;
                    d.backend = kind();
                    d.id = (flow == eCapture ? "wasapi-in:"
                                             : "wasapi-out:")
                         + juce::String(rawId);
                    juce::String endpointId(rawId);
                    CoTaskMemFree(rawId);
                    readDeviceProps(dev.p, d.name, d.identity);
                    if (d.name == "WASAPI")
                        d.name = fallbackDeviceName(endpointId);

                    // Số kênh mix thật, nhưng chỉ khai phần WASAPI
                    // chứng minh được: thu In1-In2, phát Out1-Out2.
                    // Mix báo nhiều kênh hơn không thành kênh khai giả.
                    int mixChannels = 0;
                    DWORD mixMask = 0;
                    {
                        ComPtr<IAudioClient> ac;
                        if (SUCCEEDED(dev->Activate(
                                __uuidof(IAudioClient), CLSCTX_ALL,
                                nullptr, (void**)ac.put()))) {
                            WAVEFORMATEX* mix = nullptr;
                            if (SUCCEEDED(ac->GetMixFormat(&mix)) && mix) {
                                mixChannels = (int)mix->nChannels;
                                if (mix->wFormatTag
                                        == WAVE_FORMAT_EXTENSIBLE
                                    && mix->cbSize >= 22)
                                    mixMask =
                                        reinterpret_cast<
                                            WAVEFORMATEXTENSIBLE*>(mix)
                                            ->dwChannelMask;
                                CoTaskMemFree(mix);
                            }
                        }
                    }
                    int declared = mixChannels > 0
                                       ? juce::jmin(2, mixChannels) : 0;
                    // Capture mix >2: WASAPI không mở được kênh
                    // tuyệt đối (xem note/open), không khai 2 kênh
                    // để cặp mặc định tự chọn endpoint không mở được.
                    if (flow == eCapture && mixChannels > 2)
                        declared = 0;
                    if (flow == eCapture) d.inputChannels = declared;
                    else d.outputChannels = declared;

                    // Probe rate exact đúng format sẽ mở (float32/int32/
                    // int24/int16, backend tự conversion):
                    // capture khai 2 kênh luôn mở format stereo kể
                    // cả khi chỉ yêu cầu In1 (lấy kênh 1 theo
                    // stride, không downmix mono), capture khai 1
                    // kênh mở mono, render mở stereo. Chỉ probe
                    // rate sản phẩm 44,1/48/96 kHz theo AudioTypes
                    // (không hứa 88,2/176,4/192 rồi validate chặn).
                    // Mix capture >2 kênh: không hứa rate, open bị
                    // chặn vì stereo conversion có thể trộn
                    // In3-In8 vào In1/In2 (cần ASIO).
                    d.sampleRates.clear();
                    if (declared > 0
                        && (flow == eRender
                                ? declared >= 2
                                : mixChannels <= 2)) {
                        ComPtr<IAudioClient> ac;
                        if (SUCCEEDED(dev->Activate(
                                __uuidof(IAudioClient), CLSCTX_ALL,
                                nullptr, (void**)ac.put()))) {
                            auto probeRates =
                                [&](int probeChannels) {
                                std::vector<int> rates;
                                for (int sr : {44100, 48000, 96000}) {
                                    // Rate chỉ được hứa khi có ít
                                    // nhất một format exact S_OK
                                    // đúng kênh sẽ mở; closest/
                                    // S_FALSE không tính (engine
                                    // conversion có thể trộn kênh).
                                    for (const auto& spec :
                                             kSampleFormatCandidates) {
                                        auto f = makeWaveFormat(
                                            spec, probeChannels, sr,
                                            mixMask);
                                        WAVEFORMATEX* closest = nullptr;
                                        HRESULT hr =
                                            ac->IsFormatSupported(
                                                exclusive
                                                    ? AUDCLNT_SHAREMODE_EXCLUSIVE
                                                    : AUDCLNT_SHAREMODE_SHARED,
                                                &f.Format,
                                                exclusive ? nullptr
                                                          : &closest);
                                        if (closest)
                                            CoTaskMemFree(closest);
                                        if (hr == S_OK) {
                                            rates.push_back(sr);
                                            break;
                                        }
                                    }
                                }
                                return rates;
                            };
                            d.sampleRates = probeRates(declared);
                        }
                    }

                    juce::String note =
                        U(exclusive ? "WASAPI Exclusive tự viết"
                                    : "WASAPI Shared tự viết")
                        + U(", chỉ khai In1–In2/Out1–Out2: WASAPI chưa "
                            "chứng minh ánh xạ In3–In8, cần ASIO");
                    if (mixChannels > 2)
                        note += U("; mix báo ")
                              + juce::String(mixChannels)
                              + U(" kênh, không khai phần chưa chứng minh");
                    if (flow == eCapture && mixChannels > 2)
                        note += U("; WASAPI không mở capture này: "
                                  "format stereo có thể trộn In3-In8 "
                                  "vào In1/In2, cần ASIO cho kênh "
                                  "tuyệt đối");
                    if (flow == eCapture && declared >= 2)
                        note += U("; chỉ yêu cầu In1 vẫn mở format "
                                  "stereo và lấy kênh 1, không downmix");
                    if (flow == eRender && mixChannels > 2)
                        note += U("; phát chỉ mở stereo Out1/Out2, "
                                  "kênh còn lại của mix không dùng");
                    if (flow == eRender && declared == 1)
                        note += U("; phát mono bị chặn, đường phát "
                                  "là stereo Out1/Out2");
                    if (mixChannels <= 0)
                        note += U("; không đọc được số kênh thật");
                    if (d.identity.isEmpty())
                        note += U("; không đọc được ContainerId, ghép "
                                  "cặp dựa tên");
                    note += U("; chỉ mở format exact float32/int32/"
                              "int24/int16, conversion trong backend, "
                              "không engine tự đổi rate/kênh");
                    d.note = note;
                    out.push_back(d);
                }
            }
        } // mọi ComPtr thả trước khi ComInit cân bằng CoUninitialize
        return out;
    }

    juce::Result open(const StreamConfig& cfg,
                      AudioCallback cb) override {
        if (!cb) return juce::Result::fail(U("WASAPI open: chưa có callback"));
        auto bad = validateConfig(cfg);
        if (bad.isNotEmpty()) return juce::Result::fail(bad);
        std::lock_guard<std::mutex> lock(lifecycle);
        return openLocked(cfg, std::move(cb), nullptr);
    }

    juce::Result openMulti(const StreamConfig& cfg,
                           AudioCallbackMulti cb) override {
        if (!cb)
            return juce::Result::fail(
                U("WASAPI openMulti: chưa có callback đa kênh"));
        auto bad = validateConfig(cfg);
        if (bad.isNotEmpty()) return juce::Result::fail(bad);
        std::lock_guard<std::mutex> lock(lifecycle);
        return openLocked(cfg, nullptr, std::move(cb));
    }

    juce::Result start() override {
        std::lock_guard<std::mutex> lock(lifecycle);
        // Start hai lần: trả lỗi ngay, không chạm trạng thái đang chạy.
        if (shared->running.load())
            return juce::Result::fail(U("WASAPI đang chạy"));
        if (!opened.load() || !captureClient || !renderClient
            || !captureService || !renderService)
            return juce::Result::fail(U("WASAPI chưa mở"));
        if (shared->lost.load())
            return juce::Result::fail(
                U("WASAPI đã mất thiết bị/lỗi stream, đóng rồi mở lại"));
        ComInit com;
        if (!com.usable())
            return juce::Result::fail(
                U("WASAPI start: không khởi tạo được COM, HRESULT ")
                + juce::String::toHexString((int)com.hr));
        comChangedMode.store(com.changedMode());
        joinThreadsLocked();
        if (captureThread.joinable() || renderThread.joinable())
            return juce::Result::fail(
                U("WASAPI thread audio cũ chưa dừng, gọi stop từ "
                  "thread ngoài callback rồi thử lại"));
        if (!endpointActive(captureDevice.p)
            || !endpointActive(renderDevice.p)) {
            markLost(shared, true, LostInactive);
            return juce::Result::fail(
                U("WASAPI endpoint không còn ACTIVE, đóng rồi mở lại"));
        }
        // W1: flush dữ liệu cũ của cả hai stream trước restart.
        // Reset chỉ hợp lệ khi stream đã Stop (stopLocked đã Stop,
        // streamStarted=false ở đây); lỗi Reset thì không start để
        // đuôi mẫu cũ không phát trước mẫu mới, buộc đóng/mở lại.
        // Chỉ Reset khi stream từng chạy/prefill (needsReset): lần
        // start đầu sau Initialize buffer vốn trống, không gọi
        // Reset lên client chưa từng Start.
        if (needsReset) {
            HRESULT resetHr = resetClientsLocked();
            if (FAILED(resetHr)) {
                markLost(shared, true, LostReset, resetHr);
                return juce::Result::fail(
                    U("WASAPI Reset trước Start lỗi HRESULT ")
                    + juce::String::toHexString((int)resetHr)
                    + U(", đóng rồi mở lại để buffer sạch"));
            }
            needsReset = false;
        }
        queue.reset();
        processedFrames = 0;
        shared->gapPending.store(false);
        shared->captureStalled.store(false);
        primed.store(false);
        // Reset counter TRƯỚC client Start: notification/xrun đúng
        // lúc khởi động phải được đếm, không bị xóa sau Start.
        shared->xruns.store(0);
        droppedFrames.store(0);
        underrunFrames.store(0);
        underrunEstimatedFrames.store(0);

        // Prefill silence vào render buffer trước Start để không
        // underrun ngay đầu. Chỉ silence, backend không sinh mẫu.
        needsReset = true; // prefill dở dang cũng phải Reset lượt sau
        auto prefill = prefillSilenceLocked();
        if (prefill.failed()) return prefill;
        if (shared->captureEvent) ResetEvent(shared->captureEvent);
        if (shared->renderEvent) ResetEvent(shared->renderEvent);

        HRESULT hr = captureClient->Start();
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI capture Start lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        hr = renderClient->Start();
        if (FAILED(hr)) {
            captureClient->Stop();
            return juce::Result::fail(
                U("WASAPI render Start lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        }
        streamStarted.store(true);
        // Vòng G: đọc lại stream latency sau Start (periodicity/
        // đường engine có thể khác lúc Initialize, nhất là sau
        // Reset/restart); đọc lại lỗi thì giữ số đã xác lập ở open.
        refreshStreamLatencyLocked(true, captureClient.p, true);
        refreshStreamLatencyLocked(false, renderClient.p, true);
        shared->running.store(true);
        try {
            captureThread = std::thread([this] { captureLoop(); });
            renderThread = std::thread([this] { renderLoop(); });
        } catch (...) {
            shared->running.store(false);
            shared->wakeBoth();
            joinThreadsLocked();
            captureClient->Stop();
            renderClient->Stop();
            streamStarted.store(false);
            markLost(shared, true, LostThread);
            return juce::Result::fail(U("WASAPI không tạo được thread audio"));
        }
        if (shared->lost.load()) {
            // Rút thiết bị đúng lúc khởi động: dọn sạch, báo lỗi thật.
            stopLocked();
            return juce::Result::fail(
                U("WASAPI mất thiết bị khi khởi động, đóng rồi mở lại"));
        }
        return juce::Result::ok();
    }

    void stop() override {
        std::lock_guard<std::mutex> lock(lifecycle);
        ComInit com; // client Stop cần COM trên thread gọi
        stopLocked();
    }

    void close() override {
        std::lock_guard<std::mutex> lock(lifecycle);
        ComInit com; // unregister + Release cần COM trên thread gọi
        closeLocked();
    }

    juce::String status() const override {
        juce::String text = backendName(kind());
        if (shared->lost.load()) {
            text += U(" mất thiết bị/lỗi stream (")
                  + lostReasonText(shared->lastLostReason.load());
            int hr = shared->lastLostHr.load();
            if (hr != 0)
                text += ", HRESULT " + juce::String::toHexString(hr);
            text += U("), đóng rồi mở lại");
        } else if (!opened.load()) {
            text += U(" chưa mở");
            int reason = shared->lastLostReason.load();
            if (reason != LostNone) {
                text += U(" | lỗi gần nhất: ")
                      + lostReasonText(reason);
                int hr = shared->lastLostHr.load();
                if (hr != 0)
                    text += ", HRESULT "
                          + juce::String::toHexString(hr);
            }
        } else if (shared->running.load())
            text += U(" đang chạy");
        else
            text += U(" đã mở, chưa chạy");
        if (opened.load()) {
            text += " | " + juce::String(sampleRateAtomic.load())
                  + U(" Hz | buffer yêu cầu ")
                  + juce::String(requestedBuffer.load())
                  + U(" frame, capture thật ")
                  + juce::String((int)captureFramesAtomic.load())
                  + U(", render thật ")
                  + juce::String((int)renderFramesAtomic.load())
                  + U(", latency ước tính ")
                  + juce::String(latencyFrames())
                  + U(" frame (max(buffer,stream latency) mỗi "
                      "phía + queue ")
                  + juce::String((int)queueOccupancyForLatency(
                        shared->running.load(), shared->lost.load(),
                        queue.occupancy()))
                  + ")";
            // Vòng G: mỗi phía đọc snapshot một atomic duy nhất
            // (mã format+extensible, stream latency -1 = chưa
            // xác lập) nên không thấy cặp lệch lúc open/close.
            const int captureFormatCode = captureFormatAtomic.load();
            const int renderFormatCode = renderFormatAtomic.load();
            const int64_t captureLatency =
                captureStreamLatencyFrames.load();
            const int64_t renderLatency =
                renderStreamLatencyFrames.load();
            auto formatLabel = [](int code) {
                return juce::String(sampleFormatName(
                           decodeFormatCode(code)))
                     + (decodeFormatCode(code)
                                == WasapiSampleFormat::Unknown
                            ? juce::String()
                            : U(formatCodeExtensible(code)
                                    ? " extensible" : " thường"));
            };
            text += U(" | format thu ") + formatLabel(captureFormatCode)
                  + U(", phát ") + formatLabel(renderFormatCode)
                  + U(" | stream latency thu ")
                  + (captureLatency >= 0
                         ? juce::String(captureLatency) + U(" frame")
                         : U("chưa xác lập"))
                  + U(", phát ")
                  + (renderLatency >= 0
                         ? juce::String(renderLatency) + U(" frame")
                         : U("chưa xác lập"));
            text += U(" | identity thu ")
                  + U(captureIdentityKnown.load()
                          ? "đã xác lập (ContainerId)"
                          : "chưa xác lập, ghép cặp dựa tên")
                  + U(", phát ")
                  + U(renderIdentityKnown.load()
                          ? "đã xác lập (ContainerId)"
                          : "chưa xác lập, ghép cặp dựa tên");
            if (shared->captureStalled.load())
                text += U(" | capture không có packet >1 s (stall), "
                          "đã đếm xrun+gap");
        }
        uint64_t x = shared->xruns.load();
        if (x > 0)
            text += " | xrun " + juce::String((int64_t)x);
        uint64_t dropped = droppedFrames.load();
        if (dropped > 0)
            text += U(" | bỏ mẫu ra do queue đầy ")
                  + juce::String((int64_t)dropped) + " frame";
        uint64_t under = underrunFrames.load();
        if (under > 0)
            text += U(" | chèn silence do render đói ")
                  + juce::String((int64_t)under) + " frame";
        uint64_t underEst = underrunEstimatedFrames.load();
        if (underEst > 0)
            text += U(" | silence ước tính do render đói shared ~")
                  + juce::String((int64_t)underEst)
                  + U(" frame (ước tính theo thời gian đói)");
        if (comChangedMode.load())
            text += U(" | COM thread ở apartment khác "
                      "(RPC_E_CHANGED_MODE), không CoUninitialize");
        return text;
    }

    // Ước tính frame: mỗi phía max(buffer thật, GetStreamLatency)
    // + frame đang chờ trong queue ra. Stream latency thường đã
    // nằm trong buffer engine cấp nên không cộng cả hai (đếm
    // trùng); driver báo lớn hơn buffer thì số lớn hơn thắng.
    // Không phải đo round-trip phần cứng.
    int latencyFrames() const override {
        if (!opened.load()) return 0;
        uint64_t total = effectiveSideLatency(
                             captureFramesAtomic.load(),
                             captureStreamLatencyFrames.load())
                       + effectiveSideLatency(
                             renderFramesAtomic.load(),
                             renderStreamLatencyFrames.load())
                       + (uint64_t)queueOccupancyForLatency(
                             shared->running.load(),
                             shared->lost.load(), queue.occupancy());
        return total > 2147483647ull ? 2147483647 : (int)total;
    }
    uint64_t xruns() const override { return shared->xruns.load(); }
    bool deviceLost() const override { return shared->lost.load(); }

private:
    juce::String validateConfig(const StreamConfig& cfg) const {
        // Đủ hợp đồng AudioTypes 51096f83 ngay tại backend: openMulti
        // ghi đè không được bypass validate của đường mặc định.
        if (!isKnownBackend(cfg.input.backend)
            || !isKnownBackend(cfg.output.backend)
            || cfg.input.backend != kind()
            || cfg.output.backend != kind())
            return U("WASAPI backend thu/phát chưa chọn hoặc không khớp ")
                 + backendName(kind())
                 + U(" (thu=") + backendName(cfg.input.backend)
                 + U(", phát=") + backendName(cfg.output.backend)
                 + U(") — chọn lại I-O, không mở thay backend khác");
        if (cfg.inputChannelCount > 2)
            return U("WASAPI chưa chứng minh ánh xạ In3-In8, cần ASIO"
                     " (yêu cầu In1..In")
                 + juce::String(cfg.inputChannelCount) + ")";
        if (cfg.inputChannelCount < 1)
            return U("WASAPI số kênh vào không hợp lệ: ")
                 + juce::String(cfg.inputChannelCount);
        if (cfg.pairStart != 0)
            return U("WASAPI chỉ mở In1/In2, pairStart phải bằng 0");
        if (cfg.input.inputChannels == 0)
            return U("WASAPI chưa xác lập số kênh vào thật của thiết bị thu: ")
                 + cfg.input.name;
        if (cfg.input.inputChannels < 0 || cfg.input.inputChannels > 64)
            return U("WASAPI số kênh vào khai không hợp lệ: ")
                 + cfg.input.name;
        // Vòng L: cfg khai thu >2 kênh là mix >2 đã biết trước:
        // chặn ở validate thay vì đóng stream cũ rồi mới fail ở
        // mix thật lúc open (stereo conversion trộn In3-In8).
        if (cfg.input.inputChannels > 2)
            return U("WASAPI thiết bị thu khai ")
                 + juce::String(cfg.input.inputChannels)
                 + U(" kênh vào, WASAPI chỉ mở In1/In2, cần ASIO "
                     "cho kênh tuyệt đối: ")
                 + cfg.input.name;
        if (cfg.inputChannelCount > cfg.input.inputChannels)
            return U("WASAPI yêu cầu In1..In")
                 + juce::String(cfg.inputChannelCount)
                 + U(" nhưng thiết bị thu chỉ có ")
                 + juce::String(cfg.input.inputChannels)
                 + U(" kênh vào thật: ") + cfg.input.name
                 + U(" — không nhân đôi mono thành Ref giả");
        if (cfg.output.outputChannels == 0)
            return U("WASAPI chưa xác lập số kênh ra thật của thiết bị phát: ")
                 + cfg.output.name;
        if (cfg.output.outputChannels < 2
            || cfg.output.outputChannels > 64)
            return U("WASAPI thiết bị phát phải có stereo Out1/Out2 thật: ")
                 + cfg.output.name;
        // Vòng L: kênh chéo khai trong cfg cũng phải trong miền
        // thật 0..64 như validateStreamConfig AudioTypes L, kể
        // cả khi backend không dùng chiều đó để mở stream.
        if (cfg.input.outputChannels < 0
            || cfg.input.outputChannels > 64
            || cfg.output.inputChannels < 0
            || cfg.output.inputChannels > 64)
            return U("WASAPI số kênh chéo thu/phát khai không hợp lệ "
                     "(0..64) — Làm mới rồi chọn lại I-O");
        if (cfg.bufferFrames < 64 || cfg.bufferFrames > 8192
            || (cfg.bufferFrames & (cfg.bufferFrames - 1)) != 0)
            return U("WASAPI bộ đệm không hợp lệ (64..8192, lũy thừa 2): ")
                 + juce::String(cfg.bufferFrames);
        if (cfg.sampleRate != 44100 && cfg.sampleRate != 48000
            && cfg.sampleRate != 96000)
            return U("WASAPI tốc độ lấy mẫu không hỗ trợ (chỉ 44100/48000/96000): ")
                 + juce::String(cfg.sampleRate);
        if (cfg.input.id == cfg.output.id)
            return U("WASAPI thu/phát cùng một endpoint, không phải cặp vào/ra");
        // Vòng H: khớp validDeviceIdIdentity AudioTypes H — id
        // chứa khoảng trắng/ký tự điều khiển là id giả, chặn ở
        // validate thay vì qua rồi fail ở GetDevice.
        auto badEndpointId = [](const juce::String& id,
                                const char* prefix) {
            // Suffix endpoint thật sau tiền tố wasapi-in:/out:,
            // không phải phần sau dấu ":" đầu tiên ("in:...").
            auto suffix = id.startsWith(prefix)
                ? id.substring((int)juce::String(prefix).length())
                : juce::String();
            // Vòng L: listDevices chỉ phát endpoint id <=1000 ký
            // tự (validEndpointId), suffix dài hơn là cfg giả/cũ
            // không thể khớp endpoint đã liệt kê.
            return id.length() > 1024 || !id.startsWith(prefix)
                || suffix.isEmpty() || suffix.length() > 1000
                || !hasAsciiAlnum(suffix)
                || suffix.containsAnyOf(" \t\r\n")
                || hasUnicodeSpaceChar(id)
                || hasControlChar(id) || hasExtraFormatChar(id)
                || hasFullwidthChar(id)
                || hasAnyCombiningMark(id);
        };
        if (badEndpointId(cfg.input.id, "wasapi-in:"))
            return U("WASAPI id thiết bị thu không hợp lệ: ")
                 + cfg.input.id;
        if (badEndpointId(cfg.output.id, "wasapi-out:"))
            return U("WASAPI id thiết bị phát không hợp lệ: ")
                 + cfg.output.id;
        // Identity tiền tố backend khác, legacy không tiền tố
        // hoặc wasapi: suffix không phải GUID exact là identity
        // giả (vòng R siết tại backend, xem đầu file).
        auto badIdentity = [](const juce::String& identity) {
            if (identity.isEmpty()) return false;
            // Vòng M: identity thật không chứa khoảng trắng ở
            // bất kỳ vị trí nào ("wasapi:{guid}" hoặc rỗng);
            // identity legacy chứa khoảng trắng không thể khớp
            // identity thật lúc open, chặn trước khi đóng cũ.
            if (identity.length() > 1024
                || identity.containsAnyOf(" \t\r\n")
                || hasUnicodeSpaceChar(identity)
                || hasControlChar(identity)
                || hasExtraFormatChar(identity)
                || hasFullwidthChar(identity)
                || hasOrphanAnyCombiningMark(identity))
                return true;
            // Vòng I: tiền tố đã biết phải canonical chữ thường
            // (AudioTypes I), GUID toàn 0 là identity rỗng giả.
            auto lower = identity.toLowerCase();
            for (auto prefix : {"wasapi:", "winmm:", "asio:"})
                if (lower.startsWith(prefix)
                    && !identity.startsWith(prefix))
                    return true;
            if (isZeroGuidIdentity(identity)) return true;
            // Vòng R: identity không rỗng chỉ nhận GUID exact
            // wasapi:{8-4-4-4-12 hex} khác 0. Suffix không phải
            // GUID, identity legacy không tiền tố và tiền tố
            // backend khác không khớp được identity backend
            // phát ra lúc open, chặn trước khi đóng stream cũ.
            if (identity.startsWith("wasapi:"))
                return !guidSuffixUsable(identity.substring(7));
            return true;
        };
        // Vòng J/L: tên cfg thô hoặc dài hơn 256 không khớp được
        // tên endpoint đã vệ sinh kẹp 256 (fallback ngắn hơn) lúc
        // open, chặn trước khi đóng stream cũ.
        auto badName = [](const juce::String& name) {
            // Vòng M: listDevices luôn phát tên thật hoặc
            // fallback WASAPI, tên rỗng/toàn khoảng trắng là
            // cfg không thể khớp endpoint thật lúc open.
            // Vòng O: khoảng trắng đôi/dấu tổ hợp mồ côi không
            // khớp tên đã gộp/vệ sinh lúc open. Vòng P: khoảng
            // trắng đầu/cuối cũng vậy (tên đã trim khi đọc).
            return name.trim().isEmpty() || name.length() > 256
                || name.trim() != name
                || name.contains("  ")
                || hasUnicodeSpaceChar(name)
                || hasControlChar(name)
                || hasExtraFormatChar(name)
                || hasFullwidthChar(name)
                || hasOrphanAnyCombiningMark(name);
        };
        if (badName(cfg.input.name) || badName(cfg.output.name))
            return U("WASAPI tên thiết bị thu/phát không hợp lệ ")
                 + U("(ký tự điều khiển/dài bất thường) — Làm mới ")
                 + U("rồi chọn lại I-O");
        // Vòng K: note cùng chuẩn ký tự tên/id (AudioTypes K),
        // trần 1024 vì note backend sinh dài hơn tên thật.
        auto badNote = [](const juce::String& note) {
            return note.length() > 1024 || hasControlChar(note)
                || hasExtraFormatChar(note)
                || hasFullwidthChar(note)
                || hasOrphanAnyCombiningMark(note);
        };
        if (badNote(cfg.input.note) || badNote(cfg.output.note))
            return U("WASAPI ghi chú thiết bị thu/phát không hợp lệ ")
                 + U("(ký tự điều khiển/dài bất thường) — Làm mới ")
                 + U("rồi chọn lại I-O");
        // Vòng K: danh sách rate đã khai phải đúng dạng backend
        // thật ghi ra (validDeclaredRates AudioTypes K).
        if (!validDeclaredRates(cfg.input)
            || !validDeclaredRates(cfg.output))
            return U("WASAPI danh sách tốc độ lấy mẫu đã khai không ")
                 + U("hợp lệ (trùng rate/rate ngoài 44100/48000/")
                 + U("96000/dài bất thường) — Làm mới rồi chọn lại I-O");
        // Vòng J: rate đã khai phải chứa rate chọn.
        auto rateNotDeclared = [](const DeviceInfo& d, int rate) {
            return !d.sampleRates.empty()
                && std::find(d.sampleRates.begin(),
                             d.sampleRates.end(), rate)
                       == d.sampleRates.end();
        };
        if (rateNotDeclared(cfg.input, cfg.sampleRate)
            || rateNotDeclared(cfg.output, cfg.sampleRate))
            return U("WASAPI tốc độ lấy mẫu chọn ")
                 + juce::String(cfg.sampleRate)
                 + U(" Hz không nằm trong rate exact đã khai của ")
                 + U("thiết bị thu/phát — Làm mới rồi chọn lại I-O");
        if (badIdentity(cfg.input.identity)
            || badIdentity(cfg.output.identity))
            return U("WASAPI identity thu/phát không hợp lệ (tiền "
                     "tố backend khác hoặc suffix rỗng): ")
                 + cfg.input.identity + " / " + cfg.output.identity
                 + U(" — Làm mới rồi chọn lại I-O");
        if (!samePhysicalDevice(cfg.input, cfg.output))
            return U("WASAPI thu/phát khác thiết bị, khác clock "
                     "(loopback yêu cầu cùng soundcard): ")
                 + cfg.input.name + " / " + cfg.output.name;
        return {};
    }

    // Đọc GetStreamLatency một phía vào snapshot atomic (-1 =
    // chưa xác lập). keepPrevious (đọc lại sau Start, vòng G):
    // lần đọc lại lỗi/giá trị vô lý thì giữ số đã xác lập ở open,
    // không hạ xuống chưa xác lập vì một lần đọc hỏng.
    void refreshStreamLatencyLocked(bool capture, IAudioClient* client,
                                    bool keepPrevious) {
        REFERENCE_TIME streamLatency = 0;
        HRESULT latencyHr = client->GetStreamLatency(&streamLatency);
        int64_t latencyFrames = SUCCEEDED(latencyHr)
            ? streamLatencyToFrames(streamLatency, config.sampleRate)
            : -1;
        auto& slot = capture ? captureStreamLatencyFrames
                             : renderStreamLatencyFrames;
        if (latencyFrames >= 0 || !keepPrevious)
            slot.store(latencyFrames);
    }

    static bool endpointActive(IMMDevice* dev) {
        if (dev == nullptr) return false;
        DWORD state = 0;
        return SUCCEEDED(dev->GetState(&state))
            && state == DEVICE_STATE_ACTIVE;
    }

    juce::Result openLocked(const StreamConfig& cfg, AudioCallback cb,
                            AudioCallbackMulti cbMulti) {
        ComInit com;
        if (!com.usable())
            return juce::Result::fail(
                U("WASAPI open: không khởi tạo được COM, HRESULT ")
                + juce::String::toHexString((int)com.hr));
        comChangedMode.store(com.changedMode());
        closeLocked();
        config = cfg;
        callback = std::move(cb);
        callbackMulti = std::move(cbMulti);
        requestedBuffer.store(cfg.bufferFrames);
        sampleRateAtomic.store(cfg.sampleRate);
        shared->lost.store(false);
        shared->lastLostReason.store(LostNone);
        shared->lastLostHr.store(0);
        shared->captureStalled.store(false);
        captureIdentityKnown.store(false);
        renderIdentityKnown.store(false);
        captureFormatAtomic.store((int)WasapiSampleFormat::Unknown);
        renderFormatAtomic.store((int)WasapiSampleFormat::Unknown);
        captureStreamLatencyFrames.store(-1);
        renderStreamLatencyFrames.store(-1);
        captureSampleFormat = {};
        renderSampleFormat = {};
        shared->xruns.store(0);
        droppedFrames.store(0);
        underrunFrames.store(0);
        underrunEstimatedFrames.store(0);
        shared->gapPending.store(false);
        primed.store(false);
        needsReset = false;

        if (!ensureEvents()) {
            closeLocked();
            return juce::Result::fail(U("WASAPI không tạo được event"));
        }
        auto result = initEndpointLocked(cfg.input.id, true);
        if (result.failed()) { closeLocked(); return result; }
        result = initEndpointLocked(cfg.output.id, false);
        if (result.failed()) { closeLocked(); return result; }

        queue.allocate(queueCapacityFor(
            cfg.bufferFrames, captureFramesAtomic.load(),
            renderFramesAtomic.load()));
        renderScratch.assign(
            (size_t)renderFramesAtomic.load() * 2, 0.0f);

        // Identity thật hai phía cùng xác lập mà khác nhau là khác
        // soundcard/clock dù cfg khai tên giống nhau: chặn trước mở.
        if (actualCaptureIdentity.isNotEmpty()
            && actualRenderIdentity.isNotEmpty()
            && actualCaptureIdentity != actualRenderIdentity) {
            closeLocked();
            return juce::Result::fail(
                U("WASAPI identity thu/phát thật khác nhau (khác "
                  "soundcard/clock), chọn đúng một soundcard"));
        }
        result = registerNotificationLocked();
        if (result.failed()) { closeLocked(); return result; }
        if (!endpointActive(captureDevice.p)
            || !endpointActive(renderDevice.p)) {
            markLost(shared, true, LostInactive);
            closeLocked();
            return juce::Result::fail(
                U("WASAPI endpoint không còn ACTIVE khi mở"));
        }
        opened.store(true);
        return juce::Result::ok();
    }

    bool ensureEvents() {
        if (!shared->captureEvent)
            shared->captureEvent =
                CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!shared->renderEvent)
            shared->renderEvent =
                CreateEventW(nullptr, FALSE, FALSE, nullptr);
        return shared->captureEvent != nullptr
            && shared->renderEvent != nullptr;
    }

    juce::Result initEndpointLocked(const juce::String& fullId,
                                    bool capture) {
        // COM do openLocked giữ (ComInit), không init lại ở đây.
        juce::String id =
            fullId.fromFirstOccurrenceOf(":", false, false);
        ComPtr<IMMDeviceEnumerator> en;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),
                                    nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(en.put()))))
            return juce::Result::fail(
                U("Không tạo được WASAPI enumerator"));
        auto& device = capture ? captureDevice : renderDevice;
        if (FAILED(en->GetDevice(id.toWideCharPointer(), device.put())))
            return juce::Result::fail(
                U("Không thấy endpoint WASAPI (đã rút?): ") + id);
        (capture ? captureEndpointId : renderEndpointId) = id;
        // Đối chiếu endpoint thật với cfg: identity/tên lệch là cfg
        // cũ/thiết bị đã đổi, chặn trước Initialize thay vì mở nhầm.
        {
            juce::String actualName, actualIdentity;
            readDeviceProps(device.p, actualName, actualIdentity);
            if (actualName == "WASAPI")
                actualName = fallbackDeviceName(id);
            const DeviceInfo& want = capture ? config.input
                                             : config.output;
            if (want.identity.isNotEmpty()
                && actualIdentity != want.identity.toLowerCase())
                return juce::Result::fail(
                    U("WASAPI identity endpoint thật không khớp cấu hình ")
                    + U(capture ? "(thu): " : "(phát): ") + want.name
                    + U(" — Làm mới rồi chọn lại I-O"));
            if (want.name.isNotEmpty() && actualName != want.name)
                return juce::Result::fail(
                    U("WASAPI tên endpoint thật không khớp cấu hình ")
                    + U(capture ? "(thu): " : "(phát): ") + want.name
                    + U(" / ") + actualName
                    + U(" — Làm mới rồi chọn lại I-O"));
            (capture ? actualCaptureIdentity : actualRenderIdentity)
                = actualIdentity;
            (capture ? captureIdentityKnown : renderIdentityKnown)
                .store(actualIdentity.isNotEmpty());
        }
        auto& client = capture ? captureClient : renderClient;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL,
                                    nullptr, (void**)client.put())))
            return juce::Result::fail(
                U("Không kích hoạt được WASAPI client"));

        // Vòng H: kênh format capture suy từ mix thật ở dưới,
        // không từ số kênh cfg khai (cfg khai 1 trên endpoint
        // stereo mở mono là downmix In1 giả). Render luôn stereo.
        int channels = 2;
        // Mix thật: capture mix >2 kênh thì format stereo có thể bị
        // shared engine trộn In3-In8 vào In1/In2; mix ít hơn format
        // thì kênh khai là giả. Cả hai đều chặn rõ, cần ASIO/chọn lại.
        DWORD mixMask = 0;
        {
            WAVEFORMATEX* mix = nullptr;
            if (FAILED(client->GetMixFormat(&mix)) || mix == nullptr)
                return juce::Result::fail(
                    U("WASAPI không đọc được mix format ")
                    + U(capture ? "(thu)" : "(phát)"));
            int mixChannels = (int)mix->nChannels;
            // Vòng G: mask thật của endpoint (chỉ khi mix là
            // extensible đủ cbSize) để format extensible không ép
            // vị trí loa sai với endpoint mono.
            if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE
                && mix->cbSize >= 22)
                mixMask = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)
                              ->dwChannelMask;
            CoTaskMemFree(mix);
            if (capture && mixChannels > 2)
                return juce::Result::fail(
                    U("WASAPI mix capture báo ")
                    + juce::String(mixChannels)
                    + U(" kênh: format stereo có thể trộn In3-In8 "
                        "vào In1/In2, cần ASIO cho kênh tuyệt đối"));
            if (capture) {
                channels = captureFormatChannelsFor(
                    mixChannels, config.inputChannelCount);
                if (channels == 0)
                    return juce::Result::fail(
                        U("WASAPI mix capture thật chỉ có ")
                        + juce::String(mixChannels)
                        + U(" kênh, yêu cầu In1..In")
                        + juce::String(config.inputChannelCount)
                        + U(" — không nhân đôi mono thành Ref giả, "
                            "Làm mới rồi chọn lại I-O"));
                captureFormatChannels = channels;
            } else if (mixChannels < channels) {
                return juce::Result::fail(
                    U("WASAPI mix thật chỉ có ")
                    + juce::String(mixChannels)
                    + U(" kênh, ít hơn format sẽ mở ")
                    + juce::String(channels) + U(" kênh (phát)"));
            }
        }
        // Chọn format exact đầu tiên driver/engine xác nhận S_OK
        // VÀ Initialize thành công: float32 ưu tiên (không
        // quantization), rồi int32/int24/int16 conversion trong
        // backend, extensible trước plain trong cùng format
        // (plain vòng G/L cho driver exclusive từ chối
        // extensible). Closest/S_FALSE
        // bị bỏ qua: mở format đó là engine tự đổi rate/kênh, có
        // thể trộn In1/In2. Vòng G: probe S_OK mà Initialize trả
        // AUDCLNT_E_UNSUPPORTED_FORMAT thì thử candidate kế tiếp
        // bằng IAudioClient mới thay vì open fail ngay; lỗi
        // Initialize khác vẫn fail rõ. Không candidate nào mở
        // được thì lỗi rõ, không mở gần đúng.
        // Vòng H: min period exclusive của thiết bị. Buffer yêu
        // cầu dưới min period có thể bị Initialize từ chối dù
        // format exact; duration nâng lên min period, buffer thật
        // đọc lại GetBufferSize, status hiện yêu cầu/thật riêng.
        REFERENCE_TIME minPeriod = 0;
        if (exclusive) {
            REFERENCE_TIME defaultPeriod = 0;
            if (FAILED(client->GetDevicePeriod(&defaultPeriod,
                                               &minPeriod)))
                minPeriod = 0;
        }
        SampleFormatSpec chosen{};
        bool initialized = false;
        HRESULT lastUnsupportedHr = S_OK;
        for (const auto& spec : kSampleFormatCandidates) {
            auto fmt = makeWaveFormat(spec, channels,
                                      config.sampleRate, mixMask);
            WAVEFORMATEX* closest = nullptr;
            HRESULT probeHr = client->IsFormatSupported(
                exclusive ? AUDCLNT_SHAREMODE_EXCLUSIVE
                          : AUDCLNT_SHAREMODE_SHARED,
                &fmt.Format, exclusive ? nullptr : &closest);
            if (closest) CoTaskMemFree(closest);
            if (probeHr != S_OK) continue;
            // bufferFrames thật -> REFERENCE_TIME (100 ns), làm
            // tròn lên. Shared: periodicity 0, engine có thể cấp
            // buffer lớn hơn, số thật đọc lại bằng GetBufferSize.
            // Exclusive: duration = periodicity, giữ aligned-retry.
            REFERENCE_TIME duration = referenceTimeForFrames(
                config.bufferFrames, config.sampleRate);
            if (exclusive)
                duration = exclusiveDurationFor(duration, minPeriod);
            HRESULT hr = client->Initialize(
                exclusive ? AUDCLNT_SHAREMODE_EXCLUSIVE
                          : AUDCLNT_SHAREMODE_SHARED,
                AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration,
                exclusive ? duration : 0, &fmt.Format, nullptr);
            if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED && exclusive) {
                UINT32 aligned = 0;
                if (SUCCEEDED(client->GetBufferSize(&aligned))
                    && validBufferFrames(aligned,
                                         config.sampleRate)) {
                    duration = referenceTimeForFrames(
                        (int64_t)aligned, config.sampleRate);
                    client.reset();
                    if (FAILED(device->Activate(
                            __uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                            (void**)client.put())))
                        return juce::Result::fail(
                            U("WASAPI kích hoạt lại sau aligned lỗi"));
                    hr = client->Initialize(
                        AUDCLNT_SHAREMODE_EXCLUSIVE,
                        AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration,
                        duration, &fmt.Format, nullptr);
                }
            }
            if (SUCCEEDED(hr)) {
                chosen = spec;
                initialized = true;
                break;
            }
            if (hr != AUDCLNT_E_UNSUPPORTED_FORMAT)
                return juce::Result::fail(
                    U("WASAPI Initialize lỗi HRESULT ")
                    + juce::String::toHexString((int)hr)
                    + U(", buffer yêu cầu ")
                    + juce::String(config.bufferFrames) + U(" frame ")
                    + U(capture ? "(thu)" : "(phát)"));
            // Candidate này probe qua nhưng Initialize bị từ chối:
            // client đã Initialize lỗi không dùng lại, kích hoạt
            // client mới cho candidate kế tiếp.
            lastUnsupportedHr = hr;
            client.reset();
            if (FAILED(device->Activate(__uuidof(IAudioClient),
                                        CLSCTX_ALL, nullptr,
                                        (void**)client.put())))
                return juce::Result::fail(
                    U("WASAPI kích hoạt lại để thử format exact kế tiếp lỗi"));
        }
        if (!initialized)
            return juce::Result::fail(
                U("WASAPI không hỗ trợ format exact "
                  "float32/int32/int24/int16 ")
                + juce::String(channels) + U(" kênh ")
                + juce::String(config.sampleRate)
                + U(" Hz ở chế độ ")
                + U(exclusive ? "Exclusive" : "Shared")
                + U(capture ? " (thu)" : " (phát)")
                + (lastUnsupportedHr != S_OK
                       ? U(" (Initialize từ chối format đã probe, "
                           "HRESULT ")
                             + juce::String::toHexString(
                                   (int)lastUnsupportedHr)
                             + U(")")
                       : juce::String())
                + U(" — không mở gần đúng để engine tự đổi "
                    "rate/kênh"));
        // Chỉ công bố format vào status sau Initialize thành công.
        (capture ? captureSampleFormat : renderSampleFormat) = chosen;
        (capture ? captureFormatAtomic : renderFormatAtomic)
            .store(encodeFormatCode(chosen));

        HANDLE event = capture ? shared->captureEvent
                               : shared->renderEvent;
        if (FAILED(client->SetEventHandle(event)))
            return juce::Result::fail(U("WASAPI SetEventHandle lỗi"));
        UINT32 frames = 0;
        if (FAILED(client->GetBufferSize(&frames))
            || !validBufferFrames(frames, config.sampleRate))
            return juce::Result::fail(
                U("WASAPI GetBufferSize lỗi hoặc buffer vô lý: ")
                + juce::String((int64_t)frames) + U(" frame"));
        (capture ? captureFramesAtomic : renderFramesAtomic)
            .store(frames);
        // Stream latency driver/engine báo sau Initialize. Không
        // đọc được/giá trị vô lý thì ghi chưa xác lập, không làm
        // open fail: latencyFrames() khi đó dùng buffer thật.
        refreshStreamLatencyLocked(capture, client.p, false);
        if (capture) {
            if (FAILED(client->GetService(
                    IID_PPV_ARGS(captureService.put()))))
                return juce::Result::fail(
                    U("WASAPI capture service lỗi"));
        } else {
            if (FAILED(client->GetService(
                    IID_PPV_ARGS(renderService.put()))))
                return juce::Result::fail(
                    U("WASAPI render service lỗi"));
        }
        return juce::Result::ok();
    }

    juce::Result registerNotificationLocked() {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),
                                    nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(notifyEnumerator.put()))))
            return juce::Result::fail(
                U("WASAPI không tạo được enumerator cho notification"));
        auto* client = new DeviceNotificationClient(
            shared, captureEndpointId, renderEndpointId,
            currentGeneration(shared));
        HRESULT hr = notifyEnumerator->RegisterEndpointNotificationCallback(
            client);
        if (FAILED(hr)) {
            client->Release();
            notifyEnumerator.reset();
            return juce::Result::fail(
                U("WASAPI đăng ký IMMNotificationClient lỗi HRESULT ")
                + juce::String::toHexString((int)hr)
                + U(", không mở khi chưa theo dõi được rút thiết bị"));
        }
        notifyClient = client; // giữ ref tạo ban đầu tới close
        return juce::Result::ok();
    }

    void unregisterNotificationLocked() {
        if (notifyClient != nullptr) {
            notifyClient->deactivate();
            if (notifyEnumerator)
                notifyEnumerator
                    ->UnregisterEndpointNotificationCallback(notifyClient);
            notifyClient->Release();
            notifyClient = nullptr;
        }
        notifyEnumerator.reset();
    }

    // W1: IAudioClient::Reset flush toàn bộ dữ liệu đang chờ trong
    // buffer và reset vị trí stream; tài liệu Microsoft yêu cầu
    // stream đã Stop trước khi Reset. Gọi cả capture lẫn render kể
    // cả khi một phía lỗi, trả HRESULT lỗi đầu tiên gặp.
    HRESULT resetClientsLocked() {
        HRESULT firstFailure = S_OK;
        if (captureClient) {
            HRESULT hr = captureClient->Reset();
            if (FAILED(hr) && SUCCEEDED(firstFailure))
                firstFailure = hr;
        }
        if (renderClient) {
            HRESULT hr = renderClient->Reset();
            if (FAILED(hr) && SUCCEEDED(firstFailure))
                firstFailure = hr;
        }
        return firstFailure;
    }

    juce::Result prefillSilenceLocked() {
        UINT32 renderFrames = renderFramesAtomic.load();
        UINT32 padding = 0;
        HRESULT hr = renderClient->GetCurrentPadding(&padding);
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI GetCurrentPadding trước Start lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        // W1: start() đã Reset trước prefill nên padding phải bằng
        // 0. Còn padding nghĩa là buffer vẫn giữ dữ liệu không rõ
        // nguồn (mẫu cũ/silence cũ) — từ chối start thay vì để dữ
        // liệu đó phát trước mẫu mới, cả shared lẫn exclusive.
        if (padding > 0)
            return juce::Result::fail(
                U("WASAPI render buffer còn ")
                + juce::String((int)padding)
                + U(" frame sau Reset, đóng rồi mở lại để buffer sạch"));
        UINT32 available = renderFrames;
        BYTE* dst = nullptr;
        hr = renderService->GetBuffer(available, &dst);
        if (SUCCEEDED(hr) && dst == nullptr) hr = E_POINTER;
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI prefill GetBuffer lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        hr = renderService->ReleaseBuffer(
            available, AUDCLNT_BUFFERFLAGS_SILENT);
        if (FAILED(hr))
            return juce::Result::fail(
                U("WASAPI prefill ReleaseBuffer lỗi HRESULT ")
                + juce::String::toHexString((int)hr));
        return juce::Result::ok();
    }

    void joinThreadsLocked() {
        // Không join chính thread đang gọi (stop/close không được gọi
        // từ callback; guard này chỉ tránh deadlock tự join).
        auto self = std::this_thread::get_id();
        if (captureThread.joinable()
            && captureThread.get_id() != self)
            captureThread.join();
        if (renderThread.joinable()
            && renderThread.get_id() != self)
            renderThread.join();
    }

    void stopLocked() {
        shared->running.store(false);
        shared->wakeBoth();
        joinThreadsLocked();
        if (streamStarted.load()) {
            if (captureClient) captureClient->Stop();
            if (renderClient) renderClient->Stop();
            streamStarted.store(false);
            // W1: flush buffer ngay sau Stop. stop() không trả lỗi
            // được nên nếu Reset ở đây lỗi thì giữ needsReset để
            // start() Reset lại và kiểm HRESULT thật trước khi
            // phát mẫu mới.
            needsReset = FAILED(resetClientsLocked());
        }
        if (shared->captureEvent) ResetEvent(shared->captureEvent);
        if (shared->renderEvent) ResetEvent(shared->renderEvent);
        // Frame cũ trong queue không thuộc lượt chạy sau: xóa để
        // latency/status sau stop không báo queue stale.
        queue.reset();
        primed.store(false);
        shared->captureStalled.store(false);
    }

    void closeLocked() {
        stopLocked();
        // W2: bump trước unregister/deactivate. Callback cũ đến sau
        // điểm này (kể cả sau khi open lại cùng endpoint) mang
        // generation cũ và bị markLostIfGeneration từ chối.
        bumpGeneration(shared);
        unregisterNotificationLocked();
        captureService.reset();
        renderService.reset();
        captureClient.reset();
        renderClient.reset();
        captureDevice.reset();
        renderDevice.reset();
        captureEndpointId = {};
        renderEndpointId = {};
        callback = nullptr;
        callbackMulti = nullptr;
        opened.store(false);
        // Hợp đồng Backends vòng E: xruns/deviceLost chỉ thiết bị
        // hiện tại. Sau close không còn thiết bị hiện tại nên xóa
        // lost/counter cũ; lý do lỗi gần nhất giữ trong status.
        shared->lost.store(false);
        shared->xruns.store(0);
        droppedFrames.store(0);
        underrunFrames.store(0);
        underrunEstimatedFrames.store(0);
        shared->gapPending.store(false);
        shared->captureStalled.store(false);
        captureIdentityKnown.store(false);
        renderIdentityKnown.store(false);
        captureFormatAtomic.store((int)WasapiSampleFormat::Unknown);
        renderFormatAtomic.store((int)WasapiSampleFormat::Unknown);
        captureStreamLatencyFrames.store(-1);
        renderStreamLatencyFrames.store(-1);
        captureSampleFormat = {};
        renderSampleFormat = {};
        renderScratch.clear();
        actualCaptureIdentity = {};
        actualRenderIdentity = {};
        captureFramesAtomic.store(0);
        renderFramesAtomic.store(0);
        queue.reset();
        // Event không đóng ở đây: shared state giữ tới khi backend và
        // mọi callback notification đến muộn cùng thả shared_ptr.
    }

    void captureLoop() {
        // CI277: loi thread audio (cap phat/COM/callback) thanh
        // markLost dung an toan, khong terminate tien trinh.
        try { captureLoopInner(); }
        catch (...) { markLost(shared, true, LostThread); }
    }
    void captureLoopInner() {
        ComInit com;
        if (!com.usable()) {
            markLost(shared, true, LostCom, com.hr);
            return;
        }
        DWORD taskIndex = 0;
        HANDLE task =
            AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        std::vector<float> outL(8192), outR(8192), zeroR(8192, 0.0f);
        std::vector<float> insBuf[2];
        for (auto& b : insBuf) b.assign(8192, 0.0f);
        const int nCh = config.inputChannelCount; // 1..2, đã chặn ở open
        const int stride = captureFormatChannels; // format thật 1..2
        const SampleFormatSpec sampleSpec = captureSampleFormat;
        const int bytes = sampleBytes(sampleSpec);
        auto lastPacket = std::chrono::steady_clock::now();
        bool stallEpisode = false;

        while (shared->running.load() && !shared->lost.load()) {
            bool didWork = false;
            while (shared->running.load() && !shared->lost.load()) {
                UINT32 packet = 0;
                HRESULT hr = captureService->GetNextPacketSize(&packet);
                if (FAILED(hr)) {
                    markLost(shared, true, LostCapture, hr);
                    break;
                }
                if (packet == 0) break;
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                UINT64 pos = 0;
                hr = captureService->GetBuffer(&data, &frames, &flags,
                                               &pos, nullptr);
                if (FAILED(hr)) {
                    markLost(shared, true, LostCapture, hr);
                    break;
                }
                didWork = true;
                if (frames > 0) {
                    lastPacket = std::chrono::steady_clock::now();
                    stallEpisode = false;
                    shared->captureStalled.store(false);
                }
                bool silent =
                    (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                bool discontinuity =
                    (flags & (AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY
                              | AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR))
                    != 0;
                const BYTE* src = data;
                // Packet lớn chia chunk <=8192, không bỏ cả packet.
                for (UINT32 offset = 0;
                     offset < frames && shared->running.load();
                     offset += 8192) {
                    UINT32 chunk =
                        std::min<UINT32>(8192, frames - offset);
                    for (int c = 0; c < nCh; ++c)
                        std::fill(insBuf[c].begin(),
                                  insBuf[c].begin() + chunk, 0.0f);
                    std::fill(outL.begin(), outL.begin() + chunk, 0.0f);
                    std::fill(outR.begin(), outR.begin() + chunk, 0.0f);
                    if (!silent && src != nullptr) {
                        // Decode theo format exact đã mở, stride
                        // kênh thật: In1 chỉ lấy kênh 1, không
                        // downmix, int24 đóng gói lệch 3 byte.
                        for (UINT32 i = 0; i < chunk; ++i)
                            for (int c = 0; c < nCh; ++c)
                                insBuf[c][i] = sanitizeSample(
                                    decodeSample(
                                        src + ((size_t)(offset + i)
                                                   * (size_t)stride
                                               + (size_t)c)
                                                  * (size_t)bytes,
                                        sampleSpec));
                    } else if (!silent && src == nullptr
                               && chunk > 0) {
                        // Packet có frame mà không có data và không
                        // cờ SILENT: mất mẫu thật, đếm xrun+gap.
                        discontinuity = true;
                        shared->xruns.fetch_add(1);
                    }
                    bool gap = discontinuity
                        || shared->gapPending.exchange(false);
                    discontinuity = false; // chỉ chunk đầu của packet
                    double ts = config.sampleRate > 0
                        ? (double)processedFrames
                              / (double)config.sampleRate
                        : 0.0;
                    try {
                        if (callbackMulti) {
                            const float* ptrs[2] = {insBuf[0].data(),
                                                    insBuf[1].data()};
                            callbackMulti(ptrs, nCh, outL.data(),
                                          outR.data(), (int)chunk,
                                          ts, gap);
                        } else if (callback) {
                            callback(insBuf[0].data(),
                                     nCh > 1 ? insBuf[1].data()
                                             : zeroR.data(),
                                     outL.data(), outR.data(),
                                     (int)chunk, ts, nCh, gap);
                        }
                    } catch (...) {
                        // CI277: callback loi khong thoat khoi
                        // thread capture, khong bo ReleaseBuffer
                        // o duoi: markLost dung an toan, bao ro.
                        markLost(shared, true, LostCallback);
                        std::fill(outL.begin(),
                                  outL.begin() + chunk, 0.0f);
                        std::fill(outR.begin(),
                                  outR.begin() + chunk, 0.0f);
                    }
                    processedFrames += chunk;
                    for (UINT32 i = 0; i < chunk; ++i) {
                        outL[i] = limitSample(outL[i]);
                        outR[i] = limitSample(outR[i]);
                    }
                    uint32_t dropped =
                        queue.push(outL.data(), outR.data(), chunk);
                    primed.store(true);
                    if (dropped > 0) {
                        // Queue đầy: phần đuôi block bị bỏ nhưng đếm
                        // rõ + gap cho block kế, không im lặng.
                        droppedFrames.fetch_add(dropped);
                        shared->xruns.fetch_add(1);
                        shared->gapPending.store(true);
                    }
                }
                hr = captureService->ReleaseBuffer(frames);
                if (FAILED(hr)) {
                    shared->xruns.fetch_add(1);
                    shared->gapPending.store(true);
                }
            }
            if (!didWork && shared->running.load()) {
                // Stall: >1 s không packet (kể cả chưa packet đầu
                // tiên, vòng I) là mất mẫu thật dù endpoint chưa
                // báo removed. Đếm xrun+gap
                // một lần mỗi đợt, status hiện stall; packet trở
                // lại thì xóa cờ. Không markLost vì có thể hồi.
                if (!stallEpisode
                    && captureStallDue(
                           std::chrono::duration_cast<
                               std::chrono::milliseconds>(
                               std::chrono::steady_clock::now()
                               - lastPacket)
                               .count())) {
                    stallEpisode = true;
                    shared->captureStalled.store(true);
                    shared->xruns.fetch_add(1);
                    shared->gapPending.store(true);
                }
                if (shared->captureEvent)
                    WaitForSingleObject(shared->captureEvent, 100);
            }
        }
        if (task) AvRevertMmThreadCharacteristics(task);
    }

    // Ghi một block render từ queue; phần thiếu đệm silence và đếm
    // underrun/gap nếu stream đã primed (silence khởi động không đếm).
    bool writeRenderBlock(uint32_t want, uint32_t& copiedOut) {
        BYTE* dstBytes = nullptr;
        HRESULT hr = renderService->GetBuffer(want, &dstBytes);
        if (SUCCEEDED(hr) && dstBytes == nullptr) hr = E_POINTER;
        if (FAILED(hr)) {
            markLost(shared, true, LostRender, hr);
            return false;
        }
        // Encode float queue sang format exact đã mở qua scratch
        // (chỉ render thread chạm; cấp sẵn ở open, chỉ lớn thêm
        // nếu driver cấp block lớn hơn buffer đã báo).
        if (renderScratch.size() < (size_t)want * 2)
            renderScratch.assign((size_t)want * 2, 0.0f);
        uint32_t copied =
            queue.popInterleaved(renderScratch.data(), want);
        const SampleFormatSpec sampleSpec = renderSampleFormat;
        const int bytes = sampleBytes(sampleSpec);
        for (uint32_t i = 0; i < copied; ++i)
            for (int c = 0; c < 2; ++c)
                encodeSample(
                    dstBytes + ((size_t)i * 2 + (size_t)c)
                                   * (size_t)bytes,
                    renderScratch[(size_t)i * 2 + (size_t)c],
                    sampleSpec);
        if (copied < want) {
            std::memset(dstBytes + (size_t)copied * 2 * (size_t)bytes,
                        0,
                        (size_t)(want - copied) * 2 * (size_t)bytes);
            if (primed.load()) {
                underrunFrames.fetch_add(want - copied);
                shared->xruns.fetch_add(1);
                shared->gapPending.store(true);
            }
        }
        hr = renderService->ReleaseBuffer(
            want, copied == 0 ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
        if (FAILED(hr)) {
            markLost(shared, true, LostRender, hr);
            return false;
        }
        copiedOut = copied;
        return true;
    }

    void renderLoop() {
        try { renderLoopInner(); }
        catch (...) { markLost(shared, true, LostThread); }
    }
    void renderLoopInner() {
        ComInit com;
        if (!com.usable()) {
            markLost(shared, true, LostCom, com.hr);
            return;
        }
        DWORD taskIndex = 0;
        HANDLE task =
            AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        const UINT32 renderFrames = renderFramesAtomic.load();
        bool underrunEpisode = false;
        // W4: mốc bắt đầu đợt đói shared để ước tính frame silence
        // engine tự đệm (thời gian đói x sampleRate). Chỉ render
        // thread chạm hai biến này.
        std::chrono::steady_clock::time_point underrunStart{};
        auto finishUnderrunEpisode = [&] {
            if (!underrunEpisode) return;
            underrunEpisode = false;
            if (config.sampleRate <= 0) return;
            double seconds =
                std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - underrunStart)
                    .count();
            if (seconds <= 0.0) return;
            uint64_t estimated = (uint64_t)std::llround(
                seconds * (double)config.sampleRate);
            if (estimated > 0)
                underrunEstimatedFrames.fetch_add(estimated);
        };

        while (shared->running.load() && !shared->lost.load()) {
            if (exclusive) {
                // Exclusive event-driven: chờ renderEvent báo buffer
                // sẵn sàng, rồi ghi trọn buffer. Queue rỗng vẫn phải
                // ghi (silence có đếm underrun nếu đã primed), nếu
                // không stream exclusive sẽ không báo event tiếp.
                DWORD wait =
                    WaitForSingleObject(shared->renderEvent, 100);
                if (!shared->running.load() || shared->lost.load())
                    break;
                if (wait != WAIT_OBJECT_0) continue;
                UINT32 padding = 0;
                HRESULT hr =
                    renderClient->GetCurrentPadding(&padding);
                if (FAILED(hr)) {
                    markLost(shared, true, LostRender, hr);
                    break;
                }
                if (padding > 0) continue; // event sớm, chờ buffer trống
                for (int i = 0; i < 3 && shared->running.load()
                                && queue.occupancy() < renderFrames;
                     ++i)
                    Sleep(1); // chờ ngắn capture bồi đủ trọn buffer
                uint32_t copied = 0;
                if (!writeRenderBlock(renderFrames, copied)) break;
                continue;
            }

            // Shared: ghi phần trống hiện có, chờ renderEvent khi
            // buffer đầy hoặc queue trống, không phụ thuộc packet
            // capture.
            UINT32 padding = 0;
            HRESULT hr = renderClient->GetCurrentPadding(&padding);
            if (FAILED(hr)) {
                markLost(shared, true, LostRender, hr);
                break;
            }
            UINT32 available =
                padding < renderFrames ? renderFrames - padding : 0;
            if (available == 0) {
                WaitForSingleObject(shared->renderEvent, 100);
                continue;
            }
            uint32_t queued = queue.occupancy();
            if (queued == 0) {
                if (primed.load() && padding == 0
                    && !underrunEpisode) {
                    // Buffer phát đã cạn mà queue trống: underrun
                    // thật, đếm xrun + gap và ghi mốc bắt đầu đói.
                    // Không tự chèn silence vào dòng mẫu ở shared
                    // (engine tự đệm khi cạn); frame silence ước
                    // tính cộng khi đợt đói kết thúc (W4).
                    shared->xruns.fetch_add(1);
                    shared->gapPending.store(true);
                    underrunEpisode = true;
                    underrunStart =
                        std::chrono::steady_clock::now();
                }
                WaitForSingleObject(shared->renderEvent, 2);
                continue;
            }
            // Queue có mẫu trở lại: đợt đói kết thúc tại đây, cộng
            // frame silence ước tính trước khi ghi block mới.
            finishUnderrunEpisode();
            uint32_t want =
                std::min<uint32_t>(available, queued);
            uint32_t copied = 0;
            if (!writeRenderBlock(want, copied)) break;
        }
        // Stop/lost giữa đợt đói: vẫn cộng phần ước tính đã trôi qua
        // để status sau stop không báo 0 frame cho đợt đói dài.
        finishUnderrunEpisode();
        if (task) AvRevertMmThreadCharacteristics(task);
    }

    bool exclusive;
    std::shared_ptr<WasapiShared> shared;
    std::mutex lifecycle;
    StreamConfig config;
    AudioCallback callback;
    AudioCallbackMulti callbackMulti;
    std::thread captureThread, renderThread;
    StereoSpscQueue queue;
    std::atomic<bool> opened{false};
    std::atomic<bool> streamStarted{false};
    std::atomic<bool> primed{false};
    std::atomic<bool> comChangedMode{false};
    std::atomic<bool> captureIdentityKnown{false};
    std::atomic<bool> renderIdentityKnown{false};
    int captureFormatChannels = 2; // chỉ lifecycle/capture thread đọc
    // Format exact đã mở: lifecycle ghi ở open trước khi thread
    // chạy, capture/render thread đọc bản sao cục bộ; mã snapshot
    // một atomic (enum+extensible) cho status() đọc từ thread bất
    // kỳ. Stream latency một atomic mỗi phía, -1 = chưa xác lập.
    SampleFormatSpec captureSampleFormat{};
    SampleFormatSpec renderSampleFormat{};
    std::atomic<int> captureFormatAtomic{
        (int)WasapiSampleFormat::Unknown};
    std::atomic<int> renderFormatAtomic{
        (int)WasapiSampleFormat::Unknown};
    std::atomic<int64_t> captureStreamLatencyFrames{-1};
    std::atomic<int64_t> renderStreamLatencyFrames{-1};
    std::vector<float> renderScratch; // chỉ render thread chạm
    juce::String actualCaptureIdentity, actualRenderIdentity;
    std::atomic<uint32_t> captureFramesAtomic{0};
    std::atomic<uint32_t> renderFramesAtomic{0};
    std::atomic<int> requestedBuffer{0};
    std::atomic<int> sampleRateAtomic{0};
    std::atomic<uint64_t> droppedFrames{0};
    std::atomic<uint64_t> underrunFrames{0}; // exclusive: frame đã chèn
    // W4 shared: frame silence engine tự đệm, ước tính theo thời
    // gian đói x sampleRate, tách riêng khỏi số đếm đúng ở trên.
    std::atomic<uint64_t> underrunEstimatedFrames{0};
    uint64_t processedFrames = 0; // chỉ capture thread ghi, reset ở start
    bool needsReset = false; // W1: chỉ lifecycle thread chạm
    juce::String captureEndpointId, renderEndpointId;
    ComPtr<IMMDevice> captureDevice, renderDevice;
    ComPtr<IAudioClient> captureClient, renderClient;
    ComPtr<IAudioCaptureClient> captureService;
    ComPtr<IAudioRenderClient> renderService;
    ComPtr<IMMDeviceEnumerator> notifyEnumerator;
    DeviceNotificationClient* notifyClient = nullptr;
};

std::unique_ptr<IAudioBackend> makeWasapiBackend(bool ex) {
    return std::make_unique<WasapiBackend>(ex);
}
} // namespace mn
#else
namespace mn {
std::unique_ptr<IAudioBackend> makeWasapiBackend(bool) {
    return nullptr;
}
} // namespace mn
#endif
