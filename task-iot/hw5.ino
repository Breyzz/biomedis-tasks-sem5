#include <Arduino.h>

#include "iot-b.h"
#include "akun-telu.h"
#include "fake_ecg.h"

const char* STUDENT_ID   = "101052400007";
const char* STUDENT_NAME = "Rembrandt Amadeo Putra";

const char* MQTT_HOST = "10.21.72.3";
const uint16_t MQTT_PORT = 1883;

// MQTT declaration for info

char DEVICE_KEY[13];
char TOPIC_INFO[160];
char TOPIC_DATA[160];
char TOPIC_STATUS[160];
char TOPIC_CMD[160];
char MQTT_CLIENT_ID[96];

// Parameter sinyal dan paket yang digunakan dari fake_ecg
constexpr int      FS_HZ            = 100;
constexpr uint32_t SAMPLE_PERIOD_US = 1000000UL / FS_HZ;
constexpr int      BATCH_SIZE       = 25;         // 25 sample

// Struktur data yang dikirim merupakan little-endian dan tanpa padding

#pragma pack(push, 1)
struct EcgFrame {
  float   ts_sec;
  int16_t samples[BATCH_SIZE];
};
#pragma pack(pop)

static_assert(sizeof(EcgFrame) == 4 + 2 * BATCH_SIZE, "EcgFrame harus 4 + 2*BATCH_SIZE byte");

EcgFrame frame;
int batch_count = 0;
uint32_t sample_index = 0;
uint32_t next_sample_us = 0;

// Command/perintah dimana keadaan bisa dikontrol dari dashboard
bool running = true;
float hr_bpm = 72.0f;
float gain   = 1.0f;
bool status_dirty = true;
double phase_t = 0.0;

void apply_command(const char* cmd) {
  if (strcmp(cmd, "PAUSE") == 0) {
    running = false;
  } else if (strcmp(cmd, "RESUME") == 0) {
    running = true;
  } else if (strcmp(cmd, "RESET") == 0) {
    running = true;
    hr_bpm = 72.0f;
    gain = 1.0f;
  } else if (strncmp(cmd, "HR:", 3) == 0) {
    hr_bpm = constrain((float)atof(cmd + 3), 40.0f, 180.0f);
  } else if (strncmp(cmd, "GAIN:", 5) == 0) {
    gain = constrain((float)atof(cmd + 5), 0.25f, 4.0f);
  } else {
    Serial.print("CMD tidak dikenal: ");
    Serial.println(cmd);
    return;
  }

  Serial.print("CMD: ");
  Serial.println(cmd);
  status_dirty = true;
}

void on_mqtt(char* topic, byte* payload, unsigned int length) {
  if (strcmp(topic, TOPIC_CMD) != 0) {
    return;
  }

  char buf[32];
  const unsigned int n = (length < sizeof(buf) - 1) ? length : sizeof(buf) - 1;
  memcpy(buf, payload, n);
  buf[n] = '\0';

  apply_command(buf);
}

// Publish info dan status

void publish_info() {
  char info[320];

  snprintf(
    info,
    sizeof(info),
    "{\"activity\":\"hw5\","
     "\"student_id\":\"%s\","
     "\"student_name\":\"%s\","
     "\"efuse_mac\":\"%s\","
     "\"sample_hz\":%d,"
     "\"batch_size\":%d,"
     "\"packet_bytes\":%u,"
     "\"encoding\":\"ts_f32le+int16le_uV\"}",
     STUDENT_ID,
     STUDENT_NAME,
     DEVICE_KEY,
     FS_HZ,
     BATCH_SIZE,
     (unsigned)sizeof(EcgFrame));

  iot_mqtt_publish_text(TOPIC_INFO, info, true);
}

void publish_status() {
  char st[96];

  snprintf(
    st,
    sizeof(st),
    "{\"running\":%d,\"hr\":%.0f,\"gain\":%.2f}",
    running ? 1 : 0,
    hr_bpm,
    gain
  );

  iot_mqtt_publish_text(TOPIC_STATUS, st, true);
  status_dirty = false;
}

bool ensure_mqtt() {
  if (iot_mqtt_connected()) {
    return true;
  }

  if (!iot_mqtt_reconnect()) {
    return false;
  }

  iot_mqtt_subscribe(TOPIC_CMD);
  publish_info();
  publish_status();

  return true;
}

// Pembangkit sampel ECG

int16_t next_ecg_sample_uv() {
  phase_t += ((double)hr_bpm / 72.0) / FS_HZ;

  if (phase_t >= 1000.0) {
    phase_t -= 1000.0;
  }

  const float mv = fake_ecg((float)phase_t) * gain;
  const long uv = lroundf(mv * 1000.0f);

  return (int16_t)constrain(uv, -32768L, 32767L);
}

void setup() {
  Serial.begin(115200);
  delay(300);

  const uint64_t efuse = ESP.getEfuseMac() & 0xFFFFFFFFFFFFULL;

  snprintf(
    DEVICE_KEY,
    sizeof(DEVICE_KEY),
    "%04X%08X",
    (uint16_t)(efuse >> 32),
    (uint32_t)efuse
  );

  snprintf(TOPIC_INFO,     sizeof(TOPIC_INFO),     "ibeslab/hw5/%s/%s/info",   STUDENT_ID, DEVICE_KEY);
  snprintf(TOPIC_DATA,     sizeof(TOPIC_DATA),     "ibeslab/hw5/%s/%s/data",   STUDENT_ID, DEVICE_KEY);
  snprintf(TOPIC_STATUS,   sizeof(TOPIC_STATUS),   "ibeslab/hw5/%s/%s/status", STUDENT_ID, DEVICE_KEY);
  snprintf(TOPIC_CMD,      sizeof(TOPIC_CMD),      "ibeslab/hw5/%s/%s/cmd",    STUDENT_ID, DEVICE_KEY);
  snprintf(MQTT_CLIENT_ID, sizeof(MQTT_CLIENT_ID), "hw5-%s-%s",                STUDENT_ID, DEVICE_KEY);

  Serial.println();
  Serial.println("===== IBESLab HW5 =====");
  Serial.print("eFuse MAC   : ");
  Serial.println(DEVICE_KEY);
  Serial.printf("Paket       : %u byte, %d sampel, %.1f paket/s\n",
               (unsigned)sizeof(EcgFrame), BATCH_SIZE,
               (float)FS_HZ / (float)BATCH_SIZE);

  if (!iot_wifi_campus(
    WIFI_SSID,
    WIFI_USER,
    WIFI_PASS,
    WIFI_USER
  )) {
    Serial.println("ERROR: campus Wi-Fi failed.");
    while (true) {
      delay(1000);
    }
  }

  iot_mqtt_set_buffer_size(512);

  if (!iot_mqtt_begin_plain(
    MQTT_HOST,
    MQTT_PORT,
    MQTT_CLIENT_ID,
    on_mqtt
  )) {
    Serial.println("ERROR: MQTT connection failed.");
    while (true) {
      delay(1000);
    }
  }

  iot_mqtt_subscribe(TOPIC_CMD);
  publish_info();
  publish_status();

  Serial.print("Data topic : ");
  Serial.println(TOPIC_DATA);
  Serial.print("Cmd topic  : ");
  Serial.println(TOPIC_CMD);
  Serial.println();

  next_sample_us = micros() + SAMPLE_PERIOD_US;
}

void loop() {
  ensure_mqtt();
  iot_mqtt_loop();
  
  if (status_dirty && iot_mqtt_connected()) {
    publish_status();
  }

  const uint32_t now_us = micros();

  if ((int32_t)(now_us - next_sample_us) < 0) {
    return;
  }

  next_sample_us = now_us + SAMPLE_PERIOD_US;

  if (!running) {
    return;        // Pause: kalau sample index udah berhenti
  }

  if (batch_count == 0) {
    frame.ts_sec = (float)sample_index / (float)FS_HZ;
  }

  frame.samples[batch_count] = next_ecg_sample_uv();
  batch_count++;
  sample_index++;

  if (batch_count < BATCH_SIZE) {
    return;
  }

  const bool ok = iot_mqtt_publish_binary(
    TOPIC_DATA,
    reinterpret_cast<const uint8_t*>(&frame),
    sizeof(frame),
    false
  );

  if (!ok) {
    Serial.println("WARNING: MQTT publish failed.");
  }

  batch_count = 0;
}
