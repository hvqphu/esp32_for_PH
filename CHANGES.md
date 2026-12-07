# Thay doi so voi ban goc

## Loi bien dich (log ban gui)
- recorder.cpp, video.cpp, visualizer.cpp: bo `slot_cfg.msb_right` va `slot_cfg.total_slot`
  (ESP32 core 3.3.x khong con 2 truong nay trong i2s_std_slot_config_t).

## Sua de tinh nang chay duoc
- codec.h/.cpp (MOI): khoi tao codec ES8311 qua I2C (0x18/0x19, chung bus voi touch). Truoc day chi cau hinh I2S
  nen loa/mic khong ra tieng/khong thu duoc. Them MCLK (IO4) vao moi cau hinh I2S.
  Am luong + do nhay mic trong Cai dat gio dieu khien ES8311 that su.
- music: tao `Audio` khi vao app va huy khi thoat (khong giu kenh I2S) de Ghi am/Video/Visualizer dung duoc I2S;
  setPinout co MCLK; am luong qua codec.
- recorder: phat lai chay trong task rieng -> nut STOP/Back hoat dong; tang stack task.
- video: tu nhan khung hinh 000.jpg hoac 001.jpg (web upload dat ten tu 001); cham man hinh de dung.
- web_server: upload video/anh luu vao dung thu muc (?dir=), vi trinh duyet khong cho dau "/" trong ten file;
  xoa thu muc dung duong dan day du; tu mount SD khi upload.
- calculator: viet lai bo tinh (truoc day "=" chi atof), them nut "<" xoa, sua bo cuc vua man hinh 240px.
- settings: sua ro ri man hinh LVGL moi lan chuyen trang (con tro bi null truoc khi xoa);
  deep sleep dung ext0 wakeup (BOOT) thay vi EXT1 ANY_LOW.
- config: gia tri mac dinh thanh pho/quoc gia lan chay dau.
- gps: module GPS khong doi baud -> giu 9600 baud (truoc: ESP32 doi baud 115200 nen khong nhan duoc du lieu), toi da 2 Hz.
- mpu9250/compass: GPIO22 khong ton tai tren ESP32-S3 -> doi SCL sang IO14 (SDA IO21) trong pins.h;
  sua don vi bias khi hieu chuan, doi truc AK8963, kim la ban quay quanh tam.
- visualizer: doc I2S co timeout (khong treo UI), bo cua so Hann/magnitude bi ap hai lan.
- partitions.csv (MOI): app 6MB + LittleFS cho flash 16MB (bang mac dinh chi ~1.3MB app, de bao "Sketch too big").
  Xoa file nay neu board cua ban khong phai flash 16MB.
- aichat: giu nguyen ban demo.

## Luu y phan cung
- MPU9250: noi SDA -> IO21, SCL -> IO14.
- GPS: TX module -> IO3, RX module -> IO2 (nhu cu).
- Thu vien ESP32-audioI2S 3.4.x: neu bao loi `setPinout` 4 doi so, doi thanh `setPinout(I2S_BCLK, I2S_LRCK, I2S_DOUT)`.

# Dot sua 2 (audio / video / visualizer / xoay anh)
- Loa: amp chi bat khi that su phat (AudioMgr::ampOn/ampOff), codec DAC mute luc nghi -> het tieng nhieu khi mo app.
  App chi nghe mic (Ghi am luc thu, Visualizer) chay full-duplex, TX gui im lang, khong de chan DOUT troi noi.
- Am luong ES8311: toi da 0 dB (truoc +16 dB gay meo). Mic PGA 0-30 dB theo thanh truot (truoc co dinh 30 dB -> bao hoa).
- Ghi am: bo 0.3 s dau (tieng bup khi codec on dinh).
- Music: giai ma MP3 chay trong task rieng (audio->loop()) co mutex; tu dung khi het bai.
- Video: sua mau loan (pushImage phai nhan rgb565_t), dong bo hinh theo am thanh bang dong ho thuc,
  loa bat/tat dung luc, cham man hinh de thoat.
- Visualizer: lay mau 32 kHz, FFT 512, chuan hoa dBFS + bu doc pho, bo dai bi chia 0 (truoc dai >8 kHz bi NaN).
- Web: anh/video DOC tu dong xoay 90 do sang phai khi tai len; giai ma am thanh video 1 lan.

## Chan doan am thanh (them moi)
- Cai dat > Chan doan > "Test loa": phat tone 1 kHz 2 giay, hien thi dia chi ES8311, ket qua quet I2C, Chip ID, ma loi I2S (cung in ra Serial).
- codec.cpp: bo sung thanh ghi khoi tao 0x0B/0x0C/0x10/0x11/0x15/0x1B theo driver tham chieu.
- Hoan tac cac thanh ghi them o dot truoc (0x0B/0x0C/0x10/0x11/0x15/0x1B) vi sau khi them loa mat tieng.
- Volume DAC: 0xA0..0xC8 (-31..+4.5 dB) vi dai cu (toi da 0 dB, tone bien do thap) co the qua nho; tone test bien do 20000, volume 100%.
- Volume DAC toi da 0 dB (0x90..0xBF); Test loa phat 4 bip 30/50/70/100% de tim nguong meo.
- codec.cpp: bat I2S (MCLK/BCLK/LRCK) tam thoi trong luc cau hinh ES8311 (chip can clock dang chay khi ghi thanh ghi).
- Loa: cho phep doi muc kich amp (LOW/HIGH) luc chay trong Chan doan > Test loa; define I2S_AMP_ACTIVE_HIGH.
- Loa sach chi khi BCLK du cao (test: 16k/16bit rè, 16k/32bit, 44.1k, 48k sach): recorder/video/visualizer/test loa dung khe I2S 32 bit (BCLK=64fs, ws_width=32) va `Codec::begin(32)` (ES8311 SDP 32 bit); nhac (44.1/48 kHz, khe 16 bit) dung `Codec::begin(16)`.
- codec.cpp: chuoi thanh ghi ES8311 giong het sketch test da sach.
- Test loa: mo I2S truoc roi cau hinh codec (clock chay lien tuc), du lieu 32 bit nhu sketch test.
- Test loa da sach -> ap dung cho moi app: AudioMgr::outOpen/outWriteMono16/outClose (phat) va micOpen/micRead/micClose (thu): I2S stereo, du lieu 32 bit, mo I2S TRUOC roi moi Codec::begin(bits, true). Recorder, Video, Visualizer dung cac ham nay; Music goi Codec::begin(16, true) sau khi thu vien mo I2S.

## Dot toi uu ket noi va upload (2026-11-09)
- Wi-Fi khoi dong tre 1.2 giay, ket noi theo state machine khong block UI; thu tung profile va tu retry sau timeout.
- Sau 3 lan that bai mo AP+STA: dien thoai van vao trang cau hinh trong luc STA tiep tuc thu modem.
- Tat Wi-Fi power-save; bo hanh vi tu ngat Wi-Fi khi vao Music/Visualizer; NTP UTC+7 chay nen.
- Tang chunk upload tu 32 KB len 128 KB; sua tinh tien do va seek dung offset khi retry.
- GPS khong dong UART/khong gui standby khi thoat app; dua xuong 1 Hz de giu warm-start.

## v3 – tối ưu ảnh, chuỗi ảnh và video
- Photo: tái sử dụng bộ đệm RGB565 320x240, ưu tiên PSRAM; không cấp phát/giải phóng lại ở mỗi lần đổi ảnh.
- Photo: thay vòng lặp copy từng pixel bằng copy theo từng hàng có cắt biên, giảm tải CPU khi giải mã JPEG.
- Photo: tăng giới hạn danh sách ảnh từ 32 lên 100; đóng handle từng file khi quét thẻ.
- Photo: bổ sung trình chiếu tự động theo `slideshow_delay_ms` trong Cài đặt, có nút tạm dừng/tiếp tục; nút tiến/lùi vẫn hoạt động.
- Video upload: tái sử dụng một canvas 320x240 thay vì tạo canvas mới cho từng frame; tăng chất lượng JPEG frame lên 0.78.
- Video upload: chờ metadata/khung hình đúng cách, xử lý lỗi seek/encode/upload, giải phóng object URL và video decoder sau khi xong.
- Video playback: tối ưu callback JPEG theo copy từng hàng; bỏ bước kiểm tra tồn tại file lặp lại trước khi mở JPEG.
- Video không có WAV: tính thời lượng từ số ảnh JPEG thật trong thư mục, không giả định mỗi phần dài 120 giây.
- Lưu ý: video vẫn được chuyển trên trình duyệt thành chuỗi JPEG 320x240 ở 12 FPS + WAV mono 16 kHz; ESP32 không giải mã MP4/H.264 trực tiếp. Chất lượng và độ mượt thực tế còn phụ thuộc tốc độ thẻ SD, JPEGDEC, bus TFT và khả năng trình duyệt trên điện thoại.
- Photo: dùng các mức giải mã JPEGDEC 1/2, 1/4, 1/8 cho ảnh gốc lớn; căn giữa và cắt phần thừa để vừa khung 320x240, tránh giải mã full-size không cần thiết. Các mức scale là tính năng sẵn có của JPEGDEC.

## v4 (sua loi tren ban toi uu)
- Web: web_server_init() duoc goi ca khi ket noi WiFi nha (truoc day chi chay o che do AP) -> truy cap IP hien thi duoc.
- WiFi: mac dinh BAT (khoa NVS moi wifi_on2), chi tat khi nguoi dung tat chu dong -> tu ket noi sau khi bat/reset/ngu. Luon ket noi o che do modem-sleep; tu chuyen PS_NONE khi co nguoi dung web / tai len (30 s), roi quay lai tiet kiem dien.
- Thoi tiet: dung http (khong TLS), thu lai 3 lan, giu du lieu cu khi loi, phan biet loi mang / loi JSON, tu thu lai sau 30 s, stack 12 KB.
- Nhac: giai phong I2S truoc khi tao Audio, log [audio]/[Music] ra Serial, bao "Loi file" neu connecttoFS that bai.
- Anh: anh bat dau duoi thanh trang thai (y=28), bo nut truoc/sau/tam dung; vuot trai/phai doi anh, giu man hinh tam dung dem slideshow (tha ra dem lai), nut Back dang vien thuoc dep hon.
- GPS: khi tat van giu giao dien, bao 'GPS dang tat' trong o toc do; toc do ve bang 3 chu so 7 doan rat lon.
- Music/Visualizer: tam tat WiFi khi vao (nhuong RAM trong cho I2S DMA), tu bat lai khi thoat (WifiMgr::suspend/resume). Log [Music] in them largest/psram.
- Music: doi tuong Audio dat vao PSRAM (placement new) de du RAM trong cho I2S DMA. Weather: https (setInsecure) -> http -> https.
- Music: bo phat WAV rieng (PCM16, mono/stereo) thay thu vien Audio -> het loi I2S DMA/OOM; chi liet ke .wav. AudioMgr::outWriteStereo16.
- Dong ho (timer.cpp/.h, lunar.cpp/.h moi): 4 trang vuot/bam icon: Dong ho (gio lon + duong/am lich), Bam gio, Dem nguoc, Bao thuc (toi da 5, luu NVS, chon file WAV ke ca rec_, bao ke ca khi o app khac).
- La ban lam lai theo ban phac: bieu do tu truong X/Y/Z, ap suat, do cao (GPS), gia toc, vong la ban + kim chi Bac + so do.
- La ban: bo cuc canh lai theo ban phac moi (vi tri/cỡ chu/mau, vong 117 px, so do lon).
- Nhac: giao dien kieu Now Playing (kinh mo), anh bia tu tao (gradient + chu cai theo ten bai), nen doi mau theo bai, lap lai (tat/tat ca/1 bai) va ngau nhien.
- La ban: doc BMP280 (ap suat/do cao that), hieu chuan 15 s khong chan UI + luu NVS, dung huong GPS khi khong co AK8963, chi ve lai khi so doi. Dong ho: chi cap nhat chu khi doi, dropdown bao thuc dung mau toi.
- Nhac: ten bai 1 dong; bai dang chon chay chu ngang, bai khac cat bang ...
- Nhac: ten bai dang chon chay ngang, bai khac cat '...' (co chieu cao co dinh); nut lap/tron hien chu All/1/On + log Serial, vung cham lon hon.

## v4 - Bang cai dat nhanh + Thu vien + Log
- status_bar.cpp: vuot tu thanh trang thai xuong -> bang cai dat nhanh: nut tron WiFi / Bluetooth / GPS (bat-tat, luu NVS), nut Nguon (co hop xac nhan), 3 thanh truot Do sang / Am luong / Mic (luu NVS khi tha tay). Dong bang: vuot len, cham nen toi, hoac cham thanh trang thai.
- settings.cpp: bo han trang "Am luong & Mic" va "Tat nguon". Thu vien: duyet the SD (thu muc/file, dung luong), vao thu muc, xoa file/thu muc co hop xac nhan. Log: danh sach "ten ..... trang thai", loi do dau, nut "Xoa loi".
- applog.h/.cpp (MOI): nhat ky he thong; loi duoc luu LittleFS (/applog.txt). Hook: flash, touch, psram, sd, gps, mpu, bmp280, wifi, thoi tiet, ram (moi app khi vao) va "ram:<app>" khi cap phat bo nho that bai (het RAM).
- Cac file sua nhe de gan log: esp32_smart_screen.ino, sd_card.cpp, gps.cpp, compass.cpp, wifi_manager.cpp, weather.cpp, app_manager.cpp.

## v4.1 - AI Chat buoc 1: "che do AI" + bang RAM
- aichat.h/.cpp: khi vao AI Chat tat web server, dua GPS ngu (dong UART), xoa bang cai dat nhanh; hien RAM trong / khoi lon nhat / DMA / PSRAM va danh gia "du RAM cho TLS" (can khoi lien tuc >= 45 KB). Thoat -> bat lai web + GPS.
- web_server.cpp/.h: web_server_pause(bool). status_bar.cpp/.h: status_bar_release_panel().

## v4.2 - Sua con lan gio/phut (Dem nguoc + Bao thuc), bo cuc man AI
- timer.cpp: style_roller(): dat font/khoang dong cho ca LV_PART_SELECTED (truoc day hang giua dung font khac -> lech/cat), chieu cao tu khop 3 hang, thanh sang o hang giua, keo doc khong chuyen trang.
- aichat.cpp: gon lai bo cuc, het chong chu.

## v4.3 - Thu vien het treo, Video co danh sach
- settings.cpp (Thu vien): bo SD_MMC.usedBytes()/totalBytes() (quet toan bo bang FAT -> treo may voi the lon), chi dung cardSize(); phan trang 12 muc/trang (nut < n >) de khong tao hang tram doi tuong LVGL gay het RAM.
- video.h/.cpp: vao app hien danh sach video (kieu danh sach nhac: icon, ten, thoi luong, so phan); chon -> phat toan man hinh; Back trong player -> ve danh sach, Back o danh sach -> ve Media. Player: thanh thoi gian cach xa hang nut (TL_Y 196->176), nut dieu huong to hon (44x28) va cach nhau xa hon.

## v4.4 - AI Chat buoc 2: thu TLS + OTA XiaoZhi
- aichat.h/.cpp: nut "Ket noi XiaoZhi": POST https://api.tenclass.net/xiaozhi/ota/ (Device-Id = MAC, Client-Id = UUID luu NVS, Activation-Version 1). Hien ket qua: ma kich hoat / da kich hoat + URL WebSocket / loi TLS. In toan bo phan hoi + RAM ra Serial ("[AI] OTA ..."), ghi vao Log ("ai-ota").

## v4.5 - Sua con lan (so nhay loan), mau chu Thu vien, AI buoc 3 (WebSocket)
- timer.cpp: con lan chuyen sang che do NORMAL (bo INFINITE hay tu nhay vi tri), tat momentum/elastic -> so khong nhay loan khi vuot nhanh.
- settings.cpp: ten file/thu muc trong Thu vien dat mau chu ro rang (lv_obj_create khong ke thua mau chu).
- ws_lite.h/.cpp (MOI): WebSocket client toi gian (ws/wss, khong can thu vien ngoai).
- aichat.h/.cpp: giao dien moi (Kich hoat / Chat thu). "Kich hoat" = OTA lay ma + luu WebSocket URL/token vao NVS. "Chat thu" = ket noi WSS, gui hello, gui cau hoi bang chu (listen/detect), hien tra loi tren man hinh (bo dau tieng Viet). Am thanh Opus nhan ve chua phat (se lam buoc sau).

## v4.5.1 - Dong RAM AI Chat het nhay
- aichat.cpp: hien khoang khoi lon nhat (8 lan do), danh gia theo gia tri thap nhat, 3 muc DU / SAT / THIEU; buffer tinh (khong cap phat lai moi giay).
- v4.5.2: ws_lite.h them #include <WiFiClient.h> (sua loi bien dich).

## v4.5.3 - Web tai len: mp3 cung doi sang WAV
- web_server.cpp: truoc day mp3 duoc gui nguyen ban nhung firmware chi phat WAV (mp3 khong hien trong danh sach nhac / bao thuc). Nay mp3 cung duoc trinh duyet giai ma va doi sang WAV 16-bit mono 44.1 kHz.

## v4.6 - AI Chat: "Che do AI" toi gian + nut vat ly
- ai_mode.h/.cpp (MOI): vao AI Chat -> bam "Che do AI" -> thiet bi KHOI DONG LAI vao moi truong toi gian: khong LVGL, LittleFS, SD, cam bien, GPS, web server; chi con man hinh (ve truc tiep bang LovyanGFX), cam ung, WiFi, TLS, WebSocket. Giu nut BOOT (GPIO0) de noi; bam khi AI dang tra loi de ngat. Nut "Thoat" tren man hinh -> khoi dong lai ve giao dien thuong. Hien RAM thuc (trong / lon nhat / min / PSRAM).
- Buoc nay AM THANH CHUA CO: giu BOOT roi tha -> gui 1 cau hoi mau bang chu, hien cau tra loi (bo dau). Buoc sau: thu mic + Opus.
- aichat.cpp/.h: giao dien thuong con "Kich hoat" (OTA) + "Che do AI" (khoi dong lai). esp32_smart_screen.ino: nhanh khoi dong toi gian khi co co "che do AI" (RTC, chi sau restart phan mem).

## v4.7 - Che do AI: mic -> Opus -> server, server -> Opus -> loa (1 bo duy nhat)
- ai_mode.cpp: chay toan bo che do AI trong 1 task rieng stack 32 KB (Opus can nhieu stack), loopTask bi xoa. Dong RAM them "stk" = KB stack con trong thap nhat.
- Giu BOOT: mo mic 16 kHz, ma hoa Opus (khung 60 ms, 20 kbps) gui len WSS; tha ra: gui `listen stop`. Am thanh tra ve duoc giai ma Opus va phat ra loa. Bo 2 khung dau cho het tieng "tach".
- Can thu vien Opus co `opus.h` (Library Manager: "esp32_opus" cua sh123). Khong co -> che do AI chi gui cau mau bang chu nhu v4.6.
- ws_lite.h/.cpp: them gui/nhan frame nhi phan (setBinaryBuffer, sendBinary, poll tra 2 = binary).

## v4.7.1
- ai_mode.cpp: sua dong "stk" (ESP-IDF tra ve byte, khong phai word); bo dong "Ban:" trung lap (server da gui lai stt).

## v4.7.2
- ai_mode.cpp: #include <opus.h> truc tiep (Arduino IDE khong tu tim thu vien qua __has_include nen truoc do luon bao "chua cai Opus").

## v4.8
- ai_mode.cpp: bieu cam - nhan `llm.emotion` tu server (happy/laughing/sad/angry/surprised/thinking/loving/sleepy/cool/winking...) va ve mat cuoi o thanh tren (11 kieu).
- Sua chu chong len nhau: tat tu dong xuong dong cua LovyanGFX (setTextWrap(false)) va cat tu dai theo do rong pixel.

## v4.8.1 - AI mat ket noi
- ai_mode.cpp / ws_lite.h: ping WebSocket moi 15 s khi roi; tat WiFi power-save trong che do AI; khi mat ket noi tu dong noi lai moi 2.5 s (khong can bam BOOT), dong loa/mic dung cach, ghi heap vao Serial.

## v4.8.2
- pins.h: AI_BTN_PIN / AI_BTN_ACTIVE_LOW - doi chan nut bam de noi (mac dinh GPIO0 = BOOT). ai_mode.cpp dung 2 macro nay.

## v4.9 - Giao dien "mat" cho che do AI
- ai_mode.cpp: bo cuc moi: thanh tren (RAM/lon/min/PSRAM/stk, pin %, Thoat), mat o giua (2 mat chu nhat bo goc mau cyan + mieng cong; chop mat, mieng nhep nhay khi AI noi, doi hinh theo cam xuc: vui/cuoi/buon/gian/ngac nhien/nghi/yeu/buon ngu/nhay mat; cam = dang nghe), cau tra loi cua AI chay ngang o duoi. Ve qua sprite trong PSRAM (khong nhap nhay, khong ton RAM trong).

## v4.9 - Che do AI: giao dien "mat"
- ai_mode.cpp: man hinh AI la khuon mat lon (2 mat chu nhat bo goc + mieng, mau cyan; cam xuc tu server: vui/cuoi/buon/gian/ngac nhien/suy nghi/yeu/buon ngu/ngau/nhay mat), mat chop dinh ky, mieng nhep khi AI noi (chi day lai vung mieng de khong lam giat am thanh).
- Thanh tren: RAM / lon nhat / min / PSRAM / stack, % pin (GPIO9), nut Thoat. Duoi cung: chu cau tra loi cua AI chay ngang (khong hien cau nguoi dung noi); khi khong co chu thi hien huong dan/trang thai/loi.
- Mau mat: cam khi dang nghe, xanh duong khi buon, do khi gian. Sprite mat va chu nam trong PSRAM.

## v4.9.1
- aichat.cpp: bam app AI Chat -> vao thang che do AI (khong qua man hinh Kich hoat/Che do AI) khi da kich hoat va lan truoc ket noi duoc.
- ai_mode.cpp: neu ket noi that bai (chua kich hoat/token sai) danh dau `need_act` -> lan sau vao app se hien man hinh Kich hoat de kich hoat lai.

## v5.0 - Home 1 hang ngang + anh nen Home tu web
- home.h/.cpp: bo bo cuc luoi 2x3 / 2 trang; Home la 1 hang app ngang o duoi, vuot trai/phai: AI Chat, GPS, Thoi tiet, Media, Nhay nhac, Dong ho, La ban, May tinh, Cai dat. Nen mo 40% de icon doc duoc tren anh. Anh nen JPEG giai ma vao bo dem PSRAM (320x240), giai phong khi roi Home. Doi anh tu web -> Home tu ve lai.
- web_server.cpp: o "Anh nen man hinh Home" trong khu Tai len: chon 1 anh, tu xoay/doi JPEG <=320x240 nhu anh thuong, ghi de `/home_bg.jpg` (LittleFS, khong chiem the SD); nut "Xoa anh nen Home". Route /api/home_bg, /api/home_bg_del.
- config.h/.cpp: HOME_BG_PATH doi thanh /home_bg.jpg; co g_home_bg_dirty.

## v5.0.1 - WiFi ket noi nhanh
- wifi_manager.cpp: truoc day thu tung mang theo thu tu, moi mang cho toi 12 s (mang khong co song -> mat 12 s roi moi sang mang ke) => 20-30 s. Nay: (1) nho mang vua ket noi (profile + kenh + BSSID) va vao thang, timeout 5 s (thuong 1-3 s); (2) neu that bai thi quet 1 lan khong chan, chi thu mang da luu ma THAY duoc, manh nhat truoc; (3) bo cuoc som khi khong thay mang / sai mat khau (sau 2,5 s) thay vi cho het 9 s.

## v5.0.2
- Cai dat > Log: nut "Xoa het" xoa TAT CA muc (ca ok lan loi) va file /applog.txt. (applog_clear_all)

## v5.0.3 - AI mode: "TLS/TCP that bai"
- ws_lite.cpp: thong bao loi kem ma loi mbedTLS + khoi RAM lon nhat con lai (vd "TLS/TCP that bai (-32512) max=27K"), in them Serial.
- ai_mode.cpp: ket noi thu toi 3 lan (cach 1,2 s); neu mat ket noi giua chung roi noi lai bi TLS that bai (RAM phan manh) -> tu khoi dong lai vao che do AI (heap sach). Chi danh dau "can kich hoat lai" khi loi handshake (token sai), khong phai loi mang/TLS.

## v5.0.4 - Anh nen Home khong luu duoc
- web_server.cpp: ghi thang vao /home_bg.jpg (bo buoc .tmp + rename + so sanh totalSize co the sai tren core 3.3.x); tra ve thong bao loi cu the ("Khong mo duoc file nen", "Ghi nen that bai (day bo nho?)", ...) hien tren trang web va ghi vao Cai dat > Log (muc "homebg").

## v5.0.5 - AI mode: TLS -32512 (het RAM)
- ai_mode.cpp: ma -32512 = MBEDTLS_ERR_SSL_ALLOC_FAILED (khong du RAM trong lien tuc). Giu san khoi 44 KB RAM trong ngay dau ai_main (heap con sach) va tra lai ngay truoc khi bat tay TLS, de cac cap phat nho cua audio/Opus/WiFi o giua khong cat vun khoi RAM. In Serial "[AI] giu RAM cho TLS".

## v5.0.6 - mbedTLS dung PSRAM
- ai_mode.cpp: log cho thay luc vao ai_main chi con free=60 KB, max=31 KB (stack 32 KB Opus da chiem khoi lon) -> TLS (2 bo dem 16 KB) khong du -> -32512. Bo "giu RAM"; thay bang mbedtls_platform_set_calloc_free -> moi cap phat TLS nam trong PSRAM (co the tat bang AI_TLS_PSRAM 0).

## v5.0.7 - giam hoat anh khi AI noi
- ai_mode.cpp: khi dang nghe/noi khong chop mat, khong nhep mieng (chi con mat theo cam xuc); chu chay duoi man hinh cap nhat thua hon khi AI noi (45 ms, buoc 6 px). Giam tai CPU/SPI -> het giat am thanh.

## v5.0.8
- ai_mode.cpp: bao pin trong che do AI dung bieu tuong pin ve tay (khung + dau cuc + ruot theo %, xanh/vang/do) giong thanh trang thai, kem so %.

## v5.0.9
- ai_mode.cpp: AI dang noi -> chi nhep mieng (mat khong chop, 200 ms/lan, chi day lai vung mieng); cho / nghe / suy nghi -> hai mat chop nhu cu (2,5-6 s/lan), mieng dung yen.

## v5.1 - pin + bo chu chay
- status_bar.cpp: thanh trang thai (giao dien thuong) dung bieu tuong pin giong che do AI: khung + dau cuc + ruot theo % (xanh / vang <=40% / do <=20%) thay cho bieu tuong font LVGL, kem so %.
- ai_mode.cpp: BO han dong chu chay ngang (mq_add khong lam gi) -> duoi man hinh chi con dong trang thai/huong dan tinh (Giu nut de noi / Dang nghe / Dang suy nghi / loi). Het ve lai 316x30 px lien tuc.

## v5.1.1
- status_bar.cpp: dau cuc pin va than pin nam chung 1 khung (29x12), dau cuc sat than; khoang cach toi so % giam (pad 3 -> 1). Truoc do dau cuc la phan tu flex rieng nen bi tach xa than pin va so %.

## v5.1.2 - AP "smart display" on dinh
- wifi_manager.cpp: khi dang phat AP cau hinh, chi thu ket noi lai WiFi nha moi 45 s (truoc: lien tuc ~3 s/lan, moi lan quet/ket noi STA lam AP chap chon -> dien thoai khong thay "smart display"); neu co thiet bi dang noi vao AP thi khong quet.

## v5.2 - Home ngan keo, Media 2x2, Video, Thoi tiet, Giai tri
- home: icon + ten app sat nhau hon; hang app nam trong ngan keo o day man hinh - keo len de mo, keo xuong (hoac cham thanh nho) de dong; hang van vuot ngang binh thuong. Trang thai mo/dong luu NVS ("home"/"dr_open") nen giu sau khi thoat app hoac khoi dong lai. Them app Giai tri vao hang (truoc Cai dat).
- media: 4 muc (Anh, Video, Nhac, Ghi am) xep luoi 2x2 giua man hinh, icon/ten nho hon, o trong ban mo de lo anh nen.
- video: trinh phat giong may nghe nhac: thanh thoi gian (cham/keo de tua), nut truoc/sau, play tron, Lap / Lap tat ca / Lap 1, Xao tron; het nhom -> tu qua nhom ke.
- weather: nen la canh minh hoa theo thoi tiet + ngay/dem (nang, may, mua, tuyet, dong, suong...) ngoai mau nen.
- games (MOI): app Giai tri gom Ran san moi, Xep hinh, Chim bay, Pha gach - chi dung cam ung. Do hoa kieu tile/sprite NES: hinh 1-bit vai byte + man choi sinh bang thuat toan, khong co file anh nao. Diem cao luu NVS ("games"). Nut < Back o goc trai tren de thoat.
- app_manager.h: them APP_GAMES; applog.cpp: ten app; esp32_smart_screen.ino: dang ky + include games.h.

## v5.2.1
- weather.cpp: sua loi bien dich 'narrowing conversion int -> int8_t' (toa do canh minh hoa > 127) bang cach doi mang sang int16_t.

## v5.3
- media: them nen den mo (50%) sau luoi 2x2, giong ngan keo Home.
- games: menu hien anh nen Home, nen mo sau cac o, nut Back / tieu de dang vien mo.
- games - Chim bay: nhay thap hon (luc vo canh 250 -> 185, trong luc 820 -> 800, ~21 px/lan thay vi ~38 px); khe ong rong hon (74 -> 80) va khe ke tiep chi lech toi da +-65 px so voi khe truoc nen de qua hon.
- games - am thanh (loa codec, bip vuong 16 kHz, task rieng): an diem/qua ong, cham/xoay/roi, xoa dong, pha gach, doi huong, mat mang, het game, len man, va nhac "Ky luc moi!" khi diem vuot diem cao nhat (kem the thong bao tren man hinh). Nut "Am: Bat/Tat" o goc phai tren khi dang choi, luu NVS.
- gps: dong trang thai khi chua co fix hien "tim sat sN ok/MAT eM": N = so ve tinh module dang bao, ok/MAT = co nhan duoc cau NMEA hop le trong 3 s qua hay khong, M = so goi loi checksum (de phan biet loi nguon/nhieu voi chua du thoi gian bat ve tinh).

## v5.4 - app MPU
- La ban doi ten thanh "MPU" (Home + log). Hien thi toan bo thong so cam bien: gia toc XYZ (g), con quay XYZ (do/s), tu truong XYZ (uT) - moi nhom la 1 do thi 3 duong X do / Y xanh la / Z xanh duong kem so lieu so; goc nghieng (pitch/roll), nhiet do MPU, nhiet do BMP, ap suat, do cao, |a|; la ban + huong (do) o goc phai. Calib giu nguyen.

## v5.4.1 - MPU khong co cam bien tu
- mpu: neu MPU khong co AK8963 (MPU6500/6050) thi do thi thu 3 doi tu "Tu truong" sang "Nghieng (P/R)" (pitch do, roll xanh la), an nut Calib; la ban chi chay theo huong di chuyen GPS khi dang di (nhan "GPS"), con lai hien "GPS --".

## v5.5 - man hinh ngu
- screen_sleep.h/.cpp (MOI): "ngu" man hinh = chi tat den nen (lcd.setBrightness(0)); WiFi, GPS, nhac, bao thuc, web... van chay. Cham 2 lan len man hinh de danh thuc; cham danh thuc khong bi gui toi LVGL (khong bam nham vao app).
- home: cham 2 lan len nen Home (ngoai icon va ngan keo) -> ngu ngay. Anh nen Home khong con nhan cham rieng.
- Cai dat > "Man hinh ngu": 15 s / 30 s / 1 phut (mac dinh) / 2 phut / 5 phut / Khong tat. Het thoi gian khong cham -> ngu. Luu NVS ("sleep_s").
- Cac app chay vong lap rieng (video, game) khong bi tu ngu; thoat ra tinh la co thao tac. Bao thuc keu tu bat lai man hinh.
- touch.cpp, config.h/.cpp, timer.cpp, esp32_smart_screen.ino: noi vao screen_sleep.

## v5.5.1
- screen_sleep: tu ngu bo qua app GPS, Nhay theo nhac (visualizer), Thoi tiet, AI chat; roi khoi cac app nay thi dem lai tu dau. Cac app khac ap dung deu.

## v5.5.2 - GPS Trip + Total luu
- gps: Total (tong quang duong) luu NVS ("gps"/"total": ghi moi 60 s neu tang >= 20 m va khi thoat app), khong bi xoa khi vao lai app / khoi dong lai; chi xoa khi "Khoi phuc goc" (config_factory_reset_keep_xiaozhi).
- gps: them Trip ngay tren Total (cot trai dai duoi) = quang duong chuyen di, dat lai moi lan vao app; AVG tinh theo Trip. Cham dai duoi chi dat lai Trip/AVG/MAX, khong dat lai Total.

## v5.5.3
- pin: 100% ung voi 4.1 V (truoc 4.2 V); tu 4.1 V tro len deu hien 100%. Duong cong 0-85% giu nguyen (4.02 V = 85%). Ap dung ca thanh trang thai (status_bar.cpp) va che do AI (ai_mode.cpp).

## v5.5.4 - tat nguon khi het pin
- status_bar.cpp / ai_mode.cpp: pin 0% (<= 3.0 V) doc 2 lan lien tiep (~30-60 s) -> hien thong bao 3 s, tat GPS (gps_sleep), tat loa, tat den nen, ngu sau (esp_deep_sleep). Danh thuc bang nut BOOT. Khong tat han duoc nguon bang phan mem; neu GPS/mach khac van cap dien tu pin thi van ton dong nho.

## v5.6 - GPS: ban do bau troi
- gps: vong tron chan troi (do nghieng MPU) duoc thay bang ban do bau troi (sky plot) tu GPS: doc cau GPGSV, moi ve tinh la 1 cham theo goc ngang/phuong vi (tren = Bac, tam = thien dinh, vong 30/60 do). Mau theo SNR: xanh la >= 35, vang >= 25, cam yeu, xam = thay nhung chua bam. Dung de danh gia vi tri dat ang-ten. Phan thoi gian tu GPS de lam sau.

## v5.6.1
- gps: nhan "Vi do" / "Kinh do" (khong dau); toa do kem N/S (vi do) va E/W (kinh do), vi du 16.46053N 107.60415E; ban do bau troi co du 4 huong N, E, S, W.

## v5.6.2 - bot "khong tim thay" GPS / MPU
- mpu9250: begin() thu toi 6 lan, moi lan khoi phuc bus I2C (9 xung SCL) va thu ca dia chi 0x68 va 0x69.
- touch.cpp: I2C 400 kHz -> 100 kHz (day noi dai on dinh hon; cam ung van nhanh).
- gps: bo khoi tao MPU thua khi vao app GPS (khong con dung do nghieng) - tranh log "mpu khong tim thay" gia; neu luc vao khong thay GPS thi tu quet lai toi 3 lan (cach 12 s) va tu bao "ok" khi nhan duoc NMEA hop le.

## v5.7 - nguon cam bien rieng (TPS63020)
- power.h/.cpp (MOI): sensor_power(bool) bat/tat module buck-boost TPS63020 cap nguon cho GPS + MPU qua chan EN (SENSOR_PWR_PIN = IO21 trong pins.h, muc cao = bat); power_shutdown(): tat loa, den nen, tha chan UART/I2C, cat nguon cam bien (giu EN thap trong luc ngu sau bang gpio_hold) roi ngu sau, danh thuc bang nut BOOT.
- esp32_smart_screen.ino: bat nguon cam bien dau setup(); che do AI giu nguon cam bien TAT (khong can GPS/MPU).
- Cai dat > "Tat nguon": nut tat nguon thiet bi. Pin 0% (status_bar.cpp / ai_mode.cpp) cung dung power_shutdown().

## v5.8 - app "Tai len" (tai/xoa tep qua WiFi nhanh va an toan)
- MOI upload.h/.cpp: app "Tai len" (icon tren Home, AppId APP_UPLOAD). Chi khi dang o app nay web tai len/xoa tep moi hoat dong
  (web_server.cpp tra 403 cho /api/storage, delete, mkdir, upload... neu ngoai app). Ngoai le: khi chua co WiFi nao, ESP phat AP
  "smart display" (192.168.4.1) van mo trang de nhap WiFi.
- Vao app: WiFi.setSleep(false) + TxPower 19.5 dBm; vong lap chinh delay 1 ms; thoat app thi tra ve che do tiet kiem dien va tat web.
- Nut duoi man hinh: chuyen WiFi router <-> WiFi truc tiep (ESP tu phat "smart display", MK 12345678, kenh 40 MHz) -
  WifiMgr::setDirectAP()/isDirectAP(); trong luc truc tiep, quan ly tu ket noi tam dung.
- Man hinh hien IP, thanh phan tram, ten tep, toc do KB/s - MB/s, so tep xong / so tep bi huy.
- Ghi the SD qua dem 64 KB trong PSRAM (truoc: tung manh 1436 B). Manh gui tu trinh duyet tang 128 KB -> 256 KB.
- Tep ghi vao <ten>.tmp, nhan du kich thuoc (size/last) moi doi ten that; sai/thieu -> xoa .tmp. Manh thieu offset bi tu choi (409-like, 500).
- Mat ket noi (dien thoai roi mang, dong trang, ESP mat WiFi, thoat app) -> xoa ngay tep .tmp dang do (UPLOAD_FILE_ABORTED hoac 20 s khong co du lieu).
  Video: moi phan video_G_K co file _wip cho den khi /api/part_done; loi giua chung chi xoa phan dang do, cac phan truoc van xem duoc.
  Vao app luon quet don *.tmp va phan video con _wip (sau mat dien).
- Sua loi xoa thu muc video: truoc day chi xoa toi da 200 tep (phan 2 phut co ~1440 khung) roi rmdir that bai -> nay xoa theo lo den het.
- screen_sleep: khong tu ngu khi dang o app Tai len.

## v5.8.1 - vien cam ung (lap vao hop)
- touch.cpp: vung cham duoc (bi hop che vien) duoc keo gian ra toan man hinh: x' = (x-m)*(W-1)/(W-1-2m), tuong tu y. Ap dung cho moi noi doc cam ung (LVGL, game, video).
- config.h/.cpp: `touch_inset` (px, 0-24, mac dinh 12, NVS "tinset"; khoi phuc goc dat lai 12).
- settings.cpp: muc moi "Vien cam ung" (roller 0/4/8/12/16/20/24 px, co hieu ngay).
- upload.cpp: sua chu bi xuong dong/cat, nen mo dam hon.

## v5.9 - xoay man hinh (lat 180 do)
- MOI autorotate.h/.cpp: MPU doc gia toc ~4 lan/giay; truc X huong len (>0.7 g) = binh thuong, huong xuong (<-0.7 g) = lat 180 do; phai on dinh 0.7 s moi xoay,
  nam ngang/cheo thi giu nguyen. Du lieu video MPU cua ban: dung thang dung ax=+0.99, dao nguoc ax=-1.00.
- display.cpp/.h: display_set_flip() (lcd.setRotation 1 <-> 3), display_flipped(); touch.cpp: lat toa do cam ung khi man hinh lat.
- config: rot_mode (NVS "rotm"): 0 tu dong, 1 tu dong dao chieu, 2 binh thuong, 3 lat 180 do. Mac dinh 0.
- settings.cpp: muc "Xoay man hinh". main: autorotate_init() sau WifiMgr::init(), autorotate_loop() trong loop().
- Khong xoay doc 90/270 do: giao dien cu the 320x240 (toa do pixel co dinh) se vo bo cuc. Game/video chay vong lap rieng nen khong xoay trong luc dang choi.

## v6.0 - Audio FX, Media dang cuon, xoay doc 90 do
- MOI app "Audio FX" (trong Media): phat WAV tu the nho, chinh gain, HPF, EQ 5 bang, nen (compressor), delay, reverb, 7 preset; luu NVS.
  Vao app: ampli loa tren bo TAT (codec van phat) de lay tin hieu ngo vao ampli dua ra ampli ngoai; cong tac "Ampli loa tren bo" bat lai.
  Hieu ung cung ap dung cho audio app khac khi bat (qua AudioMgr).
- Media: dang danh sach cuon (kieu Cai dat): Anh, Video, Nhac, Ghi am, Audio FX.
- Cai dat nhanh (vuot xuong): them nut bat/tat xoay tu dong.
- Xoay man hinh: Ngang / Ngang lat 180 / Doc (chi Media va Audio FX); app khac chi ngang + lat 180. Rotation 6 che do trong Cai dat.
- display: display_set_rotation, screen_w/h, lvgl_set_resolution; touch map theo 4 huong.
- CHUA bien dich/thu tren phan cung.

## v6.1 - Phat MP3
- MOI pcmfile.h/.cpp + minimp3.h (minimp3, CC0): giai ma MP3 tren thiet bi, MP3 luon ra MONO ((L+R)/2); doc ID3v2/ID3v1, thoi luong (Xing/CBR), tua.
- Nhac va Audio FX deu quet va phat .mp3 + .wav qua PcmFile (Audio FX ap dung ca cho MP3). Task phat MP3 dung stack 24 KB.
- Web: MP3 duoc tai len nguyen ban (khong con chuyen sang WAV). Dinh dang khac (flac/ogg/m4a...) van chuyen sang WAV tren trinh duyet.
- Gioi han: chi MPEG Layer 3 (MP3), khong Layer 1/2; chua doc tag ID3 de lay ten bai (dung ten file). CHUA bien dich/thu tren phan cung.

## v6.2 - sua loi + MCP + nghe tu dong
- Sua crash khi phat MP3 (tran stack loopTask: open() khong con giai ma khung, chi doc tieu de).
- Cai dat: thu tu Thu vien, Chan doan, Khong day, Xoay man hinh, Vien cam ung, Man hinh ngu, Slide speed, Khoi phuc goc; bo cac muc con lai.
- Audio FX: sua chu mat mau (dat mau chu ro rang, ke ca danh sach preset). Cam ung man hinh doc: doi chieu 2 truc.
- Nhac: cot LED 16 dai nhay theo pho tan cua am thanh dang phat (khong dung mic) thay cho ten bai o tren cung.
- AI Chat: MCP (get_device_status, set_volume, set_brightness, exit_ai_mode) + nut "Tu nghe" (nghe tu dong, server bat het cau).

## v6.2.1
- AI: dong RAM khong con de len nut "Tu nghe" (chi ve o x 96..184).
- Audio FX: dat mau chu truc tiep tren tung nhan.

## v6.2.2
- Audio FX: thanh truot khong con nhan cham truc tiep; chi doi gia tri khi keo NGANG tren hang (vuot doc chi cuon danh sach).

## v6.3 - Man hinh chao + kiem tra he thong luc khoi dong
- MOI boot_screen.h/.cpp: khi cap dien hoac duoc danh thuc (sau khi tat nguon bang nut) hien logo + 2 dong chu, dong thoi kiem tra 12 muc:
  flash, PSRAM (ghi/doc 128 KB), RAM, man hinh, cam ung, codec ES8311, pin, GPS (nghe NMEA), MPU, BMP280, the SD, WiFi.
  Ket qua ghi vao Cai dat > Chan doan > Log (cung tag voi cac module) va file /boot_log.txt (kem thoi gian, ly do reset). Hien ~2-5 s, xong kiem tra la vao Home.
- Web: nut "Man hinh chao": doi 2 dong chu (tu dong bo dau), doi logo (tu co ve toi da 112x112), ve logo mac dinh, xem log kiem tra.
- Che do AI khong hien man hinh chao (khoi dong toi gian de nhuong RAM).

## v6.3.1
- Sua chop man hinh luc khoi dong/danh thuc: den nen chi bat sau khi panel da xoa den (truoc day lcd.init() bat den nen khi man hinh con hinh cu). Sua mau logo (dao byte RGB565).

## v6.4 - Tang toc tai len anh/video
- Video: moi phan duoc gui thanh 1 tep `frames.pak` (header "VPK1" + so khung + bang offset + cac JPEG) qua /api/upload_chunk?dir=...
  thay vi hang nghin tep NNN.jpg. Trinh duyet lay khung bang requestVideoFrameCallback (khong seek tung khung; thieu thi seek bu).
  video.cpp doc truc tiep tu goi; thu muc video kieu cu (NNN.jpg) van phat binh thuong.
- Anh: chuan bi (giai ma/thu nho/nen) truoc toi 2 anh ke tiep trong khi gui anh hien tai.
- web_server.cpp: /api/upload_chunk nhan them tham so `dir`.

## v6.5 - Man hinh doc cho tat ca app
- autorotate: moi app duoc xoay doc, tru Anh va Video (chi ngang). Game tu ep ngang trong luc choi roi tra lai huong cu.
- home.cpp: ngan keo doc = luoi 3 cot x 2 hang (cuon doc); anh nen khong xoay (can giua).
- settings.cpp: do rong cac dong/danh sach/o nhap theo man hinh (macro FW), nut Test loa nho lai o man doc.
- visualizer.cpp: cot hep hon + nhieu doan hon (24) o man doc; nen can giua.
- aichat.cpp, upload.cpp, games.cpp: bo cuc theo chieu rong man hinh (nut xuong hang rieng o man doc).
- calculator.cpp (doc): cot phai + - * /, nut C o goc tren phai.
- Thanh trang thai (icon chi hien khi bat, pin dung) va nguon gio (WiFi > GPS; app GPS uu tien GPS) da co san, giu nguyen.
- boot_screen.cpp: man chao o man doc duoc can giua theo chieu doc (them do lech y = (cao - 240) / 2).

## v6.5.1
- app_manager.cpp: sua loi tu khoi dong lai (Guru Meditation LoadProhibited, EXCVADDR 0x20) khi xoay man hinh: reenterCurrent() xoa man hinh dang hien roi lv_scr_load() voi act_scr = NULL. Nay nap man hinh tam truoc khi onExit()/onEnter().

## v6.6
- autorotate.cpp: luoi an toan - neu huong giao dien app (luc dung) lech huong man hinh hien tai thi tu dung lai giao dien; neu do phan giai LVGL lech man hinh thi cap nhat lai. In log `[ROT] ...` de chan doan.
- app_manager.cpp: ghi nho huong luc dung giao dien (autorotate_note_built).
- esp32_smart_screen.ino: do phan giai LVGL luc khoi dong theo huong that (truoc day co dinh 320x240 -> sai khi khoa che do doc); in "(ban 6.6)" o dau log de biet dung ban.
- calculator.cpp (doc): nut/khoang cach nhet vua 320 px (ket thuc y=309), man hinh khong cuon.
- gps.cpp, touch.cpp, weather.cpp: them #include "display.h" (loi bien dich 'screen_h was not declared' o gps.cpp).


## v6.7
- Sua loi tai video bi huy khi web dang chuan bi: web chi tao thu muc phan video tren thiet bi NGAY TRUOC khi gui (truoc do chup khung hinh + tach am thanh xong het), nen watchdog 20 s khong con huy nham.
- Them app Radio (radio.cpp/.h, APP_RADIO): phat luong MP3 http/https qua WiFi (minimp3, tron mono, tu doi ve 44.1 kHz), co cot LED pho, danh sach dai.
  Dai mac dinh: SomaFM, Radio Paradise. Muon them dai: tao /radio.txt tren the SD, moi dong "Ten|URL" (toi da 12 dai, ten khong dau).
  Khong ho tro AAC/HLS (.m3u8) nen cac dai VOV (HLS) chua nghe duoc; can luong MP3.

## v6.8 - Tieng Viet co dau
- Them font Inter co day du tieng Viet (vi_font_10/12/14/16/20/24.c + vi_font.h), tao tu gen.py; ky hieu LV_SYMBOL va ky tu thieu lay tu montserrat (fallback).
- Theme LVGL mac dinh (nut, ban phim, hop thoai) dung vi_font_14; moi lv_font_montserrat_10..24 trong cac app da doi sang vi_font_*.
- Toan bo chu giao dien LVGL (Home, Cai dat, Radio, Nhac, Thoi tiet, Dong ho/Bao thuc, GPS, Ghi am, Tai len, Video, ...) da viet co dau.
- Giu nguyen khong dau (do dung font tich hop cua LovyanGFX, chi ve duoc ASCII): man hinh khoi dong, che do AI (ai_mode), va chu ve trong luc choi game (khung game).
- Ten thanh pho luu ASCII (khoa tra cuu toa do) nhung hien thi co dau qua vi_city().
- Sua APP_NAMES thieu "radio" (applog) sau khi them app Radio.
- Anh nen (Home/Games/Upload) khi man hinh doc: giu kieu ngang, thu nho vua chieu rong (zoom 75%), khong cat.
- Cai dat > Khong day: man doc dat IP xuong dong rieng, cong tac gat nho 44x22, gian hang 58 px (het che IP).
- Giai tri: them 4 tro choi DOC (2048, Nhay cao, Dua xe, Ban may bay; tu chuyen man hinh doc khi choi), menu cuon doc (8 tro), nut Tam dung (thanh tren, cham man hinh de tiep tuc) cho tat ca tro. Sua lo chu co dau lot vao phan ve game (LovyanGFX chi ASCII).
- v6.9: app Bản đồ (mapapp.cpp/h): bản đồ online Esri, kéo/zoom, đường/vệ tinh, chấm GPS, cache thẻ SD /map
- v6.9.1: sua o vuong (thieu dau): theme boc ngoai ep vi_font_14 len moi man hinh + lop tren cung (hop thoai, roller, nut, label thuong); game ve chu ASCII tu dong bo dau (fold_ascii)
- v6.9.2: Ban do: uu tien HTTP (cong 80) vi HTTPS can ~34KB RAM trong (log 'het RAM can 16717B'), chi dung TLS khi may chu bat buoc va du RAM; stack task 10KB; dung som sau 3 o loi mang; tag applog 'ban do' ASCII
- v6.9.3: Ban do: sua kiem tra RAM (MALLOC_CAP_8BIT, truoc do tinh ca IRAM), hien ly do HTTP that bai, nhan 2 dong; them tools/tai_ban_do.py tai san o ban do tu PC vao the SD (/map)
- v6.9.4: go bo app Ban do (xoa mapapp.h/.cpp va cac dang ky)
- v7.0: App Ban do (khong can the nho): o ban do Esri qua WiFi (HTTP truoc, HTTPS sau; mbedTLS cap phat trong PSRAM), bo nho tam 48 o trong PSRAM, keo/cham 2 lan phong to/nut +-/duong-ve tinh/danh sach 12 thanh pho/GPS/thuoc ty le; nho vi tri lan truoc
- v7.1: AI Chat treo: nghi do xin stack 32KB that bai (khoi RAM lien tuc <32KB) -> loopTask bi xoa im lang. Sua: xin stack truoc khi WifiMgr::init() (chuyen vao ai_main), thu 32/28/24KB, that bai thi bao tren man hinh + khoi dong lai vao UI thuong; in [AI] free/max ra Serial; JPEGDEC cua Ban do cap phat PSRAM (bot .bss)
- v7.2: Ban do luu o len the SD (/map/s0/<z>/<x>/<y>.jpg, chi kieu Duong, doc SD truoc khi goi mang) + nut 'Tai ve the nho' tai san z10..z17 cho Hue / Da Nang / Ha Noi / Bac Giang (~32.500 o, ~1 GB; ban kinh z10-14: 30km, z15: 20, z16: 15, z17: 8), co tien do/dung/tiep tuc; them Bac Giang vao danh sach thanh pho; tools/tai_ban_do.py tai tren PC (--preset 4tp)
- v7.3: Ban do: cham vi tri luon hien (ke ca luc dang tai o), tu bam theo GPS khi di chuyen (anh dich muot, ve lai khi lech >40px), KHONG bam khi dang keo; roi tay 20 s tu bam lai; nut GPS sang xanh khi dang bam theo
- v7.4: Radio: them/xoa dai qua trang web (nut Radio: tim radio-browser, Nghe thu, Them; luu /radio.txt tren SD, toi da 40 dai, chi MP3). Ban do: GPS vao nhanh hon (nho baud lan truoc, doi baud sau 1.2 s), tan suat tu dong 1-5 Hz theo HDOP/ve tinh nhu app GPS, vong toc do (kieu bien bao) tren thuoc ty le, quang duong di trong Ban do cong vao Total cua app GPS. Ghi am: loc DC + AGC (toi da +30 dB) + gioi han mem
- v7.5: Ban do: dong duoi hien 'x Hz  N sat' / 'tim sat sN ok eN' nhu app GPS (thay toa do), khong tat man hinh khi o trong app Ban do. App GPS: them dong Do cao (doc: giua Total va MAX; ngang: cot 3), ngang xep MAX Sp tren / AVG duoi. The SD: thu 4-bit 40MHz truoc (tu kiem tra ghi/doc 256KB, loi thi ha 20MHz...), them nut 'Toc do SD' trong Thu vien (do ghi/doc MB/s)
- v7.6: Ban do: tai/xoa ban do cho 34 tinh/thanh (sau sap nhap), moi thanh pho 1 nut Tai -> doi thanh Xoa khi da tai xong (trang thai + dung luong luu /map/idx.txt), gioi han 5 GB (vuot thi bao can xoa ban do cu), xoa chay nen co hoi lai. GPS log hanh trinh: gpslog.cpp ghi /gpslog/YYYYMMDD_HHMMSS.csv (UTC+0: time_utc,lat,lon,alt_m,speed_kmh,course_deg), ghi khi mo app GPS/Ban do va fix tot, toi da 5 GB tu xoa file cu nhat, xoay file 20 MB; trang web nut 'Log GPS': bat/tat, tai CSV, doi sang GPX ngay tren dien thoai, xoa
- v7.7: GPS log ghi dung 3 diem/giay: khi bat log, tan suat GPS giu co dinh 3 Hz trong app GPS/Ban do (tat tu dong 1-5 Hz); bo qua che do 1 diem/5 s khi dung yen; roi app thi tra GPS ve 1 Hz. Neu module chi chay 9600 baud (toi da 2 Hz) thi ghi theo toc do do
- v7.8: GPS log ghi MOI lan GPS cap nhat theo tan suat tu dong 1-5 Hz (huy che do co dinh 3 Hz cua v7.7); khong ghi thua 1 diem/5 s khi dung yen
- v7.9: Man hinh chao hien tieng Viet co dau (ve bang font vi_font_* truc tiep, tu chon co chu vua be rong); trang web cho nhap co dau (20 / 36 ky tu), nhan tien do 'Đang khởi động / Sẵn sàng / LỖI' co dau
- v8.0: Che do AI: giu nguon cam bien BAT (cam bien tat nguon keo bus I2C chung xuong -> mat cam ung 'No controller found' va ES8311 khong thay). GPS log: bat dau ghi khi toc do >= 5 km/h, ghi lien tuc, dung khi toc do < 1 km/h trong 2 giay
- v8.1: Bat nguon cam bien ngay dau setup() (truoc config/LittleFS/display/touch/kiem tra, ca che do AI)
- v8.2: Kiem tra BMP280 luc khoi dong: doi lan do dau xong (toi da 200 ms) thay vi doc ngay sau khi cau hinh -> het bao 'khong doc duoc'
- v8.3: Xep hinh, Chim bay, Pha gach, 2048 choi duoc o ca man hinh ngang va doc (bo cuc tu thich ung theo huong dang dung, khong ep xoay man hinh); chim bay: khe ong luon nam tren mat dat; pha gach doc: 7 cot x 8 hang
- v8.4: Trang web Man hinh chao: sua dong huong dan cu ('chi hien thi chu khong dau') thanh huong dan co dau
- v8.5: Trang web doi giao dien sang dang tab kieu hop thoai Properties cua Windows (WiFi, Tai len, Thanh pho, Man hinh chao, Radio, Log GPS); chi hien 1 tab, mac dinh Tai len; dung luong + danh sach file nam trong tab Tai len
- v8.6: App GPS: them dong ngay gio dd/mm/yy hh:mm (UTC+7) ngay trong khung toc do (hien ca khi GPS tat). Trang web Log GPS: nut Video tao video tu log ngay tren trinh duyet dien thoai (ve lai giao dien app GPS: toc do 7 doan, Trip/MAX/AVG/do cao/vi-kinh do, huong di chuyen trong vong tron, ngay gio UTC+7; thong so khong luu (Total, so ve tinh) hien dau *); co ban MP4/WebM ghi thoi gian thuc va ban AVI MJPEG tao nhanh; chon bo cuc doc/ngang, nen toi hoac xanh la
- v8.7: Video tu log GPS chi tao bo cuc doc 3:4 (bo lua chon ngang)
- v8.8: Dong ghi chu dau file log GPS chi ghi 'time = UTC+0' (bo giai thich gio Viet Nam)
- v8.9: App Ban do: nut "Đến" (goc tren trai) mo ban phim so nhap toa do "vi do, kinh do" -> "Tim" (ghim do + nhay toi diem), "Dan" (duong thang tu vi tri GPS toi diem + khoang cach, huong, ETA, goi y re), "Xoa". Diem den luu NVS.
- v9.0: Toi uu tai nguyen: thanh trang thai chi cap nhat 5 lan/giay va khong dat lai mau bieu tuong WiFi moi vong lap (truoc ~200 lan/giay -> LVGL ve lai lien tuc); nhan dong ho Ghi am chi cap nhat khi doi chu; man hinh ngu -> vong lap chinh 30 ms va tat doc MPU; (sua) loi trung ham hav_m
- v9.1: Radio / Nhac / Audio FX: khi RAM trong con it (khoi lon nhat < stack can, log "het RAM: can 28672B") thi tu dong dat stack task trong PSRAM (task_util.h) thay vi bao loi; Nhac/Audio FX nay bao loi dung neu khong tao duoc task
- v9.2: Nhap toa do o app Ban do chap nhan do*phut*giay (phim * ngan cach, vd 16*29*8.6, 107*33*43.3 = dang Google Maps 16°29'08.6"N 107°33'43.3"E); them goi y tren man hinh nhap
- v9.3: Sua video log GPS hien gio UTC+0 thay vi UTC+7: dong thoi gian trong CSV thieu chu Z nen trinh duyet hieu la gio dia phuong. Log moi ghi them Z; web coi log cu (khong Z) la UTC; GPX cung them Z
- v9.4: Trang web: thanh tien do khi tao video tu log GPS (phan tram, so khung / thoi gian con lai)
- v9.5: Ban phim nhap toa do: them lai phim "Dau cach" (rong), giu phim * cho do-phut-giay; bo cuc 5 hang
- v9.6: App moi "Hồng ngoại": duyệt /ir tren the SD (dinh dang Flipper .ir, toi da 1 GB, hien dung luong), phat NEC/NECext/Samsung32/SIRC/RC5/RC6/raw, hoc lenh tu remote that (mat thu IO2, luu /ir/Learned), "Do" ma tu dong (gui lenh Power lan luot, bo ma trung, tim loai phu hop); phat IO14 (LEDC 36-40 kHz)
- v9.7: Hong ngoai: them Kaseikyo (Panasonic) va NEC42 (≈98,7% nut trong Flipper-IRDB phat duoc; chua ho tro RCA, Pioneer); Web: tab "Hồng ngoại" chon file zip/.ir/thu muc tren dien thoai (giai nen zip trong trinh duyet, loc theo hang/loai) tai len /ir, xem dung luong va xoa theo thu muc (can mo app Tai len)
- v9.8: Thoi tiet dung vi tri gan nhat thay thanh pho co dinh: uu tien vi tri GPS luu lan cuoi (<24 gio, tu luu khi app GPS/Ban do co fix tot), neu khong co thi dinh vi theo IP cua WiFi (ip-api.com, du phong ipwho.is, luu 6 gio theo tung WiFi), roi moi den GPS cu / Ha Noi; ten hien thi = thanh pho gan nhat (<60 km) hoac ten tu IP; ap suat mat bien o app GPS cung dung vi tri nay; Web: bo tab "Thanh pho". File MOI: location.h, location.cpp
- v9.9: Hong ngoai: nut "Do" cho chon loai thiet bi truoc (Tivi, Dieu hoa, Quat... hoac Tat ca), moi ma dung 1 giay; man hinh Do gon, khong can cuon (ten model chay ngang, 4 nut 2x2 giu nguyen thu tu); sua mau nut tren web
- v9.10: App Hong ngoai chi chay o dang doc (autorotate ep ve doc khi may dang ngang)
- v9.11: Giam ap luc RAM trong: (1) Ghi am / Audio FX / Video tam tat WiFi khi vao (nhu Nhac), bat lai khi thoat; (2) HTTPS cua Thoi tiet, dinh vi IP va AI Chat OTA dung PSRAM cho mbedTLS (tls_psram.h, MOI), khong con ngon ~35-40 KB RAM trong; (3) Ban do: het RAM trong thi stack task dat trong PSRAM (task_util.h)
- v9.12: Radio: bo dem 64 KB (PSRAM), dung phat va nap lai khi can bo dem thay vi phat tung manh, tu noi lai toi 6 lan khi mat luong, phat not phan con trong bo dem khi may chu ngat; Nhat ky RAM: danh dau THIEU khi khoi lon nhat < 20 KB (truoc day 8 KB nen luon 'binh thuong')
- v9.13: 2 app moi: "Quet camera" (quet WiFi, cham diem nghi ngo theo ten mang / hang theo MAC / mang mo, cham 1 dong de do vi tri bang cuong do tin hieu) va "Xuyen tuong" (cam bien WiFi CSI y tuong RuView: phat hien chuyen dong va nhip tho giua may va router, can ket noi WiFi + hieu chuan). File MOI: wifi_tools.h, wifi_tools.cpp, oui_cam.h
- v9.14: Web tab WiFi: them nut "Chi ket noi (khong luu mang)" (WifiMgr::connectTemp): ket noi tam, khong ghi vao danh sach WiFi da luu; Quet camera: the 3 dong theo mau; Xuyen tuong: bo loc MAC + kich thich xen ke DNS/cong dong
- v9.15: mat khau AP rieng tung may (ngau nhien, luu NVS, hien tren man hinh Khong day + app Tai len, thay '12345678'); mat khau trang web (Basic auth, user admin) dat o Cai dat > Cau hinh AI & Web, trong = tat; reset goc xoa mat khau web.
- v9.16: sua loi v9.15 - o mat khau web khong co duong vao: them muc 'Mat khau web' trong menu Cai dat (trang rieng, co ban phim tren man hinh).
- v9.17: trang 'Mat khau web' chi dung ngang (ep ngang, tu tra huong khi thoat), ban phim phu toan man hinh, o nhap o tren cung; bam OK de luu.
- v9.18: sua ban phim trang Mat khau web chi hien hang tren: callback nghe LV_EVENT_ALL nen thu ban phim ngay moi su kien; nay chi dong khi OK/huy.
- v9.19: o nhap mat khau web ha xuong (khong bi thanh trang thai che), ban phim phim rong hon (giam le/khoang cach).
- v9.20: ban phim mat khau web: tat lap phim khi giu + kich hoat khi nha tay + chong doi 150 ms (1 cham ra 4-9 ky tu); web: collectHeaders(Authorization) de dang nhap Basic chac chan duoc nhan.
- v9.21: sua loi bien dich v9.20: LV_BTNMATRIX_CTRL_REPEAT_DISABLE khong co trong LVGL 8.4 -> dung LV_BTNMATRIX_CTRL_NO_REPEAT.
- v9.22: sua mat khau AP doi moi lan khoi dong (Preferences::getString tra do dai gom '\0' = 9 nen kiem tra !=8 luon sai); nay chi tao moi khi khoi phuc cai dat goc (WifiMgr::resetApPass).
- v9.23: doi ten app 'Quet camera' thanh 'Cuong do wifi' (icon Home).
- v9.24: ten app tren Home: 'WiFi power' (ten cu qua dai).
- v9.25: App MOI 'BMS pin' (bms_jk.h/.cpp + bms_jk_parse.h): ket noi BLE toi JK BMS, CHI DOC (chi gui lenh yeu cau 0x96/0x97). Home: vong cung % pin, ap/dong, cell cao/thap/chenh, dung luong, nhiet, cong suat, thoi gian con lai. Status: thong so chinh co dinh + chon doc lap dien ap/dien tro cell. Quet/chon BMS luu NVS 'jkbms'. Tam tat WiFi khi vao (nhu Nhac), chi dung doc, can bat Bluetooth o thanh trang thai.
- v9.26: BMS pin: nut Quay lai / Trang chu / Trang thai bang tieng Viet.
- v9.27: BMS pin: nhap ma PIN ghep doi (trang Quet > 'Ma PIN BMS', ban phim so toan man hinh nhu mat khau web, luu NVS jkbms/pin; chi dung khi co PIN: BLESecurity IO_CAP_IN + callback onPassKeyRequest). CHUA thu voi BMS that doi PIN.
- v9.28: sua crash app BMS: (1) BLEDevice::init() that bai ('hci inits failed') van goi getScan() -> con tro rong LoadProhibited; nay kiem tra ket qua, bao 'BLE loi khoi tao' + RAM trong; (2) lenh async den muon sau khi thoat app (bam Back/Trang chu 2 lan) dung con tro UI da xoa; (3) bao mat PIN bat ca cho NimBLE (thu vien dang dung NimBLE, khong phai Bluedroid).
- v9.29: I2S thieu RAM trong (log AI chat: i2s_alloc_dma_desc failed lap lai moi ~67 ms) -> audio_manager thu DMA 6x256 roi 4x128 roi 3x64; ai_mode chi thu lai outOpen moi 1,5 s
- v9.30: CHE DO BMS (nhu che do AI): vao app BMS -> khoi dong lai toi gian (khong WiFi/web/kiem tra SD+cam bien), BLE khoi tao truoc het; Quay lai -> khoi dong lai binh thuong
- v9.31: che do AI tu bat WiFi, che do BMS tu bat Bluetooth (chi trong RAM; khoi dong lai binh thuong theo cai dat cu)
- v9.32: app BMS ve bang LovyanGFX (KHONG LVGL) trong che do BMS: sprite 240x320 PSRAM, chu co dau ve bang font vi_font_*, giu nguyen man Trang chu/Trang thai/Chon thiet bi/Nhap PIN; app BMS trong giao dien thuong chi la cong vao (khoi dong lai); bo guard bms_mode o loop/WiFi
- v9.33: sua loi bien dich bms_jk.cpp: sprite s_fb trung ten bo dem khung BLE s_fb[400] -> doi thanh s_spr
- v9.34: sap xep lai app Home: AI Chat, BMS, GPS, Ban do, Thoi tiet, Media, Giai tri, Hong ngoai, roi cac app con lai
- v9.35: app BMS: gop 2 nut Trang chu/Trang thai thanh 1 nut doi qua lai, dat ngay duoi nut Quet; bo thanh nav duoi (them cho cho lua cell)
