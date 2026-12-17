#include "secrets.h"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

// ==========================================
// 2. KONFIGURASI MQTT
// ==========================================

const char MQTT_BROKER[] = "broker.hivemq.com";
const int MQTT_PORT = 1883;

const char DEVICE_ID[] = "ESP32_WATER_01";

const char TOPIK_DATA[] =
  "kelompok4/proyek-iot/data";

const char TOPIK_ONLINE[] =
  "kelompok4/proyek-iot/online";

const char TOPIK_COMMAND[] =
  "kelompok4/proyek-iot/command";

// ==========================================
// 3. OBJEK WIFI DAN MQTT
// ==========================================

WiFiClient espClient;
PubSubClient client(espClient);

// ==========================================
// 4. KONFIGURASI PIN ESP32
// ==========================================

#define TRIG_PIN 13
#define ECHO_PIN 12

#define TDS_PIN 32

#define LED_MERAH 25
#define LED_HIJAU 26

#define BUZZER_KERUH 27
#define BUZZER_PENUH 14

// ==========================================
// 5. PENGATURAN SISTEM
// ==========================================

float BATAS_TDS = 300.0;
float BATAS_PENUH = 95.0;
float TEGANGAN_NOL = 0.142;

float jarakAir = 0;
float TINGGI_TANGKI = 90.0;

float ketinggianAir = 0;
float persentaseAir = 0;
float teganganTDS = 0;
float nilaiTDS = 0;

String statusAir = "NORMAL";

bool kondisiKeruh = false;
bool kondisiPenuh = false;

// ==========================================
// 6. PENGATURAN WAKTU MILLIS
// ==========================================

unsigned long waktuSensor = 0;
unsigned long waktuKirim = 0;
unsigned long waktuWiFi = 0;
unsigned long waktuMQTT = 0;
unsigned long waktuBlynk = 0;

const unsigned long INTERVAL_SENSOR = 1000;
const unsigned long INTERVAL_KIRIM = 9000;
const unsigned long INTERVAL_RECONNECT = 5000;

// ==========================================
// 7. PENGATURAN DELAY DUA BUZZER
// ==========================================

// BUZZER 1: AIR KERUH
unsigned long waktuBuzzer1 = 0;
bool statusBuzzer1 = false;

const unsigned long KERUH_ON = 1000;
const unsigned long KERUH_OFF = 500;

// BUZZER 2: AIR PENUH
unsigned long waktuBuzzer2 = 0;
bool statusBuzzer2 = false;

const unsigned long PENUH_ON = 700;
const unsigned long PENUH_OFF = 300;

// ==========================================
// 8. MEMBACA SENSOR ULTRASONIK
// ==========================================

float bacaJarakAir() {

  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  unsigned long durasi = pulseIn(
    ECHO_PIN,
    HIGH,
    30000
  );

  if (durasi == 0) {
    return -1;
  }

  float jarak = durasi * 0.0343 / 2.0;

  if (jarak < 2 || jarak > 400) {
    return -1;
  }

  return jarak;
}

// ==========================================
// 9. MENGHITUNG KETINGGIAN AIR
// ==========================================

void hitungKetinggianAir() {

  float hasilJarak = bacaJarakAir();

  if (hasilJarak < 0) {
    Serial.println("ERROR: Ultrasonik tidak terbaca");
    return;
  }

  jarakAir = hasilJarak;

  ketinggianAir = TINGGI_TANGKI - jarakAir;

  if (ketinggianAir < 0) {
    ketinggianAir = 0;
  }

  if (ketinggianAir > TINGGI_TANGKI) {
    ketinggianAir = TINGGI_TANGKI;
  }

  persentaseAir =
    (ketinggianAir / TINGGI_TANGKI) * 100.0;

  kondisiPenuh = (persentaseAir >= BATAS_PENUH);

  Serial.print("Jarak sensor ke air: ");
  Serial.print(jarakAir);
  Serial.println(" cm");

  Serial.print("Persentase air: ");
  Serial.print(persentaseAir);
  Serial.println(" %");

  Serial.print("Status tangki: ");

  Serial.println(
    kondisiPenuh ? "PENUH" : "BELUM PENUH"
  );
}

// ==========================================
// 10. MEMBACA SENSOR TDS
// ==========================================

float bacaTDS() {

  const int JUMLAH_SAMPLE = 10;

  unsigned long totalMilliVolt = 0;

  for (int i = 0; i < JUMLAH_SAMPLE; i++) {
    totalMilliVolt += analogReadMilliVolts(TDS_PIN);
    delay(2);
  }

  float voltage =
    (totalMilliVolt / (float)JUMLAH_SAMPLE) / 1000.0;

  teganganTDS = voltage;

  float vEfektif = voltage - TEGANGAN_NOL;

  if (vEfektif < 0) {
    vEfektif = 0;
  }

  float suhu = 25.0;
  float koefisienSuhu = 1.0 + 0.02 * (suhu - 25.0);
  float teganganKompensasi = vEfektif / koefisienSuhu;

  float tds = (
    133.42 * pow(teganganKompensasi, 3)
    - 255.86 * pow(teganganKompensasi, 2)
    + 857.39 * teganganKompensasi
  ) * 0.5;

  if (tds < 0) {
    tds = 0;
  }

  return tds;
}

// ==========================================
// 11. ANALISIS KUALITAS AIR
// ==========================================

void analisisKualitasAir() {

  nilaiTDS = bacaTDS();

  if (nilaiTDS > BATAS_TDS) {

    statusAir = "KERUH";
    kondisiKeruh = true;

  } else {

    statusAir = "JERNIH";
    kondisiKeruh = false;
  }

  // LED HIJAU = AIR JERNIH
  digitalWrite(
    LED_HIJAU,
    kondisiKeruh ? LOW : HIGH
  );

  // LED MERAH = AIR KERUH
  digitalWrite(
    LED_MERAH,
    kondisiKeruh ? HIGH : LOW
  );
}

// ==========================================
// 12. KONTROL DUA BUZZER
// ==========================================

void kontrolBuzzer() {

  unsigned long sekarang = millis();

  // =================================
  // BUZZER 1: AIR KERUH
  // Bunyi 1000 ms
  // Diam 500 ms
  // =================================

  if (kondisiKeruh) {

    unsigned long interval;

    if (statusBuzzer1) {
      interval = KERUH_ON;
    } else {
      interval = KERUH_OFF;
    }

    if (sekarang - waktuBuzzer1 >= interval) {

      waktuBuzzer1 = sekarang;

      statusBuzzer1 = !statusBuzzer1;

      digitalWrite(
        BUZZER_KERUH,
        statusBuzzer1 ? HIGH : LOW
      );
    }

  } else {

    statusBuzzer1 = false;
    digitalWrite(BUZZER_KERUH, LOW);
    waktuBuzzer1 = sekarang;
  }

  // =================================
  // BUZZER 2: AIR PENUH
  // Bunyi 700 ms
  // Diam 300 ms
  // =================================

  if (kondisiPenuh) {

    unsigned long interval;

    if (statusBuzzer2) {
      interval = PENUH_ON;
    } else {
      interval = PENUH_OFF;
    }

    if (sekarang - waktuBuzzer2 >= interval) {

      waktuBuzzer2 = sekarang;

      statusBuzzer2 = !statusBuzzer2;

      digitalWrite(
        BUZZER_PENUH,
        statusBuzzer2 ? HIGH : LOW
      );
    }

  } else {

    statusBuzzer2 = false;
    digitalWrite(BUZZER_PENUH, LOW);
    waktuBuzzer2 = sekarang;
  }
}

// ==========================================
// 13. KONEKSI WIFI
// ==========================================

void koneksiWiFi() {

  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  unsigned long sekarang = millis();

  if (sekarang - waktuWiFi >= INTERVAL_RECONNECT) {

    waktuWiFi = sekarang;

    Serial.println("Menghubungkan WiFi...");

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

// ==========================================
// 14. CALLBACK MQTT
// ==========================================

void callbackMQTT(
  char* topic,
  byte* payload,
  unsigned int length
) {

  StaticJsonDocument<256> doc;

  DeserializationError error =
    deserializeJson(doc, payload, length);

  if (error) {
    Serial.println("JSON command tidak valid");
    return;
  }

  if (doc["batas_tds"].is<float>() ||
      doc["batas_tds"].is<int>()) {

    BATAS_TDS = doc["batas_tds"].as<float>();
  }

  if (doc["batas_maksimum_air"].is<float>() ||
      doc["batas_maksimum_air"].is<int>()) {

    BATAS_PENUH =
      doc["batas_maksimum_air"].as<float>();
  }

  Serial.println("Konfigurasi berhasil diperbarui");
  Serial.print("Batas TDS: ");
  Serial.println(BATAS_TDS);
  Serial.print("Batas penuh: ");
  Serial.println(BATAS_PENUH);
}

// ==========================================
// 15. KONEKSI MQTT
// ==========================================

void koneksiMQTT() {

  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (client.connected()) {
    return;
  }

  unsigned long sekarang = millis();

  if (sekarang - waktuMQTT >= INTERVAL_RECONNECT) {

    waktuMQTT = sekarang;

    Serial.println("Menghubungkan MQTT...");

    if (client.connect(
      DEVICE_ID,
      TOPIK_ONLINE,
      1,
      true,
      "OFFLINE"
    )) {

      Serial.println("MQTT BERHASIL TERHUBUNG!");

      client.subscribe(TOPIK_COMMAND);

      client.publish(
        TOPIK_ONLINE,
        "ONLINE",
        true
      );

    } else {

      Serial.print("MQTT gagal. State: ");
      Serial.println(client.state());
    }
  }
}

// ==========================================
// 16. MENGIRIM DATA KE MQTT
// ==========================================

void kirimDataMQTT() {

  if (!client.connected()) {
    Serial.println("MQTT belum terhubung!");
    return;
  }

  StaticJsonDocument<512> doc;

  doc["device_id"] = DEVICE_ID;

  doc["ketinggian_air"] = ketinggianAir;
  doc["persentase_air"] = persentaseAir;
  doc["jarak_air"] = jarakAir;

  doc["tegangan_tds"] = teganganTDS;
  doc["nilai_tds"] = nilaiTDS;
  doc["status_air"] = statusAir;

  doc["led_hijau"] =
    kondisiKeruh ? "OFF" : "ON";

  doc["led_merah"] =
    kondisiKeruh ? "ON" : "OFF";

  doc["buzzer_keruh"] =
    kondisiKeruh ? "ON" : "OFF";

  doc["buzzer_penuh"] =
    kondisiPenuh ? "ON" : "OFF";

  doc["status_penuh"] =
    kondisiPenuh ? "PENUH" : "BELUM PENUH";

  char buffer[512];

  serializeJson(doc, buffer);

  bool berhasil = client.publish(
    TOPIK_DATA,
    buffer
  );

  if (berhasil) {
    Serial.println("DATA MQTT BERHASIL DIKIRIM!");
    Serial.println(buffer);
  } else {
    Serial.println("GAGAL MENGIRIM DATA MQTT!");
  }
}

// ==========================================
// 17. MENGIRIM DATA KE BLYNK
// ==========================================

void kirimDataBlynk() {

  if (!Blynk.connected()) {
    Serial.println("Blynk belum terhubung!");
    return;
  }

  Blynk.virtualWrite(V0, ketinggianAir);
  Blynk.virtualWrite(V1, persentaseAir);
  Blynk.virtualWrite(V2, jarakAir);
  Blynk.virtualWrite(V3, nilaiTDS);
  Blynk.virtualWrite(V4, teganganTDS);

  Blynk.virtualWrite(V5, statusAir);

  Blynk.virtualWrite(
    V6,
    kondisiPenuh ? "PENUH" : "BELUM PENUH"
  );

  Blynk.virtualWrite(V7, kondisiKeruh ? 0 : 1);
  Blynk.virtualWrite(V8, kondisiKeruh ? 1 : 0);
  Blynk.virtualWrite(V9, kondisiKeruh ? 1 : 0);
  Blynk.virtualWrite(V10, kondisiPenuh ? 1 : 0);

  Serial.println("Data berhasil dikirim ke Blynk!");
}

// ==========================================
// 18. MENAMPILKAN DATA SERIAL MONITOR
// ==========================================

void tampilkanData() {

  Serial.println();
  Serial.println("================================");
  Serial.println("     MONITORING KUALITAS AIR");
  Serial.println("================================");

  Serial.print("Jarak Permukaan Air : ");
  Serial.print(jarakAir);
  Serial.println(" cm");

  Serial.print("Ketinggian Air      : ");
  Serial.print(ketinggianAir);
  Serial.println(" cm");

  Serial.print("Persentase Air      : ");
  Serial.print(persentaseAir);
  Serial.println(" %");

  Serial.print("Tegangan TDS        : ");
  Serial.print(teganganTDS, 3);
  Serial.println(" V");

  Serial.print("Nilai TDS           : ");
  Serial.print(nilaiTDS);
  Serial.println(" ppm");

  Serial.print("Status Kualitas     : ");
  Serial.println(statusAir);

  Serial.print("Status Tangki       : ");
  Serial.println(
    kondisiPenuh ? "PENUH" : "BELUM PENUH"
  );

  Serial.print("LED Hijau           : ");
  Serial.println(kondisiKeruh ? "OFF" : "ON");

  Serial.print("LED Merah           : ");
  Serial.println(kondisiKeruh ? "ON" : "OFF");

  Serial.print("Buzzer Keruh        : ");
  Serial.println(kondisiKeruh ? "AKTIF" : "MATI");

  Serial.print("Buzzer Penuh        : ");
  Serial.println(kondisiPenuh ? "AKTIF" : "MATI");

  Serial.println("================================");
}

// ==========================================
// 19. SETUP
// ==========================================

void setup() {

  Serial.begin(115200);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  pinMode(LED_HIJAU, OUTPUT);
  pinMode(LED_MERAH, OUTPUT);

  pinMode(BUZZER_KERUH, OUTPUT);
  pinMode(BUZZER_PENUH, OUTPUT);

  digitalWrite(LED_HIJAU, LOW);
  digitalWrite(LED_MERAH, LOW);

  digitalWrite(BUZZER_KERUH, LOW);
  digitalWrite(BUZZER_PENUH, LOW);

  analogReadResolution(12);
  analogSetPinAttenuation(TDS_PIN, ADC_11db);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Blynk.config(BLYNK_AUTH_TOKEN);

  client.setServer(MQTT_BROKER, MQTT_PORT);
  client.setCallback(callbackMQTT);
  client.setBufferSize(512);

  Serial.println();
  Serial.println("SYSTEM MONITORING AIR ESP32");
  Serial.println("Memulai sistem...");

  waktuSensor = millis();
  waktuKirim = millis();
  waktuBlynk = millis();
  waktuWiFi = millis();
  waktuMQTT = millis();

  waktuBuzzer1 = millis();
  waktuBuzzer2 = millis();
}

// ==========================================
// 20. LOOP
// ==========================================

void loop() {

  // KONEKSI WIFI
  koneksiWiFi();

  unsigned long sekarang = millis();

  // KONEKSI BLYNK
  if (WiFi.status() == WL_CONNECTED) {

    if (Blynk.connected()) {

      Blynk.run();

    } else if (sekarang - waktuBlynk >= INTERVAL_RECONNECT) {

      waktuBlynk = sekarang;

      Serial.println("Menghubungkan ke Blynk...");

      if (Blynk.connect(1000)) {
        Serial.println("BLYNK TERHUBUNG!");
      } else {
        Serial.println("BLYNK GAGAL TERHUBUNG!");
      }
    }
  }

  // KONEKSI MQTT
  koneksiMQTT();

  if (client.connected()) {
    client.loop();
  }

  // PEMBACAAN SENSOR SETIAP 1 DETIK
  if (sekarang - waktuSensor >= INTERVAL_SENSOR) {

    waktuSensor = sekarang;

    hitungKetinggianAir();

    analisisKualitasAir();

    tampilkanData();
  }

  // KONTROL DUA BUZZER
  kontrolBuzzer();

  // PENGIRIMAN DATA SETIAP 9 DETIK
  if (sekarang - waktuKirim >= INTERVAL_KIRIM) {

    waktuKirim = sekarang;

    // KIRIM DATA KE MQTT
    kirimDataMQTT();

    // KIRIM DATA KE BLYNK
    kirimDataBlynk();
  }
}
