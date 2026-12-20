# noir license server + store

Backend lisensi serial key **dan toko** untuk client noir — **Next.js 16 (App Router) + PostgreSQL** (NeonDB via driver `pg`, connection pooling bawaan).

- `/` → **landing penjualan**: price list, trial gratis, tombol download mod
- `/admin` → dashboard admin (key, order, harga, setting)
- `POST /api/v1/validate` dan semua endpoint admin **sama persis** dengan versi Express sebelumnya, jadi client C++ tidak perlu diubah.

## Requirement

- **Node.js >= 22** (script CLI memakai `--env-file-if-exists`). Untuk production disarankan Node 24+.
- npm.
- Database PostgreSQL (NeonDB atau lain) — isi `DATABASE_URL` di `.env`. Schema dibuat & di-seed otomatis saat pertama kali query dijalankan, jadi tidak perlu migrasi manual.

## Setup

```powershell
cd server
npm install
Copy-Item .env.example .env
# edit .env, minimal ganti ADMIN_TOKEN jadi string random yang panjang
npm run build
npm start
```

Mode development (hot reload): `npm run dev`

Cek hidup:

```powershell
curl.exe http://127.0.0.1:3000/health
# {"success":true,"status":"ok","uptime":1,"admin_enabled":true,"rate_limit":true,"payment_provider":"mock"}
```

## Environment (`.env`)

| Variable | Default | Keterangan |
|---|---|---|
| `PORT` | `3000` | Port HTTP (dibaca Next.js dari environment) |
| `ADMIN_TOKEN` | _(kosong)_ | Token untuk `/api/v1/admin/*` dan dashboard. Kosong = admin **dimatikan** (503) |
| `DATABASE_URL` | _(wajib)_ | Connection string PostgreSQL (NeonDB). Pakai endpoint **pooler** untuk production |
| `KEY_PREFIX` | `NOIR` | Prefix key yang digenerate, mis. `NOIR-7K3M-Q9XZ` |
| `CORS_ORIGIN` | _(kosong)_ | Isi `*` atau daftar origin dipisah koma hanya jika ada dashboard web di origin lain |
| `RATE_LIMIT_MAX` | `0` | Batas request `/api/v1/validate`, `/api/trial`, `/api/checkout`, `/api/mock-pay`, `/api/orders/sync`, `/api/orders/cancel` per IP per window. `0` = mati (`.env.example`: `30`) |
| `RATE_LIMIT_WINDOW_MS` | `60000` | Panjang window rate limit |
| `TRUST_PROXY` | `0` | Set `1` **hanya** di belakang Nginx/Caddy yang mengeset `X-Forwarded-For`, atau di **Vercel** (Vercel menimpa header itu dengan IP asli client, jadi aman). Wajib agar trial-satu-per-IP melihat IP asli visitor |
| `PREMKU_API_KEY` | _(kosong)_ | API Key dari Profil Premku untuk membuat deposit QRIS via `https://premku.com/api/pay`. Kosong = fallback ke **QRIS mock** (dev/smoke test). Jangan commit key ini |
| `PREMKU_SYNC_MIN_INTERVAL_MS` | `5000` | Jeda minimum antar cek status (`/api/pay_status`) ke Premku untuk order yang sama. Request polling yang berdekatan/bersamaan (reload, banyak tab) dilayani dari state lokal, dan pengecekan yang benar-benar paralel digabung jadi satu request ke gateway. `0` = mati |

Bind host mengikuti Next.js (`0.0.0.0`). Untuk bind ke interface tertentu: `npx next start -H 127.0.0.1`.

## Deploy ke Vercel

Konfigurasi sudah siap di `vercel.json` + `.vercelignore`:

```json
{
  "$schema": "https://openapi.vercel.sh/vercel.json",
  "framework": "nextjs",
  "installCommand": "npm ci",
  "buildCommand": "npm run build",
  "regions": ["sin1"]
}
```

- Region `sin1` (Singapore) dipilih karena NeonDB ada di `ap-southeast-1` — query jadi < 5 ms.
- `npm ci` + `npm run build` = build deterministik dari `package-lock.json`.

### Langkah (GitHub → Vercel)

1. Push repo ke GitHub. `.gitignore` di root mengecualikan artefak build Visual Studio (`.vs/`, `build/`, `dist/`, `*.vcxproj.user`), sedangkan `server/.gitignore` mengecualikan `server/node_modules`, `server/.next`, `server/.env`, `server/data/`, screenshot `admin-check`, dan **`server/public/download/*.zip`** (zip 144 MB melebihi limit GitHub 100 MB maupun upload Vercel 100 MB).
2. Di Vercel: **Add New Project** → import repo → set **Root Directory = `server`** (framework Next.js terdeteksi otomatis).
3. Isi **Environment Variables** (variabel di `.env` lokal **tidak** ikut ter-deploy):

   | Variable | Nilai | Keterangan |
   |---|---|---|
   | `DATABASE_URL` | _(wajib)_ | Connection string Neon (pooler) |
   | `ADMIN_TOKEN` | _(wajib)_ | Token admin; kosong = dashboard mati |
   | `TRUST_PROXY` | `1` | Wajib di Vercel agar trial 1x per IP akurat |
   | `RATE_LIMIT_MAX` | `30` | Lihat catatan di bawah |
   | `RATE_LIMIT_WINDOW_MS` | `60000` | |
   | `KEY_PREFIX` | `NOIR` | |
   | `CORS_ORIGIN` | _(opsional)_ | Cukup jika memang ada front-end lintas origin |
   | `PREMKU_API_KEY` | _(opsional)_ | API Key Premku; kosong = QRIS mock. Jika IP Whitelist Premku diaktifkan, daftarkan IP server/egress Vercel |

4. **Deploy**. Build jalan `npm run build`, lalu `next start`-nya Vercel.

### Catatan penting

- **File mod di-host sendiri.** `public/download/noir.zip` (144 MB) tidak ikut deploy. Upload zip ke server/CDN Anda, lalu di admin → **Settings** isi *File download* dengan **URL absolut** (`https://…/noir.zip`). `GET /api/download` akan redirect langsung ke URL itu (label tombol otomatis memakai nama file dari URL, dan ukuran file tidak ditampilkan karena ada di host lain).
- **`public/offsets.json` tetap ikut deploy** — client C++ mengambil `https://noir.wtf/offsets.json`, jadi arahkan domain itu ke deployment Vercel ini.
- **Rate limit in-memory per instance.** Di serverless tiap function instance punya limiter sendiri, jadi `RATE_LIMIT_MAX` hanya pengaman lunak. Untuk proteksi ketat pasang juga limit di Vercel Firewall / WAF.
- **`pg` di-external-kan** (`serverExternalPackages: ['pg']` di `next.config.mjs`) supaya tidak ikut di-bundle — tetap jalan di Vercel.
- CLI (`keygen`, `test`, `admin-check`) tidak jalan di Vercel; jalankan lokal dengan `node --env-file-if-exists=.env …`.

## Toko (`/`)

1. **Price list** — dibaca dari tabel `plans` (seed: 1 Hari / 1 Minggu / 1 Bulan). Harga placeholder; ubah di admin → tab **Plans**.
2. **Trial** — tombol "Ambil trial" mengirim `POST /api/trial`. Server menerbitkan **1 key per IP**, berlaku sesuai setting `trial_hours` (default 1 jam). IP kedua kali → `409 trial_used`.
3. **Beli** — tombol paket → `POST /api/checkout` → order `pending` → halaman `/pay?order=...`. Jika `PREMKU_API_KEY` diisi, server membuat **deposit QRIS** lewat API Premku (`POST https://premku.com/api/pay`) dan menyimpan invoice + gambar QR + `total_bayar` (harga paket + kode unik). Halaman menampilkan QRIS dan nominal yang harus dibayar tepat; status dicek otomatis tiap 5 detik lewat `POST /api/orders/sync` (server memanggil `/api/pay_status`), atau manual lewat tombol "Cek status pembayaran". Setelah terkonfirmasi `paid`, **key terbit otomatis**. Tanpa `PREMKU_API_KEY`, checkout memakai **QRIS (mock)** lama dengan tombol "Saya sudah bayar" (`POST /api/mock-pay`).
4. **Download** — `/download` meminta key; `GET /api/download?key=...` mengecek key ada, tidak banned, tidak expired, lalu redirect ke file di `public/download/`.

### Pembayaran via Premku (API Deposit)

1. Buka [premku.com](https://premku.com) → **Profil Pengguna** → salin **API Key**, lalu isi di `.env`:
   ```dotenv
   PREMKU_API_KEY=your_api_key
   ```
   Jika **IP Whitelist** diaktifkan di profil Premku, daftarkan IP publik server (atau IP egress Vercel).
2. Endpoint Premku yang dipakai (semua request dari server, API key tidak pernah dikirim ke browser):
   - `POST /api/pay` → buat deposit, balik `invoice`, `kode_unik`, `total_bayar`, `qr_image`, `qr_raw`.
   - `POST /api/pay_status` → cek status deposit saat `POST /api/orders/sync` atau halaman `/pay` dibuka.
   - `POST /api/cancel_pay` → batalkan deposit pending saat admin menekan **Cancel** di tab Orders. Jika gateway menolak karena sudah dibayar, order disinkronkan menjadi `paid` dan key diterbitkan; jika sudah expired, order jadi `expired`.
3. `GET /health` menampilkan `"payment_provider":"premku"` saat gateway aktif, atau `"mock"` saat `PREMKU_API_KEY` kosong.
4. Order Premku **tidak** di-expire oleh timer lokal 15 menit; status `expired`/`canceled` mengikuti gateway. Webhook deposit tidak didokumentasikan Premku, jadi sinkronisasi terjadi selama halaman pembayaran terbuka (polling 5 detik) atau saat admin membatalkan/membuka ulang pembayaran. Untuk mencegah penumpukan request ke Premku saat reload/multi-tab: pengecekan status per order di-dedupe (single-flight) dan di-throttle minimal `PREMKU_SYNC_MIN_INTERVAL_MS` (default 5 detik, juga diklaim lewat kolom `premku_synced_at` agar berlaku lintas instance), serta polling di browser berhenti saat tab tidak aktif.

> Tanpa `PREMKU_API_KEY`, pembayaran memakai **QRIS mock** (khusus development/smoke test). Jangan dipakai jualan nyata.

### File mod

Taruh file di `public/download/` dan samakan namanya dengan setting **download_file** (default `noir.zip`). Tombol Download memvalidasi key dulu, tetapi file itu sendiri ada di `public/`, jadi siapa pun yang tahu URL file bisa mengunduhnya. Kalau perlu ditutup total, pindahkan file ke folder di luar `public/` dan kirim via route handler.

**download_file juga menerima URL absolut** (`https://…/noir.zip`) untuk file yang di-host di tempat lain — dipakai di Vercel karena zip mod terlalu besar untuk ikut ter-deploy. Kalau nilainya URL, `GET /api/download` langsung redirect ke URL tersebut dan dialog download tidak menampilkan ukuran file.

## Dashboard admin (`/admin`)

Buka di browser, paste `ADMIN_TOKEN`, klik **Connect** (token disimpan di `sessionStorage`).

| Tab | Isi |
|---|---|
| **Keys** | Generate batch, cari (key/hwid/note), revoke/unrevoke, reset HWID, edit note & expiry, delete |
| **Orders** | Semua order store: plan, total, status, key, metode (Premku · QRIS / QRIS mock), invoice + nominal bayar, waktu. Filter status; cancel order `pending` (Premku: cek/cancel deposit di gateway) |
| **Plans** | Ubah nama, harga, durasi (hari), aktif/nonaktif. Perubahan langsung ke landing |
| **Settings** | Durasi trial (jam), nama file download, nama toko, tagline |

## Generate key lewat CLI

Script keygen menulis langsung ke DB yang sama:

```powershell
npm run keygen                                   # 1 key, tanpa expiry
npm run keygen -- --count 10                     # 10 key
npm run keygen -- --count 5 --days 30            # 5 key, expiry 30 hari
npm run keygen -- --count 3 --note "wave 1"      # dengan catatan
npm run keygen -- --json                         # output JSON
npm run keygen -- --list 20                      # lihat 20 key terbaru
```

## Endpoint

### Publik (dipakai client)

`POST /api/v1/validate` — body `{ "key": "NOIR-7K3M-Q9XZ", "hwid": "a1b2c3d4..." }`

1. Key dinormalisasi (uppercase, spasi dibuang) — sama seperti `normalize_key()` di client.
2. Format, banned, dan expiry dicek.
3. Key yang belum dipakai di-bind ke HWID. Satu PC hanya boleh memakai satu key.
4. HWID lain → `403 hwid_mismatch`.

Respons sukses:

```json
{
  "success": true,
  "message": "OK",
  "data": {
    "key": "NOIR-7K3M-Q9XZ",
    "hwid": "a1b2c3d4...",
    "expires_at": null,
    "first_used_at": "2026-12-13T10:00:00.000Z",
    "last_seen_at": "2026-12-13T10:00:00.000Z"
  }
}
```

Respons gagal:

| HTTP | `code` | Arti |
|---|---|---|
| 400 | `bad_request` | `key` / `hwid` tidak dikirim |
| 400 | `bad_hwid` | HWID tidak valid (8–128 char `[A-Za-z0-9_-]`) |
| 400 | `invalid_json` | Body bukan JSON valid |
| 413 | `body_too_large` | Body > 16 KB |
| 200 | `invalid_key` | Key tidak ada / format salah |
| 403 | `banned` | Key di-revoke |
| 403 | `expired` | Key kedaluwarsa |
| 403 | `hwid_mismatch` | Key terikat ke PC lain / PC sudah terikat key lain |
| 429 | `rate_limited` | Terlalu banyak request (`Retry-After`) |

> `invalid_key` sengaja balik `200` dengan `success:false` supaya client mudah membedakan "key salah" dari error server.

### Toko (publik)

| Method | Path | Fungsi |
|---|---|---|
| `POST` | `/api/trial` | Terbitkan key trial 1x per IP (`409 trial_used` jika sudah) |
| `POST` | `/api/checkout` | `{ plan_id }` → buat order `pending` (+ deposit QRIS Premku jika gateway aktif) |
| `GET` | `/api/mock-pay?order_id=` | Baca order + key (jika sudah paid) |
| `POST` | `/api/orders/sync` | `{ order_id }` → cek status deposit Premku via `/api/pay_status`; jika paid, key terbit (idempoten, rate-limited) |
| `POST` | `/api/orders/cancel` | `{ order_id }` → batalkan order pending dari tombol X pembeli (Premku: `cancel_pay`; jika sudah dibayar → sinkron `paid` + key) |
| `POST` | `/api/mock-pay` | `{ order_id }` → simulasi pembayaran mock (hanya saat gateway Premku nonaktif; `403 mock_pay_disabled` jika aktif) |
| `GET` | `/api/download?key=` | Validasi key lalu `302` ke file mod |

Status order: `pending` → `paid` / `expired` / `canceled` (oleh admin atau gateway). Order mock expired otomatis setelah 15 menit; order Premku mengikuti status gateway. Order menyimpan `payment_provider` (`premku` atau `mock`), `payment_total`, `premku_invoice`, dan `qr_image`.

### Admin (butuh token)

Kirim `x-admin-token: <ADMIN_TOKEN>` **atau** `Authorization: Bearer <ADMIN_TOKEN>`.

| Method | Path | Fungsi |
|---|---|---|
| `GET` | `/api/v1/admin/keys?q=&limit=&offset=` | List / cari key |
| `POST` | `/api/v1/admin/keys` | Generate batch: `{ count, duration_days?, note? }` |
| `GET` | `/api/v1/admin/keys/:key` | Detail satu key |
| `PATCH` | `/api/v1/admin/keys/:key` | Update `{ note?, duration_days?, banned? }` |
| `POST` | `/api/v1/admin/keys/:key/revoke` | Ban key |
| `POST` | `/api/v1/admin/keys/:key/unrevoke` | Unban key |
| `POST` | `/api/v1/admin/keys/:key/reset-hwid` | Lepas binding HWID |
| `DELETE` | `/api/v1/admin/keys/:key` | Hapus key permanen |
| `GET` | `/api/v1/admin/orders?status=&limit=&offset=` | List order |
| `GET` | `/api/v1/admin/orders/:id` | Detail order |
| `DELETE` | `/api/v1/admin/orders/:id` | Cancel order `pending` (Premku: panggil `cancel_pay`; jika sudah dibayar → sinkron `paid` + key terbit) |
| `GET` | `/api/v1/admin/plans` | List plan |
| `PATCH` | `/api/v1/admin/plans/:id` | `{ name?, price_idr?, duration_days?, active?, sort? }` |
| `GET` | `/api/v1/admin/settings` | Baca setting toko |
| `PATCH` | `/api/v1/admin/settings` | `{ trial_hours?, download_file?, store_name?, store_tagline? }` |

### Lain

- `GET /health` → status server + `payment_provider` (`premku` atau `mock`).
- Path lain → `404` JSON `{ "code": "not_found" }`.

## Test

```powershell
npm run build
npm test
```

Test menjalankan build produksi di port random dengan DB sementara, lalu menguji health, auth admin, generate, validate (bind, lowercase, mismatch, banned, expired), revoke/unrevoke, reset-hwid, patch, delete, landing, trial (sekali per IP), checkout → mock-pay → key, cancel order, plans, settings, download (valid/invalid key), 404 JSON, JSON rusak, dan halaman admin. Setelah itu test menyalakan fake gateway Premku di port lokal dan server kedua dengan `PREMKU_API_KEY` + `PREMKU_API_BASE_URL` di-override untuk menguji deposit QRIS, `mock-pay` ditolak 403, sync pending → paid + key idempoten, sync expired, cancel pending via `cancel_pay`, cancel order yang ternyata sudah dibayar, dan error gateway. Server mode mock memakai `PREMKU_API_KEY: ''` agar `.env` Premku tidak mengganggu test.

> **Peringatan:** `npm test` menghapus semua baris `orders`, `trials`, dan key berawalan `NOIR-` di `DATABASE_URL` (sebelum dan sesudah test). Jalankan hanya dengan database khusus test, atau arahkan `DATABASE_URL` ke schema sementara.

## Struktur

```
server/
  .env.example            contoh konfigurasi
  next.config.mjs         config Next.js (serverExternalPackages)
  public/download/        file mod (noir.zip) + README.txt
  src/
    app/
      layout.js, globals.css, not-found.js
      page.js               landing toko (server component)
      pay/page.js           halaman bayar QRIS (Premku / mock) + key
      download/page.js      form key → download
      admin/page.js         dashboard (tab Keys/Orders/Plans/Settings)
      health/route.js
      api/trial/route.js
      api/checkout/route.js
      api/mock-pay/route.js
      api/orders/sync/route.js
      api/download/route.js
      api/v1/validate/route.js
      api/v1/admin/keys/…   (route, [key], revoke, unrevoke, reset-hwid)
      api/v1/admin/orders/… (route, [id])
      api/v1/admin/plans/…  (route, [id])
      api/v1/admin/settings/route.js
      (fallback)/[...rest]/route.js   404 JSON untuk path lain
    components/
      admin/                TokenGate, GenerateCard, KeysTable, KeyRow, Pager, EditDialog, OrdersTable, PlansPanel, SettingsPanel
      store/                StoreProvider, PremkuQr, StoreParts, StoreHeader, Modal
    lib/
      config.js             baca env
      db.js                 koneksi PostgreSQL (pg Pool) + schema + seed plans
      keys.js               normalisasi / format / generate key
      key-repo.js           query key
      admin-api.js          logika CRUD admin
      admin-route.js        wrapper route admin
      admin-auth.js         verifikasi ADMIN_TOKEN
      admin-client.js       fetch helper dashboard
      http.js               json(), error, CORS, body limit
      rate-limit.js         limiter in-memory per IP
      plans.js              CRUD price list
      premku.js             API deposit Premku (pay, pay_status, cancel_pay)
      orders.js             order + Premku/mock QRIS + pembayaran
      trials.js             trial per IP + deteksi IP client
      settings.js           setting toko
      download.js           validasi key untuk download
      format.js             helper rupiah / tanggal / countdown
  scripts/keygen.js         CLI generator
  test/smoke.mjs            end-to-end test
```

Tabel di NeonDB: `keys` (+ `source`, `order_id`, `trial_ip`), `plans`, `orders`, `trials`, `settings`.

## Integrasi ke client C++ (nanti)

Di `src/render/login.h` ganti isi `validate_serial()` supaya POST ke `/api/v1/validate` dengan body `{ key, hwid }`. Client sudah punya `s_hwid` (SHA-256 MachineGuid) dan memakai WinHTTP di `src/Offsets/OffsetLoader.hpp`.

- **Fail-closed**: kalau request timeout / server tidak terjangkau, anggap **gagal**.
- Simpan `key.dat` hanya untuk auto-fill, bukan bypass validasi.
- Pakai HTTPS di production (reverse proxy Nginx/Caddy), jangan expose port 3000 langsung.
- Set `TRUST_PROXY=1` bila di belakang proxy agar trial per IP akurat.

## Keamanan & catatan produksi

- `ADMIN_TOKEN` wajib panjang & random. Tanpa itu endpoint admin mati.
- Aktifkan `RATE_LIMIT_MAX` di production dan/atau di reverse proxy. Limiter in-memory per proses — dengan banyak instance, pasang limit di proxy juga.
- QRIS mock hanya fallback development/smoke test; untuk jualan nyata isi `PREMKU_API_KEY` dan pastikan `GET /health` menampilkan `"payment_provider":"premku"`. Jangan hardcode/commit API key ke repo.
- Jika memakai IP Whitelist Premku, daftarkan IP publik server; tanpa itu request gateway akan ditolak.
- Backup database PostgreSQL ( NeonDB: snapshot / point-in-time restore ) secara berkala.
