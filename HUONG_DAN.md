# HƯỚNG DẪN SỬ DỤNG – ESP32 Smart Display (bản 9.27)

> Lưu ý: toàn bộ thay đổi từ v9.8 trở đi chưa được thử trên máy thật. Chi tiết từng phiên bản xem `CHANGES.md`.

## 0. Chọn thẻ nhớ (đọc trước khi mua thẻ)
Máy dành dung lượng tối đa trên thẻ SD cho các mục sau:

| Mục | Thư mục | Dung lượng tối đa |
|---|---|---|
| Nhật ký hành trình GPS | `/gpslog` | 5 GB |
| Bản đồ offline | `/map` | 5 GB |
| Lệnh hồng ngoại (.ir) | `/ir` | 1 GB |
| **Cộng** | | **11 GB** |

Ngoài ra thẻ còn chứa ảnh, video, nhạc, ghi âm, file WAV báo thức, `radio.txt`... Nên chọn thẻ **từ 32 GB trở lên** (tối thiểu 16 GB) để còn chỗ cho các nội dung này.

## 1. Thao tác chung
- **Home:** hàng icon app nằm trong ngăn kéo ở đáy màn hình. Kéo lên để mở, kéo xuống (hoặc chạm thanh nhỏ) để đóng. Vuốt ngang để xem thêm app.
- **Bảng cài đặt nhanh:** vuốt từ thanh trạng thái (trên cùng) xuống: nút WiFi, Bluetooth, GPS, xoay tự động; thanh độ sáng, âm lượng, mic.
- **Nút Back:** góc trên trái mỗi app.
- **Xoay màn hình:** theo cảm biến MPU. Chế độ dọc chỉ dùng ở một số app; chỉnh ở Cài đặt → Xoay màn hình.
- **Màn hình ngủ:** tự tắt sau thời gian đã chọn, chạm 2 lần để đánh thức. Các app GPS, Nhảy nhạc, Thời tiết, AI Chat không bị tự ngủ.
- **Ảnh nền Home:** tải lên bằng app Tải lên. Ở chế độ dọc, ảnh giữ nguyên như lúc ngang (không cắt, không thu nhỏ).

## 2. Các app
| App | Dùng để làm gì |
|---|---|
| **AI Chat** | Trò chuyện giọng nói với XiaoZhi. Vào app, máy khởi động lại sang "Chế độ AI" tối giản; thoát để về chế độ thường. Có nút "Tự nghe". Cần WiFi. Có thể nhờ AI mở nhạc từ thẻ SD (mp3/wav để ở thư mục gốc thẻ, tối đa 40 bài): nói "liệt kê bài hát", "mở bài số 3", "bài tiếp theo", "phát ngẫu nhiên". Khi nhạc phát mic tắt, **chạm màn hình hoặc bấm nút để dừng**. |
| **GPS** | Vị trí, tốc độ, bản đồ bầu trời vệ tinh, tổng quãng đường (lưu lại, chỉ xóa khi Khôi phục gốc). Có ghi log hành trình vào `/gpslog`. |
| **Thời tiết** | Thời tiết theo vị trí gần nhất (GPS đã lưu, nếu không có thì theo IP của WiFi). Cần WiFi. |
| **Media** | Danh sách: Ảnh, Video, Nhạc, Ghi âm, Audio FX (cần thẻ SD). |
| **Radio** | Phát radio MP3 qua WiFi. Thêm đài: tạo file `/radio.txt` trên thẻ SD, mỗi dòng `Tên|URL` (tối đa 12 đài, tên không dấu). |
| **Bản đồ** | Bản đồ offline cho 34 tỉnh/thành, mức zoom 10–17, lưu ở `/map` (tối đa 5 GB). Chọn thành phố rồi bấm **Tải** (cần WiFi), bấm **Xóa** để giải phóng chỗ. Nút "Đến" nhập tọa độ (hỗ trợ dạng độ*phút*giây). Bàn phím tọa độ có nút **Lưu** (đặt tên, máy tự chuyển sang ngang để nhập) và **Thích** (danh sách tối đa 20 vị trí yêu thích: bấm tên để đi tới, **Dẫn** để chỉ đường, **x** để xóa). |
| **Hồng ngoại** | Đọc file `.ir` (định dạng Flipper, ví dụ kho Flipper-IRDB) chép vào `/ir` trên thẻ SD, giữ cấu trúc Loại/Hãng/Model. Chọn loại thiết bị rồi Dò (mỗi mã 1 giây), hoặc bấm "Học" để học lệnh từ remote thật. Nút **Thích** ở đầu trang: lưu/mở các model hay dùng (tối đa 60, lưu ở `/ir_fav.txt`). Chỉ dùng chế độ dọc. |
| **WiFi power** | Quét WiFi: tên, MAC, kênh, có/không mật khẩu, điểm "nghi ngờ" theo tên mạng và hãng. Chạm vào một mạng để dò vị trí theo cường độ tín hiệu. Chế độ dọc. |
| **Xuyên tường** | Cảm biến WiFi CSI: phát hiện chuyển động/nhịp thở, hiển thị đếm gói và chẩn đoán. Chế độ dọc. Chưa xác nhận hoạt động ổn định. |
| **Nhảy nhạc** | Phổ âm thanh (visualizer) theo mic. |
| **Đồng hồ** | 4 trang: Đồng hồ (kèm âm lịch), Bấm giờ, Đếm ngược, Báo thức (tối đa 5, chọn file WAV, báo cả khi đang ở app khác). |
| **MPU** | Gia tốc, con quay, từ trường, góc nghiêng, la bàn, khí áp, độ cao. Nút Calib có nếu cảm biến có từ kế. |
| **Máy tính** | Máy tính cơ bản. |
| **Giải trí** | Trò chơi cảm ứng: Rắn săn mồi, Xếp hình, Chim bay, Phá gạch, 2048, Nhảy cao, Đua xe, Bắn máy bay. Có nút Tạm dừng ở thanh trên. |
| **Tải lên** | Phát WiFi để tải file từ điện thoại/PC lên máy qua trình duyệt (ảnh nền, âm thanh, `.ir`...). |
| **Cài đặt** | Xem mục 4. |

## 3. Trang web của thiết bị
Chạy trong app Tải lên hoặc khi máy ở chế độ AP. Mở trình duyệt vào IP hiển thị trên màn hình, đăng nhập `admin` với mật khẩu web (để trống = không khóa; sai mật khẩu 5 lần thì web khóa 60 giây). Có các tab: Tải lên, WiFi (kèm "Chỉ kết nối, không lưu mạng"), Màn hình chào, Radio, Log GPS, Hồng ngoại.

## 4. Cài đặt
Thư viện · Chẩn đoán (Hiệu suất, Log, Test loa) · Không dây (3 ô WiFi / Bluetooth / GPS, chạm để bật/tắt) · Xoay màn hình · Viền cảm ứng · Màn hình ngủ · Mật khẩu web (chỉ ngang) · Slide speed · Khôi phục gốc.

## 5. WiFi và mật khẩu AP
- Chưa có WiFi nhà hoặc kết nối thất bại 3 lần thì máy phát AP tên **"smart display"**. Mật khẩu AP ngẫu nhiên 8 ký tự, riêng từng máy, xem ở Cài đặt → Không dây. Chỉ đổi khi Khôi phục gốc.
- Khôi phục gốc xóa mật khẩu web và mọi WiFi đã lưu, tạo lại mật khẩu AP, giữ cấu hình XiaoZhi, rồi khởi động lại. Điện thoại cần "quên mạng" rồi kết nối lại.

## 6. Hạn chế đã biết
- Radio có thể mất tiếng.
- Bàn phím mật khẩu web chỉ có chữ thường.
- Bluetooth hiện chỉ là công tắc, chưa có chức năng.
- Đăng nhập web dùng HTTP thường, không khóa tạm khi nhập sai nhiều lần.
