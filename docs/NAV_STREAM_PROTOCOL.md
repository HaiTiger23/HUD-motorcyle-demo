# HUD map stream v1

Giao thức riêng cho app HUD Connect, không tương thích trực tiếp với IPA MOTO GPS.
ESP cung cấp service `ee43a100-1b32-4d0f-9ab8-2248b0a01000`.
RX `ee43a101-1b32-4d0f-9ab8-2248b0a01000` có Write/Write Without Response,
write yêu cầu mã hóa. ACK `ee43a102-1b32-4d0f-9ab8-2248b0a01000` có Notify/Read;
read yêu cầu mã hóa. Firmware chỉ xử lý/gửi ACK khi kết nối đã mã hóa.

Kênh tốc độ `ee43a104-1b32-4d0f-9ab8-2248b0a01000` có encrypted Write/Write NR:
hai byte UInt16 little endian đơn vị 0,1 km/h, giá trị 0..3000 hoặc 65535=không
có dữ liệu. Tách kênh để không làm rối trạng thái fragment/ACK ảnh. Board bỏ
dữ liệu tốc độ cũ quá 5 giây; app có thể bỏ qua một mẫu khi BLE back-pressure.

Tóm tắt chuyến trên kênh info `ee43a106-1b32-4d0f-9ab8-2248b0a01000` dùng
`[1, remaining_m:u32LE, turn_m:u32LE, eta_minute:u16LE, maneuver:u8, instruction:UTF-8]`.
Khi có lượt rẽ thứ hai hoặc đang chạy thử, app thêm
`[NUL, flags:u8, next_maneuver:u8, gap_m:u16LE]` sau chuỗi chỉ dẫn. Bit 0 của
`flags` đánh dấu chạy thử. `next_maneuver=255` nghĩa là chưa có lượt rẽ thứ
hai. `gap_m` tính từ lượt rẽ thứ nhất. Firmware cũ dừng đọc chữ ở NUL, còn
firmware mới vẫn nhận gói chuyến đi có chuỗi kết thúc theo chiều dài gói.

Giữ nguyên quảng bá ANCS/AMS. App tìm `HUD iPhone` khi mở lần đầu ở foreground,
sau đó lưu UUID CoreBluetooth để kết nối lại, không dựa vào quét mọi thiết bị nền.

Mỗi GATT write chứa một packet. Số nguyên là unsigned 32-bit little endian.

| Op | Payload | GATT mode |
| --- | --- | --- |
| 1 | frame_id, total_bytes, CRC32 | With Response |
| 2 | frame_id, offset, JPEG bytes | Without Response; tuân canSendWriteWithoutResponse |
| 3 | frame_id | With Response; chờ ACK |
| 5 | một byte: 0=tuyến HUD, 1=nền GPS kèm thông báo Google | With Response; trước packet 1 |
| 7 | frame_id:u32LE, speed:u16LE (0,1 px/s), flags:u8, margin:u8, previous_frame:u32LE, advance:i16LE | With Response; trước packet 1 của khung cuộn |
| 4 | không có payload | Dừng/xóa bản đồ |

CRC32 là chuẩn IEEE, polynomial đảo `0xedb88320`, init/final XOR `0xffffffff`.
Golden vector `123456789` cho `0xcbf43926`, được kiểm tra cả Swift và C++.
Packet <= min(maximumWriteValueLength, 244); payload data tối đa packet_size−9.
Ảnh baseline JPEG mặc định 320×240, precision 8 bit, 1 hoặc 3 thành phần; tối đa 48 KiB.
Khung có op 7 cùng frame_id dùng JPEG rộng 320 px, cao 240 + 2 × margin px.
Lề 12–64 px ở trên và dưới tùy tốc độ và độ phủ của ảnh Apple Maps. Bit 0 của
flags chọn mũi tên thay cho chấm và bit 1 đánh dấu nền sáng. HUD vẽ dấu xe cố
định và dịch ảnh tối đa đến mép lề hoặc 1,2 giây từ khi nhận op 7. Khi
previous_frame khớp ảnh đang hiển thị, advance cho biết tâm ảnh cũ nằm thấp
hơn tâm ảnh mới bao nhiêu pixel. HUD dùng độ lệch đó để giữ vị trí đường trên
màn hình khi đổi JPEG và điều chỉnh dần theo tốc độ mới. previous_frame = 0
bỏ qua bước căn chỉnh. Firmware vẫn nhận op 7 dài 8 byte kèm JPEG 344×264
từ app cũ. App dùng lề thay đổi cần firmware mới.
Không nhận ảnh quá kích thước hay Progressive JPEG. Nhận theo offset liên tục,
không có đường giải mã ảnh khi thiếu fragment, sai CRC hoặc sai kích thước.

ACK gồm `[status:u8, frame_id:u32]`, status 0 khi ảnh được nhận/kiểm tra và chờ
LVGL, 1 khi bị từ chối. ACK không chứng minh ảnh đã được render hoàn tất.

Kênh ACK còn gửi điều khiển bản đồ (Notify, chỉ peer đã mã hóa), đúng 10 byte:
`[0x80, command:u8, displayed_frame:u32LE, dx:i16LE, dy:i16LE]`.
Command 1=zoom in, 2=zoom out, 3=bám GPS, 4=kéo, 5=xem tự do.
Chỉ command 4 có dx/dy khác 0, giới hạn ±300/±200 pixel. ID lấy từ khung UI đã
nhận, không phải khung đang truyền dở. App giữ 6 ngữ cảnh snapshot gần nhất,
bỏ điều khiển có ID không còn trong cache hoặc khi không dẫn đường. Phép đảo
chiếu kéo dùng chính snapshot của ID đó, bao gồm hướng camera. Không thay tọa
độ GPS thật hay nguồn tính tiến độ/tốc độ. Zoom giới hạn khoảng camera 180–5000 m.
Packet này tách biệt ACK ảnh 5 byte; app cũ có thể bỏ qua mà không đổi GATT.
Khi camera đổi, callback nền cũ bị hủy và không gửi nền chưa đúng camera.

Hai bộ đệm JPEG nằm trong PSRAM. UI chỉ nhận ảnh hoàn chỉnh, đổi bộ đệm và xóa
cache ảnh LVGL ở main thread; BLE callback không gọi LVGL. Không nhận ảnh mới
khi ảnh hoàn chỉnh trước đó còn chờ main loop lấy.

Disconnect/reset phiên hủy dữ liệu dở dang và yêu cầu UI xóa ảnh. Op 4 xóa ngay;
không có ảnh mới sau 15 giây thì UI cảnh báo dữ liệu cũ. App timeout 12 giây
sẽ hủy kết nối để xóa hàng đợi ATT trước khi thử lại, không nối fragment cũ
vào khung mới. Chỉ hỗ trợ một điện thoại đồng thời như ANCS hiện tại.

Native checks: `test/nav_protocol_test.cpp` (ASan/UBSan); Swift checks trong
`ios/Core/Checks/main.swift`. Chúng kiểm tra frame/CRC/giới hạn, không chứng minh
toàn bộ JPEG decoder, BLE radio, bản đồ MapKit hay navigation hoạt động trên máy thật.

## Ứng dụng trên HUD

Bộ giải mã: `lib/app_protocol`; phía iPhone: `HUDAppWire` trong `ios/Core`. Không đổi GATT,
nên app hoặc firmware cũ chỉ bỏ qua các gói này.

iPhone → HUD, characteristic `ee43a106` (số nhiều byte là little-endian, chữ UTF-8 không có NUL):

| Gói | Nội dung |
| --- | --- |
| `0x20` thời tiết | `count:u8 (1-24), phút từ đầu giờ đầu tiên:u16, giờ đầu tiên:u8, count × (độ C:i8, mưa %:u8, kiểu:u8), địa điểm`. Kiểu 0-5: quang, ít mây, mây, sương mù, mưa, dông; bit 7 là ban đêm |
| `0x21` lời nhắc | `token, index, count (0-12), cờ (1 có giờ, 2 đã xong), id:u32, hạn:u32 (Unix, 0 là không có), tên` |
| `0x22` danh sách YouTube | `token, index, count (0-12), tên` |
| `0x23` trạng thái | `chủ đề, giá trị, chữ` |

`count = 0` nghĩa là danh sách rỗng; token mới thay toàn bộ danh sách.

HUD → iPhone, Notify trên `ee43a102`, đúng 8 byte: `[0x81, chủ đề, lệnh, phụ, giá trị:u32]`.

| Chủ đề | Lệnh |
| --- | --- |
| 1 Tìm iPhone | 0 dừng, 1 đổ chuông |
| 2 Máy ảnh | 0 đóng, 1 mở (lặp mỗi 4 giây để giữ), 2 chụp (phụ = số giây chờ), 3 đổi camera |
| 3 Lời nhắc | 0 xin danh sách, 1 đánh dấu xong (giá trị = id) |
| 5 YouTube | 0 xin danh sách đã lưu, 1 phát (phụ = vị trí, giá trị = token), 2 phát/dừng, 3 bài sau, 4 bài trước |
| 6 Thời tiết | 0 xin dự báo |

Trạng thái YouTube: 0 đã đóng, 1 đang phát, 2 thông báo, 3 tạm dừng, 4 lỗi tìm hoặc phát.
Trạng thái máy ảnh: 1 đang chạy, 2 đã lưu ảnh, 3 lỗi. Lời nhắc: 1 đọc được, 2 chưa được cấp quyền.

Hình máy ảnh dùng đường truyền ảnh bản đồ: gửi op `[8]` (With Response), rồi một JPEG 320×240
bằng packet 1-3; HUD trả ACK như khung bản đồ. Tìm YouTube bằng giọng nói dùng kênh giọng nói
với mục đích 2 trong gói `0xA0`.
