#include "radio.h"
#include "gpslog.h"
#include "web_server.h"
#include <WiFi.h>
#include <WebServer.h>
#include <SD_MMC.h>
#include "sd_card.h"
#include "config.h"
#include "wifi_manager.h"
#include <LittleFS.h>
#include "applog.h"
#include "boot_screen.h"
#include <esp_heap_caps.h>
#include <esp_wifi.h>

WebServer server(80);
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="vi">
<head>
    <meta charset="UTF-8"><meta name="viewport" content="width=device-width, initial-scale=1.0"><title>Smart Display</title>
    <style>
        body { font-family: Arial; background: #f4f6f8; margin: 0; padding: 20px; }
        .container { max-width: 600px; margin: auto; background: white; padding: 20px; border-radius: 12px; box-shadow: 0 4px 10px rgba(0,0,0,0.1); }
        h2 { text-align: center; color: #0D1117; }
        .btn-group { display: flex; gap: 10px; margin-bottom: 20px; flex-wrap: wrap; }
        .btn { flex: 1; padding: 12px; border: none; border-radius: 8px; font-size: 16px; color: white; cursor: pointer; min-width: 100px; font-weight: bold; background: #6E7681;}
        .btn-wifi { background: #58A6FF; } .btn-upload { background: #3FB950; }
        .storage-bar { background: #DA3633; color: white; padding: 12px; border-radius: 8px; text-align: center; margin-bottom: 20px; }
        .file-list { list-style: none; padding: 0; margin: 0; background: #000; color: white; border-radius: 12px; max-height: 350px; overflow-y: auto; }
        .file-item { display: flex; justify-content: space-between; padding: 12px; border-bottom: 1px solid #333; align-items: center;}
        .btn-del { background: #DA3633; color: white; border: none; padding: 6px 10px; border-radius: 4px; cursor: pointer; }
        .tabs { display: flex; flex-wrap: wrap; gap: 3px 2px; margin: 12px 0 0 0; padding: 0; position: relative; z-index: 1; }
        .tab { flex: 1 1 28%; padding: 9px 6px; font-size: 14px; background: #e9e9e9; color: #222; border: 1px solid #adadad; border-radius: 5px 5px 0 0; cursor: pointer; margin-bottom: -1px; }
        .tab:hover { background: #dcecfc; border-color: #7eb4ea; }
        .tab.active { background: #fff; border-bottom: 1px solid #fff; font-weight: bold; color: #000; }
        .panel { border: 1px solid #adadad; background: #fff; padding: 14px; border-radius: 0 0 6px 6px; min-height: 160px; }
        .form-group { display: none; background: transparent; padding: 0; margin: 0; }
        .form-group select { padding: 8px; width: 100%; border-radius: 4px; border: 1px solid #ccc; }
        .progress { width: 100%; background: #ccc; height: 10px; border-radius: 5px; display: none; margin-top: 10px; }
        .progress-bar { height: 100%; background: #3FB950; width: 0%; border-radius: 5px; }
        #status-text { font-size: 12px; color: #555; margin-top: 5px; text-align: center; }
    </style>
</head>
<body>
<div class="container">
    <h2>Smart Display</h2>
    <div class="tabs">
        <button class="tab" data-t="wifi-form" onclick="toggle('wifi-form')">WiFi</button>
        <button class="tab active" data-t="upload-area" onclick="toggle('upload-area')">Tải lên</button>
        <button class="tab" data-t="boot-form" onclick="toggle('boot-form'); bootLoad()">Màn hình chào</button>
        <button class="tab" data-t="radio-form" onclick="toggle('radio-form'); radioLoad()">Radio</button>
        <button class="tab" data-t="gl-form" onclick="toggle('gl-form'); glLoad()">Log GPS</button>
        <button class="tab" data-t="ir-form" onclick="toggle('ir-form')">Hồng ngoại</button>
    </div>
    <div class="panel">
    <div id="boot-form" class="form-group">
        <b>Màn hình khởi động</b> <span style="font-size:12px; color:#555">(hiện khi cấp điện / bật lại sau khi tắt nguồn, kèm kiểm tra hệ thống)</span>
        <input type="text" id="bootTitle" maxlength="20" placeholder="Dòng chữ lớn (tối đa 20 ký tự, có dấu)" style="margin-top:8px; padding:8px; width:100%; box-sizing:border-box">
        <input type="text" id="bootTag" maxlength="36" placeholder="Dòng chữ nhỏ (tối đa 36 ký tự, có dấu)" style="margin-top:8px; padding:8px; width:100%; box-sizing:border-box">
        <div style="font-size:12px; color:#555; margin-top:4px">Hỗ trợ tiếng Việt có dấu (cần firmware 7.9 trở lên). Chữ đã lưu trước đây là không dấu thì nhập lại rồi bấm Lưu chữ.</div>
        <button class="btn btn-upload" onclick="bootSaveText()" style="width:100%; margin-top:8px">Lưu chữ</button>
        <div style="margin-top:12px; padding-top:10px; border-top:1px solid #aaa"><b>Logo</b> <span style="font-size:12px; color:#555">(tự co về tối đa 112×112; nền trong suốt sẽ thành nền tối)</span></div>
        <input type="file" id="bootLogoInput" accept="image/*,.heic,.heif,.avif,.bmp,.gif,.webp,.svg" onchange="bootPreview()" style="margin-top:8px">
        <canvas id="bootPrev" width="112" height="112" style="display:block; margin:8px auto; background:#0D1117; border-radius:6px"></canvas>
        <button class="btn btn-upload" onclick="bootSetLogo()" style="width:100%" id="btnBootLogo">Đặt làm logo khởi động</button>
        <button class="btn" onclick="bootDelLogo()" style="width:100%; margin-top:8px; background:#6E7681">Về logo mặc định</button>
        <button class="btn btn-wifi" onclick="bootShowLog()" style="width:100%; margin-top:12px">Xem log kiểm tra lần khởi động gần nhất</button>
        <pre id="bootLog" style="display:none; background:#0D1117; color:#c9d1d9; padding:10px; border-radius:6px; font-size:12px; white-space:pre-wrap; max-height:260px; overflow:auto; margin-top:8px"></pre>
        <div id="boot-status" style="font-size:12px; color:#555; margin-top:8px; text-align:center"></div>
    </div>
    <div id="wifi-form" class="form-group">
        <button class="btn btn-wifi" onclick="scanWifi()" style="width:100%" id="btnScan">Quét mạng WiFi</button>
        <select id="wifiSelect" size="5" style="margin-top:10px; padding:6px; width:100%; display:none"></select>
        <input type="text" id="wifiSsid" placeholder="Tên WiFi (SSID)" style="margin-top:10px; padding:8px; width:100%; box-sizing:border-box">
        <input type="password" id="wifiPass" placeholder="Mật khẩu" style="margin-top:8px; padding:8px; width:100%; box-sizing:border-box">
        <button class="btn btn-upload" onclick="saveWifi()" style="width:100%; margin-top:10px">Lưu &amp; kết nối</button>
        <button class="btn" onclick="tempWifi()" style="width:100%; margin-top:6px">Chỉ kết nối (không lưu mạng)</button>
        <div id="wifi-status" style="font-size:12px; color:#555; margin-top:8px; text-align:center"></div>
        <div style="margin-top:10px; font-weight:bold">WiFi đã lưu</div>
        <ul id="wifi-saved" style="list-style:none; padding:0; margin:5px 0 0 0"></ul>
    </div>
    <div id="ir-form" class="form-group">
        <b>Hồng ngoại - dữ liệu lệnh</b> <span style="font-size:12px; color:#555">(tải file .ir vào thư mục /ir trên thẻ SD, tối đa 1 GB; mở app "Tải lên" trên thiết bị trước)</span>
        <div style="font-size:12px; color:#555; margin-top:6px">Nguồn gợi ý: kho <b>Flipper-IRDB</b> trên GitHub (giấy phép CC0). Tải file zip về điện thoại rồi chọn trực tiếp ở đây, không cần giải nén. Chọn được: file .zip, nhiều file .ir hoặc cả thư mục.</div>
        <div style="margin-top:8px">File .zip / .ir: <input type="file" id="irFiles" accept=".zip,.ir" multiple></div>
        <div style="margin-top:6px">Cả thư mục: <input type="file" id="irDir" webkitdirectory multiple></div>
        <input type="text" id="irFilter" placeholder="Chỉ lấy đường dẫn chứa (cách nhau dấu phẩy), vd: tvs,acs,samsung,daikin. Trống = tất cả" style="margin-top:8px; padding:8px; width:100%; box-sizing:border-box">
        <label style="display:block; margin-top:6px; font-size:13px"><input type="checkbox" id="irSkipConv" checked> Bỏ thư mục <b>_Converted_</b> (khoảng 7000 file, 55 MB, chuyển đổi từ nguồn khác)</label>
        <button class="btn btn-upload" id="irGo" onclick="irStart()" style="width:100%; margin-top:8px">Tải lên thiết bị</button>
        <button class="btn" onclick="irStop()" style="width:100%; margin-top:6px; background:#DA3633">Dừng</button>
        <div style="height:16px; background:#ddd; border:1px solid #adadad; border-radius:8px; overflow:hidden; margin-top:8px"><div id="ir-fill" style="height:100%; width:0%; background:#238636"></div></div>
        <div id="ir-msg" style="font-size:13px; margin-top:4px"></div>
        <div style="margin-top:12px; padding-top:10px; border-top:1px solid #aaa"><b>Dữ liệu trên thẻ</b> <button class="btn" onclick="irInfo()" style="margin-left:6px; flex:none; padding:6px 12px; font-size:14px">Cập nhật dung lượng</button></div>
        <div id="ir-store" style="margin-top:6px; font-size:13px"></div>
    </div>
    <div id="radio-form" class="form-group">
        <b>Đài radio online</b> <span style="font-size:12px; color:#555">(chỉ phát được luồng MP3; lưu trong thẻ nhớ, tối đa 40 đài)</span>
        <div style="margin-top:10px"><b>Tìm đài</b> <span style="font-size:12px; color:#555">(điện thoại cần có Internet, dữ liệu từ radio-browser.info)</span></div>
        <input type="text" id="radioQ" placeholder="Tên đài (để trống = đài phổ biến nhất)" style="margin-top:6px; padding:8px; width:100%; box-sizing:border-box">
        <select id="radioCC" style="margin-top:6px; padding:8px; width:100%">
            <option value="VN">Việt Nam</option><option value="">Tất cả quốc gia</option>
            <option value="US">Mỹ</option><option value="GB">Anh</option><option value="JP">Nhật Bản</option>
            <option value="KR">Hàn Quốc</option><option value="FR">Pháp</option><option value="DE">Đức</option>
        </select>
        <button class="btn btn-wifi" onclick="radioSearch()" style="width:100%; margin-top:6px">Tìm</button>
        <div id="radio-results" style="margin-top:8px"></div>
        <div style="margin-top:12px; padding-top:10px; border-top:1px solid #aaa"><b>Thêm thủ công</b></div>
        <input type="text" id="radioName" maxlength="36" placeholder="Tên đài" style="margin-top:6px; padding:8px; width:100%; box-sizing:border-box">
        <input type="url" id="radioUrl" placeholder="Địa chỉ luồng MP3 (http://... hoặc https://...)" style="margin-top:6px; padding:8px; width:100%; box-sizing:border-box">
        <button class="btn btn-upload" onclick="radioAddManual()" style="width:100%; margin-top:6px">Thêm đài</button>
        <div id="radio-status" style="font-size:12px; color:#555; margin-top:8px; text-align:center"></div>
        <div style="margin-top:10px; font-weight:bold">Đài trên thiết bị</div>
        <ul id="radio-list" style="list-style:none; padding:0; margin:5px 0 0 0"></ul>
        <div style="font-size:12px; color:#555; margin-top:6px">Thay đổi có hiệu lực khi mở lại app Radio.</div>
    </div>
    <div id="gl-form" class="form-group">
        <b>Log hành trình GPS</b> <span style="font-size:12px; color:#555">(mở app GPS hoặc Bản đồ: tự bắt đầu ghi khi tốc độ ≥ 5 km/h, dừng khi tốc độ về 0 trong 2 giây; thời gian UTC+0, giờ Việt Nam = UTC+7)</span>
        <div id="gl-status" style="font-size:13px; color:#333; margin-top:8px"></div>
        <button class="btn" id="gl-en" onclick="glToggle()" style="width:100%; margin-top:6px; background:#6E7681; color:#fff"></button>
        <ul id="gl-list" style="list-style:none; padding:0; margin:8px 0 0 0"></ul>
        <div id="gl-vopt" style="display:none; margin-top:12px; padding:10px; border:1px solid #adadad; border-radius:6px; background:#fafafa">
            <b>Tạo video từ log</b> <span id="gl-vname" style="font-size:12px; color:#555"></span>
            <div style="font-size:12px; color:#555; margin:4px 0 8px 0">Video dọc 3:4, vẽ lại giao diện app GPS dọc: tốc độ, Trip, MAX, AVG, độ cao, vĩ/kinh độ, hướng di chuyển (mũi tên trong vòng tròn), ngày giờ (UTC+7) trong khung tốc độ. Thông số không được lưu trong log (Total, số vệ tinh) hiện dấu *.</div>
            <input type="hidden" id="gv-orient" value="P">
            <select id="gv-method" style="padding:8px; width:100%; margin-bottom:6px"><option value="rt">MP4/WebM - ghi theo thời gian thực (tốn đúng bằng thời lượng log)</option><option value="avi">AVI (MJPEG) - tạo nhanh, không cần chờ</option></select>
            <select id="gv-bg" style="padding:8px; width:100%; margin-bottom:6px"><option value="app">Nền tối như app</option><option value="green">Nền xanh lá (để xóa nền khi ghép video)</option></select>
            <button class="btn" id="gv-go" onclick="gvMake()" style="width:100%; background:#8957E5; color:#fff">Tạo video</button>
            <div id="gv-bar" style="display:none; margin-top:8px">
                <div style="height:16px; background:#ddd; border:1px solid #adadad; border-radius:8px; overflow:hidden"><div id="gv-fill" style="height:100%; width:0%; background:#8957E5; transition:width .2s"></div></div>
                <div id="gv-pct" style="font-size:12px; color:#333; margin-top:3px; text-align:center"></div>
            </div>
            <canvas id="gv-canvas" width="480" height="640" style="width:100%; max-width:300px; display:block; margin:10px auto 0 auto; background:#000; border-radius:6px"></canvas>
        </div>
        <div style="font-size:12px; color:#555; margin-top:6px">CSV: time_utc,lat,lon,alt_m,speed_kmh,course_deg. Tổng tối đa 5 GB, đầy thì tự xóa file cũ nhất. "GPX" được chuyển đổi ngay trên điện thoại (GPX 1.0, có speed/course).</div>
    </div>
    <div id="upload-area" class="form-group">
        <input type="file" id="fileInput" onchange="processFile()" accept="image/*,video/*,audio/*,.mp3,.wav,.flac,.ogg,.oga,.opus,.m4a,.aac,.wma,.aif,.aiff,.amr,.mka,.webm,.heic,.heif,.avif,.bmp,.gif,.webp,.mov,.mkv,.avi" multiple>
        <button class="btn btn-upload" onclick="startUpload()" style="width:100%; margin-top:10px;" id="btnSend" disabled>Bắt đầu Gửi</button>
        <div style="margin-top:14px; padding-top:10px; border-top:1px solid #aaa">
            <b>Ảnh nền màn hình Home</b> <span style="font-size:12px; color:#555">(chỉ 1 ảnh, mỗi lần tải lên sẽ ghi đè ảnh cũ)</span>
            <input type="file" id="homeInput" accept="image/*,.heic,.heif,.avif,.bmp,.gif,.webp" style="margin-top:8px">
            <button class="btn btn-upload" onclick="uploadHome()" style="width:100%; margin-top:8px" id="btnHome">Đặt làm nền Home</button>
            <button class="btn" onclick="delHome()" style="width:100%; margin-top:8px; background:#6E7681; color:white">Xóa ảnh nền Home</button>
        </div>
        <div class="progress" id="progress-bar-container"><div class="progress-bar" id="progress-bar"></div></div>
        <div id="status-text">Sẵn sàng</div>
        <div class="storage-bar" id="storage-info" style="margin-top:14px">Đang tải dung lượng...</div>
        <ul class="file-list" id="file-list"><li class="file-item">Đang tải...</li></ul>
    </div>
    </div>
</div>
<script>
    function bootMsg(m) { document.getElementById('boot-status').innerText = m; }
    function asciiFold(s, n) { return Array.from(s.normalize('NFC').replace(/[\x00-\x1f\x7f]/g, '')).slice(0, n).join(''); }
    async function bootLoad() {
        try {
            const a = (await (await fetch('/api/boot_info')).text()).split('\n');
            document.getElementById('bootTitle').value = a[0] || ''; document.getElementById('bootTag').value = a[1] || '';
            bootMsg(a[2] === '1' ? 'Đang dùng logo tùy chỉnh' : 'Đang dùng logo mặc định');
        } catch (e) { bootMsg('Không đọc được cấu hình'); }
    }
    async function bootSaveText() {
        const t = asciiFold(document.getElementById('bootTitle').value, 20), s = asciiFold(document.getElementById('bootTag').value, 36);
        document.getElementById('bootTitle').value = t; document.getElementById('bootTag').value = s;
        const r = await fetch('/api/boot_text?t=' + encodeURIComponent(t) + '&s=' + encodeURIComponent(s), {method:'POST'});
        bootMsg(r.ok ? 'Đã lưu chữ (hiện ở lần khởi động tới)' : 'Lưu không được');
    }
    let bootBlob = null;                     // {w,h,data:Uint8Array RGB565 little-endian}
    async function bootPreview() {
        const f = document.getElementById('bootLogoInput').files[0]; bootBlob = null;
        if (!f) return;
        const img = new Image(), url = URL.createObjectURL(f);
        try {
            img.src = url;
            if (img.decode) await img.decode(); else await new Promise((ok, no) => { img.onload = ok; img.onerror = no; });
            let iw = img.naturalWidth || img.width, ih = img.naturalHeight || img.height;
            if (!iw || !ih) { iw = ih = 112; }                       // SVG khong co kich thuoc co san
            const k = Math.min(112 / iw, 112 / ih), w = Math.max(8, Math.round(iw * k)), h = Math.max(8, Math.round(ih * k));
            const cv = document.getElementById('bootPrev'); cv.width = w; cv.height = h;
            const cx = cv.getContext('2d', {alpha:false});
            cx.fillStyle = '#0D1117'; cx.fillRect(0, 0, w, h);
            cx.imageSmoothingEnabled = true; cx.imageSmoothingQuality = 'high';
            cx.drawImage(img, 0, 0, w, h);
            const px = cx.getImageData(0, 0, w, h).data, out = new Uint8Array(4 + w * h * 2);
            out[0] = 76; out[1] = 71; out[2] = w; out[3] = h;       // 'L','G',w,h
            for (let i = 0, j = 4; i < w * h; i++, j += 2) {
                const v = ((px[i*4] & 0xF8) << 8) | ((px[i*4+1] & 0xFC) << 3) | (px[i*4+2] >> 3);
                out[j] = v & 255; out[j+1] = v >> 8;
            }
            bootBlob = out; bootMsg('Xem trước ' + w + '×' + h + ' - bấm "Đặt làm logo khởi động"');
        } catch (e) { bootMsg('Không đọc được ảnh này'); }
        finally { URL.revokeObjectURL(url); }
    }
    async function bootSetLogo() {
        if (!bootBlob) { bootMsg('Hãy chọn ảnh logo trước'); return; }
        const b = document.getElementById('btnBootLogo'); b.disabled = true;
        try {
            const r = await fetch('/api/boot_logo', {method:'POST', body:createFD(new File([bootBlob], 'boot_logo.bin'))});
            bootMsg(r.ok ? 'Đã đặt logo (hiện ở lần khởi động tới)' : 'Lỗi: ' + (await r.text()));
        } catch (e) { bootMsg('Lỗi gửi logo'); }
        b.disabled = false;
    }
    async function bootDelLogo() {
        const r = await fetch('/api/boot_logo_del', {method:'POST'});
        bootMsg(r.ok ? 'Đã về logo mặc định' : 'Xóa không được');
    }
    async function bootShowLog() {
        const el = document.getElementById('bootLog');
        try { el.textContent = await (await fetch('/api/boot_log')).text(); } catch (e) { el.textContent = 'Không đọc được log'; }
        el.style.display = 'block';
    }
    function toggle(id) {
        document.querySelectorAll('.form-group').forEach(e => e.style.display = 'none');
        const e = document.getElementById(id); if (e) e.style.display = 'block';
        document.querySelectorAll('.tab').forEach(t => t.classList.toggle('active', t.dataset.t === id));
        if (id === 'wifi-form') loadWifiSaved();
    }
    function esc(t) { return String(t).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c])); }
    function wifiMsg(m) { document.getElementById('wifi-status').innerText = m; }
    function loadWifiSaved() {
        fetch('/api/wifi_profiles').then(r => r.json()).then(list => {
            let ul = document.getElementById('wifi-saved'); ul.innerHTML = '';
            if (!list.length) { ul.innerHTML = '<li style="color:#777">Chưa có</li>'; return; }
            list.forEach((s, i) => {
                let li = document.createElement('li'); li.style.cssText = 'display:flex;justify-content:space-between;padding:6px 0;border-bottom:1px solid #ccc';
                li.innerHTML = '<span>' + esc(s) + '</span><button class="btn-del">Xóa</button>';
                li.querySelector('button').onclick = () => { if (confirm('Xóa ' + s + '?')) fetch('/api/wifi_delete?ssid=' + encodeURIComponent(s), {method:'POST'}).then(loadWifiSaved); };
                ul.appendChild(li);
            });
        }).catch(() => {});
    }
    function scanWifi() {
        let b = document.getElementById('btnScan'); b.disabled = true; wifiMsg('Đang quét (vài giây)...');
        fetch('/api/wifi_scan').then(r => r.json()).then(list => {
            let sel = document.getElementById('wifiSelect'); sel.innerHTML = '';
            list.forEach(n => { let o = document.createElement('option'); o.value = n.ssid; o.textContent = n.ssid + '  (' + n.rssi + ' dBm)' + (n.enc ? ' 🔒' : ''); sel.appendChild(o); });
            sel.style.display = list.length ? 'block' : 'none';
            sel.onchange = () => { document.getElementById('wifiSsid').value = sel.value; };
            wifiMsg(list.length ? 'Chọn mạng rồi nhập mật khẩu' : 'Không tìm thấy mạng nào');
        }).catch(() => wifiMsg('Lỗi quét WiFi')).finally(() => b.disabled = false);
    }
    function saveWifi() {
        let ssid = document.getElementById('wifiSsid').value.trim(), pass = document.getElementById('wifiPass').value;
        if (!ssid) { wifiMsg('Hãy nhập hoặc chọn tên WiFi'); return; }
        wifiMsg('Đang lưu...');
        fetch('/api/wifi_save?ssid=' + encodeURIComponent(ssid) + '&pass=' + encodeURIComponent(pass), {method:'POST'})
            .then(r => r.text()).then(() => {
                wifiMsg('Đã lưu. Thiết bị đang kết nối "' + ssid + '". Trang này sẽ mất kết nối; nếu thành công, xem IP mới ở Cài đặt > Không dây rồi mở lại. Nếu thất bại, thiết bị tự phát lại WiFi "smart display".');
                loadWifiSaved();
            }).catch(() => wifiMsg('Lỗi lưu WiFi'));
    }
    function tempWifi() {
        let ssid = document.getElementById('wifiSsid').value.trim(), pass = document.getElementById('wifiPass').value;
        if (!ssid) { wifiMsg('Hãy nhập hoặc chọn tên WiFi'); return; }
        wifiMsg('Đang gửi lệnh...');
        fetch('/api/wifi_temp?ssid=' + encodeURIComponent(ssid) + '&pass=' + encodeURIComponent(pass), {method:'POST'})
            .then(r => r.text()).then(() => {
                wifiMsg('Thiết bị đang kết nối "' + ssid + '" (không lưu, mất sau khi khởi động lại hoặc khi mất sóng). Nếu thành công trang này mất kết nối, xem IP mới ở Cài đặt > Không dây. Nếu thất bại, thiết bị quay về mạng đã lưu hoặc tự phát WiFi "smart display".');
            }).catch(() => wifiMsg('Lỗi gửi lệnh'));
    }
    function esc(s) { return String(s).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c])); }
    let glEn = true;
    function glMsg(m) { document.getElementById('gl-status').innerText = m; }
    function glSize(b) { return b >= 1048576 ? (b / 1048576).toFixed(1) + ' MB' : (b / 1024).toFixed(1) + ' KB'; }
    async function glLoad() {
        try {
            const t = await (await fetch('/api/gpslog')).text();
            const L = t.split('\n').filter(x => x.length);
            const h = L.shift().split('|');
            glEn = h[0] === '1';
            glMsg('Đã dùng ' + (parseFloat(h[1]) / 1073741824).toFixed(3) + ' GB / 5 GB' + (h[2] ? '  |  đang ghi: ' + h[2] : ''));
            const b = document.getElementById('gl-en'); b.innerText = glEn ? 'Đang BẬT ghi log - bấm để tắt' : 'Đang TẮT ghi log - bấm để bật';
            const ul = document.getElementById('gl-list'); ul.innerHTML = '';
            if (!L.length) { ul.innerHTML = '<li style="color:#777">Chưa có log (cần thẻ nhớ và tín hiệu GPS tốt)</li>'; return; }
            L.reverse().forEach(l => {
                const p = l.split('|'), n = p[0];
                const li = document.createElement('li');
                li.style.cssText = 'padding:6px 0; border-bottom:1px solid #ddd';
                li.innerHTML = '<b>' + esc(n.replace('.csv', '')) + '</b> <span style="font-size:12px; color:#666">(' + glSize(parseInt(p[1])) + ', giờ UTC)</span><br>' +
                    '<a class="btn btn-upload" style="padding:5px 10px; margin:4px 4px 0 0; text-decoration:none; display:inline-block" href="/api/gpslog_get?f=' + encodeURIComponent(n) + '" download="' + esc(n) + '">CSV</a>' +
                    '<button class="btn btn-wifi" style="padding:5px 10px; margin:4px 4px 0 0" onclick="glGpx(\'' + esc(n) + '\')">GPX</button>' +
                    '<button class="btn" style="background:#8957E5; color:#fff; padding:5px 10px; margin:4px 4px 0 0" onclick="glVopen(\'' + esc(n) + '\')">Video</button>' +
                    '<button class="btn" style="background:#DA3633; color:#fff; padding:5px 10px; margin:4px 0 0 0" onclick="glDel(\'' + esc(n) + '\')">Xóa</button>';
                ul.appendChild(li);
            });
        } catch (e) { glMsg('Lỗi tải danh sách'); }
    }
    async function glToggle() { try { await fetch('/api/gpslog_en?v=' + (glEn ? 0 : 1), {method: 'POST'}); } catch (e) {} glLoad(); }
    async function glDel(n) {
        if (!confirm('Xóa log ' + n + ' ?')) return;
        try { await fetch('/api/gpslog_del?f=' + encodeURIComponent(n), {method: 'POST'}); } catch (e) {}
        glLoad();
    }
    async function glGpx(n) {
        glMsg('Đang chuyển đổi sang GPX...');
        try {
            const t = await (await fetch('/api/gpslog_get?f=' + encodeURIComponent(n))).text();
            let o = '<?xml version="1.0" encoding="UTF-8"?>\n<gpx version="1.0" creator="Smart Display" xmlns="http://www.topografix.com/GPX/1/0">\n<desc>Time in UTC+0 (Z). Vietnam time = UTC+7</desc>\n<trk><name>' + n + '</name><trkseg>\n';
            let cnt = 0;
            for (const ln of t.split('\n')) {
                if (!ln || ln[0] === '#' || ln.startsWith('time_utc')) continue;
                const f = ln.split(',');
                if (f.length < 5) continue;
                o += '<trkpt lat="' + f[1] + '" lon="' + f[2] + '"><ele>' + f[3] + '</ele><time>' + (/Z$/.test(f[0].trim()) ? f[0].trim() : f[0].trim() + 'Z') + '</time>' + (f[5] && f[5].trim() ? '<course>' + f[5].trim() + '</course>' : '') + '<speed>' + (parseFloat(f[4]) / 3.6).toFixed(2) + '</speed></trkpt>\n';
                cnt++;
            }
            o += '</trkseg></trk></gpx>\n';
            const a = document.createElement('a');
            a.href = URL.createObjectURL(new Blob([o], {type: 'application/gpx+xml'}));
            a.download = n.replace('.csv', '.gpx'); document.body.appendChild(a); a.click(); a.remove();
            glMsg('Đã tạo GPX (' + cnt + ' điểm)');
        } catch (e) { glMsg('Lỗi chuyển đổi'); }
    }
    // ===== Tao video tu log GPS (chay hoan toan trong trinh duyet, ESP32 chi gui file CSV) =====
    const GV = { sel: null, busy: false };
    function glVopen(n) {
        GV.sel = n;
        const o = document.getElementById('gl-vopt'); o.style.display = 'block';
        document.getElementById('gl-vname').innerText = n;
        o.scrollIntoView({behavior: 'smooth'});
    }
    function gvParse(txt) {
        const P = [];
        for (const ln of txt.split('\n')) {
            if (!ln || ln[0] === '#' || ln.startsWith('time_utc')) continue;
            const f = ln.split(','); if (f.length < 5) continue;
            let ts = f[0].trim(); if (!/(Z|[+-]\d\d:?\d\d)$/.test(ts)) ts += 'Z';       // log cu khong co Z: coi la UTC
            const t = Date.parse(ts); if (isNaN(t)) continue;
            const c = (f[5] && f[5].trim() !== '') ? parseFloat(f[5]) : NaN;
            P.push({t: t, lat: parseFloat(f[1]), lon: parseFloat(f[2]), alt: parseFloat(f[3]), v: parseFloat(f[4]), c: c});
        }
        return P;
    }
    function gvDist(a, b) {
        const dx = (b.lon - a.lon) * 111320 * Math.cos((a.lat + b.lat) * Math.PI / 360), dy = (b.lat - a.lat) * 110574;
        return Math.sqrt(dx * dx + dy * dy);
    }
    // Tinh Trip / MAX / AVG / tan so (Hz) cho tung diem theo cung quy tac app GPS tren may
    function gvPrep(P) {
        let trip = 0, maxv = 0, mov = 0, anchor = P[0], hz = 1;
        const V = [0];
        for (let i = 0; i < P.length; i++) {
            const p = P[i];
            if (i > 0) {
                const q = P[i - 1], dt = p.t - q.t;
                if (p.v >= 5 && dt < 5000) mov += dt;
                if (p.v >= 5) { const d = gvDist(anchor, p); if (d >= 3 && d < 200) { trip += d; anchor = p; } else if (d >= 200) anchor = p; }
                else anchor = p;
                if (dt > 0 && dt < 1500) hz = Math.max(1, Math.min(5, Math.round(1000 / dt)));
                V.push(V[i - 1] + (dt > 5000 ? 1000 : dt));      // doan dung/mat log > 5 s duoc rut con 1 s
            }
            if (p.v > maxv) maxv = p.v;
            p.trip = trip; p.max = maxv; p.hz = hz;
            p.avg = mov > 2000 ? (trip / 1000) / (mov / 3600000) : 0;
        }
        return {P: P, V: V, dur: V[V.length - 1] + 1000};
    }
    function gvAt(m, vt) {
        const P = m.P, V = m.V;
        let lo = 0, hi = P.length - 1;
        if (vt >= V[hi]) { const e = P[hi]; return {t: e.t, lat: e.lat, lon: e.lon, alt: e.alt, v: e.v, c: e.c, trip: e.trip, max: e.max, avg: e.avg, hz: e.hz}; }
        while (lo < hi - 1) { const mid = (lo + hi) >> 1; if (V[mid] <= vt) lo = mid; else hi = mid; }
        const a = P[lo], b = P[lo + 1], gap = b.t - a.t;
        if (gap > 5000) return {t: a.t, lat: a.lat, lon: a.lon, alt: a.alt, v: 0, c: a.c, trip: a.trip, max: a.max, avg: a.avg, hz: a.hz};
        const k = (V[lo + 1] > V[lo]) ? (vt - V[lo]) / (V[lo + 1] - V[lo]) : 0;
        let c = a.c;
        if (isFinite(a.c) && isFinite(b.c)) { let d = ((b.c - a.c + 540) % 360) - 180; c = (a.c + d * k + 360) % 360; }
        else if (!isFinite(a.c) && isFinite(b.c)) c = b.c;
        return {t: a.t + gap * k, lat: a.lat + (b.lat - a.lat) * k, lon: a.lon + (b.lon - a.lon) * k, alt: a.alt + (b.alt - a.alt) * k,
                v: a.v + (b.v - a.v) * k, c: c, trip: a.trip, max: a.max, avg: a.avg, hz: a.hz};
    }
    function gv2(n) { return (n < 10 ? '0' : '') + n; }
    function gvStamp(t) {                      // dd/mm/yy hh:mm:ss theo gio Viet Nam (UTC+7)
        const d = new Date(t + 7 * 3600000);
        return gv2(d.getUTCDate()) + '/' + gv2(d.getUTCMonth() + 1) + '/' + gv2(d.getUTCFullYear() % 100) + ' ' + gv2(d.getUTCHours()) + ':' + gv2(d.getUTCMinutes()) + ':' + gv2(d.getUTCSeconds());
    }
    // ---- Ve 1 khung hinh: bo cuc giong app GPS (dung 240x320 / 320x240, nhan he so S) ----
    function gvDraw(ctx, s, portrait, S, bg) {
        const ACC = '#39D0E8', DIM = (bg === 'green') ? '#FFFFFF' : '#8B949E', LINE = (bg === 'green') ? '#FFFFFF' : '#30363D';
        const SW = portrait ? 240 : 320, SH = portrait ? 320 : 240;
        const DIV_X = portrait ? SW : 238, DIV_Y = portrait ? 188 : 195, DIV_Y2 = 105;
        ctx.setTransform(S, 0, 0, S, 0, 0);
        ctx.fillStyle = bg === 'green' ? '#00FF00' : '#0D1117'; ctx.fillRect(0, 0, SW, SH);
        ctx.textBaseline = 'top';
        const txt = (t, x, y, col, px, al) => { ctx.font = px + 'px Arial, sans-serif'; ctx.fillStyle = col; ctx.textAlign = al || 'left'; ctx.fillText(t, x, y); };
        ctx.fillStyle = LINE;
        if (!portrait) { ctx.fillRect(DIV_X, 28, 2, DIV_Y - 28); ctx.fillRect(DIV_X, DIV_Y2, 320 - DIV_X, 2); }
        ctx.fillRect(0, DIV_Y, SW, 2);
        // dong trang thai: tan so (uoc tinh tu nhip ghi) + so ve tinh (khong luu -> *)
        txt(s.hz + ' Hz  * sat', DIV_X - 6, 36, DIM, 10, 'right');
        // toc do: 3 chu so 7 doan nhu app
        {
            const W = portrait ? 56 : 60, H = portrait ? 96 : 100, T = portrait ? 11 : 12, GAP = 10;
            const x0 = (DIV_X - (3 * W + 2 * GAP)) / 2, y0 = portrait ? 66 : 60, mid = (H - T) / 2;
            const sx = [T, W - T, W - T, T, 0, 0, T], sy = [0, T, mid + T, H - T, mid + T, T, mid];
            const sw = [W - 2 * T, T, T, W - 2 * T, T, T, W - 2 * T], sh = [T, mid - T, mid - T, T, mid - T, mid - T, T];
            const MAP = [0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F];
            let sp = Math.round(s.v); if (!(sp >= 0)) sp = 0; if (sp > 999) sp = 999;
            const str = ('   ' + sp).slice(-3);
            for (let d = 0; d < 3; d++) {
                const ch = str[d]; if (ch === ' ') continue;
                const mk = MAP[ch.charCodeAt(0) - 48];
                for (let k = 0; k < 7; k++) {
                    ctx.globalAlpha = ((mk >> k) & 1) ? 1 : 0.1; ctx.fillStyle = ACC;
                    ctx.beginPath(); ctx.roundRect ? ctx.roundRect(x0 + d * (W + GAP) + sx[k], y0 + sy[k], sw[k], sh[k], 4) : ctx.rect(x0 + d * (W + GAP) + sx[k], y0 + sy[k], sw[k], sh[k]);
                    ctx.fill();
                }
            }
            ctx.globalAlpha = 1;
        }
        txt('Km/h', DIV_X - 62, DIV_Y - 26, ACC, 16);
        txt(gvStamp(s.t), 6, DIV_Y - 22, DIM, 12);                         // ngay gio ghi (UTC+7) ngay trong khung toc do
        // vi do / kinh do
        const la = Math.abs(s.lat).toFixed(5) + (s.lat >= 0 ? 'N' : 'S'), lo = Math.abs(s.lon).toFixed(5) + (s.lon >= 0 ? 'E' : 'W');
        if (portrait) { txt('Vĩ độ:', 104, DIV_Y + 6, DIM, 12); txt(la, 104, DIV_Y + 22, ACC, 12); txt('Kinh độ:', 172, DIV_Y + 6, DIM, 12); txt(lo, 172, DIV_Y + 22, ACC, 12); }
        else { txt('Vĩ độ:', DIV_X + 6, 38, DIM, 12); txt(la, DIV_X + 6, 54, ACC, 12); txt('Kinh độ:', DIV_X + 6, 72, DIM, 12); txt(lo, DIV_X + 6, 88, ACC, 12); }
        // vong tron (vi tri ban do ve tinh tren app): hien huong di chuyen
        {
            const D = portrait ? 88 : 76, r = D / 2 - 2;
            const px = portrait ? SW - D - 6 : DIV_X + (320 - DIV_X - D) / 2, py = portrait ? 320 - D - 6 : DIV_Y2 + 2 + (DIV_Y - DIV_Y2 - 2 - D) / 2;
            const cx = px + D / 2, cy = py + D / 2;
            ctx.fillStyle = '#161B22'; ctx.beginPath(); ctx.arc(cx, cy, D / 2, 0, 7); ctx.fill();
            ctx.lineWidth = 2; ctx.strokeStyle = ACC; ctx.beginPath(); ctx.arc(cx, cy, D / 2 - 1, 0, 7); ctx.stroke();
            ctx.lineWidth = 1; ctx.strokeStyle = LINE;
            for (let k = 1; k <= 2; k++) { ctx.beginPath(); ctx.arc(cx, cy, r * k / 3, 0, 7); ctx.stroke(); }
            ctx.beginPath(); ctx.moveTo(cx, cy - r); ctx.lineTo(cx, cy + r); ctx.moveTo(cx - r, cy); ctx.lineTo(cx + r, cy); ctx.stroke();
            ctx.textAlign = 'center';
            txt('N', cx, cy - r - 1, DIM, 12, 'center'); txt('S', cx, cy + r - 12, DIM, 12, 'center');
            txt('W', cx - r + 4, cy - 7, DIM, 12, 'center'); txt('E', cx + r - 4, cy - 7, DIM, 12, 'center');
            if (isFinite(s.c)) {                                              // mui ten chi huong di chuyen (Bac o tren)
                const h = s.c * Math.PI / 180, L = r - 14, hx = Math.sin(h), hy = -Math.cos(h);
                const tx = cx + hx * L, ty = cy + hy * L, bx = cx - hx * 8, by = cy - hy * 8, nx = -hy, ny = hx;
                ctx.fillStyle = '#3FB950';
                ctx.beginPath(); ctx.moveTo(tx, ty); ctx.lineTo(bx + nx * 8, by + ny * 8); ctx.lineTo(cx - hx * 3, cy - hy * 3); ctx.lineTo(bx - nx * 8, by - ny * 8); ctx.closePath(); ctx.fill();
                txt(Math.round(s.c) + '°', cx, cy + r - 26, '#3FB950', 10, 'center');
            }
        }
        // dong duoi: Trip / Total(*) / MAX / AVG / Do cao
        const trip = s.trip < 1000 ? 'Trip:' + Math.floor(s.trip) + 'm' : 'Trip:' + (s.trip / 1000).toFixed(2) + 'km';
        const alt = 'Độ cao:' + Math.round(s.alt) + 'm', mx = 'MAX Sp:' + s.max.toFixed(1), av = 'AVG:' + s.avg.toFixed(1);
        if (portrait) { txt(trip, 6, DIV_Y + 8, ACC, 12); txt('Total:*', 6, DIV_Y + 30, ACC, 12); txt(alt, 6, DIV_Y + 52, ACC, 12); txt(mx, 6, DIV_Y + 76, ACC, 12); txt(av, 6, DIV_Y + 98, ACC, 12); }
        else { txt(trip, 4, DIV_Y + 6, ACC, 12); txt('Total:*', 4, DIV_Y + 24, ACC, 12); txt(mx, 110, DIV_Y + 6, ACC, 12); txt(av, 110, DIV_Y + 24, ACC, 12); txt(alt, 216, DIV_Y + 15, ACC, 12); }
    }
    // ---- AVI (MJPEG): dung duoc ngay ca khi trinh duyet khong co WebCodecs (trang http khong phai secure context) ----
    function gvBuildAvi(blobs, w, h, fps) {
        const n = blobs.length; let maxSz = 0;
        for (const b of blobs) if (b.size > maxSz) maxSz = b.size;
        const hd = new ArrayBuffer(12 + 12 + 64 + 12 + 4 + 64 + 48), v = new DataView(hd);
        let o = 0;
        const fcc = (s) => { for (let i = 0; i < 4; i++) v.setUint8(o + i, s.charCodeAt(i)); o += 4; };
        const u32 = (x) => { v.setUint32(o, x, true); o += 4; }, u16 = (x) => { v.setUint16(o, x, true); o += 2; };
        let moviData = 4; for (const b of blobs) moviData += 8 + b.size + (b.size & 1);
        const idxSize = n * 16, total = 4 + (12 + 192 - 4 + 4) + (8 + moviData) + (8 + idxSize);
        fcc('RIFF'); u32(4 + (8 + 192) + (8 + moviData) + (8 + idxSize)); fcc('AVI ');
        fcc('LIST'); u32(192); fcc('hdrl');
        fcc('avih'); u32(56); u32(Math.round(1000000 / fps)); u32(Math.round(maxSz * fps)); u32(0); u32(0x10); u32(n); u32(0); u32(1); u32(maxSz); u32(w); u32(h); u32(0); u32(0); u32(0); u32(0);
        fcc('LIST'); u32(4 + 64 + 48 + 4 + 4 - 4 + 0); // se ghi lai ben duoi
        o -= 4; u32(116); fcc('strl');
        fcc('strh'); u32(56); fcc('vids'); fcc('MJPG'); u32(0); u16(0); u16(0); u32(0); u32(1); u32(fps); u32(0); u32(n); u32(maxSz); u32(0xFFFFFFFF); u32(0); u16(0); u16(0); u16(w); u16(h);
        fcc('strf'); u32(40); u32(40); u32(w); u32(h); u16(1); u16(24); fcc('MJPG'); u32(w * h * 3); u32(0); u32(0); u32(0); u32(0);
        const parts = [hd.slice(0, o)];
        const mh = new ArrayBuffer(12), mv = new DataView(mh);
        mv.setUint32(0, 0x5453494C, true); mv.setUint32(4, moviData, true); mv.setUint32(8, 0x69766F6D, true);   // 'LIST' size 'movi'
        parts.push(mh);
        const idx = new ArrayBuffer(idxSize), iv = new DataView(idx);
        let off = 4;
        for (let i = 0; i < n; i++) {
            const ch = new ArrayBuffer(8), cv = new DataView(ch);
            cv.setUint32(0, 0x63643030, true); cv.setUint32(4, blobs[i].size, true);                        // '00dc'
            parts.push(ch, blobs[i]); if (blobs[i].size & 1) parts.push(new Uint8Array(1));
            iv.setUint32(i * 16, 0x63643030, true); iv.setUint32(i * 16 + 4, 0x10, true); iv.setUint32(i * 16 + 8, off, true); iv.setUint32(i * 16 + 12, blobs[i].size, true);
            off += 8 + blobs[i].size + (blobs[i].size & 1);
        }
        const ih = new ArrayBuffer(8), ihv = new DataView(ih);
        ihv.setUint32(0, 0x31786469, true); ihv.setUint32(4, idxSize, true);                              // 'idx1'
        parts.push(ih, idx);
        return new Blob(parts, {type: 'video/x-msvideo'});
    }
    function gvBar(p, txt) {                   // thanh tien do tao video (p: 0..1, null = an)
        const b = document.getElementById('gv-bar');
        if (p === null) { b.style.display = 'none'; return; }
        b.style.display = 'block';
        p = Math.max(0, Math.min(1, p));
        document.getElementById('gv-fill').style.width = (p * 100).toFixed(1) + '%';
        document.getElementById('gv-pct').innerText = Math.round(p * 100) + '%' + (txt ? '  -  ' + txt : '');
    }
    function gvProgress(p, msg, extra) { glMsg(msg + ' ' + Math.round(p * 100) + '%'); gvBar(p, extra); }
    function gvSave(blob, name) {
        const a = document.createElement('a');
        a.href = URL.createObjectURL(blob); a.download = name; document.body.appendChild(a); a.click(); a.remove();
        setTimeout(() => URL.revokeObjectURL(a.href), 60000);
    }
    async function gvMake() {
        if (GV.busy || !GV.sel) return;
        GV.busy = true;
        const btn = document.getElementById('gv-go'); btn.disabled = true;
        try {
            const portrait = document.getElementById('gv-orient').value === 'P', method = document.getElementById('gv-method').value, bg = document.getElementById('gv-bg').value;
            glMsg('Đang đọc log...'); gvBar(0, 'đang đọc log');
            const txt = await (await fetch('/api/gpslog_get?f=' + encodeURIComponent(GV.sel))).text();
            const P = gvParse(txt);
            if (P.length < 2) { glMsg('Log quá ngắn, chưa đủ để tạo video'); gvBar(null); return; }
            const m = gvPrep(P);
            const cvs = document.getElementById('gv-canvas'), S = (method === 'avi') ? 1.5 : 2;
            cvs.width = Math.round((portrait ? 240 : 320) * S); cvs.height = Math.round((portrait ? 320 : 240) * S);
            const ctx = cvs.getContext('2d'), base = GV.sel.replace('.csv', '');
            if (method === 'avi') {
                const fps = 5, N = Math.floor(m.dur / 1000 * fps) + 1, blobs = [];
                for (let i = 0; i < N; i++) {
                    gvDraw(ctx, gvAt(m, i * 1000 / fps), portrait, S, bg);
                    blobs.push(await new Promise(r => cvs.toBlob(r, 'image/jpeg', 0.85)));
                    if (i % 8 === 0) { gvProgress(i / N * 0.95, 'Đang tạo khung hình', i + '/' + N + ' khung'); await new Promise(r => setTimeout(r, 0)); }
                }
                gvBar(0.97, 'đang ghép file AVI'); await new Promise(r => setTimeout(r, 0));
                gvSave(gvBuildAvi(blobs, cvs.width, cvs.height, fps), base + '_gps.avi'); gvBar(1, 'xong');
                glMsg('Đã tạo AVI (' + N + ' khung, ' + Math.round(m.dur / 1000) + ' s)');
            } else {
                if (typeof MediaRecorder === 'undefined' || !cvs.captureStream) { glMsg('Trình duyệt không hỗ trợ ghi video, hãy chọn AVI'); gvBar(null); return; }
                const types = ['video/mp4;codecs=avc1.42E01E', 'video/mp4', 'video/webm;codecs=vp9', 'video/webm;codecs=vp8', 'video/webm'];
                const mt = types.find(t => MediaRecorder.isTypeSupported(t));
                if (!mt) { glMsg('Trình duyệt không hỗ trợ ghi video, hãy chọn AVI'); return; }
                const fps = 10, stream = cvs.captureStream(fps), rec = new MediaRecorder(stream, {mimeType: mt, videoBitsPerSecond: 1500000}), chunks = [];
                rec.ondataavailable = (e) => { if (e.data && e.data.size) chunks.push(e.data); };
                gvDraw(ctx, gvAt(m, 0), portrait, S, bg);
                rec.start(1000);
                const t0 = performance.now();
                await new Promise((res) => {
                    const tick = () => {
                        const vt = performance.now() - t0;
                        gvDraw(ctx, gvAt(m, vt), portrait, S, bg);
                        gvProgress(Math.min(1, vt / m.dur) * 0.98, 'Đang ghi video (giữ màn hình sáng, không chuyển tab)', 'còn ~' + Math.max(0, Math.round((m.dur - vt) / 1000)) + ' s');
                        if (vt >= m.dur) { rec.onstop = res; rec.stop(); } else setTimeout(tick, 1000 / fps);
                    };
                    tick();
                });
                const ext = mt.startsWith('video/mp4') ? 'mp4' : 'webm';
                gvSave(new Blob(chunks, {type: mt.split(';')[0]}), base + '_gps.' + ext); gvBar(1, 'xong');
                glMsg('Đã tạo video ' + ext.toUpperCase() + ' (' + Math.round(m.dur / 1000) + ' s)');
            }
        } catch (e) { glMsg('Lỗi tạo video: ' + e); gvBar(null); }
        finally { GV.busy = false; btn.disabled = false; }
    }
    function rmsg(m) { document.getElementById('radio-status').innerText = m; }
    let radioPrev = null, radioFound = [];
    // ---- Hong ngoai: chon zip / file / thu muc .ir tren dien thoai va tai len /ir ----
    let irStopFlag = false;
    function irMsg(m) { document.getElementById('ir-msg').innerText = m; }
    function irSan(s) { return s.replace(/[\\:*?"<>|\u0000-\u001f]/g, '_').replace(/[. ]+$/, '').slice(0, 80); }
    function irSize(b) { return b >= 1048576 ? (b / 1048576).toFixed(1) + ' MB' : Math.round(b / 1024) + ' KB'; }
    async function irZip(file) {                                  // doc danh sach trong zip (khong tai het len RAM thiet bi, giai nen ngay trong trinh duyet)
        if (typeof DecompressionStream === 'undefined') throw new Error('Trình duyệt chưa hỗ trợ giải nén zip, hãy giải nén rồi chọn thư mục');
        const buf = await file.arrayBuffer(), dv = new DataView(buf), u8 = new Uint8Array(buf);
        let e = -1;
        for (let i = buf.byteLength - 22; i >= Math.max(0, buf.byteLength - 70000); i--) if (dv.getUint32(i, true) === 0x06054b50) { e = i; break; }
        if (e < 0) throw new Error('Không phải file zip hợp lệ');
        const n = dv.getUint16(e + 10, true); let p = dv.getUint32(e + 16, true);
        const td = new TextDecoder('utf-8'), out = [];
        for (let k = 0; k < n; k++) {
            if (dv.getUint32(p, true) !== 0x02014b50) break;
            const meth = dv.getUint16(p + 10, true), csz = dv.getUint32(p + 20, true), nl = dv.getUint16(p + 28, true), el = dv.getUint16(p + 30, true), cl = dv.getUint16(p + 32, true), lo = dv.getUint32(p + 42, true);
            const name = td.decode(u8.subarray(p + 46, p + 46 + nl)); p += 46 + nl + el + cl;
            if (!/\.ir$/i.test(name) || name.endsWith('/')) continue;
            out.push({p: name, get: async () => {
                const ln = dv.getUint16(lo + 26, true), le = dv.getUint16(lo + 28, true), st = lo + 30 + ln + le, raw = u8.subarray(st, st + csz);
                if (meth === 0) return new Blob([raw]);
                if (meth !== 8) throw new Error('zip nén kiểu lạ');
                return await new Response(new Blob([raw]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).blob();
            }});
        }
        return out;
    }
    async function irCollect() {
        const out = [], fl = [...document.getElementById('irFiles').files, ...document.getElementById('irDir').files];
        for (const f of fl) {
            if (/\.zip$/i.test(f.name)) out.push(...await irZip(f));
            else if (/\.ir$/i.test(f.name)) out.push({p: f.webkitRelativePath || ('Upload/' + f.name), get: async () => f});
        }
        if (out.length > 1) {                                       // bo thu muc goc bao ngoai (vd Flipper-IRDB-main/)
            const first = out[0].p.split('/')[0];
            if (out.every(o => o.p.indexOf('/') > 0 && o.p.split('/')[0] === first) && new Set(out.map(o => o.p.split('/')[1])).size > 1) out.forEach(o => o.p = o.p.slice(first.length + 1));
        }
        const toks = document.getElementById('irFilter').value.toLowerCase().split(',').map(s => s.trim()).filter(s => s);
        const skipConv = document.getElementById('irSkipConv').checked;
        return out.filter(o => {
            const lp = o.p.toLowerCase();
            if (skipConv && lp.startsWith('_converted_/')) return false;
            if (o.p.split('/').some(s => s.startsWith('.'))) return false;
            return !toks.length || toks.some(t => lp.indexOf(t) >= 0);
        }).map(o => { o.p = o.p.split('/').map(irSan).filter(s => s).join('/'); return o; });
    }
    function irStop() { irStopFlag = true; }
    async function irStart() {
        const btn = document.getElementById('irGo'); btn.disabled = true; irStopFlag = false;
        const fill = document.getElementById('ir-fill'); fill.style.width = '0%';
        try {
            irMsg('Đang đọc danh sách file...');
            const list = await irCollect();
            if (!list.length) { irMsg('Không có file .ir nào phù hợp (kiểm tra ô lọc hoặc file đã chọn)'); return; }
            let i = 0, ok = 0, bad = 0, skip = 0, fail = 0;
            while (i < list.length && !irStopFlag) {
                const fd = new FormData(); let n = 0, bytes = 0;
                while (i < list.length && n < 30 && bytes < 200000) {
                    const e = list[i++]; let b;
                    try { b = await e.get(); } catch (x) { bad++; continue; }
                    if (b.size > 1000000) { bad++; continue; }
                    fd.append('f', b, e.p.replace(/\//g, '|')); bytes += b.size; n++;
                }
                if (!n) continue;
                let done = false;
                for (let t = 0; t < 3 && !done; t++) {
                    try {
                        const r = await fetch('/api/ir_put', {method: 'POST', body: fd});
                        if (r.status === 403) { irMsg('Hãy mở app "Tải lên" trên thiết bị rồi thử lại'); return; }
                        const m = (await r.text()).trim().split(' ');
                        if (m[0] === 'OK') { ok += +m[1]; bad += +m[2]; skip += +m[3]; done = true; }
                    } catch (x) { await new Promise(s => setTimeout(s, 800)); }
                }
                if (!done) { irMsg('Mất kết nối với thiết bị, đã gửi ' + ok + ' file'); return; }
                fill.style.width = (i / list.length * 100).toFixed(1) + '%';
                irMsg('Đang tải ' + i + '/' + list.length + ' (đã lưu ' + ok + (bad ? ', lỗi ' + bad : '') + (skip ? ', bỏ qua ' + skip : '') + ')');
                if (skip && skip >= n) { irMsg('Thẻ đã đầy hoặc /ir vượt 1 GB, dừng. Hãy xóa bớt dữ liệu cũ bên dưới.'); break; }
            }
            irMsg((irStopFlag ? 'Đã dừng: ' : 'Xong: ') + 'lưu ' + ok + ' file' + (bad ? ', lỗi ' + bad : '') + (skip ? ', bỏ qua ' + skip + ' (đầy)' : ''));
            irInfo();
        } catch (x) { irMsg('Lỗi: ' + x.message); }
        finally { btn.disabled = false; }
    }
    async function irInfo() {
        const el = document.getElementById('ir-store'); el.innerText = 'Đang tính dung lượng (vài giây)...';
        try {
            const t = await (await fetch('/api/ir_info')).text(); let h = '';
            t.split('\n').filter(l => l).forEach(l => {
                const a = l.split('|');
                if (a[0] === '=') h = '<div><b>Tổng: ' + a[1] + ' file, ' + irSize(+a[2]) + ' / 1024 MB</b></div>' + h;
                else h += '<div style="display:flex; justify-content:space-between; gap:6px; padding:3px 0; border-bottom:1px solid #ddd"><span>' + esc(a[0]) + ' <span style="color:#666">(' + a[1] + ' file, ' + irSize(+a[2]) + ')</span></span><button class="btn" style="background:#DA3633; padding:5px 12px; flex:none" data-n="' + encodeURIComponent(a[0]) + '" onclick="irDel(this)">Xóa</button></div>';
            });
            el.innerHTML = h || 'Chưa có dữ liệu';
        } catch (x) { el.innerText = 'Không đọc được thẻ nhớ'; }
    }
    async function irDel(b) {
        const n = decodeURIComponent(b.dataset.n);
        if (!confirm('Xóa "' + n + '" khỏi thẻ nhớ?')) return;
        b.disabled = true;
        const r = await fetch('/api/ir_del', {method: 'POST', headers: {'Content-Type': 'application/x-www-form-urlencoded'}, body: 'p=' + encodeURIComponent(n)});
        irMsg(r.ok ? 'Đã xóa ' + n : 'Không xóa được ' + n); irInfo();
    }
    async function radioLoad() {
        try {
            const t = await (await fetch('/api/radio')).text();
            const ul = document.getElementById('radio-list'); ul.innerHTML = '';
            const lines = t.split('\n').filter(l => l.length);
            if (!lines.length) { ul.innerHTML = '<li>Chưa có đài nào</li>'; return; }
            lines.forEach((l, i) => {
                const p = l.indexOf('|'), li = document.createElement('li');
                li.style.cssText = 'display:flex; justify-content:space-between; align-items:center; gap:6px; padding:5px 0; border-bottom:1px solid #ccc';
                li.innerHTML = '<span style="word-break:break-all"><b>' + esc(l.slice(0, p)) + '</b><br><span style="font-size:11px; color:#666">' + esc(l.slice(p + 1)) + '</span></span><button class="btn" style="background:#DA3633; color:#fff; padding:6px 12px" onclick="radioDel(' + i + ')">Xóa</button>';
                ul.appendChild(li);
            });
        } catch (e) { rmsg('Không đọc được danh sách đài'); }
    }
    async function radioAdd(name, url) {
        try {
            const r = await fetch('/api/radio_add?n=' + encodeURIComponent(name) + '&u=' + encodeURIComponent(url), {method: 'POST'});
            const t = await r.text();
            rmsg(r.ok ? 'Đã thêm: ' + name : 'Lỗi: ' + t);
            if (r.ok) radioLoad();
        } catch (e) { rmsg('Lỗi kết nối tới thiết bị'); }
    }
    function radioAddManual() {
        const n = document.getElementById('radioName').value.trim(), u = document.getElementById('radioUrl').value.trim();
        if (!n || !u) { rmsg('Nhập tên đài và địa chỉ luồng'); return; }
        radioAdd(n, u);
    }
    async function radioDel(i) {
        if (!confirm('Xóa đài này khỏi thiết bị?')) return;
        try { await fetch('/api/radio_del?i=' + i, {method: 'POST'}); } catch (e) {}
        radioLoad();
    }
    function radioListen(i) {
        if (radioPrev) { radioPrev.pause(); radioPrev = null; }
        const a = new Audio(radioFound[i].url); radioPrev = a;
        a.play().catch(() => rmsg('Trình duyệt không phát được luồng này (thử thêm vào thiết bị để nghe)'));
        rmsg('Đang nghe thử: ' + radioFound[i].name);
    }
    function radioStopPrev() { if (radioPrev) { radioPrev.pause(); radioPrev = null; } }
    function radioAddFound(i) { radioAdd(radioFound[i].name, radioFound[i].url); }
    async function radioSearch() {
        radioStopPrev();
        const q = document.getElementById('radioQ').value.trim(), cc = document.getElementById('radioCC').value;
        const box = document.getElementById('radio-results'); box.innerText = 'Đang tìm...';
        const hosts = ['https://de1.api.radio-browser.info', 'https://at1.api.radio-browser.info', 'https://nl1.api.radio-browser.info'];
        let list = null;
        for (const h of hosts) {
            try {
                const u = h + '/json/stations/search?hidebroken=true&order=clickcount&reverse=true&limit=60&codec=MP3' + (cc ? '&countrycode=' + cc : '') + (q ? '&name=' + encodeURIComponent(q) : '');
                const r = await fetch(u);
                if (r.ok) { list = await r.json(); break; }
            } catch (e) {}
        }
        if (!list) { box.innerText = 'Không kết nối được máy chủ tìm đài (điện thoại cần có Internet).'; return; }
        radioFound = list.filter(s => s.url_resolved && /^https?:/i.test(s.url_resolved) && s.url_resolved.length < 168 && !/\.(m3u8?|pls|aac|ogg|opus)(\?|$)/i.test(s.url_resolved))
                         .map(s => ({name: (s.name || '').trim().replace(/[|\r\n]/g, ' ').slice(0, 36), url: s.url_resolved, kbps: s.bitrate, cc: s.countrycode, tls: /^https:/i.test(s.url_resolved)}))
                         .filter(s => s.name);
        if (!radioFound.length) { box.innerText = 'Không thấy đài MP3 phù hợp.'; return; }
        box.innerHTML = '';
        radioFound.forEach((s, i) => {
            const d = document.createElement('div');
            d.style.cssText = 'display:flex; justify-content:space-between; align-items:center; gap:6px; padding:5px 0; border-bottom:1px solid #ccc';
            d.innerHTML = '<span><b>' + esc(s.name) + '</b><br><span style="font-size:11px; color:#666">' + esc(s.cc || '') + (s.kbps ? ' · ' + s.kbps + ' kbps' : '') + (s.tls ? ' · https' : '') + '</span></span>' +
                '<span style="white-space:nowrap"><button class="btn" style="background:#6E7681; color:#fff; padding:6px 10px" onclick="radioListen(' + i + ')">Nghe</button> <button class="btn btn-upload" style="padding:6px 10px" onclick="radioAddFound(' + i + ')">Thêm</button></span>';
            box.appendChild(d);
        });
    }
    
    function getIcon(n) { n = n.toLowerCase(); return n.endsWith('.jpg')?'🖼️':(/\.(wav|mp3|m4a|aac)$/.test(n)?'🎵':'📁'); }
    function loadFiles() {
        fetch('/api/storage').then(r => r.json()).then(data => {
            if (!data.files) { document.getElementById('storage-info').innerText = 'Mở app "Tai len" trên thiết bị để xem / tải / xóa tệp'; document.getElementById('file-list').innerHTML = ''; return; }
            document.getElementById('storage-info').innerText = `Thẻ: ${data.total}MB | Trống: ${data.free}MB`;
            let list = document.getElementById('file-list'); list.innerHTML = '';
            if (!data.files.length) return list.innerHTML = '<li class="file-item">Thẻ trống</li>';
            // Cac phan video_G_P (hoac video_G cu) cung G duoc gop thanh 1 muc "Video G"
            let groups = {}, items = [];
            data.files.forEach(f => {
                let m = /^video_(\d+)(?:_(\d+))?$/.exec(f.name);
                if (m) {
                    let g = m[1];
                    if (!groups[g]) { groups[g] = {g: g, names: [], size: 0}; items.push({video: groups[g]}); }
                    groups[g].names.push(f.name); groups[g].size += f.size;
                } else items.push({file: f});
            });
            window.vgroups = groups;
            items.forEach(it => {
                let li = document.createElement('li'); li.className = 'file-item';
                if (it.video) {
                    let v = it.video, n = v.names.length;
                    li.innerHTML = `<span>📁 Video ${v.g}${n > 1 ? ' (' + n + ' phần)' : ''}</span><button class="btn-del" onclick="delVideo('${v.g}')">Xóa</button>`;
                } else {
                    let f = it.file;
                    li.innerHTML = `<span>${getIcon(f.name)} ${f.name} (${f.size}KB)</span><button class="btn-del" onclick="delFile('${f.name}')">Xóa</button>`;
                }
                list.appendChild(li);
            });
        });
    }
    async function delVideo(g) {
        let v = (window.vgroups || {})[g]; if (!v) return;
        if (!confirm('Xóa Video ' + g + (v.names.length > 1 ? ' (' + v.names.length + ' phần)' : '') + '?')) return;
        for (const n of v.names) await fetch('/api/delete?file=' + encodeURIComponent(n), {method:'POST'});
        loadFiles();
    }
    function delFile(n) { if(confirm('Xóa '+n+'?')) fetch('/api/delete?file='+encodeURIComponent(n), {method:'POST'}).then(loadFiles); }
    
    let sFiles = [], vidIdx = 0;
    function processFile() { sFiles = Array.from(document.getElementById('fileInput').files); document.getElementById('btnSend').disabled = sFiles.length === 0; if (sFiles.length) setStatus('Đã chọn ' + sFiles.length + ' tệp'); }
    function setStatus(m) { document.getElementById('status-text').innerText = m; }
    function setProgress(p) { document.getElementById('progress-bar').style.width = p + '%'; }
    
    async function startUpload() {
        if(!sFiles.length) return; document.getElementById('btnSend').disabled = true;
        document.getElementById('progress-bar-container').style.display = 'block';
        // Tim so thu tu video_N lon nhat dang co tren the de nhieu video khong ghi de len nhau
        try {
            let d = await (await fetch('/api/storage')).json();
            vidIdx = 0;
            d.files.forEach(f => { let m = /^video_(\d+)(?:_\d+)?$/.exec(f.name); if (m) vidIdx = Math.max(vidIdx, parseInt(m[1])); });
        } catch(e) { vidIdx = 0; }
        let ok = 0, total = sFiles.length;
        for (let k = 0; k < total; k++) {
            let f = sFiles[k]; setProgress(0);
            let tag = `[${k+1}/${total}] ${f.name}: `;
            for (let j = k + 1; j < Math.min(total, k + 3); j++)      // chuan bi truoc toi 2 anh ke tiep trong luc gui anh nay
                if (fileKind(sFiles[j]) === 'image' && !imgPrep.has(sFiles[j])) { let pp = prepareImg(sFiles[j]); pp.catch(() => {}); imgPrep.set(sFiles[j], pp); }
            try {
                let kind = fileKind(f);
                if (kind === 'image') await uploadImg(f, tag);
                else if (kind === 'video') await uploadVid(f, tag);
                else if (kind === 'audio') await uploadAudio(f, tag);
                else { await sendChunks(f, safeName(f.name) + '.' + ((f.name.split('.').pop() || 'bin').toLowerCase().replace(/[^a-z0-9]/g, '')), tag); }
                ok++;
            } catch(e) { setStatus(tag + 'lỗi, bỏ qua'); await new Promise(r => setTimeout(r, 800)); }
        }
        loadFiles(); setProgress(100); setStatus(`Xong! ${ok}/${total} tệp`);
        document.getElementById('fileInput').value = ''; sFiles = [];
    }
    function createFD(f) { let fd = new FormData(); fd.append("file", f); return fd; }

    // Phan loai theo MIME hoac duoi file (mot so trinh duyet de trong MIME cho flac/m4a/mkv...)
    function fileKind(f) {
        let ext = (f.name.split('.').pop() || '').toLowerCase();
        if (f.type.startsWith('image/') || ['jpg','jpeg','png','gif','bmp','webp','heic','heif','avif'].includes(ext)) return 'image';
        if (f.type.startsWith('audio/') || ['mp3','wav','flac','ogg','oga','opus','m4a','aac','wma','aif','aiff','amr','mka'].includes(ext)) return 'audio';
        if (f.type.startsWith('video/') || ['mp4','mov','mkv','avi','webm','3gp','m4v'].includes(ext)) return 'video';
        return 'other';
    }
    // Ten file an toan cho the nho: khong dau, chi chu/so/_/-, khong bat dau bang "rec_" (danh rieng cho ghi am)
    function safeName(name) {
        let b = name.replace(/\.[^.]*$/, '').normalize('NFD').replace(/[\u0300-\u036f]/g, '').replace(/đ/g, 'd').replace(/Đ/g, 'D')
                    .replace(/[^A-Za-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '').slice(0, 40);
        if (!b) b = 'file' + Date.now() % 100000;
        if (/^rec_/i.test(b)) b = 'm_' + b;
        return b;
    }
    // WAV PCM 16-bit mono/stereo <= 48 kHz thi thiet bi phat duoc nguyen ban
    async function isPlayableWav(f) {
        try {
            let v = new DataView(await f.slice(0, 44).arrayBuffer());
            let tag = (o) => String.fromCharCode(v.getUint8(o), v.getUint8(o+1), v.getUint8(o+2), v.getUint8(o+3));
            return tag(0) === 'RIFF' && tag(8) === 'WAVE' && tag(12) === 'fmt ' && v.getUint16(20, true) === 1 &&
                   v.getUint16(22, true) <= 2 && v.getUint32(24, true) <= 48000 && v.getUint16(34, true) === 16 && tag(36) === 'data';
        } catch (e) { return false; }
    }
    // Am thanh: MP3 va WAV PCM 16-bit gui nguyen ban (firmware co bo giai ma MP3); dinh dang khac (flac, ogg, opus, m4a, aac, wma, ...) -> WAV 16-bit mono 44.1 kHz
    async function uploadAudio(file, tag='') {
        let ext = (file.name.split('.').pop() || '').toLowerCase(), base = safeName(file.name);
        if (ext === 'mp3') {                         // MP3: thiet bi tu giai ma (ra mono) -> gui nguyen ban
            setStatus(tag + 'đang gửi MP3...');
            await sendChunks(file, base + '.mp3', tag);
            return;
        }
        if (ext === 'wav' && await isPlayableWav(file)) {
            setStatus(tag + 'đang gửi...');
            await sendChunks(file, base + '.' + ext, tag);
            return;
        }
        setStatus(tag + 'đang chuyển sang WAV...');
        let aCtx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: 44100 });
        let abuf;
        try { abuf = await aCtx.decodeAudioData(await file.arrayBuffer()); }
        catch (e) { aCtx.close(); setStatus(tag + 'trình duyệt không giải mã được định dạng này'); throw e; }
        aCtx.close();
        // tron cac kenh thanh mono (loa thiet bi la mono)
        let n = abuf.length, ch = abuf.numberOfChannels, mono = new Float32Array(n);
        for (let c = 0; c < ch; c++) { let d = abuf.getChannelData(c); for (let i = 0; i < n; i++) mono[i] += d[i] / ch; }
        let ob = new AudioBuffer({ length: n, numberOfChannels: 1, sampleRate: abuf.sampleRate });
        ob.copyToChannel(mono, 0);
        setStatus(tag + 'đang gửi WAV...');
        await sendChunks(audioBufferToWav(ob), base + '.wav', tag);
    }

    // Gui file lon theo tung manh 256 KB: co phan tram tien do, thu lai khi loi; loi han thi bao thiet bi xoa tep do dang
    async function sendChunks(blob, name, tag='', dir='', quiet=false) {
        const CH = 262144, total = blob.size;
        const mb = (x) => Math.round(x / 1048576 * 10) / 10;
        for (let off = 0; off < total || off === 0; off += CH) {
            let part = blob.slice(off, Math.min(off + CH, total)), ok = false;
            let last = (off + part.size >= total) ? 1 : 0;
            for (let t = 0; t < 4 && !ok; t++) {
                try {
                    let r = await fetch('/api/upload_chunk?name=' + encodeURIComponent(name) + '&off=' + off + '&size=' + total + '&last=' + last + (dir ? '&dir=' + encodeURIComponent(dir) : ''), {method:'POST', body:createFD(part)});
                    ok = r.ok;
                } catch (e) { ok = false; }
                if (!ok) await new Promise(r => setTimeout(r, 400));
            }
            if (!ok) { try { await fetch('/api/abort?name=' + encodeURIComponent(name), {method:'POST'}); } catch (e) {} throw new Error('upload chunk failed'); }
            if (!quiet) setProgress(Math.min(100, (off + part.size) / Math.max(total, 1) * 100));
            setStatus(tag + 'đang gửi ' + Math.min(mb(off + part.size), mb(total)) + '/' + mb(total) + ' MB');
            if (total === 0) break;
        }
    }

    // Chuan bi anh (giai ma + thu nho + nen JPEG) - tach rieng de chuan bi anh ke tiep trong khi dang gui anh hien tai
    async function prepareImg(file) {
        const img = new Image(), objectUrl = URL.createObjectURL(file);
        try {
            img.src = objectUrl;
            if (img.decode) await img.decode();
            else await new Promise((resolve, reject) => { img.onload = resolve; img.onerror = reject; });
            const iw = img.naturalWidth || img.width, ih = img.naturalHeight || img.height;
            if (!iw || !ih) throw new Error('Ảnh không hợp lệ hoặc định dạng không hỗ trợ');
            const portrait = ih > iw; // giu quy uoc anh doc xoay 90 do cua giao dien hien tai
            const w0 = portrait ? ih : iw, h0 = portrait ? iw : ih;
            const scale = Math.min(320/w0, 240/h0, 1);
            const w = Math.max(1, Math.round(w0*scale)), h = Math.max(1, Math.round(h0*scale));
            const canvas = document.createElement('canvas'); canvas.width = w; canvas.height = h;
            const ctx = canvas.getContext('2d', {alpha:false});
            if (!ctx) throw new Error('Không tạo được canvas ảnh');
            ctx.imageSmoothingEnabled = true; ctx.imageSmoothingQuality = 'high';
            if (portrait) { ctx.translate(w/2, h/2); ctx.rotate(Math.PI/2); ctx.drawImage(img, -h/2, -w/2, h, w); }
            else ctx.drawImage(img, 0, 0, w, h);
            const blob = await new Promise((resolve, reject) => canvas.toBlob(b => b ? resolve(b) : reject(new Error('Nén ảnh thất bại')), 'image/jpeg', 0.90));
            return blob;
        } finally { URL.revokeObjectURL(objectUrl); }
    }
    let imgPrep = new Map();      // file -> Promise<Blob> (da bat dau chuan bi truoc)
    async function uploadImg(file, tag='', home=false) {
        setStatus(tag + "đang giải mã và tối ưu ảnh...");
        let pr = imgPrep.get(file) || prepareImg(file); imgPrep.delete(file);
        const blob = await pr;
        setStatus(tag + "đang gửi ảnh...");
        const res = await fetch(home ? '/api/home_bg' : '/api/upload', {method:'POST', body:createFD(new File([blob], home ? 'home.jpg' : safeName(file.name)+'.jpg'))});
        if (!res.ok) throw new Error(home ? ('Không lưu được ảnh nền: ' + (await res.text())) : 'Không ghi được ảnh xuống thẻ SD');
    }

    async function uploadHome() {
        const f = document.getElementById('homeInput').files[0];
        if (!f) { setStatus('Hãy chọn 1 ảnh cho màn hình Home'); return; }
        const b = document.getElementById('btnHome'); b.disabled = true;
        try { await uploadImg(f, 'Nền Home: ', true); setStatus('Đã đặt ảnh nền Home (ghi đè ảnh cũ)'); document.getElementById('homeInput').value = ''; }
        catch (e) { setStatus('Lỗi nền Home: ' + e.message); }
        b.disabled = false;
    }
    async function delHome() {
        if (!confirm('Xóa ảnh nền Home?')) return;
        const r = await fetch('/api/home_bg_del', {method:'POST'});
        setStatus(r.ok ? 'Đã xóa ảnh nền Home' : 'Xóa không được');
    }

    async function uploadVid(file, tag='') {
        setStatus(tag + "đang chuẩn bị video...");
        const vid = document.createElement('video');
        vid.preload = 'auto'; vid.muted = true; vid.playsInline = true;
        const objectUrl = URL.createObjectURL(file);
        let gid = 0, okAll = false, madeParts = 0, donePart = 0;   // phan dang do bi xoa neu loi; cac phan da xong duoc giu lai
        try {
            await new Promise((resolve, reject) => {
                vid.onloadedmetadata = resolve;
                vid.onerror = () => reject(new Error('Không đọc được video trên trình duyệt'));
                vid.src = objectUrl;
            });
            const dur = vid.duration;
            if (!Number.isFinite(dur) || dur <= 0 || !vid.videoWidth || !vid.videoHeight) throw new Error('Video không hợp lệ');
            const chunkSize = 120, chunks = Math.ceil(dur / chunkSize);
            gid = ++vidIdx;
            const fps = 12; // Phai dong bo voi FPS trong video.cpp
            let aCtx = null, abuf = null;
            try {
                aCtx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: 16000 });
                abuf = await aCtx.decodeAudioData(await file.arrayBuffer());
            } catch(e) { abuf = null; }
            if (aCtx) await aCtx.close().catch(()=>{});

            const vPortrait = vid.videoHeight > vid.videoWidth;
            // Dung lai canvas/context cho toan bo video, tranh cap phat bo nho moi moi frame.
            const canvas = document.createElement('canvas');
            canvas.width = 320; canvas.height = 240;
            const ctx = canvas.getContext('2d', { alpha: false });
            if (!ctx) throw new Error('Trình duyệt không tạo được canvas');
            if (vid.readyState < 2) await new Promise((resolve, reject) => {
                vid.onloadeddata = resolve; vid.onerror = () => reject(new Error('Không giải mã được khung hình đầu'));
            });
            const seekTo = (time) => new Promise((resolve, reject) => {
                const target = Math.min(Math.max(0, time), Math.max(0, dur - 0.001));
                if (Math.abs(vid.currentTime - target) < 0.001 && vid.readyState >= 2) { resolve(); return; }
                const timer = setTimeout(() => { vid.removeEventListener('seeked', done); reject(new Error('Hết thời gian chờ giải mã khung hình')); }, 8000);
                const done = () => { clearTimeout(timer); resolve(); };
                vid.addEventListener('seeked', done, { once: true });
                vid.currentTime = target;
            });

            for(let i=0; i<chunks; i++) {
                const start = i*chunkSize, end = Math.min(start+chunkSize, dur);
                const folder = "video_"+gid+"_"+(i+1);
                const frames = Math.max(1, Math.floor((end-start)*fps));
                const allFrames = Math.max(1, Math.floor(dur*fps)), baseFrames = Math.floor(start*fps);
                const P = [];                                           // moi phan tu: Promise<Blob JPEG>
                const grab = () => {
                    ctx.setTransform(1,0,0,1,0,0);
                    ctx.fillStyle = '#000'; ctx.fillRect(0,0,320,240);
                    const scale = Math.min(320/vid.videoWidth, 240/vid.videoHeight);
                    if (vPortrait) {
                        const sc = Math.min(240/vid.videoWidth, 320/vid.videoHeight);
                        const dw = vid.videoWidth*sc, dh = vid.videoHeight*sc;
                        ctx.save(); ctx.translate(160,120); ctx.rotate(Math.PI/2);
                        ctx.drawImage(vid, -dw/2, -dh/2, dw, dh); ctx.restore();
                    } else {
                        ctx.drawImage(vid, (320-vid.videoWidth*scale)/2, (240-vid.videoHeight*scale)/2,
                                      vid.videoWidth*scale, vid.videoHeight*scale);
                    }
                    return new Promise((resolve, reject) => canvas.toBlob(bl => bl ? resolve(bl) : reject(new Error('Nén khung hình thất bại')), 'image/jpeg', 0.78));
                };
                const prog = () => {
                    setProgress(Math.min(95, (baseFrames + P.length) / allFrames * 95));
                    setStatus(`${tag}đang lấy khung hình ${i+1}/${chunks} • ${P.length}/${frames}`);
                };
                // Cach nhanh: cho video chay va lay khung theo requestVideoFrameCallback (khong phai seek tung khung)
                if ('requestVideoFrameCallback' in HTMLVideoElement.prototype) {
                    try {
                        await seekTo(start);
                        vid.playbackRate = 2;
                        await new Promise((resolve, reject) => {
                            let last = Date.now();
                            const dog = setInterval(() => { if (Date.now() - last > 6000) { clearInterval(dog); vid.pause(); resolve(); } }, 1000);   // treo -> phan con thieu se lay bang seek
                            const fin = () => { clearInterval(dog); vid.pause(); resolve(); };
                            const cb = (now, meta) => {
                                last = Date.now();
                                const t = meta.mediaTime;
                                if (P.length < frames && start + P.length/fps <= t + 0.0005) {
                                    const pr = grab(); pr.catch(() => {});
                                    while (P.length < frames && start + P.length/fps <= t + 0.0005) P.push(pr);   // khung bi roi -> lap lai khung gan nhat
                                    prog();
                                }
                                if (P.length >= frames || t >= end || vid.ended) { fin(); return; }
                                vid.requestVideoFrameCallback(cb);
                            };
                            vid.requestVideoFrameCallback(cb);
                            vid.play().catch(e => { clearInterval(dog); reject(e); });
                        });
                    } catch (e) { console.warn('Lay khung bang phat video that bai, dung seek:', e); vid.pause(); }
                }
                // Con thieu (khong ho tro rVFC / video ket thuc som / treo) -> seek tung khung
                for (let f = P.length; f < frames; f++) {
                    await seekTo(start + f/fps);
                    const pr = grab(); pr.catch(() => {});
                    P.push(pr);
                    if ((f % 12) === 0) prog();
                }
                const jpgs = await Promise.all(P);
                // Goi frames.pak: "VPK1", u16 so khung, u16 0, (n+1) u32 offset (little-endian), roi cac JPEG noi tiep
                const n = jpgs.length, hdr = new DataView(new ArrayBuffer(8 + (n + 1) * 4));
                'VPK1'.split('').forEach((c, q) => hdr.setUint8(q, c.charCodeAt(0)));
                hdr.setUint16(4, n, true); hdr.setUint16(6, 0, true);
                let offv = 8 + (n + 1) * 4;
                for (let q = 0; q < n; q++) { hdr.setUint32(8 + q * 4, offv, true); offv += jpgs[q].size; }
                hdr.setUint32(8 + n * 4, offv, true);
                // Tach am thanh truoc khi tao thu muc tren thiet bi (thiet bi huy phan dang do neu >20 s khong co goi nao)
                let wavBlob = null;
                try {
                    if (!abuf) throw new Error('Không giải mã được âm thanh');
                    const oCtx = new OfflineAudioContext(1, Math.ceil((end-start)*16000), 16000);
                    const src = oCtx.createBufferSource(); src.buffer = abuf; src.connect(oCtx.destination);
                    src.start(0, start, end-start);
                    const rBuf = await oCtx.startRendering();
                    wavBlob = new File([audioBufferToWav(rBuf)], 'audio.wav');
                } catch(e) { console.warn('Video không có audio hoặc audio lỗi:', e); }
                // Chi tao thu muc (va dau _wip) ngay truoc khi gui, de thoi gian chuan bi khong bi coi la mat ket noi
                madeParts = i + 1;
                const mk = await fetch('/api/mkdir?dir='+folder, {method:'POST'});
                if (!mk.ok) throw new Error('Không tạo được thư mục lưu video');
                setStatus(`${tag}đang gửi phần ${i+1}/${chunks} (${Math.round(offv/1024)} KB)`);
                await sendChunks(new Blob([hdr.buffer].concat(jpgs)), 'frames.pak', tag, folder, true);
                setProgress(Math.min(99, (baseFrames + frames) / allFrames * 100));
                if (wavBlob) {
                    try {
                        const au = await fetch('/api/upload_file?dir='+folder, {method:'POST', body:createFD(wavBlob)});
                        if (!au.ok) throw new Error('Ghi âm thanh thất bại');
                    } catch(e) { console.warn('Gửi audio lỗi:', e); }
                }
                const pd = await fetch('/api/part_done?dir='+folder, {method:'POST'});
                if (!pd.ok) throw new Error('Không chốt được phần video');
                donePart = i + 1;
            }
            setProgress(100);
            okAll = true;
        } finally {
            if (!okAll && gid && madeParts > donePart) {   // loi giua chung -> chi xoa phan dang do; phan truoc do van xem duoc
                try { await fetch('/api/delete?file=' + encodeURIComponent('video_' + gid + '_' + madeParts), {method:'POST'}); } catch (e) {}
            }
            URL.revokeObjectURL(objectUrl);
            vid.removeAttribute('src'); vid.load();
        }
    }

    function audioBufferToWav(buffer) {
        let numOfChan = buffer.numberOfChannels, length = buffer.length * numOfChan * 2 + 44, bufferArr = new ArrayBuffer(length), view = new DataView(bufferArr), channels = [], i, sample, offset = 0, pos = 0;
        function writeString(str) { for (let i = 0; i < str.length; i++) view.setUint8(pos + i, str.charCodeAt(i)); pos += str.length; }
        writeString('RIFF'); view.setUint32(pos, length - 8, true); pos += 4; writeString('WAVE'); writeString('fmt ');
        view.setUint32(pos, 16, true); pos += 4; view.setUint16(pos, 1, true); pos += 2; view.setUint16(pos, numOfChan, true); pos += 2;
        view.setUint32(pos, buffer.sampleRate, true); pos += 4; view.setUint32(pos, buffer.sampleRate * 2 * numOfChan, true); pos += 4;
        view.setUint16(pos, numOfChan * 2, true); pos += 2; view.setUint16(pos, 16, true); pos += 2; writeString('data'); view.setUint32(pos, length - pos - 4, true); pos += 4;
        for (i = 0; i < buffer.numberOfChannels; i++) channels.push(buffer.getChannelData(i));
        while (pos < length) { for (i = 0; i < numOfChan; i++) { sample = Math.max(-1, Math.min(1, channels[i][offset])); sample = (sample < 0 ? sample * 0x8000 : sample * 0x7FFF); view.setInt16(pos, sample, true); pos += 2; } offset++; }
        return new Blob([bufferArr], { type: "audio/wav" });
    }
    loadFiles();
    toggle('upload-area');
</script>
</body>
</html>
)rawliteral";

static uint32_t g_web_busy_until = 0;
static bool g_ps_none = false;

// ---- Che do Tai len: trang thai, dem ghi PSRAM, don dep tep do dang ----
static bool g_upload_mode = false;
static UploadStat g_stat;
static uint32_t g_last_act = 0;          // lan cuoi co hoat dong tai len
static uint32_t g_acc = 0, g_acc_t = 0;  // do toc do
static String g_cur_tmp;                 // tep .tmp dang nhan (neu mat ket noi se bi xoa)
static String g_cur_part;                // thu muc phan video dang nhan, vd "/video_3_2"
static bool g_reject = false;            // tai len ngoai app Tai len -> tu choi

static struct {                          // ghi dem: gom cac manh 1436 B thanh khoi 64 KB roi moi ghi the SD
    uint8_t* b = nullptr; size_t cap = 0, len = 0; File f; uint32_t total = 0; bool err = false;
} g_wb;
static void wb_alloc() {
    if (g_wb.b) return;
    g_wb.b = (uint8_t*)heap_caps_malloc(65536, MALLOC_CAP_SPIRAM);
    g_wb.cap = g_wb.b ? 65536 : 0; g_wb.len = 0;
}
static void wb_free() { if (g_wb.f) g_wb.f.close(); if (g_wb.b) { free(g_wb.b); g_wb.b = nullptr; } g_wb.cap = g_wb.len = 0; }
static void wb_flush() {
    if (g_wb.len && g_wb.f && g_wb.f.write(g_wb.b, g_wb.len) != g_wb.len) g_wb.err = true;
    g_wb.len = 0;
}
static void wb_write(const uint8_t* d, size_t n) {
    g_wb.total += n; g_acc += n;
    if (!g_wb.f || g_wb.err) return;
    if (!g_wb.b || n >= g_wb.cap) { wb_flush(); if (g_wb.f.write(d, n) != n) g_wb.err = true; return; }
    if (g_wb.len + n > g_wb.cap) wb_flush();
    memcpy(g_wb.b + g_wb.len, d, n); g_wb.len += n;
}
static void wb_begin(File f) { g_wb.f = f; g_wb.len = 0; g_wb.total = 0; g_wb.err = false; }
static void wb_end() { wb_flush(); if (g_wb.f) g_wb.f.close(); }
static void wb_abort() { g_wb.len = 0; if (g_wb.f) g_wb.f.close(); }

static void rm_dir_all(const String& p) {        // xoa thu muc co the chua hang nghin tep (theo lo, vi duyet + xoa cung luc se bo sot)
    for (int pass = 0; pass < 80; pass++) {
        File d = SD_MMC.open(p);
        if (!d || !d.isDirectory()) { if (d) d.close(); break; }
        String names[48]; int cnt = 0;
        File c = d.openNextFile();
        while (c && cnt < 48) { names[cnt++] = String(c.name()); c.close(); c = d.openNextFile(); }
        if (c) c.close();
        d.close();
        if (!cnt) break;
        for (int i = 0; i < cnt; i++) {
            String cp = names[i].startsWith("/") ? names[i] : (p + "/" + names[i]);
            SD_MMC.remove(cp);
        }
    }
    SD_MMC.rmdir(p);
}
static bool bad_name(const String& d) { return d.indexOf('/') >= 0 || d.indexOf("..") >= 0 || d.indexOf('\\') >= 0; }

// Mat ket noi / huy giua chung: bo tep dang do. Cac tep da xong va cac phan video da xong duoc giu nguyen.
static void up_cleanup(const char* why) {
    bool did = false;
    wb_abort();
    if (g_cur_tmp.length()) { SD_MMC.remove(g_cur_tmp); g_cur_tmp = ""; did = true; }
    if (g_cur_part.length()) { rm_dir_all(g_cur_part); g_cur_part = ""; did = true; }
    g_stat.active = false;
    if (did) { g_stat.aborted++; applog_set("upload", false, "huy: %s", why); }
}

void web_server_sweep_partial() {                // don rac sau khi mat dien / treo: *.tmp va phan video con file _wip
    if (!sd_mount()) return;
    File root = SD_MMC.open("/"); if (!root) return;
    String del[24]; int cnt = 0;
    File f = root.openNextFile();
    while (f && cnt < 24) {
        String n = String(f.name()); if (n.startsWith("/")) n = n.substring(1);
        bool bad = false;
        if (f.isDirectory()) { if (n.startsWith("video_")) bad = SD_MMC.exists("/" + n + "/_wip"); }
        else if (n.endsWith(".tmp")) bad = true;
        if (bad) del[cnt++] = n;
        f.close(); f = root.openNextFile();
    }
    if (f) f.close();
    root.close();
    for (int i = 0; i < cnt; i++) {
        String pth = "/" + del[i]; File t = SD_MMC.open(pth);
        bool dir = t && t.isDirectory(); if (t) t.close();
        if (dir) rm_dir_all(pth); else SD_MMC.remove(pth);
    }
    if (cnt) applog_set("upload", true, "don %d muc do dang", cnt);
}
void handleRoot() { g_web_busy_until = millis() + 30000; server.send_P(200, "text/html", index_html); }
void handleStorageInfo() {
    if (!g_upload_mode) return server.send(403, "application/json", "{\"error\":\"open upload app\"}");
    if (!sd_mount()) return server.send(500, "application/json", "{\"error\":\"SD fail\"}");
    String json = "{\"total\":" + String(SD_MMC.totalBytes()/(1024*1024)) + ",\"free\":" + String((SD_MMC.totalBytes()-SD_MMC.usedBytes())/(1024*1024)) + ",\"files\":[";
    File root = SD_MMC.open("/"); File f = root.openNextFile(); bool first = true;
    while (f) { if(!first) json += ","; String n=f.name(); if(n.startsWith("/")) n=n.substring(1); if (n.endsWith(".tmp")) { f=root.openNextFile(); continue; } json += "{\"name\":\""+n+"\",\"size\":"+String(f.size()/1024)+"}"; first=false; f=root.openNextFile(); }
    server.send(200, "application/json", json + "]}");
}
void handleDelete() {
    if (!g_upload_mode) { server.send(403, "text/plain", "Mo app Tai len"); return; }
    if (server.hasArg("file") && !bad_name(server.arg("file"))) {
        sd_mount();
        String p = "/" + server.arg("file"); File f = SD_MMC.open(p);
        bool dir = f && f.isDirectory(); if (f) f.close();
        if (dir) rm_dir_all(p); else SD_MMC.remove(p);
        server.send(200, "text/plain", "OK");
    } else server.send(400, "text/plain", "Bad");
}
void handleRadioList() {
    String o; int n = radio_station_count();
    for (int i = 0; i < n; i++) { o += radio_station_name(i); o += '|'; o += radio_station_url(i); o += '\n'; }
    server.send(200, "text/plain; charset=utf-8", o);
}
void handleRadioAdd() {
    const char* err = "Loi";
    if (!server.hasArg("n") || !server.hasArg("u")) { server.send(400, "text/plain", "Thieu tham so"); return; }
    String n = server.arg("n"), u = server.arg("u"); n.trim(); u.trim();
    if (radio_station_add(n.c_str(), u.c_str(), &err)) server.send(200, "text/plain", "OK"); else server.send(400, "text/plain", err);
}
void handleRadioDel() {
    if (!server.hasArg("i")) { server.send(400, "text/plain", "Thieu tham so"); return; }
    if (radio_station_remove(server.arg("i").toInt())) server.send(200, "text/plain", "OK"); else server.send(400, "text/plain", "Khong co dai nay");
}
static bool gl_name_ok(const String& n) {
    if (n.length() < 5 || n.length() > 40 || !n.endsWith(".csv")) return false;
    for (size_t i = 0; i < n.length(); i++) { char c = n[i]; if (!(isalnum((unsigned char)c) || c == '_' || c == '.')) return false; }
    return n.indexOf("..") < 0;
}
void handleGpsLogList() {
    gpslog_flush();
    sd_mount();
    String o; o.reserve(1024);
    o += gpslog_enabled() ? "1|" : "0|"; o += (unsigned long long)gpslog_total_bytes(); o += '|';
    { String cur = gpslog_current(); int sl = cur.lastIndexOf('/'); if (sl >= 0) cur = cur.substring(sl + 1); o += cur; } o += '\n';
    File d = sd_mounted() ? SD_MMC.open("/gpslog") : File();
    if (d && d.isDirectory()) {
        int cnt = 0;
        for (File c = d.openNextFile(); c && cnt < 300; c = d.openNextFile()) {
            if (!c.isDirectory()) { String n = c.name(); int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1); if (gl_name_ok(n)) { o += n; o += '|'; o += (unsigned long)c.size(); o += '\n'; cnt++; } }
            c.close();
        }
    }
    if (d) d.close();
    server.send(200, "text/plain; charset=utf-8", o);
}
void handleGpsLogGet() {
    String n = server.arg("f");
    if (!gl_name_ok(n)) { server.send(400, "text/plain", "Ten file sai"); return; }
    gpslog_flush();
    File f = SD_MMC.open("/gpslog/" + n, FILE_READ);
    if (!f) { server.send(404, "text/plain", "Khong co file"); return; }
    server.sendHeader("Content-Disposition", "attachment; filename=\"" + n + "\"");
    server.streamFile(f, "text/csv");
    f.close();
}
void handleGpsLogDel() {
    String n = server.arg("f");
    if (!gl_name_ok(n)) { server.send(400, "text/plain", "Ten file sai"); return; }
    if (String(gpslog_current()).endsWith(n)) gpslog_stop();
    SD_MMC.remove("/gpslog/" + n);
    server.send(200, "text/plain", "OK");
}
void handleGpsLogEn() { gpslog_set_enabled(server.arg("v") == "1"); server.send(200, "text/plain", "OK"); }
void handleMkdir() {
    if (!g_upload_mode) { server.send(403, "text/plain", "Mo app Tai len"); return; }
    if (!server.hasArg("dir") || bad_name(server.arg("dir"))) { server.send(400, "text/plain", "Bad"); return; }
    sd_mount();
    String d = server.arg("dir"), p = "/" + d;
    g_last_act = millis();
    if (!SD_MMC.exists(p)) SD_MMC.mkdir(p);
    if (d.startsWith("video_")) {                       // phan video dang nhan: danh dau _wip, xoa khi xong (part_done)
        if (g_cur_part.length() && g_cur_part != p) rm_dir_all(g_cur_part);
        File w = SD_MMC.open(p + "/_wip", FILE_WRITE); if (w) w.close();
        g_cur_part = p;
        strlcpy(g_stat.name, d.c_str(), sizeof(g_stat.name)); g_stat.bytes = 0; g_stat.total = 0; g_stat.active = true;
    }
    server.send(200, "text/plain", "OK");
}
void handlePartDone() {
    if (!g_upload_mode || !server.hasArg("dir") || bad_name(server.arg("dir"))) { server.send(400, "text/plain", "Bad"); return; }
    String p = "/" + server.arg("dir");
    g_last_act = millis();
    SD_MMC.remove(p + "/_wip");
    if (g_cur_part == p) g_cur_part = "";
    g_stat.files_done++; g_stat.active = false;
    server.send(200, "text/plain", "OK");
}
void handleAbort() {
    if (g_upload_mode) up_cleanup("trinh duyet huy");
    server.send(200, "text/plain", "OK");
}

static String jesc(const String& in) {
    String o; o.reserve(in.length() + 4);
    for (size_t i = 0; i < in.length(); i++) {
        char c = in[i];
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if ((uint8_t)c < 0x20) o += ' ';
        else o += c;
    }
    return o;
}
static bool g_wifi_connect_pending = false;
static uint32_t g_wifi_connect_at = 0;

void handleWifiScan() {
    // Che do AP thuan khong quet duoc -> chuyen AP+STA
    if (WiFi.getMode() == WIFI_AP) WiFi.mode(WIFI_AP_STA);
    int n = WiFi.scanNetworks(false, false);
    String json = "[";
    bool first = true;
    for (int i = 0; i < n; i++) {
        String s = WiFi.SSID(i);
        if (s.length() == 0) continue;
        if (!first) json += ",";
        first = false;
        json += "{\"ssid\":\"" + jesc(s) + "\",\"rssi\":" + String(WiFi.RSSI(i)) + ",\"enc\":" + (WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? "true" : "false") + "}";
    }
    WiFi.scanDelete();
    server.send(200, "application/json", json + "]");
}
void handleWifiProfiles() {
    String json = "[";
    for (int i = 0; i < WifiMgr::getProfileCount(); i++) {
        WifiMgr::WifiProfile p;
        if (!WifiMgr::getProfile(i, &p)) continue;
        if (i) json += ",";
        json += "\"" + jesc(String(p.ssid)) + "\"";
    }
    server.send(200, "application/json", json + "]");
}
void handleWifiSave() {
    if (!server.hasArg("ssid") || server.arg("ssid").length() == 0) { server.send(400, "text/plain", "Bad"); return; }
    WifiMgr::addOrUpdateProfile(server.arg("ssid").c_str(), server.arg("pass").c_str());
    g_settings.wifi_enabled = true;
    config_save_to_nvs();
    server.send(200, "text/plain", "OK");
    g_wifi_connect_pending = true;          // ket noi sau khi da tra loi trinh duyet
    g_wifi_connect_at = millis() + 800;
}
static String g_tmp_ssid, g_tmp_pass; static bool g_tmp_pending = false;
void handleWifiTemp() {
    if (!server.hasArg("ssid") || server.arg("ssid").length() == 0) { server.send(400, "text/plain", "Bad"); return; }
    g_tmp_ssid = server.arg("ssid"); g_tmp_pass = server.arg("pass");
    g_settings.wifi_enabled = true;                         // chi trong RAM, khong ghi NVS
    server.send(200, "text/plain", "OK");
    g_tmp_pending = true; g_wifi_connect_at = millis() + 800;
}
void handleWifiDelete() {
    if (server.hasArg("ssid")) { WifiMgr::removeProfile(server.arg("ssid").c_str()); server.send(200, "text/plain", "OK"); }
    else server.send(400, "text/plain", "Bad");
}

// ---- Anh nen Home: 1 anh duy nhat, ghi de; luu trong LittleFS (khong tren the SD) ----
static File bgFile; static size_t bgWritten = 0; static String bgErr;
void handleHomeBgDone() {
    if (bgErr.length()) { applog_set("homebg", false, "%s", bgErr.c_str()); server.send(500, "text/plain", bgErr); }
    else { applog_set("homebg", true, "%u B", (unsigned)bgWritten); server.send(200, "text/plain", "OK"); }
}
void handleHomeBg() {
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        bgErr = ""; bgWritten = 0;
        home_bg_remove();                                       // ghi de: xoa anh cu truoc
        LittleFS.remove("/home_bg.tmp");
        bgFile = LittleFS.open(HOME_BG_PATH, FILE_WRITE);
        if (!bgFile) bgErr = "Khong mo duoc file nen (LittleFS)";
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (bgFile && !bgErr.length()) {
            size_t w = bgFile.write(up.buf, up.currentSize);
            if (w != up.currentSize) bgErr = "Ghi nen that bai (day bo nho?)";
            else bgWritten += w;
        }
    } else if (up.status == UPLOAD_FILE_END) {
        if (bgFile) bgFile.close();
        if (!bgErr.length() && bgWritten == 0) bgErr = "Anh rong";
        if (bgErr.length()) home_bg_remove();
        else g_home_bg_dirty = true;
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (bgFile) bgFile.close();
        home_bg_remove(); bgErr = "Tai len bi huy";
    }
}
void handleHomeBgDel() { home_bg_remove(); g_home_bg_dirty = true; server.send(200, "text/plain", "OK"); }

// ---- Man hinh chao: chu + logo (LittleFS /boot_logo.bin: 'L','G',w,h + RGB565) ----
static File blFile; static size_t blWritten = 0; static String blErr;
static void boot_logo_remove() { LittleFS.remove(BOOT_LOGO_PATH); LittleFS.remove("/boot_logo.tmp"); }
void handleBootLogoDone() {
    if (blErr.length()) { applog_set("bootlogo", false, "%s", blErr.c_str()); server.send(500, "text/plain", blErr); }
    else { applog_set("bootlogo", true, "%u B", (unsigned)blWritten); server.send(200, "text/plain", "OK"); }
}
void handleBootLogo() {
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        blErr = ""; blWritten = 0;
        boot_logo_remove();
        blFile = LittleFS.open("/boot_logo.tmp", FILE_WRITE);
        if (!blFile) blErr = "Khong mo duoc file logo (LittleFS)";
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (blFile && !blErr.length()) {
            if (blWritten + up.currentSize > 4 + 112 * 112 * 2) blErr = "Logo qua lon";
            else if (blFile.write(up.buf, up.currentSize) != up.currentSize) blErr = "Ghi logo that bai (day bo nho?)";
            else blWritten += up.currentSize;
        }
    } else if (up.status == UPLOAD_FILE_END) {
        if (blFile) blFile.close();
        bool good = false;
        if (!blErr.length()) {
            File f = LittleFS.open("/boot_logo.tmp", "r");
            uint8_t h[4];
            if (f && f.read(h, 4) == 4 && h[0] == 'L' && h[1] == 'G' && h[2] >= 8 && h[3] >= 8 && h[2] <= 112 && h[3] <= 112
                && (size_t)f.size() == (size_t)(4 + h[2] * h[3] * 2)) good = true;
            if (f) f.close();
            if (!good) blErr = "Logo sai dinh dang";
        }
        if (good) LittleFS.rename("/boot_logo.tmp", BOOT_LOGO_PATH); else boot_logo_remove();
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (blFile) blFile.close();
        boot_logo_remove(); blErr = "Tai len bi huy";
    }
}
void handleBootLogoDel() { boot_logo_remove(); server.send(200, "text/plain", "OK"); }
void handleBootText() {
    bootscreen_set_text(server.arg("t").c_str(), server.arg("s").c_str());
    server.send(200, "text/plain", "OK");
}
void handleBootInfo() {
    char t[64], s[120]; bootscreen_get_text(t, sizeof(t), s, sizeof(s));
    String o = String(t) + "\n" + s + "\n" + (LittleFS.exists(BOOT_LOGO_PATH) ? "1" : "0");
    server.send(200, "text/plain", o);
}
void handleBootLog() {
    File f = LittleFS.open("/boot_log.txt", "r");
    if (!f) { server.send(200, "text/plain", "Chua co log (khoi dong lai thiet bi de tao)"); return; }
    String o = f.readString(); f.close();
    server.send(200, "text/plain", o);
}

// ---- Tai len 1 lan (anh, khung hinh video, am thanh video) ----
static String g_up_final, g_up_tmp; static bool g_up_fail = false;
void handleUpDone() {
    if (g_reject) { g_reject = false; server.send(403, "text/plain", "Mo app Tai len"); return; }
    if (g_up_fail) { g_up_fail = false; server.send(500, "text/plain", "SD"); return; }
    if (g_up_tmp.length()) g_stat.files_done++;
    server.send(200, "text/plain", "OK");
}
void handleUp() {
    HTTPUpload& up = server.upload();
    g_last_act = millis();
    if (up.status == UPLOAD_FILE_START) {
        g_up_fail = false; g_up_tmp = ""; g_up_final = "";
        g_reject = !g_upload_mode;
        if (g_reject) return;
        sd_mount();
        String name = up.filename;
        int sl = name.lastIndexOf('/');  if (sl >= 0) name = name.substring(sl + 1);
        String dir = server.hasArg("dir") ? server.arg("dir") : "";
        if (bad_name(dir) || bad_name(name) || name.length() == 0) { g_up_fail = true; return; }
        String path = dir.length() ? ("/" + dir + "/" + name) : ("/" + name);
        if (dir.length() && !SD_MMC.exists("/" + dir)) SD_MMC.mkdir("/" + dir);
        g_up_final = path;
        if (dir.length()) wb_begin(SD_MMC.open(path, FILE_WRITE));      // khung video: ca phan se bi xoa neu do dang
        else { g_up_tmp = path + ".tmp"; g_cur_tmp = g_up_tmp; wb_begin(SD_MMC.open(g_up_tmp, FILE_WRITE)); strlcpy(g_stat.name, name.c_str(), sizeof(g_stat.name)); g_stat.bytes = 0; g_stat.total = 0; g_stat.active = true; }
        if (!g_wb.f) g_up_fail = true;
    }
    else if (up.status == UPLOAD_FILE_WRITE) {
        if (g_reject || g_up_fail) return;
        wb_write(up.buf, up.currentSize);
        if (g_up_tmp.length()) g_stat.bytes += up.currentSize;
    }
    else if (up.status == UPLOAD_FILE_END) {
        if (g_reject) return;
        wb_end();
        if (g_wb.err) g_up_fail = true;
        if (!g_up_fail && g_up_tmp.length()) {                          // du kich thuoc -> doi ten .tmp thanh ten that
            if (up.totalSize && g_wb.total != up.totalSize) g_up_fail = true;
            else { SD_MMC.remove(g_up_final); if (!SD_MMC.rename(g_up_tmp, g_up_final)) g_up_fail = true; }
        }
        if (g_up_fail) { if (g_up_tmp.length()) { SD_MMC.remove(g_up_tmp); g_stat.aborted++; } else if (g_up_final.length()) SD_MMC.remove(g_up_final); }
        if (g_up_tmp.length()) { g_cur_tmp = ""; g_stat.active = false; }
    }
    else if (up.status == UPLOAD_FILE_ABORTED) {
        if (g_reject) return;
        wb_abort();
        if (g_up_tmp.length()) { up_cleanup("mat ket noi"); }
        else if (g_up_final.length()) SD_MMC.remove(g_up_final);
        g_up_fail = true;
    }
}

// ---- Tai len theo manh: /api/upload_chunk?name=<ten>&off=<vi tri>&size=<tong>&last=<0|1> ----
static bool g_ck_fail = false, g_ck_last = false; static uint32_t g_ck_size = 0;
static String chunk_name() {
    String n = server.hasArg("name") ? server.arg("name") : "file.bin";
    String o;
    for (size_t i = 0; i < n.length() && o.length() < 60; i++) {
        char ch = n[i];
        o += (isalnum((unsigned char)ch) || ch == '_' || ch == '-' || ch == '.') ? ch : '_';
    }
    if (o.length() == 0 || o[0] == '.') o = "f" + o;
    return o;
}
void handleChunkDone() {
    if (g_reject) { g_reject = false; server.send(403, "text/plain", "Mo app Tai len"); return; }
    bool fail = g_ck_fail; g_ck_fail = false;
    if (!fail && g_ck_last && g_cur_tmp.length()) {                    // manh cuoi: kiem tra du kich thuoc roi doi ten
        File f = SD_MMC.open(g_cur_tmp); uint32_t sz = f ? (uint32_t)f.size() : 0; if (f) f.close();
        String fin = g_cur_tmp.substring(0, g_cur_tmp.length() - 4);
        if (sz != g_ck_size) fail = true;
        else { SD_MMC.remove(fin); if (!SD_MMC.rename(g_cur_tmp, fin)) fail = true; }
        if (!fail) { g_cur_tmp = ""; g_stat.files_done++; g_stat.active = false; }
    }
    if (fail) server.send(500, "text/plain", "ERR"); else server.send(200, "text/plain", "OK");
}
void handleChunk() {
    g_web_busy_until = millis() + 30000;
    g_last_act = millis();
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        g_ck_fail = false;
        g_reject = !g_upload_mode;
        if (g_reject) return;
        sd_mount();
        long off = server.hasArg("off") ? server.arg("off").toInt() : 0;
        g_ck_size = server.hasArg("size") ? (uint32_t)server.arg("size").toInt() : 0;
        g_ck_last = server.hasArg("last") && server.arg("last") == "1";
        String name = chunk_name(), tmp = "/" + name + ".tmp";
        if (server.hasArg("dir")) {                                     // tai vao thu muc (vd goi frames.pak cua video)
            if (bad_name(server.arg("dir"))) { g_ck_fail = true; return; }
            tmp = "/" + server.arg("dir") + "/" + name + ".tmp";
        }
        if (off == 0) {
            if (g_cur_tmp.length() && g_cur_tmp != tmp) SD_MMC.remove(g_cur_tmp);   // tep truoc bi bo do
            if (SD_MMC.exists(tmp)) SD_MMC.remove(tmp);
            wb_begin(SD_MMC.open(tmp, FILE_WRITE));
            if (!g_wb.f) g_ck_fail = true;
        } else {
            File t = SD_MMC.open(tmp, "r+");                            // r+ de seek ve offset (append co the bo qua seek)
            if (!t || (long)t.size() < off) { if (t) t.close(); g_ck_fail = true; }   // thieu manh truoc -> bao loi, khong ghi nham
            else { t.seek((uint32_t)off); wb_begin(t); }
        }
        if (!g_ck_fail) {
            g_cur_tmp = tmp;
            strlcpy(g_stat.name, name.c_str(), sizeof(g_stat.name));
            g_stat.total = g_ck_size; g_stat.bytes = (uint32_t)off; g_stat.active = true;
        }
    }
    else if (up.status == UPLOAD_FILE_WRITE) {
        if (g_reject || g_ck_fail) return;
        wb_write(up.buf, up.currentSize);
        g_stat.bytes += up.currentSize;
    }
    else if (up.status == UPLOAD_FILE_END) {
        if (g_reject) return;
        wb_end();
        if (g_wb.err) { g_ck_fail = true; Serial.println("Upload: loi ghi the SD"); }
    }
    else if (up.status == UPLOAD_FILE_ABORTED) {
        if (g_reject) return;
        up_cleanup("mat ket noi giua chung");
        g_ck_fail = true;
    }
}

// ---- Hong ngoai: tai file .ir len /ir (nhieu file moi lan, giu cau truc thu muc, toi da 1 GB) ----
static File g_ir_f; static bool g_ir_fail = false, g_ir_reject = false, g_ir_open = false;
static char g_ir_path[220] = "";
static uint32_t g_ir_ok = 0, g_ir_bad = 0, g_ir_skip = 0;
static uint64_t g_ir_bytes = 0, g_ir_used = 0;               // g_ir_used: dung luong /ir luc do gan nhat (/api/ir_info)
static const uint64_t IR_WEB_CAP = 1ULL << 30;
static bool ir_rel_ok(const String& rel) {                  // "Loai/Hang/Model.ir"
    if (rel.length() < 4 || rel.length() > 180 || !rel.endsWith(".ir")) return false;
    int depth = 0, start = 0, L = (int)rel.length();
    for (int i = 0; i <= L; i++) {
        if (i == L || rel[i] == '/') {
            int len = i - start; if (len <= 0 || len > 80 || rel[start] == '.') return false;
            depth++; start = i + 1;
        } else {
            unsigned char ch = (unsigned char)rel[i];
            if (ch < 32 || ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') return false;
        }
    }
    return depth >= 1 && depth <= 5;
}
void handleIrPutDone() {
    if (g_ir_reject) { g_ir_reject = false; server.send(403, "text/plain", "Mo app Tai len"); return; }
    String r = "OK " + String(g_ir_ok) + " " + String(g_ir_bad) + " " + String(g_ir_skip);
    g_ir_ok = g_ir_bad = g_ir_skip = 0;
    server.send(200, "text/plain", r);
}
void handleIrPut() {
    g_web_busy_until = millis() + 30000;
    g_last_act = millis();
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        g_ir_fail = false; g_ir_open = false;
        g_ir_reject = !g_upload_mode;
        if (g_ir_reject) return;
        sd_mount();
        String rel = up.filename; rel.replace('|', '/');
        if (!ir_rel_ok(rel)) { g_ir_fail = true; g_ir_bad++; return; }
        if (g_ir_used + g_ir_bytes >= IR_WEB_CAP || (SD_MMC.totalBytes() - SD_MMC.usedBytes()) < 64ULL * 1024 * 1024) { g_ir_fail = true; g_ir_skip++; return; }
        SD_MMC.mkdir("/ir");
        String path = "/ir"; int s = 0;
        for (;;) { int sl = rel.indexOf('/', s); if (sl < 0) break; path += "/" + rel.substring(s, sl); SD_MMC.mkdir(path); s = sl + 1; }
        String full = "/ir/" + rel;
        if (full.length() >= sizeof(g_ir_path)) { g_ir_fail = true; g_ir_bad++; return; }
        if (SD_MMC.exists(full)) SD_MMC.remove(full);
        g_ir_f = SD_MMC.open(full, FILE_WRITE);
        if (!g_ir_f) { g_ir_fail = true; g_ir_bad++; return; }
        strlcpy(g_ir_path, full.c_str(), sizeof(g_ir_path)); g_ir_open = true;
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (g_ir_reject || g_ir_fail || !g_ir_open) return;
        if (g_ir_f.write(up.buf, up.currentSize) != up.currentSize) g_ir_fail = true;
        g_ir_bytes += up.currentSize;
    } else if (up.status == UPLOAD_FILE_END) {
        if (g_ir_reject || !g_ir_open) return;
        g_ir_f.close(); g_ir_open = false;
        if (g_ir_fail) { SD_MMC.remove(g_ir_path); g_ir_bad++; } else g_ir_ok++;
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (g_ir_open) { g_ir_f.close(); g_ir_open = false; SD_MMC.remove(g_ir_path); }
    }
}
static void ir_walk(const String& path, int depth, uint32_t* files, uint64_t* bytes) {
    File d = SD_MMC.open(path); if (!d || !d.isDirectory()) return;
    int k = 0;
    for (File e = d.openNextFile(); e; e = d.openNextFile()) {
        if (e.isDirectory()) { if (depth < 6) { String nm = e.name(); int sl = nm.lastIndexOf('/'); if (sl >= 0) nm = nm.substring(sl + 1); ir_walk(path + "/" + nm, depth + 1, files, bytes); } }
        else { (*files)++; *bytes += e.size(); }
        if ((++k & 63) == 0) delay(1);
    }
}
void handleIrInfo() {                                       // "ten|so file|byte" moi muc o goc /ir, dong cuoi "=|tong file|tong byte"
    g_web_busy_until = millis() + 60000; g_last_act = millis();
    sd_mount();
    String o; uint32_t tf = 0; uint64_t tb = 0;
    File d = SD_MMC.open("/ir");
    if (d && d.isDirectory()) {
        for (File e = d.openNextFile(); e; e = d.openNextFile()) {
            String nm = e.name(); int sl = nm.lastIndexOf('/'); if (sl >= 0) nm = nm.substring(sl + 1);
            uint32_t f = 0; uint64_t b = 0;
            if (e.isDirectory()) ir_walk("/ir/" + nm, 1, &f, &b); else { f = 1; b = e.size(); }
            tf += f; tb += b;
            o += nm; o += '|'; o += f; o += '|'; o += (unsigned long long)b; o += '\n';
        }
    }
    g_ir_used = tb; g_ir_bytes = 0;
    o += "=|"; o += tf; o += '|'; o += (unsigned long long)tb; o += '\n';
    server.send(200, "text/plain", o);
}
static bool ir_rm(const String& path, int depth) {
    File d = SD_MMC.open(path); if (!d) return false;
    if (!d.isDirectory()) { d.close(); return SD_MMC.remove(path); }
    if (depth > 6) { d.close(); return false; }
    for (int pass = 0; pass < 400; pass++) {
        String names[24]; int n = 0;
        for (File e = d.openNextFile(); e && n < 24; e = d.openNextFile()) { String nm = e.name(); int sl = nm.lastIndexOf('/'); if (sl >= 0) nm = nm.substring(sl + 1); names[n++] = nm; }
        d.close();
        if (n == 0) break;
        for (int i = 0; i < n; i++) ir_rm(path + "/" + names[i], depth + 1);
        d = SD_MMC.open(path); if (!d) break;
        if ((pass & 7) == 7) delay(1);
    }
    return SD_MMC.rmdir(path);
}
void handleIrDel() {                                        // xoa 1 muc o goc /ir (file hoac thu muc, de quy)
    if (!g_upload_mode) { server.send(403, "text/plain", "Mo app Tai len"); return; }
    g_web_busy_until = millis() + 60000; g_last_act = millis();
    String p = server.hasArg("p") ? server.arg("p") : "";
    if (p.length() == 0 || p.length() > 80 || p.indexOf('/') >= 0 || p.indexOf('\\') >= 0 || p.indexOf("..") >= 0 || p[0] == '.') { server.send(400, "text/plain", "Ten khong hop le"); return; }
    sd_mount();
    bool ok = ir_rm("/ir/" + p, 0);
    g_ir_used = 0;
    server.send(ok ? 200 : 500, "text/plain", ok ? "OK" : "ERR");
}

bool _run = false;
static bool _handlers_set = false;
static bool _paused = false;
void web_server_pause(bool p) {          // AI Chat tam dung web de nhuong RAM
    _paused = p;
    if (p && _run) { server.stop(); _run = false; }
}
// Basic auth (user "admin"); web_pass rong = khong khoa. Upload: chunk khi chua xac thuc bi bo qua, handler cuoi tra 401.
static uint8_t  s_authFail = 0; static uint32_t s_lockUntil = 0;
static bool web_locked() { return s_lockUntil && (int32_t)(s_lockUntil - millis()) > 0; }
static bool authOk() {
    if (!g_settings.web_pass[0]) return true;
    if (web_locked()) return false;
    if (server.authenticate("admin", g_settings.web_pass)) { s_authFail = 0; return true; }
    // chi dem khi co gui mat khau (yeu cau dau tien cua trinh duyet khong co header thi khong tinh)
    if (server.hasHeader("Authorization") && ++s_authFail >= 5) { s_authFail = 0; s_lockUntil = millis() | 1; s_lockUntil += 60000; }   // shortcut: khoa chung 60 s cho moi may, khong theo IP
    return false;
}
static void reg(const char* uri, HTTPMethod m, WebServer::THandlerFunction h, WebServer::THandlerFunction up = nullptr) {
    WebServer::THandlerFunction f = [h]() { if (!authOk()) { if (web_locked()) server.send(429, "text/plain", "Sai mat khau nhieu lan, thu lai sau 60 giay"); else server.requestAuthentication(); return; } h(); };
    if (up) server.on(uri, m, f, [up]() { if (authOk()) up(); });
    else server.on(uri, m, f);
}
void web_server_init() {
    if (_run || _paused) return;
    if (!g_upload_mode && !WifiMgr::isAPMode()) return;   // web chi mo trong app Tai len (hoac AP cau hinh WiFi khi chua co mang)
    if (_handlers_set) { server.begin(); _run = true; return; }
    _handlers_set = true;
    { static const char* hk[] = { "Authorization" }; server.collectHeaders(hk, 1); }   // dam bao header dang nhap duoc giu lai
    reg("/", HTTP_GET, handleRoot);
    reg("/api/storage", HTTP_GET, handleStorageInfo);
    reg("/api/delete", HTTP_POST, handleDelete);
    reg("/api/wifi_scan", HTTP_GET, handleWifiScan);
    reg("/api/wifi_profiles", HTTP_GET, handleWifiProfiles);
    reg("/api/wifi_save", HTTP_POST, handleWifiSave);
    reg("/api/wifi_temp", HTTP_POST, handleWifiTemp);
    reg("/api/wifi_delete", HTTP_POST, handleWifiDelete);
    reg("/api/gpslog", HTTP_GET, handleGpsLogList);
    reg("/api/gpslog_get", HTTP_GET, handleGpsLogGet);
    reg("/api/gpslog_del", HTTP_POST, handleGpsLogDel);
    reg("/api/gpslog_en", HTTP_POST, handleGpsLogEn);
    reg("/api/radio", HTTP_GET, handleRadioList);
    reg("/api/radio_add", HTTP_POST, handleRadioAdd);
    reg("/api/radio_del", HTTP_POST, handleRadioDel);
    reg("/api/mkdir", HTTP_POST, handleMkdir);
    reg("/api/home_bg", HTTP_POST, handleHomeBgDone, handleHomeBg);
    reg("/api/home_bg_del", HTTP_POST, handleHomeBgDel);
    reg("/api/boot_info", HTTP_GET, handleBootInfo);
    reg("/api/boot_text", HTTP_POST, handleBootText);
    reg("/api/boot_logo", HTTP_POST, handleBootLogoDone, handleBootLogo);
    reg("/api/boot_logo_del", HTTP_POST, handleBootLogoDel);
    reg("/api/boot_log", HTTP_GET, handleBootLog);
    reg("/api/upload", HTTP_POST, handleUpDone, handleUp);
    reg("/api/upload_file", HTTP_POST, handleUpDone, handleUp);
    reg("/api/part_done", HTTP_POST, handlePartDone);
    reg("/api/abort", HTTP_POST, handleAbort);
    reg("/api/upload_chunk", HTTP_POST, handleChunkDone, handleChunk);
    reg("/api/ir_put", HTTP_POST, handleIrPutDone, handleIrPut);
    reg("/api/ir_info", HTTP_GET, handleIrInfo);
    reg("/api/ir_del", HTTP_POST, handleIrDel);
    server.begin(); _run = true;
}
bool web_server_upload_mode() { return g_upload_mode; }
const UploadStat& web_server_upload_stat() { return g_stat; }
void web_server_set_upload_mode(bool on) {
    if (on == g_upload_mode) return;
    if (on) {
        g_upload_mode = true;
        memset(&g_stat, 0, sizeof(g_stat)); g_cur_tmp = ""; g_cur_part = ""; g_reject = false;
        g_acc = 0; g_acc_t = millis(); g_last_act = millis();
        wb_alloc();
        WiFi.setSleep(false);                          // khong ngu modem
        WiFi.setTxPower(WIFI_POWER_19_5dBm);           // cong suat phat toi da
        g_ps_none = true;
        web_server_sweep_partial();                    // don tep dang do con sot tu lan truoc
        web_server_init();
    } else {
        up_cleanup("thoat app");
        g_upload_mode = false;
        wb_free();
        WiFi.setSleep(WIFI_PS_MIN_MODEM); g_ps_none = false;
        if (_run && !WifiMgr::isAPMode()) { server.stop(); _run = false; }
    }
}
void web_server_loop() {
    if (!_run) return;
    if (!g_upload_mode && !WifiMgr::isAPMode()) { server.stop(); _run = false; return; }   // het AP cau hinh -> dong web
    server.handleClient();
    uint32_t now = millis();
    if (g_upload_mode) {
        if (now - g_acc_t >= 1000) { g_stat.kbps = g_acc / 1024; g_acc = 0; g_acc_t = now; }
        // Dang nhan do ma 20 s khong thay du lieu (dien thoai roi mang / tat trang) -> xoa tep/phan dang do
        if ((g_cur_tmp.length() || g_cur_part.length()) && now - g_last_act > 20000UL) up_cleanup("mat ket noi");
        if (!g_cur_tmp.length() && !g_cur_part.length() && now - g_last_act > 3000UL) { g_stat.active = false; g_stat.kbps = 0; }
    } else {
        // Co nguoi dung web -> tat modem-sleep de tai len nhanh; roi thi tro lai tiet kiem dien
        bool busy = (int32_t)(g_web_busy_until - now) > 0;
        if (busy != g_ps_none) { g_ps_none = busy; WiFi.setSleep(busy ? WIFI_PS_NONE : WIFI_PS_MIN_MODEM); }
    }
    if (g_tmp_pending && (int32_t)(millis() - g_wifi_connect_at) >= 0) {
        g_tmp_pending = false;
        WifiMgr::connectTemp(g_tmp_ssid.c_str(), g_tmp_pass.c_str());   // that bai -> WifiMgr quay lai mang da luu / AP
    }
    if (g_wifi_connect_pending && (int32_t)(millis() - g_wifi_connect_at) >= 0) {
        g_wifi_connect_pending = false;
        WifiMgr::connectBest();   // that bai -> tu bat lai AP "smart display"
    }
}