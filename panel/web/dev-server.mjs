// Local preview of the ESP32 page: serves web/dist/index.html and forwards /api/* to the ESP32.
// usage: node web/dev-server.mjs [esp32-ip] [port]
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const esp = process.argv[2] || '192.168.4.1';
const port = Number(process.argv[3] || 8766);

http
  .createServer((req, res) => {
    if (req.url.startsWith('/api/')) {
      const p = http.request({ host: esp, port: 80, path: req.url, method: req.method, headers: { ...req.headers, host: esp } }, r => {
        res.writeHead(r.statusCode, r.headers);
        r.pipe(res);
      });
      p.on('error', e => {
        res.writeHead(502);
        res.end(String(e));
      });
      req.pipe(p);
      return;
    }
    res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-cache' });
    res.end(fs.readFileSync(path.join(here, 'dist', 'index.html')));
  })
  .listen(port, () => console.log(`preview on http://localhost:${port} (API from ${esp})`));
