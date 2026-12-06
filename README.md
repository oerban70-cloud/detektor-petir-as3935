# Detektor Petir AS3935 + ESP32

Petir menyambar 10 km jauhnya, alat ini sudah tahu. Sensor AS3935
(Franklin lightning sensor) mendengar gelombang radio sambaran petir dan
memperkirakan jaraknya (1–40 km). ESP32 membaca register sensor langsung
lewat I2C, menampilkan jarak dan energi sambaran di OLED, dan membunyikan
buzzer bila petir terdeteksi di bawah jarak peringatan.

Video: https://youtube.com/shorts/Vqovxhl1QxU

## Cara kerja

1. AS3935 terus mendengarkan gelombang radio khas sambaran petir.
2. Begitu ada kejadian, pin IRQ naik dan ESP32 membaca register interupsi.
3. Bila sumbernya petir, ESP32 membaca perkiraan jarak (register 0x07)
   dan energi sambaran 20 bit (register 0x04–0x06), lalu menampilkannya
   di OLED.
4. Bila jaraknya 10 km atau lebih dekat, buzzer berbunyi tiga kali dan
   LED peringatan menyala.
5. Kejadian yang bukan petir (disturber dari motor atau catu switching,
   dan noise) dikenali dari kode interupsinya dan diabaikan.

## Wiring

| AS3935 | ESP32 |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO21 |
| SCL | GPIO22 |
| IRQ | GPIO27 |

| OLED SSD1306 | ESP32 |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO21 |
| SCL | GPIO22 |

| Komponen | ESP32 |
| --- | --- |
| Buzzer aktif (+) | GPIO25 |
| Buzzer aktif (−) | GND |
| LED peringatan (lewat resistor 220 Ω) | GPIO26 |
| Katoda LED | GND |

Skema lengkap: `schematic.png`.

## Konfigurasi

Di bagian atas sketch `DetektorPetirAS3935/DetektorPetirAS3935.ino`:

- `ALAMAT_AS3935` — alamat I2C sensor (0x00–0x03, diatur pin A0/A1 modul;
  modul CJMCU umumnya 0x03).
- `JARAK_PERINGATAN_KM` — buzzer bunyi bila petir lebih dekat dari ini
  (bawaan 10 km).
- `MODE_LUAR_RUANGAN` — gain AFE luar ruangan atau dalam ruangan.
- `AMBANG_NOISE` dan `PENOLAK_SPIKE` — naikkan bila sensor sering
  melaporkan noise atau disturber di lingkunganmu.

Jauhkan sensor dari motor, catu switching, dan lampu LED murah: ketiganya
sumber gangguan yang paling sering. Perkiraan jarak AS3935 adalah estimasi
statistik dari energi sambaran, bukan pengukuran pasti.

## Library

Sketch memakai Adafruit SSD1306 + Adafruit GFX (+ Adafruit BusIO).
ZIP-nya ada di folder `libraries/` — pasang lewat Arduino IDE:
Sketch → Include Library → Add .ZIP Library. Sensor AS3935 dibaca
langsung lewat register I2C, tanpa library sensor tambahan.

## Verifikasi compile

Tercompile dengan arduino-cli 1.6.0, ESP32 core 4.0.0, board ESP32 DevKit:

- Ukuran sketch: 330.601 byte (25% dari 1.310.720 byte)
- RAM global: 25.272 byte (7% dari 327.680 byte)

## Lisensi

MIT — lihat `LICENSE`.
