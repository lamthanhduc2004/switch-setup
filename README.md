# Switch Setup

Homebrew setup máy Switch một lần bấm trên Atmosphère. Giấy phép GPL-3.0.

Bản 0.2.0 đã chạy trên Switch Lite (emuMMC, 23.0.1 → 23.5.0); liên kết tài khoản của bản 0.2.1 chưa được xác nhận trên máy thật.

## App tự làm

1. Hiện % pin, múi giờ Bangkok, theme tối, Pro Controller qua cáp USB.
2. Lưu và kết nối Wi-Fi trong `wifi.ini`.
3. Tạo và cài forwarder RetroArch ra màn hình Home.
4. Tạo user nếu máy chưa có.
5. Cập nhật firmware từ thư mục trên thẻ.
6. Liên kết tài khoản ngoại tuyến cho mọi user chưa liên kết.
7. Khởi động lại một lần.

Có lỗi thì app dừng lại để xem, không tự khởi động lại. Kết quả nằm trong `/config/switch-setup/log.txt`.

## Chép vào thẻ (hoặc thư mục phôi)

- `switch-setup.nro` → `/switch/switch-setup.nro`
- `sdcard/config` → `/config`
- Đổi tên `wifi.ini.example` thành `wifi.ini` rồi điền mạng.

Forwarder cần sigpatches/sys-patch. Mật khẩu trong `wifi.ini` là chữ thường: bấm X trong app trước khi giao máy.

## Tắt mạng khi sleep

Chưa rõ `sleep_network_mode` có đúng là mục này không. Cách tìm, chỉ cần làm một lần: chạy app, xem số ở dòng
"Mang khi sleep", tự gạt mục đó trong System Settings, chạy lại và xem số mới. Điền số của trạng thái tắt vào `config.ini`.

## Build

Cần devkitPro (`switch-dev`): `make -C hbl && make`

## Nguồn

- Dựng forwarder và loader (`hbl/`): [Sphaira](https://github.com/NaGaa95/sphaira), nx-hbloader
- Dữ liệu liên kết tài khoản: [Linkalho](https://github.com/impeeza/linkalho)
- Trình tự cập nhật firmware: Daybreak ([Atmosphère](https://github.com/Atmosphere-NX/Atmosphere))
