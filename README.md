# WatchDogVideo

Aplikasi Windows native (C11, Win32 API + Media Foundation) yang berjalan diam-diam di background, mendeteksi proses game/program target, lalu memutar video fullscreen sekali per sesi boot sambil mengunci input keyboard dan mouse hingga video selesai.

---

## 1. Install Dependensi (MinGW-w64 / `w64devkit`)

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

## 2. Menambah / Mengubah Program Target

1. Cek nama proses `.exe` program di **Task Manager** → tab **Details** → kolom **Name** (cukup nama file-nya saja, **tanpa path lengkap**).
2. Buka `src/main.c`, lalu edit `TARGET_PROCESSES_PRIMARY`:

```c
#define TARGET_PROCESSES_PRIMARY \
    L"RobloxPlayerBeta.exe",     \
    L"Windows10Universal.exe",   \
    L"NamaProgramBaru.exe"
```

- Pencocokan nama proses tidak sensitif huruf besar/kecil.
- Jangan lupa tanda koma `,` di akhir setiap baris kecuali baris terakhir, serta tanda `\` di akhir baris kecuali baris terakhir.
- Untuk ikut memantau `RobloxStudioBeta.exe`, ubah `ENABLE_STUDIO_TARGET` menjadi `1` di `src/main.c`.

---

## 3. Mengganti Video (Opsional)

Ganti file `res/video.mp4` dengan video **MP4 (H.264 + AAC)** milik Anda dengan nama yang sama (`video.mp4`).

---

## 4. Build ke `WatchDogVideo.exe`

Dari **PowerShell** di dalam folder proyek:

```powershell
cd C:\Users\flovy\project0
C:\w64devkit\bin\make.exe release CC=C:\w64devkit\bin\gcc.exe WINDRES=C:\w64devkit\bin\windres.exe
```

Hasil build: `WatchDogVideo.exe` (x64, statis, mandiri tanpa DLL eksternal).

### Alternatif: Build dengan MSVC

Jika menggunakan Visual Studio Build Tools (*Desktop development with C++*), buka **x64 Native Tools Command Prompt for VS** lalu jalankan:

```bat
cd C:\Users\flovy\project0
build.bat
```

### Menghapus file hasil build

```powershell
C:\w64devkit\bin\make.exe clean
```

---

## 5. Mengganti Nama `.exe` & Keterangan di Properties

### Ganti nama file `.exe`

- **MinGW-w64 ([Makefile](file:///C:/Users/flovy/project0/Makefile)):** ubah baris `TARGET`:
  ```makefile
  TARGET := NamaBaru.exe
  ```
- **MSVC ([build.bat](file:///C:/Users/flovy/project0/build.bat)):** ubah `/OUT:WatchDogVideo.exe` menjadi `/OUT:NamaBaru.exe`.

### Ganti keterangan di Properties (tab *Details*)

Buka [res/app.rc](file:///C:/Users/flovy/project0/res/app.rc), lalu ubah nilai di bagian `VERSIONINFO`:

```rc
VALUE "CompanyName",      "Nama Perusahaan Anda\0"
VALUE "FileDescription",  "Deskripsi aplikasi Anda\0"
VALUE "FileVersion",      "1.0.0.0\0"
VALUE "InternalName",     "NamaBaru\0"
VALUE "OriginalFilename", "NamaBaru.exe\0"
VALUE "ProductName",      "Nama Produk Anda\0"
VALUE "ProductVersion",   "1.0.0.0\0"
```

*(Jangan hapus `\0` di akhir setiap string. Setelah diubah, build ulang dengan `make release` atau `build.bat`.)*

### Menambahkan icon ke `.exe`

1. Siapkan file icon berformat **`.ico`** (misalnya `app.ico`), lalu taruh di `res/app.ico`.
2. Tambahkan 1 baris ini di bawah `#include <windows.h>` pada [res/app.rc](file:///C:/Users/flovy/project0/res/app.rc):
   ```rc
   IDI_ICON1 ICON "app.ico"
   ```
3. Build ulang dengan `make release` atau `build.bat`. Kode C tidak perlu diubah.

---

## Penggunaan Singkat

- **Menjalankan:** `.\WatchDogVideo.exe` (otomatis mendaftar ke startup `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`).
- **Reset trigger di sesi boot yang sama (testing):** hapus file `%LOCALAPPDATA%\WatchDogVideo\last_session.dat`.

---

## 6. Cara Menghapus (Uninstall)

Cara paling mudah: jalankan [uninstall.bat](file:///C:/Users/flovy/project0/uninstall.bat) (bisa double-click atau lewat terminal). Script tersebut otomatis menghentikan proses, menghapus entri startup Registry, menghapus `%LOCALAPPDATA%\WatchDogVideo`, membersihkan file sementara `%TEMP%\wdv_playback_*.mp4`, dan menghapus `WatchDogVideo.exe`.

Atau secara manual melalui **PowerShell**:

```powershell
# 1. Hapus entri auto-start dari Registry Windows
.\WatchDogVideo.exe --uninstall

# 2. Hentikan proses yang sedang berjalan di background (jika ada)
taskkill /IM WatchDogVideo.exe /F

# 3. Hapus folder penanda sesi
Remove-Item "$env:LOCALAPPDATA\WatchDogVideo" -Recurse -Force -ErrorAction SilentlyContinue

# 4. Hapus file exe (opsional: hapus juga folder proyek jika sudah tidak dipakai)
Remove-Item ".\WatchDogVideo.exe" -Force -ErrorAction SilentlyContinue
```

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
