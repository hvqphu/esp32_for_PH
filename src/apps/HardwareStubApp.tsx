import React from 'react';
import { ChevronLeft, Cpu, ExternalLink } from 'lucide-react';
import { AppId } from '../types';

interface HardwareStubAppProps {
  appId: AppId;
  onBack: () => void;
  onOpenPortalTab?: (tab: 'upload' | 'boot' | 'radio') => void;
}

const INFO: Record<string, { title: string; desc: string; detail: string }> = {
  upload: {
    title: 'Tải lên (Web Server)',
    desc: 'Trang web thiết bị đang chạy song song ở bảng bên cạnh (hoặc nút bên dưới).',
    detail: 'Hỗ trợ đổi ảnh nền Home, sửa chữ/logo màn hình chào, tìm & thêm đài Radio.',
  },
  gps: {
    title: 'GPS & Hành trình',
    desc: 'UART NMEA (IO4/IO5) chỉ có trên phần cứng ESP32-S3.',
    detail: 'Trình duyệt sử dụng Geolocation API trong app Thời tiết để lấy tọa độ thực tế.',
  },
  map: {
    title: 'Bản đồ Offline',
    desc: 'Đọc tile bản đồ /map trên thẻ nhớ SD_MMC không khả dụng trực tiếp trên web.',
    detail: 'Firmware gốc lưu tile OSM zoom 10–17 cho 34 tỉnh/thành trên thẻ SD.',
  },
  aichat: {
    title: 'AI Chat (XiaoZhi)',
    desc: 'Chế độ AI tối giản yêu cầu codec I2S ES8311 + WebSocket phần cứng.',
    detail: 'Đã lược bỏ khỏi bản chạy trình duyệt theo giới hạn phần cứng nhúng.',
  },
  media: {
    title: 'Media (SD Card)',
    desc: 'Trình duyệt ảnh/video/nhạc MJPEG & MP3 đọc trực tiếp từ thẻ SD_MMC.',
    detail: 'Dùng app Radio hoặc Nhảy nhạc để thử âm thanh trực tiếp trên web.',
  },
  ir: {
    title: 'Hồng ngoại (.ir)',
    desc: 'Phát/học tín hiệu hồng ngoại qua chân GPIO RMT cần mắt phát/thu IR.',
    detail: 'Không có phần cứng IR trên trình duyệt.',
  },
  camscan: {
    title: 'WiFi power',
    desc: 'Quét chế độ promiscuous / RSSI 802.11 ở tầng driver esp_wifi.',
    detail: 'Trình duyệt không cho phép truy cập raw WiFi frames.',
  },
  wall: {
    title: 'Xuyên tường (WiFi CSI)',
    desc: 'Thu Channel State Information từ chip ESP32-S3.',
    detail: 'Chức năng phụ thuộc phần cứng WiFi PHY của ESP32.',
  },
};

export const HardwareStubApp: React.FC<HardwareStubAppProps> = ({
  appId,
  onBack,
  onOpenPortalTab,
}) => {
  const item = INFO[appId] || {
    title: 'Module phần cứng',
    desc: 'Yêu cầu phần cứng ESP32-S3.',
    detail: '',
  };

  return (
    <div className="w-full h-full bg-[#0D1117] text-[#E6EDF3] pt-[26px] px-2.5 pb-2.5 flex flex-col justify-between select-none">
      <div className="flex items-center justify-between">
        <button
          onClick={onBack}
          className="h-[24px] px-2 rounded-full bg-[#161B22] border border-[#30363D] text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> Back
        </button>
        <span className="text-[12px] font-semibold truncate ml-2">{item.title}</span>
      </div>

      <div className="bg-[#161B22] border border-[#30363D] rounded-xl p-3 text-center space-y-2 my-auto">
        <div className="w-9 h-9 rounded-full bg-[#21262D] mx-auto flex items-center justify-center text-[#E3B341]">
          <Cpu className="w-5 h-5" />
        </div>
        <div className="text-[12px] font-medium text-white leading-snug">{item.desc}</div>
        <div className="text-[10px] text-[#8B949E] leading-snug">{item.detail}</div>
        {appId === 'upload' && onOpenPortalTab && (
          <button
            onClick={() => onOpenPortalTab('upload')}
            className="mt-1 px-3 py-1.5 rounded-lg bg-[#0E8A7D] text-white text-[11px] font-medium inline-flex items-center gap-1 cursor-pointer"
          >
            <ExternalLink className="w-3 h-3" /> Mở Trang web thiết bị
          </button>
        )}
      </div>

      <div className="text-[10px] text-center text-[#6E7681]">ESP32-S3 Hardware Abstraction</div>
    </div>
  );
};
