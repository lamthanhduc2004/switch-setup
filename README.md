# Switch Setup

Homebrew setup máy Switch một lần bấm trên Atmosphère. Giấy phép GPL-3.0.

Đã chạy trên Switch Lite (emuMMC, 23.5.0), gồm cả tự mở Lockpick_RCM và tắt mạng khi sleep. Chưa xác nhận riêng: thay Tinfoil cũ bằng bản mới.

## App tự làm

1. Hiện % pin, múi giờ Bangkok, theme tối, Pro Controller qua cáp USB, Auto-Sleep = Never.
2. Lưu và kết nối Wi-Fi trong `wifi.ini`, đồng bộ giờ qua NTP, tắt giữ mạng khi sleep.
3. Tạo và cài forwarder RetroArch ra màn hình Home. Cài Tinfoil từ file `[050000BADDAD0000]…nsp` ở gốc thẻ.
4. Tạo user `TOPO` nếu máy chưa có user nào.
5. Cập nhật firmware. Có nhiều bản trên thẻ thì hỏi chọn trước khi chạy; có một bản thì tự cập nhật.
6. Liên kết tài khoản ngoại tuyến cho mọi user chưa liên kết.
7. Khởi động lại một lần. Nếu cần dump key thì vào thẳng Lockpick_RCM (phải tự chọn "Dump from EmuNAND").

Có lỗi thì app dừng lại để xem, không tự khởi động lại. Kết quả nằm trong `/config/switch-setup/log.txt`.

> Nên backup NAND trước khi dùng. App cập nhật firmware, sửa dữ liệu tài khoản và ghi cài đặt hệ thống.
> Firmware, Tinfoil, RetroArch và Lockpick_RCM không kèm theo, bạn tự chuẩn bị.

## Tải và cài

**[Tải switch-setup.zip](https://github.com/lamthanhduc2004/switch-setup/releases/latest/download/switch-setup.zip)**

- Giải nén thẳng vào gốc thẻ SD (có sẵn hai thư mục `switch` và `config`).

> [!IMPORTANT]
> **Phải sửa `ssid` và `password` trong `wifi.ini` thì app mới tự kết nối Wi-Fi được.**
>
> 1. Vào `/config/switch-setup` trên thẻ, đổi tên `wifi.ini.example` thành `wifi.ini`.
> 2. Mở file, thay `TEN_WIFI` và `MAT_KHAU` bằng mạng của bạn (đúng cả chữ hoa, chữ thường):
>
> ```ini
> ssid = TEN_WIFI
> password = MAT_KHAU
> hidden = 0
> ```
>
> Mạng ẩn thì đặt `hidden = 1`. Chưa có Wi-Fi thì app cũng không đồng bộ được giờ.

Forwarder và Tinfoil cần sigpatches/sys-patch. Mật khẩu trong `wifi.ini` là chữ thường: bấm X trong app trước khi giao máy.

## Tắt mạng khi sleep

`sleep_network_mode`: 0 = On, 1 = Off (đã xác nhận trên máy thật).

## Build

Cần devkitPro (`switch-dev`): `make -C hbl && make`

## Nguồn

- Dựng forwarder và loader (`hbl/`): [Sphaira](https://github.com/NaGaa95/sphaira), nx-hbloader
- Dữ liệu liên kết tài khoản: [Linkalho](https://github.com/impeeza/linkalho)
- Trình tự cập nhật firmware: Daybreak ([Atmosphère](https://github.com/Atmosphere-NX/Atmosphere))
