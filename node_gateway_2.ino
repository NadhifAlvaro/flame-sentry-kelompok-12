#include <SPI.h>
#include <LoRa.h>
#include <WiFi.h>
#include <esp_system.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>


// =====================================================
// 1. KONFIGURASI WIFI
// =====================================================

const char* WIFI_SSID = "Yang paling ganteng disini";
const char* WIFI_PASSWORD = "Raphiansyah";

// =====================================================
// 2. KONFIGURASI FIREBASE
// =====================================================

const char* FIREBASE_API_KEY = "AIzaSyA7bF4o8b-8Un5BKfQ21FeuGMUPhssECQE";

const char* FIREBASE_EMAIL = "gateway1@gmail.com";
const char* FIREBASE_PASSWORD = "g123456789";

const char* DATABASE_URL =
"https://monitoring-kebakaran-klmpk-11-default-rtdb.asia-southeast1.firebasedatabase.app";

const char* GATEWAY_UID =
"zxStKqX33kcfSHmnYfeOSaTUkel1";

const char* SHEETS_WEB_APP_URL = "https://script.google.com/macros/s/AKfycbwGDJmTi8kd8aDIMz1eNttwFC9KD5mgW0CxdQoTNxyKw82ur0RWjVAdqYLTY9rHeiOY/exec";
const char* SHEETS_SECRET = "sheet123";

// =====================================================
// 3. PIN LORA
// =====================================================

#define PIN_LORA_SS    5
#define PIN_LORA_RST   16
#define PIN_LORA_DIO0  17

#define LORA_FREQ      921E6

// =====================================================
// 4. PIN OUTPUT
// =====================================================

#define PIN_BUZZER     25
#define PIN_LED_MERAH  26
#define PIN_LED_HIJAU  27

// Buzzer menggunakan HIGH Trigger
#define BUZZER_ON      HIGH
#define BUZZER_OFF     LOW

// =====================================================
// 5. STATUS KEBAKARAN
// =====================================================

#define STATUS_AMAN      0
#define STATUS_WASPADA   1
#define STATUS_BAHAYA    2

int statusSekarang = STATUS_AMAN;

// =====================================================
// 6. VARIABEL WIFI DAN FIREBASE
// =====================================================

WiFiClientSecure secureClient;

String idToken = "";
String refreshToken = "";

unsigned long waktuLogin = 0;
unsigned long waktuCobaWiFi = 0;
unsigned long waktuCobaFirebase = 0;

const unsigned long INTERVAL_WIFI = 15000;
const unsigned long INTERVAL_FIREBASE = 30000;

bool firebaseLogin = false;

// =====================================================
// 7. VARIABEL SENSOR
// =====================================================

String nodeID = "";

uint32_t sequenceNumber = 0;

int nilaiAsap = 0;
float suhu = 0;
float kelembapan = 0;
int api = 0;

float skorAnomali = -1;   

float nilaiRSSI = 0;
float nilaiSNR = 0;


const unsigned long LORA_DIAM_MS = 15UL * 60UL * 1000UL;

const int LORA_RESET_MAKS = 3;

const unsigned long WIFI_MATI_MAKS_MS = 5UL * 60UL * 1000UL;

const uint32_t HEAP_BLOK_MIN_BYTE = 20000;

const unsigned long INTERVAL_LAPORAN_MS = 5UL * 60UL * 1000UL;

unsigned long waktuPaketTerakhir = 0;
unsigned long waktuWiFiOk = 0;
unsigned long waktuLaporan = 0;
int jumlahResetLoRa = 0;

// =====================================================
// 8. VARIABEL LED BERKEDIP
// =====================================================

unsigned long waktuBlink = 0;
bool kondisiLED = false;

const unsigned long INTERVAL_BLINK = 500;

// =====================================================
// 9. DEKLARASI FUNGSI
// =====================================================

void koneksiWiFi();
void periksaWiFi();
bool loginFirebase();
bool refreshFirebaseToken();
bool pastikanToken();
bool kirimFirebase(String path, String metode, String payload);

void terimaLoRa();
bool bacaPaket(String paket);
void kontrolAlarm();
void kirimDataFirebase();
void sinkronisasiWaktu();
bool ambilWaktu(char* tanggal, size_t ukuranTanggal, char* jam, size_t ukuranJam, char* iso, size_t ukuranISO, uint32_t* epoch);
void kirimKeGoogleSheets(String payload);

String encodeURL(String data);
void jagaKesehatan();
void resetLoRa();

// =====================================================
// 10. SETUP
// =====================================================

void setup() {

  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("================================");
  Serial.println("   GATEWAY MONITORING KEBAKARAN");
  Serial.println("================================");

  // OUTPUT
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_MERAH, OUTPUT);
  pinMode(PIN_LED_HIJAU, OUTPUT);

  digitalWrite(PIN_BUZZER, BUZZER_OFF);
  digitalWrite(PIN_LED_MERAH, LOW);
  digitalWrite(PIN_LED_HIJAU, HIGH);

  // =================================================
  // INISIALISASI LORA
  // =================================================

  Serial.println("[LoRa] Menginisialisasi LoRa...");

  LoRa.setPins(
    PIN_LORA_SS,
    PIN_LORA_RST,
    PIN_LORA_DIO0
  );

  if (!LoRa.begin(LORA_FREQ)) {

    Serial.println("[LoRa] GAGAL TERHUBUNG!");

    while (true) {
      delay(1000);
    }
  }

  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setPreambleLength(8);
  LoRa.enableCrc();

  Serial.println("[LoRa] BERHASIL TERHUBUNG");

  // =================================================
  // KONEKSI WIFI
  // =================================================

  koneksiWiFi();

  // Sinkronisasi waktu WIB melalui NTP
  if (WiFi.status() == WL_CONNECTED) {
    sinkronisasiWaktu();
  }

  // =================================================
  // KONFIGURASI HTTPS
  // =================================================


  secureClient.setInsecure();

  // =================================================
  // LOGIN FIREBASE
  // =================================================

  if (WiFi.status() == WL_CONNECTED) {

    Serial.println("[Firebase] Menghubungkan...");

    if (loginFirebase()) {
      Serial.println("[Firebase] LOGIN BERHASIL");
    } else {
      Serial.println("[Firebase] LOGIN GAGAL");
    }
  }

  waktuPaketTerakhir = millis();
  waktuWiFiOk = millis();
  waktuLaporan = millis();

  Serial.print("[GW] Penyebab boot (esp_reset_reason): ");
  Serial.println((int)esp_reset_reason());   

  Serial.println();
  Serial.println("[GW] GATEWAY SIAP");
  Serial.println("[GW] Menunggu paket dari Node Sensor");
  Serial.println("================================");

}

// =====================================================
// 11. LOOP UTAMA
// =====================================================

void loop() {

  jagaKesehatan();

  periksaWiFi();

  
  if (WiFi.status() == WL_CONNECTED && !firebaseLogin) {

    if (millis() - waktuCobaFirebase >= INTERVAL_FIREBASE) {

      waktuCobaFirebase = millis();

      Serial.println("[Firebase] Mencoba login kembali...");

      loginFirebase();
    }
  }

  
  terimaLoRa();

  
  kontrolAlarm();

}

// =====================================================
// PENGAWAS KESEHATAN: FUNGSI
// =====================================================

void resetLoRa() {

  Serial.println("[LoRa] Mereset modul LoRa...");

  LoRa.end();
  delay(200);

  LoRa.setPins(
    PIN_LORA_SS,
    PIN_LORA_RST,
    PIN_LORA_DIO0
  );

  if (!LoRa.begin(LORA_FREQ)) {
    Serial.println("[LoRa] Reset gagal; gateway akan restart.");
    delay(500);
    ESP.restart();
  }

  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setPreambleLength(8);
  LoRa.enableCrc();

  LoRa.receive();

  Serial.println("[LoRa] Reset selesai; kembali menunggu paket.");
}

void jagaKesehatan() {

  unsigned long sekarang = millis();

  
  if (WiFi.status() == WL_CONNECTED) {
    waktuWiFiOk = sekarang;
  }
  else if (sekarang - waktuWiFiOk > WIFI_MATI_MAKS_MS) {
    Serial.println("[GW] Wi-Fi terputus terlalu lama; restart.");
    delay(300);
    ESP.restart();
  }

  
  if (ESP.getMaxAllocHeap() < HEAP_BLOK_MIN_BYTE) {
    Serial.println("[GW] Memori terfragmentasi; restart.");
    delay(300);
    ESP.restart();
  }

  
  if (sekarang - waktuPaketTerakhir > LORA_DIAM_MS) {

    jumlahResetLoRa++;

    Serial.print("[GW] Tidak ada paket LoRa terlalu lama (reset ke-");
    Serial.print(jumlahResetLoRa);
    Serial.println(").");

    if (jumlahResetLoRa >= LORA_RESET_MAKS) {
      Serial.println("[GW] LoRa tetap diam; restart gateway.");
      delay(300);
      ESP.restart();
    }

    resetLoRa();
    waktuPaketTerakhir = millis();
  }

  
  if (sekarang - waktuLaporan >= INTERVAL_LAPORAN_MS) {

    waktuLaporan = sekarang;

    Serial.println();
    Serial.print("[GW] Sehat | aktif ");
    Serial.print(sekarang / 60000UL);
    Serial.print(" menit | heap bebas ");
    Serial.print(ESP.getFreeHeap());
    Serial.print(" | blok terbesar ");
    Serial.print(ESP.getMaxAllocHeap());
    Serial.print(" | paket terakhir ");
    Serial.print((sekarang - waktuPaketTerakhir) / 1000UL);
    Serial.println(" detik lalu");
  }
}

// =====================================================
// 12. KONEKSI WIFI
// =====================================================

void koneksiWiFi() {

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("[WiFi] Menghubungkan ke ");
  Serial.println(WIFI_SSID);

  unsigned long mulai = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - mulai < 20000) {

    delay(500);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {

    Serial.println("[WiFi] BERHASIL TERHUBUNG");

    Serial.print("[WiFi] IP Address: ");
    Serial.println(WiFi.localIP());

    Serial.print("[WiFi] RSSI: ");
    Serial.println(WiFi.RSSI());

  } else {

    Serial.println("[WiFi] GAGAL TERHUBUNG");

  }

}

// =====================================================
// 13. MEMERIKSA WIFI
// =====================================================

void periksaWiFi() {

  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  if (millis() - waktuCobaWiFi < INTERVAL_WIFI) {
    return;
  }

  waktuCobaWiFi = millis();

  Serial.println("[WiFi] Koneksi terputus. Menghubungkan ulang...");

  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

}

// =====================================================
// 14. LOGIN FIREBASE AUTHENTICATION
// =====================================================

bool loginFirebase() {

  if (WiFi.status() != WL_CONNECTED) {
    return false;
  }

  HTTPClient http;

  String url =
    "https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key="
    + String(FIREBASE_API_KEY);

  DynamicJsonDocument requestDoc(512);

  requestDoc["email"] = FIREBASE_EMAIL;
  requestDoc["password"] = FIREBASE_PASSWORD;
  requestDoc["returnSecureToken"] = true;

  String requestBody;
  serializeJson(requestDoc, requestBody);

  http.begin(secureClient, url);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(10000);

  int httpCode = http.POST(requestBody);

  String response = http.getString();

  http.end();

  if (httpCode != 200) {

    Serial.print("[Firebase] Login HTTP Error: ");
    Serial.println(httpCode);

    Serial.println(response);

    firebaseLogin = false;

    return false;
  }

  DynamicJsonDocument responseDoc(4096);

  DeserializationError error =
    deserializeJson(responseDoc, response);

  if (error) {

    Serial.println("[Firebase] Gagal membaca respons login");

    return false;
  }

  String uid = responseDoc["localId"] | "";

  if (uid != GATEWAY_UID) {

    Serial.println("[Firebase] UID akun tidak sesuai!");

    idToken = "";
    refreshToken = "";
    firebaseLogin = false;

    return false;
  }

  idToken = responseDoc["idToken"] | "";
  refreshToken = responseDoc["refreshToken"] | "";

  if (idToken.length() == 0 ||
      refreshToken.length() == 0) {

    Serial.println("[Firebase] Token tidak ditemukan");

    firebaseLogin = false;

    return false;
  }

  waktuLogin = millis();
  firebaseLogin = true;

  Serial.println("[Firebase] Autentikasi berhasil");
  Serial.println("[Firebase] UID Gateway terverifikasi");

  return true;

}

// =====================================================
// 15. ENCODE URL
// =====================================================

String encodeURL(String data) {

  String hasil = "";

  const char hex[] = "0123456789ABCDEF";

  for (unsigned int i = 0; i < data.length(); i++) {

    uint8_t c = (uint8_t)data[i];

    if ((c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') ||
        c == '-' || c == '_' ||
        c == '.' || c == '~') {

      hasil += (char)c;

    } else {

      hasil += '%';
      hasil += hex[c >> 4];
      hasil += hex[c & 0x0F];

    }
  }

  return hasil;

}

// =====================================================
// 16. REFRESH FIREBASE TOKEN
// =====================================================

bool refreshFirebaseToken() {

  if (WiFi.status() != WL_CONNECTED ||
      refreshToken.length() == 0) {

    return false;
  }

  HTTPClient http;

  String url =
    "https://securetoken.googleapis.com/v1/token?key="
    + String(FIREBASE_API_KEY);

  String body =
    "grant_type=refresh_token&refresh_token="
    + encodeURL(refreshToken);

  http.begin(secureClient, url);

  http.addHeader(
    "Content-Type",
    "application/x-www-form-urlencoded"
  );

  http.setTimeout(10000);

  int httpCode = http.POST(body);

  String response = http.getString();

  http.end();

  if (httpCode != 200) {

    Serial.print("[Firebase] Refresh gagal: ");
    Serial.println(httpCode);

    Serial.println(response);

    firebaseLogin = false;

    return false;
  }

  DynamicJsonDocument doc(4096);

  DeserializationError error =
    deserializeJson(doc, response);

  if (error) {
    return false;
  }

  String uid = doc["user_id"] | "";

  if (uid != GATEWAY_UID) {

    Serial.println("[Firebase] UID refresh tidak sesuai!");

    firebaseLogin = false;

    return false;
  }

  idToken = doc["id_token"] | "";

  String tokenBaru = doc["refresh_token"] | "";

  if (tokenBaru.length() > 0) {
    refreshToken = tokenBaru;
  }

  if (idToken.length() == 0) {
    firebaseLogin = false;
    return false;
  }

  waktuLogin = millis();
  firebaseLogin = true;

  Serial.println("[Firebase] Token berhasil diperbarui");

  return true;

}

// =====================================================
// 17. MEMASTIKAN TOKEN MASIH BERLAKU
// =====================================================

bool pastikanToken() {

  if (!firebaseLogin) {
    return loginFirebase();
  }

  // Refresh setiap 50 menit
  if (millis() - waktuLogin >= 3000000UL) {

    Serial.println("[Firebase] Memperbarui token...");

    return refreshFirebaseToken();
  }

  return true;

}

// =====================================================
// 18. MENGIRIM DATA KE FIREBASE
// =====================================================

bool kirimFirebase(
  String path,
  String metode,
  String payload
) {

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[Firebase] Wi-Fi tidak tersedia");
    return false;
  }

  if (!pastikanToken()) {
    Serial.println("[Firebase] Token tidak tersedia");
    return false;
  }

  for (int percobaan = 0; percobaan < 2; percobaan++) {

    HTTPClient http;

    String url =
      String(DATABASE_URL) +
      path +
      "?auth=" +
      idToken;

    http.begin(secureClient, url);

    http.addHeader("Content-Type", "application/json");
    http.setTimeout(8000);

    int httpCode;

    if (metode == "POST") {
      httpCode = http.POST(payload);
    } else {
      httpCode = http.PUT(payload);
    }

    String response = http.getString();

    http.end();

    if (httpCode >= 200 && httpCode < 300) {

      Serial.print("[Firebase] ");
      Serial.print(metode);
      Serial.println(" BERHASIL");

      return true;
    }

    Serial.print("[Firebase] HTTP Error: ");
    Serial.println(httpCode);

    Serial.println(response);

    // Jika token ditolak, coba refresh satu kali
    if (httpCode == 401 || httpCode == 403) {

      firebaseLogin = false;

      if (refreshFirebaseToken()) {
        continue;
      }

      if (loginFirebase()) {
        continue;
      }
    }

    return false;
  }

  return false;

}

// =====================================================
// 19. MENERIMA PAKET LORA
// =====================================================

void terimaLoRa() {

  int ukuranPaket = LoRa.parsePacket();

  if (ukuranPaket == 0) {
    return;
  }

  waktuPaketTerakhir = millis();
  jumlahResetLoRa = 0;

  String paket = "";

  while (LoRa.available()) {
    paket += (char)LoRa.read();
  }

  nilaiRSSI = LoRa.packetRssi();
  nilaiSNR = LoRa.packetSnr();

  Serial.println();
  Serial.println("================================");
  Serial.println("[RX] PAKET DITERIMA");
  Serial.print("[RX] Data: ");
  Serial.println(paket);

  Serial.print("[RX] RSSI: ");
  Serial.println(nilaiRSSI);

  Serial.print("[RX] SNR: ");
  Serial.println(nilaiSNR);

  if (!bacaPaket(paket)) {

    Serial.println("[RX] PAKET TIDAK VALID");

    return;
  }

  Serial.println("[RX] PAKET BERHASIL DIBACA");

  char tanggal[16] = "Belum tersedia";
  char jam[16] = "Belum tersedia";
  char iso[32] = "";
  uint32_t epoch = 0;
  if (ambilWaktu(tanggal, sizeof(tanggal), jam, sizeof(jam), iso, sizeof(iso), &epoch)) {
    Serial.print("Tanggal    : "); Serial.println(tanggal);
    Serial.print("Waktu      : "); Serial.print(jam); Serial.println(" WIB");
  } else {
    Serial.println("Waktu      : BELUM TERSINKRONISASI NTP");
  }

  Serial.print("Node ID    : ");
  Serial.println(nodeID);

  Serial.print("Sequence   : ");
  Serial.println(sequenceNumber);

  Serial.print("Status     : ");
  Serial.println(statusSekarang);

  Serial.print("Asap       : ");
  Serial.println(nilaiAsap);

  Serial.print("Suhu       : ");
  Serial.println(suhu);

  Serial.print("Kelembapan : ");
  Serial.println(kelembapan);

  Serial.print("Skor D2    : ");
  Serial.println(skorAnomali);

  Serial.print("Api        : ");
  Serial.println(api == 1 ? "TERDETEKSI" : "TIDAK TERDETEKSI");

  // Output alarm
  kontrolAlarm();

  // Kirim ke Firebase
  kirimDataFirebase();

  Serial.println("================================");

}

// =====================================================
// 20. MEMBACA FORMAT PAKET CSV
// =====================================================

bool bacaPaket(String paket) {

  paket.trim();

  // Format: id,seq,status,asap,suhu,lembap,api[,skor]
  // Paket lama (7 field) tetap diterima; skor diisi -1.
  String bagian[8];

  int jumlah = 0;
  int awal = 0;

  while (jumlah < 8) {

    int koma = paket.indexOf(',', awal);

    if (koma == -1) {
      bagian[jumlah++] = paket.substring(awal);
      break;
    }

    bagian[jumlah++] = paket.substring(awal, koma);
    awal = koma + 1;
  }

  if (jumlah < 7) {
    return false;
  }

  for (int i = 0; i < jumlah; i++) {
    bagian[i].trim();
  }

  if (bagian[0].length() == 0) {
    return false;
  }

  for (int i = 1; i < 7; i++) {
    if (bagian[i].length() == 0) {
      return false;
    }
  }

  nodeID = bagian[0];

  sequenceNumber = strtoul(
    bagian[1].c_str(), NULL, 10
  );

  statusSekarang = bagian[2].toInt();

  nilaiAsap = bagian[3].toInt();

  suhu = bagian[4].toFloat();

  kelembapan = bagian[5].toFloat();

  api = bagian[6].toInt();

  skorAnomali = (jumlah >= 8 && bagian[7].length() > 0)
                  ? bagian[7].toFloat()
                  : -1.0f;

  if (statusSekarang < STATUS_AMAN ||
      statusSekarang > STATUS_BAHAYA) {

    return false;
  }

  if (api != 0 && api != 1) {
    return false;
  }

  return true;

}

// =====================================================
// 21. KONTROL LED DAN BUZZER
// =====================================================

void kontrolAlarm() {

  unsigned long sekarang = millis();

  if (statusSekarang == STATUS_AMAN) {

    digitalWrite(PIN_LED_MERAH, LOW);
    digitalWrite(PIN_LED_HIJAU, HIGH);
    digitalWrite(PIN_BUZZER, BUZZER_OFF);

    kondisiLED = false;

  }

  else if (statusSekarang == STATUS_WASPADA) {

    digitalWrite(PIN_LED_HIJAU, LOW);
    digitalWrite(PIN_BUZZER, BUZZER_OFF);

    if (sekarang - waktuBlink >= INTERVAL_BLINK) {

      waktuBlink = sekarang;

      kondisiLED = !kondisiLED;

      digitalWrite(
        PIN_LED_MERAH,
        kondisiLED ? HIGH : LOW
      );
    }

  }

  else if (statusSekarang == STATUS_BAHAYA) {

    digitalWrite(PIN_LED_HIJAU, LOW);
    digitalWrite(PIN_BUZZER, BUZZER_ON);

    if (sekarang - waktuBlink >= INTERVAL_BLINK) {

      waktuBlink = sekarang;

      kondisiLED = !kondisiLED;

      digitalWrite(
        PIN_LED_MERAH,
        kondisiLED ? HIGH : LOW
      );
    }

  }

}

// =====================================================
// 22. MENGIRIM DATA SENSOR KE FIREBASE
// =====================================================

void kirimDataFirebase() {

  DynamicJsonDocument doc(1536);

  doc["id"] = nodeID;
  doc["seq"] = sequenceNumber;
  doc["status"] = statusSekarang;
  doc["asap"] = nilaiAsap;
  doc["suhu"] = suhu;
  doc["lembap"] = kelembapan;
  doc["api"] = api;
  doc["skor"] = roundf(skorAnomali * 100.0f) / 100.0f;   // skor D2 dari node
  doc["rssi"] = nilaiRSSI;
  doc["snr"] = nilaiSNR;
  doc["waktuMillis"] = millis();

  char tanggal[16] = "";
  char jam[16] = "";
  char iso[32] = "";
  uint32_t epoch = 0;
  bool waktuValid = ambilWaktu(tanggal, sizeof(tanggal), jam, sizeof(jam), iso, sizeof(iso), &epoch);

  doc["tanggal"] = waktuValid ? tanggal : "Waktu belum tersinkronisasi";
  doc["waktu"] = waktuValid ? jam : "--:--:--";
  doc["waktuISO"] = waktuValid ? iso : "";
  doc["timestamp"] = epoch;       // Unix epoch dalam detik
  doc["timestampMs"] = (uint64_t)epoch * 1000ULL;
  doc["zonaWaktu"] = "WIB";

  String payload;
  serializeJson(doc, payload);

  Serial.println("[LOG] --------------------------------");
  Serial.print("[LOG] Tanggal : "); Serial.println(waktuValid ? tanggal : "Belum tersedia");
  Serial.print("[LOG] Jam     : "); Serial.print(waktuValid ? jam : "--:--:--"); Serial.println(" WIB");
  Serial.print("[LOG] Status  : ");
  Serial.println(statusSekarang == STATUS_BAHAYA ? "BAHAYA" : statusSekarang == STATUS_WASPADA ? "WASPADA" : "AMAN");

  bool berhasilData = false;
  bool berhasilStatus = false;

  if (firebaseLogin) {
    Serial.println("[Firebase] Mengirim data sensor...");
    berhasilData = kirimFirebase("/kebakaran/data.json", "POST", payload);
    berhasilStatus = kirimFirebase("/kebakaran/status.json", "PUT", payload);

    if (berhasilData && berhasilStatus) {
      Serial.println("[Firebase] DATA BERHASIL DISIMPAN");
    } else {
      Serial.println("[Firebase] GAGAL MENYIMPAN DATA");
    }
  } else {
    Serial.println("[Firebase] Belum login, data tidak dikirim ke Firebase");
  }

  
  kirimKeGoogleSheets(payload);
}

// =====================================================
// 23. WAKTU NTP (WIB / UTC+7)
// =====================================================

void sinkronisasiWaktu() {
  Serial.println("[Waktu] Sinkronisasi waktu NTP WIB...");
  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");

  struct tm timeinfo;
  unsigned long mulai = millis();
  while (!getLocalTime(&timeinfo) && millis() - mulai < 15000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (getLocalTime(&timeinfo)) {
    Serial.println("[Waktu] Waktu NTP berhasil disinkronisasi (WIB)");
  } else {
    Serial.println("[Waktu] Gagal sinkronisasi. Periksa internet/Wi-Fi.");
  }
}

bool ambilWaktu(char* tanggal, size_t ukuranTanggal, char* jam, size_t ukuranJam,
                char* iso, size_t ukuranISO, uint32_t* epoch) {
  time_t now = time(nullptr);
  if (now < 1700000000) return false; // jam belum valid

  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 1000)) return false;

  strftime(tanggal, ukuranTanggal, "%d-%m-%Y", &timeinfo);
  strftime(jam, ukuranJam, "%H:%M:%S", &timeinfo);
  strftime(iso, ukuranISO, "%Y-%m-%dT%H:%M:%S+07:00", &timeinfo);
  if (epoch) *epoch = (uint32_t)now;
  return true;
}

// =====================================================
// 24. KIRIM LOG KE GOOGLE SHEETS VIA APPS SCRIPT
// =====================================================

void kirimKeGoogleSheets(String payload) {

  String endpoint = String(SHEETS_WEB_APP_URL);

  if (endpoint.length() < 20 || endpoint.indexOf("/exec") == -1) {
    Serial.println("[Sheets] URL Web App tidak valid atau belum diisi.");
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[Sheets] Wi-Fi tidak tersedia; log tidak terkirim.");
    return;
  }

  DynamicJsonDocument doc(1800);
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    Serial.println("[Sheets] Payload JSON tidak valid.");
    return;
  }

  doc["secret"] = SHEETS_SECRET;

  String body;
  serializeJson(doc, body);

  Serial.println();
  Serial.println("[Sheets] Mengirim data ke Google Sheets...");

  HTTPClient http;
  const char* headerKeys[] = {"Location"};
  http.collectHeaders(headerKeys, 1);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setTimeout(20000);
  http.setReuse(false);

  if (!http.begin(secureClient, endpoint)) {
    Serial.println("[Sheets] Gagal membuka koneksi HTTP.");
    return;
  }

  http.addHeader("Content-Type", "application/json");

  int code = http.POST(body);
  String response = http.getString();
  String redirectURL = http.header("Location");
  http.end();

  Serial.print("[Sheets] POST HTTP: ");
  Serial.println(code);

 
  if (code >= 300 && code < 400 && redirectURL.length() > 0) {
    Serial.println("[Sheets] Redirect Google terdeteksi.");

    HTTPClient httpRedirect;
    httpRedirect.setTimeout(20000);
    httpRedirect.setReuse(false);

    if (!httpRedirect.begin(secureClient, redirectURL)) {
      Serial.println("[Sheets] Gagal membuka URL redirect.");
      return;
    }

    int redirectCode = httpRedirect.GET();
    response = httpRedirect.getString();
    httpRedirect.end();

    Serial.print("[Sheets] REDIRECT HTTP: ");
    Serial.println(redirectCode);
    code = redirectCode;
  }

  Serial.println("[Sheets] Respons Google:");
  Serial.println(response);

  if (code >= 200 && code < 300) {
    DynamicJsonDocument result(1024);
    DeserializationError jsonError = deserializeJson(result, response);

    if (!jsonError && result["success"] == true) {
      Serial.println("[Sheets] DATA BERHASIL DISIMPAN!");
      Serial.print("[Sheets] Nomor baris: ");
      Serial.println(result["row"] | 0);
    } else {
      Serial.println("[Sheets] Respons diterima, tetapi belum terkonfirmasi sukses.");
      Serial.println("[Sheets] Periksa deployment Apps Script dan isi Sheet.");
    }
  } else {
    Serial.print("[Sheets] PENGIRIMAN GAGAL. HTTP ");
    Serial.println(code);
  }

  Serial.println("[Sheets] Proses selesai.");
  Serial.println();
}