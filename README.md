# DirectVideo

Aplikasi Windows native (**C11**, **Win32 API** + **Media Foundation**) yang berjalan di background, mendeteksi proses game/program target, lalu memutar video secara *fullscreen* sekali per sesi *boot* sambil mengunci input keyboard dan mouse hingga video selesai.

---

## Daftar Isi

1. [Instalasi Dependensi (`w64devkit`)](#1-instalasi-dependensi-w64devkit)
2. [Konfigurasi](#2-konfigurasi)
3. [Build & Clean](#3-build--clean)
4. [Penggunaan](#4-penggunaan)
5. [Uninstall](#5-uninstall)
6. [Lisensi](#6-lisensi)
7. [Author](#author)

---

## 1. Instalasi Dependensi (`w64devkit`)

Jalankan perintah berikut di **PowerShell** untuk mengunduh dan mengekstrak `w64devkit` (x64) ke `C:\w64devkit`:

```powershell
# 1. Ambil URL rilis terbaru w64devkit (x64)
$url = (Invoke-RestMethod "https://api.github.com/repos/skeeto/w64devkit/releases/latest").assets |
       Where-Object { $_.name -match "^w64devkit-x64-.*\.7z\.exe$" } |
       Select-Object -First 1 -ExpandProperty browser_download_url

# 2. Download ke folder Downloads
$file = "$env:USERPROFILE\Downloads\w64devkit-x64.7z.exe"
curl.exe -L --fail -o $file $url

# 3. Ekstrak ke C:\ (hasilnya menjadi C:\w64devkit)
& $file -o"C:\" -y
```

---

## 2. Konfigurasi

### A. Menambah / Mengubah Program Target

1. Cek nama proses `.exe` program di **Task Manager** → tab **Details** → kolom **Name** (cukup nama file-nya saja, **tanpa path lengkap**).
2. Buka [src/main.c](src/main.c), lalu ubah `TARGET_PROCESSES_PRIMARY`:

```c
#define TARGET_PROCESSES_PRIMARY \
    L"RobloxPlayerBeta.exe",     \
    L"steam.exe",                \
    L"VALORANT.EXE",             \
    L"Windows10Universal.exe"
```

- Pencocokan nama proses tidak sensitif terhadap huruf besar/kecil (*case-insensitive*).
- Pastikan setiap baris diakhiri koma `,` dan backslash `\` kecuali baris terakhir.
- Untuk ikut memantau `RobloxStudioBeta.exe`, ubah `ENABLE_STUDIO_TARGET` menjadi `1` di [src/main.c](src/main.c).

### B. Mengganti Video (Opsional)

Ganti file [res/video.mp4](res/video.mp4) dengan video berformat **MP4 (H.264 + AAC)** milik Anda menggunakan nama file yang sama (`video.mp4`).

### C. Mengganti Nama `.exe`, Metadata Properties, & Icon

#### 1. Nama file `.exe`

Buka [Makefile](Makefile), lalu ubah nilai `TARGET` (saat ini `directvideo.exe`):

```makefile
TARGET   := directvideo.exe
```

#### 2. Keterangan di Properties (tab *Details*)

Buka [res/app.rc](res/app.rc), lalu sesuaikan nilai di bagian `VS_VERSION_INFO`:

```rc
VALUE "CompanyName",      "Nama Perusahaan Anda\0"
VALUE "FileDescription",  "Deskripsi aplikasi Anda\0"
VALUE "FileVersion",      "1.0.0.0\0"
VALUE "InternalName",     "NamaBaru\0"
VALUE "OriginalFilename", "NamaBaru.exe\0"
VALUE "ProductName",      "Nama Produk Anda\0"
VALUE "ProductVersion",   "1.0.0.0\0"
```

> **Catatan:** Jangan menghapus `\0` di akhir setiap string. Setelah diubah, lakukan build ulang.

#### 3. Icon `.exe`

1. Siapkan file icon berformat **`.ico`** dan letakkan di folder `res/` (misalnya `res/app.ico`).
2. Ubah baris icon di [res/app.rc](res/app.rc) (di bawah `#include <windows.h>`):
   ```rc
   IDI_ICON1 ICON "app.ico"
   ```
3. Build ulang proyek; kode C tidak perlu diubah.

---

## 3. Build & Clean

Jalankan perintah berikut di **PowerShell** dari dalam folder root proyek:

```powershell
# Build versi release (teroptimasi & stripped)
C:\w64devkit\bin\make.exe release CC=C:\w64devkit\bin\gcc.exe WINDRES=C:\w64devkit\bin\windres.exe
```

Untuk menghapus file hasil build (`.o` dan `.exe`):

```powershell
C:\w64devkit\bin\make.exe clean
```

---

## 4. Penggunaan

- **Menjalankan aplikasi:** jalankan file `.exe` hasil build (`.\directvideo.exe` atau sesuai `TARGET` di [Makefile](Makefile)). Aplikasi otomatis mendaftarkan diri ke startup Windows pada `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` dengan nama value `DirectVideo`.
- **Reset trigger pada sesi boot yang sama (untuk testing):** hapus file penanda sesi di `%LOCALAPPDATA%\DirectVideo\last_session.dat`.

---

## 5. Uninstall

### Otomatis

Jalankan [uninstall.bat](uninstall.bat) (melalui *double-click* atau terminal). Script ini akan menghentikan proses yang berjalan, menghapus entri startup Registry, menghapus data sesi, membersihkan file sementara `%TEMP%\wdv_playback_*.mp4`, serta menghapus file `.exe`.

> **Catatan:** Pastikan variabel `APP_NAME`, `EXE_NAME`, dan `DATA_DIR` di [uninstall.bat](uninstall.bat) sesuai dengan nama `.exe` yang Anda build di [Makefile](Makefile).

### Manual (PowerShell)

Sesuaikan `directvideo.exe` dengan nama file `.exe` hasil build Anda:

```powershell
# 1. Hapus entri auto-start (Run & StartupApproved\Run), data sesi, dan file sementara
.\directvideo.exe --uninstall

# 2. Hentikan proses yang sedang berjalan di background (jika ada)
taskkill /IM directvideo.exe /F

# 3. Pastikan entri Registry & folder data sesi benar-benar terhapus
Remove-ItemProperty -Path "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run" -Name "DirectVideo" -ErrorAction SilentlyContinue
Remove-ItemProperty -Path "HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run" -Name "DirectVideo" -ErrorAction SilentlyContinue
Remove-Item "$env:LOCALAPPDATA\DirectVideo" -Recurse -Force -ErrorAction SilentlyContinue

# 4. Hapus sisa file sementara & file exe
Remove-Item "$env:TEMP\wdv_playback_*.mp4" -Force -ErrorAction SilentlyContinue
Remove-Item ".\directvideo.exe" -Force -ErrorAction SilentlyContinue
```

---

## 6. Lisensi

Proyek ini dilisensikan di bawah **GNU General Public License v3.0 (GPL-3.0)** — lihat file [LICENSE](LICENSE) untuk detail lengkap.

---

<h2 align="center">Author</h2>

<div align="center">
  <table align="center">
    <tr>
      <td align="center">
        <a href="https://github.com/flovys">
          <img src="https://github.com/flovys.png?size=200" width="100" alt="flovys" /><br />
          <img src="https://img.shields.io/badge/flovys-2D333B?style=for-the-badge&logo=github&logoColor=white" alt="flovys" />
        </a>
      </td>
      <td align="center">
        <a href="https://github.com/rarkd">
          <img src="https://github.com/rarkd.png?size=200" width="100" alt="rarkd" /><br />
          <img src="https://img.shields.io/badge/rarkd-2D333B?style=for-the-badge&logo=github&logoColor=white" alt="rarkd" />
        </a>
      </td>
    </tr>
  </table>
</div>
