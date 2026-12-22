# HUD Connect

HUD cho xe máy dùng màn hình **ESP32-S3 2,8 inch** và app **HUD Connect** trên
iPhone. iPhone tính tuyến bằng Apple Maps, gửi bản đồ và chỉ dẫn sang HUD qua
Bluetooth. HUD cũng hiển thị đồng hồ, thông báo và điều khiển nhạc.

![Trang tìm điểm đến trên HUD với giao diện sáng, tối và lịch sử điểm đến](output/destination-ui/map-home-sheet.png)

## Tính năng

| Trên HUD | Cách dùng |
| --- | --- |
| **Bản đồ** | Chọn điểm đến trên iPhone hoặc giữ nút mic ở trang Bản đồ để tìm bằng giọng nói. Trang này cũng có danh sách điểm đến gần đây. |
| **Chỉ đường** | Bản đồ 320×240, mũi tên vị trí màu cam, khoảng cách đến lượt rẽ, tên đường, thời gian đến và tốc độ GPS. HUD hiện thêm lượt rẽ kế tiếp khi hai lượt đủ gần. |
| **Chạy thử tuyến** | Từ màn xem tuyến trên iPhone, bấm **Chạy thử trên HUD** rồi chọn tốc độ **1×, 2× hoặc 4×**. Có thể thử tại bàn mà không cần di chuyển. |
| **Đồng hồ** | Giờ đồng bộ từ iPhone, lịch âm Việt Nam, mặt **Đi xe**, **iPhone**, **Infograph** và ảnh nền tùy chọn. |
| **Thông báo và nhạc** | Đọc thông báo iPhone qua ANCS, lọc theo app và điều khiển phát nhạc qua AMS. Các nút nhạc phụ thuộc lệnh mà trình phát hỗ trợ. |
| **Menu ứng dụng** | Vuốt từ mép dưới lên để mở menu hai trang, 12 ứng dụng. Mọi ứng dụng trượt vào từ bên phải; bấm mũi tên góc trái hoặc vuốt phải để về menu. |
| **Trợ lý AI** | Mở từ menu, giữ màn hình để nói và thả để gửi. iPhone nhận dạng tiếng Việt, gọi model đã cấu hình và có thể gửi giọng đọc về loa HUD. |
| **Báo thức** | Tối đa 6 báo thức, chọn ngày trong tuần, báo lại sau 5 phút. Chạy không cần app iPhone, nhưng sau khi mất nguồn HUD phải nhận lại giờ từ iPhone. |
| **Nhắc việc** | Nhắc đổ xăng và thay nhớt theo quãng đường GPS mà app iPhone gửi; kèm Lời nhắc của iPhone, chạm để đánh dấu đã xong. |
| **Thời tiết** | Dự báo 12 giờ tới: nhiệt độ, khả năng mưa. Cần app iPhone. |
| **Tìm iPhone** | iPhone đổ chuông theo mức âm lượng đang đặt. Cần app iPhone. |
| **Máy ảnh** | HUD làm màn hình ngắm, chụp, hẹn giờ 3 giây, đổi camera. HUD Connect phải đang mở trên màn hình iPhone. |
| **YouTube** | Giữ Mic để tìm bằng giọng nói (cần khóa YouTube Data API riêng), chọn bài trên HUD. Phát trong HUD Connect khi app đang mở trên màn hình; tiếng ra loa hoặc tai nghe của iPhone, không ra loa HUD. |
| **Cài đặt nhanh** | Vuốt từ mép trên xuống để chỉnh độ sáng, loa, thời gian sáng và Bluetooth hoặc mở **Thông tin thiết bị**. App iPhone cũng có cài đặt mặt đồng hồ, màu, lọc thông báo và PIN chủ xe. |

Vuốt ngang để chuyển giữa **Đồng hồ → Thông báo → Bản đồ → Nhạc**. Trong lúc
dẫn đường, chạm vào bản đồ để mở menu. Chọn **Điều khiển** để kéo một ngón,
chụm hai ngón hoặc dùng **+/−** để thu phóng. Chọn **Xong** hoặc **Về xe** để
quay lại bám GPS. Giữ trên bản đồ khoảng **3 giây** để kết thúc chuyến.

## Cài đặt

### 1. Nạp firmware

Cần [PlatformIO](https://platformio.org/) và cáp USB có truyền dữ liệu. Cấu
hình trong [platformio.ini](platformio.ini) đã chọn môi trường
`esp32-s3-devkitm-1`, Arduino, flash 16 MB và PSRAM Octal.

```bash
git clone --branch hud-companion-updates https://github.com/HaiTiger23/HUD-motorcyle-demo.git
cd HUD-motorcyle-demo
pio run
pio run --target upload
```

Nếu có nhiều cổng, dùng `pio device list` rồi thêm
`--upload-port <cổng USB>` vào lệnh nạp. Nếu dừng ở `Connecting...`, đóng
Serial Monitor, giữ **BOOT**, nhấn rồi thả **RESET**, thả **BOOT** và nạp lại.

### 2. Cài app iPhone

1. Trên Mac, mở [ios/HUDNavigator.xcodeproj](ios/HUDNavigator.xcodeproj)
   bằng **Xcode 26 trở lên** (cần macOS 15.6 trở lên). App chạy trên **iOS 17 trở lên**.
2. Dự án đang để Team ký và mã app của người khác nên phải đổi sang của bạn.
   Trước khi mở Xcode, đổi mã app cho cả ba phần bằng một lệnh, thay `tencuaban`
   bằng chữ thường không dấu:

   ```bash
   sed -i '' 's/personal9up43x47t2/tencuaban/g' ios/HUDNavigator.xcodeproj/project.pbxproj
   ```

   Rồi trong **Signing & Capabilities**, chọn Team là Apple ID của bạn cho cả ba
   target **HUDNavigator**, **HUDShare**, **HUDScreen**. Apple ID miễn phí dùng được,
   nhưng khoảng 7 ngày phải bấm **Run** lại một lần.
3. Chọn iPhone thật rồi bấm **Run** trên scheme **HUDNavigator**. Bật Developer
   Mode nếu iPhone yêu cầu.
4. Mở **Cài đặt → Bluetooth** trên iPhone, chọn **HUD iPhone** và nhập mã hiện
   trên HUD. Cho phép **Chia sẻ thông báo hệ thống** để dùng hộp thư.
5. Mở **HUD Connect**, cho phép Bluetooth và vị trí, rồi kết nối HUD từ tab
   **Chỉ đường** hoặc **Cài đặt**.

Cập nhật **cả firmware lẫn app** khi dùng bản đồ cuộn và điều khiển bản đồ từ
HUD. Các ứng dụng Thời tiết, Nhắc việc,
Tìm iPhone, Máy ảnh và YouTube nằm ở tab **Ứng dụng** của HUD Connect; lần đầu mở,
iPhone hỏi quyền camera, ảnh và lời nhắc. Xem [chi tiết ký và cài app iPhone](ios/README.md#cài-thử-bằng-apple-account-thường).

## Dẫn đường và chạy nền

### Dùng không cần app iPhone (tự động)
Chỉ cần ghép Bluetooth **HUD iPhone** trong **Cài đặt → Bluetooth** và bật
**Chia sẻ thông báo hệ thống**. Vào **Cài đặt → Thông báo → Google Maps**
(hoặc **Bản đồ**), bật **Màn hình khóa** và đặt **Hiển thị bản xem trước =
Luôn luôn**. Khi bạn bắt đầu dẫn đường bằng **Google Maps** (chọn tuyến **Xe
máy**) hoặc **Apple Maps** rồi khóa máy bỏ túi, HUD tự phân tích thông báo
ANCS để hiện **mũi tên rẽ lớn, khoảng cách và tên đường**, giữ sáng màn hình
và phát bíp mỗi lượt rẽ mới — không cần cài app hay chứng chỉ Apple. Bạn cũng
có thể đổi **Mặt** và **Màu** đồng hồ trực tiếp trong Cài đặt nhanh (vuốt từ
mép trên xuống).

### Dùng kèm app HUD Connect (thêm bản đồ 2D, tốc độ GPS, AI)
1. Trong tab **Chỉ đường**, tìm địa điểm, chạm trên bản đồ để đặt điểm hoặc
   dán liên kết Google Maps/Apple Maps. Có thể gửi địa điểm qua menu **Chia sẻ**
   rồi mở HUD Connect để nhận.
2. Chọn tuyến **Xe máy**, **Ô tô** hoặc **Đi bộ**, xem trước rồi bấm **Bắt đầu**. Chọn
   **Chạy thử trên HUD** nếu muốn kiểm tra giao diện và các lượt rẽ tại bàn.
3. Để tiếp tục khi khóa iPhone, bật **Giữ GPS khi khóa máy** trong app và cấp
   quyền vị trí **Luôn luôn** khi iOS cho phép. Giữ app trong nền để iOS còn
   có thể cập nhật GPS và truyền bản đồ.

App ưu tiên ảnh nền Apple Maps và làm mới nền khi di chuyển hoặc đổi vùng
xem. Nếu MapKit tải nền chậm hoặc lỗi khi app chạy nền, app có thể dùng lớp
đường OpenStreetMap dự phòng. Khi đang bám GPS và đủ dữ liệu, firmware cuộn ảnh
giữa các lần nhận JPEG để chuyển động ít giật hơn. Tốc độ gửi ảnh vẫn phụ thuộc
Bluetooth. Khi ảnh quá cũ, HUD hiện **Đang cập nhật bản đồ…**.

Tuyến do MapKit tính. Liên kết Google Maps được dùng để lấy điểm đến. Chế độ
**Xe máy** ưu tiên tránh cao tốc và trạm thu phí qua MapKit (`highwayPreference`
và `tollPreference` đặt `.avoid`), nhưng MapKit chưa có dữ liệu đường cấm xe máy
nội đô riêng nên vẫn cần quan sát biển báo khi chạy xe. Đã thử tính tuyến,
truyền ảnh và mô phỏng trên iPhone và board thật. Chạy đường dài, mất mạng và
khóa máy lâu vẫn cần kiểm chứng thêm.

## Pin và chế độ chờ

- Hết thời gian chờ, HUD tắt đèn nền, đưa LCD vào chế độ ngủ và hạ xung CPU
  xuống **80 MHz**. Bluetooth và cảm ứng vẫn hoạt động. Chạm màn hình hoặc
  nhận thông báo mới được phép sẽ đánh thức HUD. Màn hình giữ sáng khi đang
  xem chỉ đường.
- Độ sáng tự động chuyển dần giữa **80% ban ngày** và **22% ban đêm** khi đã
  đồng bộ giờ. Có thể chỉnh độ sáng thủ công và đặt thời gian chờ
  **15 / 30 / 60 / 120 / 300 giây** hoặc **luôn sáng**.
- Phần trăm và trạng thái sạc là **ước tính từ điện áp pin**. Sau khi bật
  nguồn, HUD hiện `--%` trong lúc đo. Firmware lọc dao động khi đổi nguồn
  hoặc độ sáng và lưu mức bù sau khi điện áp ổn định. Board hiện chưa có
  cảm biến đo dòng pin, nên chưa có số đo thực tế để công bố thời lượng.

## Phần cứng

Board mục tiêu **ES3C28P / ES3N28P V1.0**, ESP32-S3 với flash 16 MB, PSRAM 8 MB
và màn ILI9341V dùng ngang **320×240**. ES3C28P có cảm ứng FT6336. Nếu firmware
không tìm thấy cảm ứng, màn hình giữ sáng để có thể đọc thông tin.

| Chức năng | GPIO |
| --- | --- |
| TFT CS / DC / MOSI / SCLK / MISO | 10 / 46 / 11 / 12 / 13 |
| Đèn nền TFT | 45 |
| FT6336 SCL / SDA / INT / RST | 15 / 16 / 17 / 18 |
| ADC điện áp pin | 9 |

Cấu hình chân nằm trong [board_config.h](include/board_config.h).
Thư viện được ghim trong [platformio.ini](platformio.ini) gồm LVGL 9.6.0,
TFT_eSPI 2.5.43 và NimBLE-Arduino 2.5.2. Phông tiếng Việt Noto Sans đi kèm
[giấy phép SIL OFL](lib/companion_fonts/OFL.txt).

## Phát triển và chẩn đoán

- [src/](src/) chứa firmware, giao diện LVGL, BLE, xử lý ảnh và đo pin.
- [ios/](ios/) chứa app SwiftUI, MapKit và các extension.
- [lib/](lib/) chứa parser/giao thức và giao diện EEZ Studio của demo ban đầu.
- [test/](test/) và [ios/Core/Checks/](ios/Core/Checks/) chứa kiểm tra giao thức.
- [docs/](docs/) chứa tài liệu kỹ thuật. Xem [giao thức bản đồ](docs/NAV_STREAM_PROTOCOL.md),
  [giọng nói AI](docs/AI_VOICE_PROTOCOL.md), [cài đặt BLE](docs/SETTINGS_BLE_PROTOCOL.md)
  và [màn hình, âm thanh](docs/DISPLAY_AUDIO_SETTINGS.md).

Serial Monitor ở **115200 baud**. Lệnh `STATUS` in trạng thái BLE, bản đồ,
pin và LCD. Lệnh `REFRESH` làm mới thông báo ANCS. Nếu chưa đồng bộ giờ CTS,
có thể dùng `TIME <unix-seconds> <UTC-offset-minutes>` với offset Việt Nam
là `420`.

```bash
pio device monitor -b 115200
swift run --package-path ios/Core HUDCoreChecks

clang++ -std=c++11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Ilib/nav_protocol test/nav_protocol_test.cpp \
  lib/nav_protocol/nav_protocol.cpp -o /tmp/hud-nav-protocol-test
/tmp/hud-nav-protocol-test
```

Để chạy giao diện mô phỏng EEZ/LVGL ban đầu, thêm `-DHUD_DEMO_ONLY` vào
`build_flags` rồi build và nạp lại. Tốc độ, vòng tua, cấp số và các đèn báo
trong demo này là dữ liệu mô phỏng.

## Giấy phép

Dự án chưa có tệp LICENSE chung. Các thành phần bên thứ ba có giấy phép riêng.
