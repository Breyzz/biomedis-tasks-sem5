// ============================================================================
// arm_tilt.ino - Dashboard sudut siku (bicep) dengan dua MPU6050
//
//  * ESP32 membuat WiFi hotspot sendiri dan menyajikan halaman dashboard.
//    HP dan laptop cukup tersambung ke WiFi tersebut, lalu buka http://192.168.4.1
//  * Tidak butuh library tambahan: hanya WiFi, WebServer, dan Wire bawaan core ESP32.
//  * Seluruh pengolahan sudut ada di arm_logic.h; halaman web ada di webpage.h.
//
// Pemasangan:
//   Alamat sensor diatur langsung lewat ADDR_UPPER dan ADDR_FOREARM (saat ini 0x70 dan 0x74).
//   USE_TWO_BUSES = 0 : kedua sensor di bus yang sama (Wire).
//   USE_TWO_BUSES = 1 : lengan bawah di bus kedua (Wire1, pin I2C2_SDA/I2C2_SCL).
//   Orientasi kedua sensor SAMA, di sisi luar lengan: sumbu X menuju tangan,
//   sumbu Z menghadap keluar dari kulit (sumbu engsel siku = Z).
// ============================================================================

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>

#include "arm_logic.h"
#include "webpage.h"

// ----------------------------------------------------------------------------
// Konfigurasi
// ----------------------------------------------------------------------------
static const char* AP_SSID = "ArmTilt";
static const char* AP_PASS = "bicep1234";   // minimal 8 karakter

#define USE_TWO_BUSES 1   // 0 = satu bus (Wire); 1 = dua bus terpisah (Wire dan Wire1)

// Bus 1 (Wire): lengan atas (dan lengan bawah juga bila USE_TWO_BUSES = 0)
constexpr int     I2C_SDA        = 4;       // ESP32-S3 tidak punya GPIO22; sesuaikan dengan wiringmu
constexpr int     I2C_SCL        = 5;
// Bus 2 (Wire1): hanya dipakai bila USE_TWO_BUSES = 1 (lengan bawah)
constexpr int     I2C2_SDA       = 8;
constexpr int     I2C2_SCL       = 9;

constexpr uint8_t ADDR_UPPER     = 0x68;    // lengan atas
constexpr uint8_t ADDR_FOREARM   = 0x68;    // lengan bawah

#if USE_TWO_BUSES
#define BUS_FOREARM Wire1                   // lengan bawah di bus 2
#else
#define BUS_FOREARM Wire                    // kedua sensor di bus 1
#endif

constexpr arm::HingeAxis HINGE   = arm::HINGE_Z;   // sumbu sensor yang sejajar sumbu engsel siku

constexpr uint32_t SAMPLE_PERIOD_US = 10000;       // 100 Hz

// ----------------------------------------------------------------------------
// MPU6050
// ----------------------------------------------------------------------------
constexpr uint8_t REG_SMPLRT_DIV   = 0x19;
constexpr uint8_t REG_CONFIG       = 0x1A;
constexpr uint8_t REG_GYRO_CONFIG  = 0x1B;
constexpr uint8_t REG_ACCEL_CONFIG = 0x1C;
constexpr uint8_t REG_ACCEL_XOUT_H = 0x3B;
constexpr uint8_t REG_PWR_MGMT_1   = 0x6B;
constexpr uint8_t REG_WHO_AM_I     = 0x75;

constexpr float ACC_LSB_PER_G   = 8192.0f;   // rentang +-4 g
constexpr float GYRO_LSB_PER_DPS = 65.5f;    // rentang +-500 dps

struct Imu {
  TwoWire* bus;
  uint8_t  addr;
  bool     ok;
  uint8_t  who;
  uint8_t  fails;
};

Imu imuU = {&Wire, ADDR_UPPER, false, 0, 0};
Imu imuF = {&BUS_FOREARM, ADDR_FOREARM, false, 0, 0};

bool i2cReadRegs(TwoWire& w, uint8_t addr, uint8_t reg, uint8_t* data, size_t len) {
  w.beginTransmission(addr);
  w.write(reg);
  if (w.endTransmission(false) != 0) {
    return false;
  }
  const size_t got = w.requestFrom(addr, len, true);
  if (got != len) {
    while (w.available()) {
      w.read();
    }
    return false;
  }
  for (size_t i = 0; i < len; ++i) {
    data[i] = (uint8_t)w.read();
  }
  return true;
}

bool i2cWriteReg(TwoWire& w, uint8_t addr, uint8_t reg, uint8_t value) {
  w.beginTransmission(addr);
  w.write(reg);
  w.write(value);
  return w.endTransmission(true) == 0;
}

// Cetak semua alamat yang menjawab di sebuah bus, beserta isi register 0x75.
void scanBus(TwoWire& w, const char* name) {
  Serial.printf("Bus %s: ", name);
  int found = 0;
  for (uint8_t addr = 1; addr < 127; ++addr) {
    w.beginTransmission(addr);
    if (w.endTransmission() != 0) {
      continue;
    }
    uint8_t who = 0;
    const bool r = i2cReadRegs(w, addr, 0x75, &who, 1);
    if (r) {
      Serial.printf("[alamat 0x%02X, reg0x75=0x%02X] ", addr, who);
    } else {
      Serial.printf("[alamat 0x%02X] ", addr);
    }
    ++found;
  }
  Serial.println(found ? "" : "tidak ada perangkat");
}

// Cukup memastikan perangkat menjawab di alamatnya. Modul "MPU6050" tiruan sering
// melaporkan WHO_AM_I selain 0x68 (mis. 0x70), jadi nilainya hanya dicetak.
bool initImu(Imu& imu) {
  uint8_t who = 0;
  if (!i2cReadRegs(*imu.bus, imu.addr, REG_WHO_AM_I, &who, 1)) {
    imu.ok = false;
    return false;
  }
  imu.who = who;

  bool good = i2cWriteReg(*imu.bus, imu.addr, REG_PWR_MGMT_1, 0x01);   // bangun, clock PLL
  delay(30);
  good = good && i2cWriteReg(*imu.bus, imu.addr, REG_SMPLRT_DIV, 0x00);
  good = good && i2cWriteReg(*imu.bus, imu.addr, REG_CONFIG, 0x03);        // DLPF ~42 Hz
  good = good && i2cWriteReg(*imu.bus, imu.addr, REG_GYRO_CONFIG, 0x08);   // +-500 dps
  good = good && i2cWriteReg(*imu.bus, imu.addr, REG_ACCEL_CONFIG, 0x08);  // +-4 g

  imu.ok = good;
  imu.fails = 0;
  return good;
}

bool readImu(Imu& imu, arm::Vec3& acc, arm::Vec3& gyr) {
  uint8_t raw[14];
  if (!i2cReadRegs(*imu.bus, imu.addr, REG_ACCEL_XOUT_H, raw, sizeof(raw))) {
    if (++imu.fails >= 5) {
      imu.ok = false;   // dicoba pulih otomatis tiap 2 detik
    }
    return false;
  }
  imu.fails = 0;

  const int16_t ax = (int16_t)((raw[0] << 8) | raw[1]);
  const int16_t ay = (int16_t)((raw[2] << 8) | raw[3]);
  const int16_t az = (int16_t)((raw[4] << 8) | raw[5]);
  // raw[6], raw[7] = suhu (tidak dipakai)
  const int16_t gx = (int16_t)((raw[8] << 8) | raw[9]);
  const int16_t gy = (int16_t)((raw[10] << 8) | raw[11]);
  const int16_t gz = (int16_t)((raw[12] << 8) | raw[13]);

  acc.x = ax / ACC_LSB_PER_G;
  acc.y = ay / ACC_LSB_PER_G;
  acc.z = az / ACC_LSB_PER_G;
  gyr.x = gx / GYRO_LSB_PER_DPS;
  gyr.y = gy / GYRO_LSB_PER_DPS;
  gyr.z = gz / GYRO_LSB_PER_DPS;
  return true;
}

// ----------------------------------------------------------------------------
// Web server
// ----------------------------------------------------------------------------
WebServer server(80);
arm::Engine engine;
static char jsonBuf[6144];

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleApi() {
  uint32_t since = 0;
  if (server.hasArg("s")) {
    since = (uint32_t)strtoul(server.arg("s").c_str(), nullptr, 10);
  } else {
    const uint32_t head = engine.head();
    since = head > 30 ? head - 30 : 0;   // sambungan pertama: hanya sampel terbaru
  }

  const size_t n = engine.buildJson(jsonBuf, sizeof(jsonBuf), since, millis());
  jsonBuf[n < sizeof(jsonBuf) ? n : sizeof(jsonBuf) - 1] = '\0';

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", String(jsonBuf));
}

void handleCmd() {
  const String c = server.arg("c");
  if (c == "cal") {
    engine.startCalibration();
  } else if (c == "rst") {
    engine.resetReps();
  } else if (c == "inv") {
    engine.invertSign();
  } else if (c == "thr") {
    engine.setThresholds(server.arg("lo").toFloat(), server.arg("hi").toFloat());
  } else {
    server.send(400, "application/json", "{\"ok\":0}");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", "{\"ok\":1}");
}

// ----------------------------------------------------------------------------
// Sampling
// ----------------------------------------------------------------------------
uint32_t nextTickUs = 0;
uint32_t nextRecoverMs = 0;

void sampleOnce() {
  arm::Vec3 aU = {0, 0, 0}, gU = {0, 0, 0}, aF = {0, 0, 0}, gF = {0, 0, 0};
  const bool okU = imuU.ok && readImu(imuU, aU, gU);
  const bool okF = imuF.ok && readImu(imuF, aF, gF);
  engine.feed(aU, gU, okU, aF, gF, okF, millis());
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("=== Arm Tilt ===");

  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(400000);
#if USE_TWO_BUSES
  Wire1.begin(I2C2_SDA, I2C2_SCL);
  Wire1.setClock(400000);
#endif

  engine.setHinge(HINGE);

  // Diagnosis: alamat apa saja yang benar-benar menjawab di tiap bus.
  scanBus(Wire, "1 (Wire)");
#if USE_TWO_BUSES
  scanBus(Wire1, "2 (Wire1)");
#endif

  const bool u = initImu(imuU);
  const bool f = initImu(imuF);
  Serial.printf("Sensor lengan atas  (0x%02X): %s (WHO_AM_I=0x%02X)\n", imuU.addr, u ? "OK" : "TIDAK TERDETEKSI", imuU.who);
  Serial.printf("Sensor lengan bawah (0x%02X): %s (WHO_AM_I=0x%02X)\n", imuF.addr, f ? "OK" : "TIDAK TERDETEKSI", imuF.who);
  if (!f) {
    Serial.println("PERINGATAN: sensor lengan bawah wajib ada. Periksa SDA/SCL, VCC, GND, dan pin AD0.");
  }

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.printf("WiFi hotspot : %s  (password: %s)\n", AP_SSID, AP_PASS);
  Serial.print("Buka di browser: http://");
  Serial.println(WiFi.softAPIP());

  server.on("/", handleRoot);
  server.on("/api", handleApi);
  server.on("/cmd", handleCmd);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();

  nextTickUs = micros() + SAMPLE_PERIOD_US;
  nextRecoverMs = millis() + 2000;
}

void loop() {
  server.handleClient();

  const uint32_t nowUs = micros();
  if ((int32_t)(nowUs - nextTickUs) >= 0) {
    if ((int32_t)(nowUs - nextTickUs) > 50000) {
      nextTickUs = nowUs;   // tertinggal jauh (mis. server sibuk): jangan mengejar
    }
    nextTickUs += SAMPLE_PERIOD_US;
    sampleOnce();
  }

  const uint32_t nowMs = millis();
  if ((int32_t)(nowMs - nextRecoverMs) >= 0) {
    nextRecoverMs = nowMs + 2000;
    if (!imuU.ok) initImu(imuU);
    if (!imuF.ok) initImu(imuF);
  }
}