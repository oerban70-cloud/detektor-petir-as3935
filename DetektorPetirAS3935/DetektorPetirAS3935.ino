/*
 * Detektor Petir AS3935 + ESP32 + OLED SSD1306
 * ------------------------------------------------
 * Sensor AS3935 (Franklin lightning sensor) mendeteksi gelombang radio
 * sambaran petir dan memperkirakan jaraknya (1-40 km). ESP32 membaca
 * register sensor langsung lewat I2C (tanpa pustaka sensor tambahan),
 * menampilkan jarak + energi sambaran di OLED, dan membunyikan buzzer
 * bila petir terdeteksi di bawah jarak peringatan.
 *
 * Wiring:
 *   AS3935 VCC -> 3V3        AS3935 GND -> GND
 *   AS3935 SDA -> GPIO21     AS3935 SCL -> GPIO22
 *   AS3935 IRQ -> GPIO27
 *   OLED   VCC -> 3V3        OLED   GND -> GND
 *   OLED   SDA -> GPIO21     OLED   SCL -> GPIO22
 *   Buzzer aktif (+) -> GPIO25, (-) -> GND
 *   LED peringatan: GPIO26 -> resistor 220 ohm -> anoda LED, katoda -> GND
 *
 * Catatan: alamat I2C AS3935 diatur pin A0/A1 modul (0x00-0x03).
 * Modul CJMCU umumnya 0x03; ubah ALAMAT_AS3935 bila modulmu berbeda.
 * Jauhkan sensor dari motor, catu switching, dan lampu LED murah:
 * ketiganya sumber gangguan (disturber) yang paling sering.
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------------- Konfigurasi ----------------
const uint8_t PIN_SDA = 21;
const uint8_t PIN_SCL = 22;
const uint8_t PIN_IRQ = 27;          // pin interupsi AS3935 (naik saat ada kejadian)
const uint8_t PIN_BUZZER = 25;       // buzzer aktif 3,3/5V
const uint8_t PIN_LED = 26;          // LED peringatan lewat resistor 220 ohm

const uint8_t ALAMAT_AS3935 = 0x03;  // alamat I2C sensor (0x00-0x03)
const uint8_t ALAMAT_OLED = 0x3C;    // alamat I2C OLED SSD1306
const int LEBAR_OLED = 128;
const int TINGGI_OLED = 64;

const uint8_t JARAK_PERINGATAN_KM = 10;  // buzzer bunyi bila petir lebih dekat dari ini
const bool MODE_LUAR_RUANGAN = true;     // true = gain AFE luar ruangan, false = dalam ruangan
const uint8_t AMBANG_NOISE = 2;          // noise floor 0-7 (naikkan bila sering noise)
const uint8_t PENOLAK_SPIKE = 2;         // spike rejection 0-11 (naikkan bila sering disturber)

// Register AS3935 (datasheet AMS)
const uint8_t REG_AFE = 0x00;        // gain AFE + power down
const uint8_t REG_NOISE = 0x01;      // noise floor + watchdog threshold
const uint8_t REG_SPIKE = 0x02;      // spike rejection + ambang petir + clear statistik
const uint8_t REG_INTERUPSI = 0x03;  // sumber interupsi (bit 3:0)
const uint8_t REG_ENERGI_LSB = 0x04; // energi sambaran 20 bit: 0x04, 0x05, 0x06
const uint8_t REG_JARAK = 0x07;      // perkiraan jarak (bit 5:0), 0x3F = di luar jangkauan
const uint8_t REG_KALIBRASI = 0x3D;  // perintah kalibrasi RCO

const uint8_t IRQ_NOISE = 0x01;
const uint8_t IRQ_DISTURBER = 0x04;
const uint8_t IRQ_PETIR = 0x08;
const uint8_t JARAK_DI_LUAR_JANGKAUAN = 0x3F;

Adafruit_SSD1306 oled(LEBAR_OLED, TINGGI_OLED, &Wire, -1);

volatile bool adaInterupsi = false;
uint32_t jumlahSambaran = 0;
uint8_t jarakTerakhirKm = JARAK_DI_LUAR_JANGKAUAN;
uint32_t energiTerakhir = 0;

// ---------------- Akses register I2C ----------------
bool tulisRegister(uint8_t reg, uint8_t nilai) {
  Wire.beginTransmission(ALAMAT_AS3935);
  Wire.write(reg);
  Wire.write(nilai);
  return Wire.endTransmission() == 0;
}

bool bacaRegister(uint8_t reg, uint8_t &nilai) {
  Wire.beginTransmission(ALAMAT_AS3935);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(ALAMAT_AS3935, (uint8_t)1) != 1) return false;
  nilai = Wire.read();
  return true;
}

// Ubah hanya bit pada mask, bit lain dipertahankan.
bool ubahBitRegister(uint8_t reg, uint8_t mask, uint8_t nilai) {
  uint8_t sekarang = 0;
  if (!bacaRegister(reg, sekarang)) return false;
  sekarang = (sekarang & ~mask) | (nilai & mask);
  return tulisRegister(reg, sekarang);
}

// ---------------- Inisialisasi sensor ----------------
bool inisialisasiSensor() {
  uint8_t cek = 0;
  if (!bacaRegister(REG_AFE, cek)) return false;  // sensor tidak menjawab di bus I2C

  // Gain AFE: 0x12 = luar ruangan, 0x0E = dalam ruangan (bit 5:1), power down = 0
  uint8_t gain = MODE_LUAR_RUANGAN ? 0x12 : 0x0E;
  if (!ubahBitRegister(REG_AFE, 0x3E, gain << 1)) return false;
  ubahBitRegister(REG_AFE, 0x01, 0x00);

  // Noise floor (bit 6:4) dan spike rejection (bit 3:0 register 0x02)
  ubahBitRegister(REG_NOISE, 0x70, AMBANG_NOISE << 4);
  ubahBitRegister(REG_SPIKE, 0x0F, PENOLAK_SPIKE);

  // Kalibrasi osilator RCO internal setelah power-up
  tulisRegister(REG_KALIBRASI, 0x96);
  delay(2);
  return true;
}

void IRAM_ATTR tanganiInterupsi() {
  adaInterupsi = true;
}

// ---------------- Tampilan ----------------
void tampilkanStatus(const char *judul) {
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.println(judul);
  oled.setTextSize(2);
  oled.setCursor(0, 16);
  if (jarakTerakhirKm == JARAK_DI_LUAR_JANGKAUAN) {
    oled.println("-- km");
  } else if (jarakTerakhirKm == 1) {
    oled.println("DI ATAS!");
  } else {
    oled.print(jarakTerakhirKm);
    oled.println(" km");
  }
  oled.setTextSize(1);
  oled.setCursor(0, 40);
  oled.print("Energi: ");
  oled.println(energiTerakhir);
  oled.print("Sambaran: ");
  oled.println(jumlahSambaran);
  oled.display();
}

void bunyikanPeringatan() {
  for (int i = 0; i < 3; i++) {
    digitalWrite(PIN_BUZZER, HIGH);
    digitalWrite(PIN_LED, HIGH);
    delay(180);
    digitalWrite(PIN_BUZZER, LOW);
    digitalWrite(PIN_LED, LOW);
    delay(120);
  }
}

// ---------------- Kejadian sensor ----------------
void prosesInterupsi() {
  delay(2);  // datasheet: tunggu 2 ms sebelum membaca register interupsi
  uint8_t sumber = 0;
  if (!bacaRegister(REG_INTERUPSI, sumber)) return;
  sumber &= 0x0F;

  if (sumber == IRQ_PETIR) {
    uint8_t jarak = JARAK_DI_LUAR_JANGKAUAN;
    uint8_t eLsb = 0, eMsb = 0, eMmsb = 0;
    bacaRegister(REG_JARAK, jarak);
    bacaRegister(REG_ENERGI_LSB, eLsb);
    bacaRegister(REG_ENERGI_LSB + 1, eMsb);
    bacaRegister(REG_ENERGI_LSB + 2, eMmsb);
    jarakTerakhirKm = jarak & 0x3F;
    energiTerakhir = ((uint32_t)(eMmsb & 0x1F) << 16) | ((uint32_t)eMsb << 8) | eLsb;
    jumlahSambaran++;

    Serial.print("PETIR! Jarak perkiraan: ");
    if (jarakTerakhirKm == JARAK_DI_LUAR_JANGKAUAN) {
      Serial.println("di luar jangkauan");
    } else {
      Serial.print(jarakTerakhirKm);
      Serial.println(" km");
    }
    Serial.print("Energi sambaran: ");
    Serial.println(energiTerakhir);

    bool dekat = jarakTerakhirKm != JARAK_DI_LUAR_JANGKAUAN &&
                 jarakTerakhirKm <= JARAK_PERINGATAN_KM;
    tampilkanStatus(dekat ? "PETIR DEKAT!" : "Petir terdeteksi");
    if (dekat) bunyikanPeringatan();
  } else if (sumber == IRQ_DISTURBER) {
    // Gangguan bukan petir (motor, switching): diabaikan, cukup dicatat.
    Serial.println("Disturber terdeteksi (bukan petir), diabaikan.");
  } else if (sumber == IRQ_NOISE) {
    Serial.println("Noise floor terlalu tinggi, naikkan AMBANG_NOISE.");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_IRQ, INPUT);
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LED, LOW);

  Wire.begin(PIN_SDA, PIN_SCL);

  if (!oled.begin(SSD1306_SWITCHCAPVCC, ALAMAT_OLED)) {
    Serial.println("OLED tidak ditemukan, cek wiring SDA/SCL.");
  }

  if (!inisialisasiSensor()) {
    Serial.println("AS3935 tidak menjawab! Cek wiring dan ALAMAT_AS3935.");
    tampilkanStatus("Sensor tidak ada");
    while (true) delay(1000);
  }

  attachInterrupt(digitalPinToInterrupt(PIN_IRQ), tanganiInterupsi, RISING);
  tampilkanStatus("Menunggu petir...");
  Serial.println("Detektor petir siap.");
}

void loop() {
  if (adaInterupsi) {
    adaInterupsi = false;
    prosesInterupsi();
  }
  delay(10);
}
