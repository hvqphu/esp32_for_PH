import express from 'express';
import path from 'path';
import { fileURLToPath } from 'url';
import { createServer as createViteServer } from 'vite';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);

interface RadioStation {
  name: string;
  url: string;
}

interface VirtualFile {
  name: string;
  size: number;
  type: 'image' | 'audio' | 'ir' | 'log';
  uploadedAt: string;
}

// In-memory device state (mirrors LittleFS / NVS / SD virtual files from web_server.cpp)
const deviceState = {
  bootTitle: 'SMART DISPLAY',
  bootTag: 'ESP32-S3  3.5" 320x480',
  bootLogoDataUrl: null as string | null,
  wallpaperDataUrl: null as string | null,
  radios: [
    { name: 'VOV1 Thoi su', url: 'https://stream.vovmedia.vn/vov1' },
    { name: 'VOV3 Am nhac', url: 'https://stream.vovmedia.vn/vov3' },
    { name: 'SomaFM Groove Salad', url: 'https://ice1.somafm.com/groovesalad-128-mp3' },
    { name: 'SomaFM Lush', url: 'https://ice1.somafm.com/lush-128-mp3' },
  ] as RadioStation[],
  files: [
    { name: 'radio.txt', size: 284, type: 'log', uploadedAt: '2026-12-07 08:00' },
    { name: 'boot_log.txt', size: 612, type: 'log', uploadedAt: '2026-12-07 08:00' },
  ] as VirtualFile[],
};

const PRESET_CITIES: Record<string, { name: string; lat: number; lon: number }> = {
  hcm: { name: 'TP. Hồ Chí Minh', lat: 10.7769, lon: 106.7009 },
  hanoi: { name: 'Hà Nội', lat: 21.0285, lon: 105.8542 },
  danang: { name: 'Đà Nẵng', lat: 16.0544, lon: 108.2022 },
  cantho: { name: 'Cần Thơ', lat: 10.0452, lon: 105.7469 },
  dalat: { name: 'Đà Lạt', lat: 11.9404, lon: 108.4583 },
};

async function startServer() {
  const app = express();
  app.use(express.json({ limit: '5mb' }));

  // Live weather proxy (Open-Meteo, matching weather.cpp)
  app.get('/api/weather', async (req, res) => {
    try {
      const cityKey = typeof req.query.city === 'string' ? req.query.city.toLowerCase() : '';
      let lat = Number(req.query.lat);
      let lon = Number(req.query.lon);
      let place = typeof req.query.place === 'string' ? req.query.place : '';

      if (cityKey && PRESET_CITIES[cityKey]) {
        lat = PRESET_CITIES[cityKey].lat;
        lon = PRESET_CITIES[cityKey].lon;
        place = PRESET_CITIES[cityKey].name;
      } else if (!Number.isFinite(lat) || !Number.isFinite(lon)) {
        lat = PRESET_CITIES.hcm.lat;
        lon = PRESET_CITIES.hcm.lon;
        place = PRESET_CITIES.hcm.name;
      }

      if (!place && typeof req.query.q === 'string' && req.query.q.trim()) {
        const geoUrl = `https://geocoding-api.open-meteo.com/v1/search?name=${encodeURIComponent(
          req.query.q.trim()
        )}&count=1&language=vi&format=json`;
        const geoResp = await fetch(geoUrl);
        if (geoResp.ok) {
          const geoData = (await geoResp.json()) as {
            results?: Array<{ name: string; latitude: number; longitude: number }>;
          };
          if (geoData.results && geoData.results.length > 0) {
            lat = geoData.results[0].latitude;
            lon = geoData.results[0].longitude;
            place = geoData.results[0].name;
          }
        }
      }

      const url = `https://api.open-meteo.com/v1/forecast?latitude=${lat.toFixed(4)}&longitude=${lon.toFixed(
        4
      )}&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,is_day&daily=weather_code,temperature_2m_max&timezone=auto&forecast_days=5`;

      const upstream = await fetch(url);
      if (!upstream.ok) {
        return res.status(502).json({ error: 'Weather service unavailable' });
      }
      const data = (await upstream.json()) as {
        current?: {
          temperature_2m: number;
          relative_humidity_2m: number;
          weather_code: number;
          wind_speed_10m: number;
          is_day: number;
        };
        daily?: {
          time: string[];
          weather_code: number[];
          temperature_2m_max: number[];
        };
      };

      const cur = data.current;
      const daily = data.daily;
      if (!cur || !daily) {
        return res.status(502).json({ error: 'Invalid weather response' });
      }

      const forecast = [];
      for (let i = 1; i <= 4 && i < daily.time.length; i++) {
        forecast.push({
          date: daily.time[i],
          wcode: daily.weather_code[i] ?? 0,
          tempMax: daily.temperature_2m_max[i] ?? 0,
        });
      }

      res.json({
        place: place || `${lat.toFixed(2)}, ${lon.toFixed(2)}`,
        lat,
        lon,
        temp: cur.temperature_2m,
        hum: cur.relative_humidity_2m,
        wind: cur.wind_speed_10m,
        wcode: cur.weather_code,
        isDay: cur.is_day === 1,
        forecast,
      });
    } catch (err) {
      console.error('Weather fetch error:', err);
      res.status(500).json({ error: 'Failed to load weather' });
    }
  });

  // Radio Browser search proxy (matching web_server.cpp)
  app.get('/api/radio/search', async (req, res) => {
    try {
      const q = typeof req.query.q === 'string' ? req.query.q.trim() : '';
      const cc = typeof req.query.cc === 'string' ? req.query.cc.trim() : '';
      const params = new URLSearchParams({
        limit: '15',
        hidebroken: 'true',
        codec: 'MP3',
        order: 'clickcount',
        reverse: 'true',
      });
      if (q) params.set('name', q);
      if (cc) params.set('countrycode', cc);

      const resp = await fetch(`https://de1.api.radio-browser.info/json/stations/search?${params.toString()}`, {
        headers: { 'User-Agent': 'ESP32SmartDisplayWeb/1.0' },
      });
      if (!resp.ok) {
        return res.status(502).json({ error: 'Radio directory unavailable' });
      }
      const list = (await resp.json()) as Array<{
        name?: string;
        url_resolved?: string;
        url?: string;
        bitrate?: number;
        countrycode?: string;
      }>;
      const stations = list
        .filter((s) => (s.url_resolved || s.url) && s.name)
        .slice(0, 12)
        .map((s) => ({
          name: (s.name || '').trim().slice(0, 36),
          url: s.url_resolved || s.url || '',
          bitrate: s.bitrate || 0,
          country: s.countrycode || '',
        }));
      res.json({ stations });
    } catch (err) {
      console.error('Radio search error:', err);
      res.status(500).json({ error: 'Radio search failed' });
    }
  });

  // Virtual Device Web Portal APIs
  app.get('/api/device/state', (_req, res) => {
    res.json(deviceState);
  });

  app.post('/api/device/boot', (req, res) => {
    const { bootTitle, bootTag, bootLogoDataUrl } = req.body || {};
    if (typeof bootTitle === 'string') deviceState.bootTitle = bootTitle.slice(0, 20) || 'SMART DISPLAY';
    if (typeof bootTag === 'string') deviceState.bootTag = bootTag.slice(0, 36);
    if (bootLogoDataUrl === null || typeof bootLogoDataUrl === 'string') {
      deviceState.bootLogoDataUrl = bootLogoDataUrl;
    }
    res.json({ ok: true, bootTitle: deviceState.bootTitle, bootTag: deviceState.bootTag, bootLogoDataUrl: deviceState.bootLogoDataUrl });
  });

  app.post('/api/device/wallpaper', (req, res) => {
    const { dataUrl } = req.body || {};
    if (typeof dataUrl !== 'string' || !dataUrl.startsWith('data:image/')) {
      return res.status(400).json({ error: 'Invalid image payload' });
    }
    deviceState.wallpaperDataUrl = dataUrl;
    res.json({ ok: true, wallpaperDataUrl: deviceState.wallpaperDataUrl });
  });

  app.delete('/api/device/wallpaper', (_req, res) => {
    deviceState.wallpaperDataUrl = null;
    res.json({ ok: true });
  });

  app.post('/api/device/radios', (req, res) => {
    const { name, url } = req.body || {};
    if (typeof name !== 'string' || typeof url !== 'string' || !name.trim() || !url.trim()) {
      return res.status(400).json({ error: 'Name and URL required' });
    }
    if (deviceState.radios.length >= 40) {
      return res.status(400).json({ error: 'Maximum 40 stations' });
    }
    deviceState.radios.push({ name: name.trim().slice(0, 36), url: url.trim() });
    res.json({ ok: true, radios: deviceState.radios });
  });

  app.delete('/api/device/radios/:idx', (req, res) => {
    const idx = Number(req.params.idx);
    if (!Number.isInteger(idx) || idx < 0 || idx >= deviceState.radios.length) {
      return res.status(404).json({ error: 'Not found' });
    }
    deviceState.radios.splice(idx, 1);
    res.json({ ok: true, radios: deviceState.radios });
  });

  app.post('/api/device/files', (req, res) => {
    const { name, size, type } = req.body || {};
    if (typeof name !== 'string' || !name.trim()) {
      return res.status(400).json({ error: 'File name required' });
    }
    const clean = path.basename(name.trim());
    const now = new Date();
    const stamp = `${now.getFullYear()}-${String(now.getMonth() + 1).padStart(2, '0')}-${String(now.getDate()).padStart(2, '0')} ${String(now.getHours()).padStart(2, '0')}:${String(now.getMinutes()).padStart(2, '0')}`;
    const existingIdx = deviceState.files.findIndex((f) => f.name === clean);
    const entry: VirtualFile = {
      name: clean,
      size: Number(size) || 1024,
      type: type === 'image' || type === 'audio' || type === 'ir' ? type : 'log',
      uploadedAt: stamp,
    };
    if (existingIdx >= 0) deviceState.files[existingIdx] = entry;
    else deviceState.files.unshift(entry);
    res.json({ ok: true, files: deviceState.files });
  });

  app.delete('/api/device/files/:name', (req, res) => {
    const target = req.params.name;
    deviceState.files = deviceState.files.filter((f) => f.name !== target);
    res.json({ ok: true, files: deviceState.files });
  });

  if (process.env.NODE_ENV === 'production') {
    const distPath = path.join(__dirname, 'dist');
    app.use(express.static(distPath));
    app.get('*', (_req, res) => {
      res.sendFile(path.join(distPath, 'index.html'));
    });
  } else {
    const vite = await createViteServer({
      server: { middlewareMode: true },
      appType: 'spa',
    });
    app.use(vite.middlewares);
  }

  const PORT = Number(process.env.PORT) || 3000;
  app.listen(PORT, '0.0.0.0', () => {
    console.log(`ESP32 Smart Display Web server listening on http://0.0.0.0:${PORT}`);
  });
}

startServer();
