// =====================================================
// NODE SENSOR - KELOMPOK 12
// Sistem Monitoring dan Deteksi Dini Kebakaran Hutan
// ESP32 + RFM95W + MQ-2 + DHT22 + Flame Sensor
// Versi 5 (konstanta: SIGMA_MIN_ASAP 40, SIGMA_MIN_SUHU 0,8, D2_BAHAYA 21,108)
// Versi 4: ML adaptif MULTIVARIAT (jarak Mahalanobis MQ-2 + DHT22)
// Ambang pada skor D2 berasal dari kuantil chi-square (3 derajat bebas)
// =====================================================

#include <SPI.h>
#include <LoRa.h>
#include <DHT.h>
#include <math.h>
#include "esp_sleep.h"

// ---------------- PIN ESP32 ----------------

#define PIN_SCK       18
#define PIN_MISO      19
#define PIN_MOSI      23

#define PIN_LORA_SS   5
#define PIN_LORA_RST  16
#define PIN_LORA_DIO0 17

#define PIN_DHT_DATA  27
#define PIN_API       33
#define PIN_HEATER    26
#define PIN_MQ2       34

// ---------------- KONFIGURASI SENSOR ----------------

// Berdasarkan hasil pengujian D3 yang dilaporkan
#define API_AKTIF HIGH


// ---------------- KONFIGURASI LORA ----------------

const long LORA_FREQ = 921E6;

const int LORA_SF = 7;
const long LORA_BW = 125E3;
const int LORA_CR = 5;
const int LORA_PREAMBLE = 8;

// ---------------- KONFIGURASI MQ-2 ----------------
// Ambang tetap ini dipakai hanya sebagai CADANGAN selama fase belajar

const int AMBANG_ASAP_WASPADA = 1000;
const int AMBANG_ASAP_BAHAYA  = 1800;
const int MARGIN_ASAP = 150;

// Pemanasan sementara setiap kali node bangun.
// Sesuaikan dengan hasil pengujian dan kebutuhan sensor.
const unsigned long WARMUP_MS = 40000;

// ---------------- KONFIGURASI SUHU ----------------

const float AMBANG_SUHU_WASPADA = 38.0;

// ---------------- INTERVAL ADAPTIF ----------------

const int AMAN_BERTURUT_MIN = 3;

const uint32_t INTERVAL_AMAN_S = 300;   // 5 menit
const uint32_t INTERVAL_CEPAT_S = 60;   // 1 menit

const unsigned long INTERVAL_KIRIM_API_MS = 5000;

// ---------------- MACHINE LEARNING ADAPTIF (MULTIVARIAT) ----------------

// Fase belajar: jumlah pembacaan normal yang dikumpulkan dulu.
// Selama fase ini aturan ambang tetap (cadangan) yang dipakai.
// Mode validasi (pengambilan data 6 jam): 60 sampel, satu siklus (tidur 30 s + pemanasan 40 s + proses) sekitar 75-80 detik
// => fase belajar sekitar 75-80 menit. Untuk pemakaian nyata: 288 sampel dengan interval 300 detik.
const int SAMPEL_BELAJAR_MIN = 13;   // DEMO: 13 sampel x ~71 detik = sekitar 15 menit (nilai validasi: 60)
const uint32_t INTERVAL_BELAJAR_S = 30;

// MODE_VALIDASI = true  : interval tetap pendek (INTERVAL_VALIDASI_S) walau kondisi Aman, agar data cukup rapat
// MODE_VALIDASI = false : interval adaptif normal (300 detik bila Aman) untuk pemakaian nyata
const bool MODE_VALIDASI = false;  // DEMO: interval adaptif (300 detik bila Aman). Validasi memakai true
const uint32_t INTERVAL_VALIDASI_S = 30;

// Jendela adaptasi (semakin besar, semakin lambat beradaptasi)
// Harus lebih besar atau sama dengan SAMPEL_BELAJAR_MIN
const int N_JENDELA = 288;

// Skor D2 = (x - mean)^T * Sigma^-1 * (x - mean), x = [asap, suhu, lembap]
// Pada kondisi normal D2 mengikuti chi-square dengan 3 derajat kebebasan.
// Nilai ambang = kuantil chi-square (periksa: scipy.stats.chi2.ppf(p, 3))
const float D2_WASPADA       = 11.345f;  // p = 0,99
const float D2_WASPADA_TURUN = 7.815f;   // p = 0,95 (histeresis: syarat kembali Aman)
const float D2_BAHAYA        = 21.108f;  // p = 0,9999 (alternatif: 16.266 untuk p = 0,999)

// Simpangan baku minimum (mencegah alarm palsu saat data sangat stabil)
const float SIGMA_MIN_ASAP   = 40.0;   // poin ADC, sesuaikan dengan noise Anda
const float SIGMA_MIN_SUHU   = 0.8;    // derajat C (akurasi DHT22 +-0,5; 0,8 melebarkan rentang Waspada)
const float SIGMA_MIN_LEMBAP = 2.0;    // %RH (akurasi DHT22)

// Pengaman korelasi antar-sensor
const float RHO_MAKS = 0.9f;            // korelasi dibatasi |rho| <= 0,9
// Versi 6: syarat arah kebakaran = z-asap atau z-suhu > Z_ARAH_MIN (versi 5: cukup di atas rata-rata)
const float Z_ARAH_MIN = 1.0f;
const float DET_KORELASI_MIN = 0.05f;   // bila matriks korelasi hampir singular, korelasi diabaikan

// Penyesuaian ambang otomatis (opsional). false = pakai ambang chi-square apa adanya.
// true  = setelah fase belajar, node mengumpulkan KAL_N nilai D2 lalu
//         ambang Waspada = max(D2_WASPADA, persentil KAL_PERSENTIL dari D2 itu),
//         ambang Bahaya  = max(D2_BAHAYA, KAL_FAKTOR_BAHAYA x ambang Waspada)
const bool  AMBANG_OTOMATIS   = false;
const int   KAL_N             = 100;
const float KAL_PERSENTIL     = 0.99f;
const float KAL_FAKTOR_BAHAYA = 1.5f;

// Batas darurat: selalu BAHAYA, apa pun hasil belajar
const int   BATAS_ASAP_DARURAT = 1800;
const float BATAS_SUHU_DARURAT = 55.0;

// Baseline asap tidak boleh naik lebih dari 1,5x dari hasil fase belajar
const float DRIFT_ASAP_MAKS = 1.5;

// ---------------- IDENTITAS NODE ----------------

const char* ID_NODE = "N1";

// ---------------- PENYIMPANAN RTC ----------------

RTC_DATA_ATTR int amanBerturut = 0;
RTC_DATA_ATTR int statusLalu = 0;
RTC_DATA_ATTR uint32_t sequence = 0;

// Baseline multivariat: rata-rata dan kovarians [asap, suhu, lembap]
// Urutan kovarians: aa, as, al, ss, sl, ll
struct Baseline {
  uint32_t n;
  float mean[3];
  float cov[6];
};

const int IDX_COV[3][3] = {
  {0, 1, 2},
  {1, 3, 4},
  {2, 4, 5}
};

RTC_DATA_ATTR Baseline bl = {0, {0, 0, 0}, {0, 0, 0, 0, 0, 0}};

// Ambang aktif (bisa diubah oleh penyesuaian otomatis)
RTC_DATA_ATTR float ambangW = D2_WASPADA;
RTC_DATA_ATTR float ambangB = D2_BAHAYA;
RTC_DATA_ATTR float kalD2[KAL_N] = {0};
RTC_DATA_ATTR int kalN = 0;
RTC_DATA_ATTR bool kalSelesai = false;

RTC_DATA_ATTR int anomaliBerturut = 0;
RTC_DATA_ATTR float asapAcuan = 0.0f;

// ---------------- OBJEK DAN VARIABEL ----------------

DHT dht(PIN_DHT_DATA, DHT22);

bool loraSiap = false;

unsigned long waktuMulai = 0;

// =====================================================
// INISIALISASI LORA
// =====================================================

bool mulaiLoRa() {

  Serial.println("[LoRa] Memulai inisialisasi...");

  SPI.begin(
    PIN_SCK,
    PIN_MISO,
    PIN_MOSI,
    PIN_LORA_SS
  );

  LoRa.setPins(
    PIN_LORA_SS,
    PIN_LORA_RST,
    PIN_LORA_DIO0
  );

  LoRa.setSPIFrequency(1E6);

  if (!LoRa.begin(LORA_FREQ)) {

    Serial.println("[LoRa] INISIALISASI GAGAL");

    return false;
  }

  LoRa.setSpreadingFactor(LORA_SF);
  LoRa.setSignalBandwidth(LORA_BW);
  LoRa.setCodingRate4(LORA_CR);
  LoRa.setPreambleLength(LORA_PREAMBLE);
  LoRa.setTxPower(17);
  LoRa.enableCrc();

  Serial.println("[LoRa] BERHASIL TERHUBUNG");

  return true;
}

// =====================================================
// PEMBACAAN FLAME SENSOR
// =====================================================

int bacaFlameRaw() {

  return digitalRead(PIN_API);
}

bool bacaApi() {

  // Membaca beberapa sampel untuk mengurangi pemicu sesaat
  for (int i = 0; i < 3; i++) {

    if (bacaFlameRaw() != API_AKTIF) {
      return false;
    }

    delay(20);
  }

  return true;
}

// =====================================================
// PEMBACAAN MQ-2
// =====================================================

int bacaMQ2() {

  long total = 0;

  for (int i = 0; i < 16; i++) {

    total += analogRead(PIN_MQ2);

    delay(5);
  }

  return total / 16;
}

// =====================================================
// PEMBACAAN DHT22
// =====================================================

void bacaDHT(float &suhu, float &lembap) {

  suhu = dht.readTemperature();
  lembap = dht.readHumidity();

  if (isnan(suhu) || isnan(lembap)) {

    delay(500);

    suhu = dht.readTemperature();
    lembap = dht.readHumidity();
  }
}

// =====================================================
// PENENTUAN STATUS DENGAN AMBANG TETAP (CADANGAN)
// 0 = AMAN
// 1 = WASPADA
// 2 = BAHAYA
// =====================================================

int tentukanStatus(
  bool api,
  int asap,
  float suhu,
  bool mqSiap
) {

  // Api langsung menghasilkan status BAHAYA
  if (api) {
    return 2;
  }

  // Asap melewati ambang bahaya
  if (mqSiap && asap >= AMBANG_ASAP_BAHAYA) {
    return 2;
  }

  int ambangWaspada = AMBANG_ASAP_WASPADA;

  // Margin untuk mengurangi perubahan status bolak-balik
  if (statusLalu >= 1) {
    ambangWaspada -= MARGIN_ASAP;
  }

  // Asap atau suhu melewati ambang waspada
  if (mqSiap && asap >= ambangWaspada) {
    return 1;
  }

  if (!isnan(suhu) && suhu >= AMBANG_SUHU_WASPADA) {
    return 1;
  }

  // Kembali AMAN hanya setelah kondisi turun di bawah ambang
  if (statusLalu >= 1) {

    if (mqSiap &&
        asap >= AMBANG_ASAP_WASPADA - MARGIN_ASAP) {
      return 1;
    }

    if (!isnan(suhu) &&
        suhu >= AMBANG_SUHU_WASPADA - 1.0) {
      return 1;
    }
  }

  return 0;
}

// =====================================================
// MACHINE LEARNING ADAPTIF MULTIVARIAT
// Hanya untuk MQ-2 (asap) dan DHT22 (suhu, kelembapan)
// =====================================================

float skorD2 = -1.0f;   // skor terakhir; -1 bila tidak dihitung

// Pembaruan baseline online (rata-rata dan kovarians bergerak eksponensial)
void updateBaseline(const float x[3]) {

  if (bl.n == 0) {
    bl.n = 1;

    for (int i = 0; i < 3; i++) {
      bl.mean[i] = x[i];
    }

    for (int k = 0; k < 6; k++) {
      bl.cov[k] = 0;
    }

    return;
  }

  if (bl.n < (uint32_t)N_JENDELA) {
    bl.n++;
  }

  float alpha = 1.0f / bl.n;
  float d[3];

  for (int i = 0; i < 3; i++) {
    d[i] = x[i] - bl.mean[i];
  }

  for (int i = 0; i < 3; i++) {
    bl.mean[i] += alpha * d[i];
  }

  for (int i = 0; i < 3; i++) {
    for (int j = i; j < 3; j++) {

      int k = IDX_COV[i][j];

      bl.cov[k] = (1.0f - alpha) *
                  (bl.cov[k] + alpha * d[i] * d[j]);
    }
  }
}

// Skor Mahalanobis D2. z[] = selisih terbakukan tiap sensor (untuk log).
float hitungSkor(const float x[3], float z[3]) {

  const float sigmaMin[3] = {
    SIGMA_MIN_ASAP, SIGMA_MIN_SUHU, SIGMA_MIN_LEMBAP
  };

  float rsd[3];
  float sd[3];

  for (int i = 0; i < 3; i++) {

    float v = bl.cov[IDX_COV[i][i]];

    rsd[i] = (v > 0) ? sqrtf(v) : 0.0f;
    sd[i]  = (rsd[i] < sigmaMin[i]) ? sigmaMin[i] : rsd[i];

    z[i] = (x[i] - bl.mean[i]) / sd[i];
  }

  // Korelasi dari data (dibatasi), lalu diperiksa apakah masih layak dibalik
  double a = 0, b = 0, c = 0;   // a = r(asap,suhu), b = r(asap,lembap), c = r(suhu,lembap)

  if (rsd[0] > 1e-3f && rsd[1] > 1e-3f && rsd[2] > 1e-3f) {

    a = bl.cov[IDX_COV[0][1]] / (rsd[0] * rsd[1]);
    b = bl.cov[IDX_COV[0][2]] / (rsd[0] * rsd[2]);
    c = bl.cov[IDX_COV[1][2]] / (rsd[1] * rsd[2]);

    if (a >  RHO_MAKS) a =  RHO_MAKS;
    if (a < -RHO_MAKS) a = -RHO_MAKS;
    if (b >  RHO_MAKS) b =  RHO_MAKS;
    if (b < -RHO_MAKS) b = -RHO_MAKS;
    if (c >  RHO_MAKS) c =  RHO_MAKS;
    if (c < -RHO_MAKS) c = -RHO_MAKS;
  }

  double det = 1.0 + 2.0 * a * b * c - a * a - b * b - c * c;

  if (det < DET_KORELASI_MIN) {
    a = 0; b = 0; c = 0;
    det = 1.0;
  }

  // Invers matriks korelasi 3x3 [[1,a,b],[a,1,c],[b,c,1]]
  double i00 = (1.0 - c * c) / det;
  double i11 = (1.0 - b * b) / det;
  double i22 = (1.0 - a * a) / det;
  double i01 = (b * c - a) / det;
  double i02 = (a * c - b) / det;
  double i12 = (a * b - c) / det;

  double d2 =
      i00 * z[0] * z[0] +
      i11 * z[1] * z[1] +
      i22 * z[2] * z[2] +
      2.0 * (i01 * z[0] * z[1] +
             i02 * z[0] * z[2] +
             i12 * z[1] * z[2]);

  if (d2 < 0) d2 = 0;

  return (float)d2;
}

// Level: 0 normal, 1 waspada, 2 bahaya
int levelDariML(const float x[3], float &skor, float z[3]) {

  skor = hitungSkor(x, z);

  // Hanya penyimpangan ke arah kebakaran: asap ATAU suhu naik nyata di atas rata-rata
  // (minimal Z_ARAH_MIN simpangan baku). Kelembapan turun saja, atau suhu/kelembapan
  // turun, bukan tanda kebakaran sehingga tidak menaikkan status.
  bool arahKebakaran = (z[0] > Z_ARAH_MIN) || (z[1] > Z_ARAH_MIN);

  if (!arahKebakaran) {
    return 0;
  }

  // Histeresis: bila sebelumnya sudah siaga, syarat turun lebih longgar
  float ambangTurun = (statusLalu >= 1) ? D2_WASPADA_TURUN : ambangW;

  if (skor >= ambangB) {
    return 2;
  }

  if (skor >= ambangTurun) {
    return 1;
  }

  return 0;
}

// Penyesuaian ambang otomatis (opsional)
void catatKalibrasi(float skor) {

  if (!AMBANG_OTOMATIS || kalSelesai) {
    return;
  }

  // Nilai ekstrem tidak ikut dihitung sebagai "normal"
  if (skor >= D2_BAHAYA) {
    return;
  }

  kalD2[kalN++] = skor;

  if (kalN < KAL_N) {
    return;
  }

  // Urutkan salinan (insertion sort)
  float t[KAL_N];

  for (int i = 0; i < KAL_N; i++) {
    t[i] = kalD2[i];
  }

  for (int i = 1; i < KAL_N; i++) {

    float v = t[i];
    int j = i - 1;

    while (j >= 0 && t[j] > v) {
      t[j + 1] = t[j];
      j--;
    }

    t[j + 1] = v;
  }

  int idx = (int)ceilf(KAL_PERSENTIL * KAL_N) - 1;

  if (idx < 0) idx = 0;
  if (idx >= KAL_N) idx = KAL_N - 1;

  ambangW = (t[idx] > D2_WASPADA) ? t[idx] : D2_WASPADA;

  float b = KAL_FAKTOR_BAHAYA * ambangW;

  ambangB = (b > D2_BAHAYA) ? b : D2_BAHAYA;

  kalSelesai = true;

  Serial.printf(
    "[ML] Kalibrasi selesai: ambang Waspada=%.2f Bahaya=%.2f\n",
    ambangW, ambangB
  );
}

int tentukanStatusML(
  bool api,
  int asap,
  float suhu,
  float lembap,
  bool &fasaBelajar
) {

  fasaBelajar = (bl.n < (uint32_t)SAMPEL_BELAJAR_MIN);

  skorD2 = -1.0f;

  // Batas keselamatan selalu aktif
  if (api) {
    return 2;
  }

  if (asap >= BATAS_ASAP_DARURAT) {
    return 2;
  }

  if (!isnan(suhu) && suhu >= BATAS_SUHU_DARURAT) {
    return 2;
  }

  
  if (fasaBelajar) {
    return tentukanStatus(false, asap, suhu, true);
  }

  
  float x[3] = {
    (float)asap,
    isnan(suhu)   ? bl.mean[1] : suhu,
    isnan(lembap) ? bl.mean[2] : lembap
  };

  float z[3];
  float skor;

  int level = levelDariML(x, skor, z);

  skorD2 = skor;

  catatKalibrasi(skor);

  Serial.printf(
    "[ML] z-asap=%.2f z-suhu=%.2f z-lembap=%.2f | skor D2=%.2f (W>=%.2f, B>=%.2f)\n",
    z[0], z[1], z[2], skor, ambangW, ambangB
  );

  if (level == 0) {
    anomaliBerturut = 0;
    return 0;
  }

  anomaliBerturut++;

 
  bool terkonfirmasi = (anomaliBerturut >= 2 || statusLalu >= 1);

  if (level == 2) {
    return terkonfirmasi ? 2 : 1;
  }

  return terkonfirmasi ? 1 : 0;
}

// =====================================================
// PENGIRIMAN PAKET LORA
// Format:
// id,sequence,status,asap,suhu,lembap,api,skor
// =====================================================

void kirimPaket(
  int status,
  int asap,
  float suhu,
  float lembap,
  bool api,
  float skor
) {

  char pesan[110];

  if (isnan(suhu)) {
    suhu = -99;
  }

  if (isnan(lembap)) {
    lembap = -99;
  }

  snprintf(
    pesan,
    sizeof(pesan),
    "%s,%lu,%d,%d,%.1f,%.1f,%d,%.2f",
    ID_NODE,
    (unsigned long)sequence++,
    status,
    asap,
    suhu,
    lembap,
    api ? 1 : 0,
    skor
  );

  if (!loraSiap) {

    Serial.println("[TX] GAGAL: LoRa belum siap");
    return;
  }

  LoRa.beginPacket();
  LoRa.print(pesan);

  int hasil = LoRa.endPacket();

  if (hasil == 1) {
    Serial.print("[TX] BERHASIL: ");
  } else {
    Serial.print("[TX] GAGAL: ");
  }

  Serial.println(pesan);
}

// =====================================================
// PERINGATAN API SEGERA
// =====================================================

void kirimPeringatanApi() {

  Serial.println("[FLAME] API TERDETEKSI!");
  Serial.println("[ALARM] Mengirim peringatan segera");

  kirimPaket(
    2,
    -1,
    NAN,
    NAN,
    true,
    -1.0f
  );
}

// =====================================================
// PEMANASAN MQ-2
// =====================================================

void pemanasanMQ2() {

  Serial.println("[MQ2] Pemanasan dimulai");

  unsigned long awal = millis();

  while (millis() - awal < WARMUP_MS) {

  
    if (bacaApi()) {
      kirimPeringatanApi();

    
      while (bacaApi()) {
        delay(100);
      }
    }

    delay(50);
  }

  Serial.println("[MQ2] Pemanasan selesai");
}

// =====================================================
// PROSES MASUK DEEP SLEEP
// =====================================================

void masukDeepSleep(uint32_t intervalDetik) {

  Serial.println();
  Serial.println("[SYSTEM] Menyiapkan Deep Sleep");

  digitalWrite(PIN_HEATER, LOW);

  if (loraSiap) {
    LoRa.sleep();
  }

  Serial.printf(
    "[SYSTEM] Interval tidur: %lu detik\n",
    (unsigned long)intervalDetik
  );

  Serial.println("[SYSTEM] Flame Sensor tetap menjadi sumber wake-up");

  
  esp_sleep_enable_timer_wakeup(
    (uint64_t)intervalDetik * 1000000ULL
  );

  
  if (!bacaApi()) {

    esp_sleep_enable_ext0_wakeup(
      (gpio_num_t)PIN_API,
      1
    );
  }

  Serial.flush();

  esp_deep_sleep_start();
}

// =====================================================
// SETUP
// =====================================================

void setup() {

  Serial.begin(115200);

  delay(1000);

  Serial.println();
  Serial.println("====================================");
  Serial.println("       NODE SENSOR KELOMPOK 12");
  Serial.println("====================================");

  waktuMulai = millis();

  // Flame Sensor aktif HIGH
  pinMode(PIN_API, INPUT_PULLDOWN);

  // MOSFET pemanas MQ-2
  pinMode(PIN_HEATER, OUTPUT);
  digitalWrite(PIN_HEATER, HIGH);

  // ADC MQ-2
  analogReadResolution(12);

  analogSetPinAttenuation(
    PIN_MQ2,
    ADC_11db
  );

  // DHT22
  dht.begin();

  // Informasi penyebab bangun
  esp_sleep_wakeup_cause_t penyebab =
    esp_sleep_get_wakeup_cause();

  if (penyebab == ESP_SLEEP_WAKEUP_EXT0) {
    Serial.println("[NODE] Bangun karena Flame Sensor");
  }
  else if (penyebab == ESP_SLEEP_WAKEUP_TIMER) {
    Serial.println("[NODE] Bangun karena timer");
  }
  else {
    Serial.println("[NODE] Bangun karena reset/awal");
  }

  loraSiap = mulaiLoRa();

  // Bangun karena Flame Sensor berarti api sudah terdeteksi
  bool bangunKarenaApi = (penyebab == ESP_SLEEP_WAKEUP_EXT0);
  bool api = bangunKarenaApi || bacaApi();

  if (api) {
    kirimPeringatanApi();

    
    while (bacaApi()) {
      delay(100);
    }

    Serial.println("[FLAME] Input kembali tidak aktif");
  }

  // Pemanasan MQ-2
  pemanasanMQ2();

  // Pembacaan sensor
  int asap = bacaMQ2();

  float suhu = NAN;
  float lembap = NAN;

  bacaDHT(suhu, lembap);

  // Pemeriksaan api terakhir
  api = bacaApi();

  
  bool fasaBelajar = false;

  int status = tentukanStatusML(
    api,
    asap,
    suhu,
    lembap,
    fasaBelajar
  );

  
  if (bangunKarenaApi && status < 1) {
    status = 1;
  }

  
  bool normal = (status == 0) &&
                !api &&
                !bangunKarenaApi &&
                anomaliBerturut == 0;

  
  if (asapAcuan > 0 && asap > asapAcuan * DRIFT_ASAP_MAKS) {
    normal = false;
  }

  if (normal) {

    
    if (!isnan(suhu) && !isnan(lembap)) {

      float x[3] = {(float)asap, suhu, lembap};

      updateBaseline(x);
    }

    
    if (asapAcuan == 0 &&
        bl.n >= (uint32_t)SAMPEL_BELAJAR_MIN) {
      asapAcuan = bl.mean[0];
    }
  }

  
  kirimPaket(
    status,
    asap,
    suhu,
    lembap,
    api,
    skorD2
  );

  
  if (status == 0) {
    amanBerturut++;
  } else {
    amanBerturut = 0;
  }

  statusLalu = status;

  
  uint32_t interval;

  if (status == 0 && fasaBelajar) {

    interval = INTERVAL_BELAJAR_S;
  }
  else if (MODE_VALIDASI) {

    interval = INTERVAL_VALIDASI_S;
  }
  else if (status == 0 &&
           anomaliBerturut == 0 &&
           amanBerturut >= AMAN_BERTURUT_MIN) {

    interval = INTERVAL_AMAN_S;
  }
  else {

    interval = INTERVAL_CEPAT_S;
  }

  Serial.println();
  Serial.println("====================================");
  Serial.println("          HASIL PEMBACAAN");
  Serial.println("====================================");

  Serial.printf("[MQ2] ADC: %d\n", asap);
  Serial.printf("[DHT22] Suhu: %.1f C\n", suhu);
  Serial.printf("[DHT22] Kelembapan: %.1f %%\n", lembap);
  Serial.printf("[FLAME] D3: %d\n", bacaFlameRaw());
  Serial.printf("[FLAME] Api: %s\n", api ? "YA" : "TIDAK");

  Serial.printf(
    "[ML] Fase: %s | sampel: %lu/%d\n",
    fasaBelajar ? "BELAJAR" : "AKTIF",
    (unsigned long)bl.n,
    SAMPEL_BELAJAR_MIN
  );
  Serial.printf("[ML] Asap   mean=%.1f sd=%.1f\n",
                bl.mean[0], sqrtf(bl.cov[0] > 0 ? bl.cov[0] : 0));
  Serial.printf("[ML] Suhu   mean=%.2f sd=%.2f\n",
                bl.mean[1], sqrtf(bl.cov[3] > 0 ? bl.cov[3] : 0));
  Serial.printf("[ML] Lembap mean=%.1f sd=%.2f\n",
                bl.mean[2], sqrtf(bl.cov[5] > 0 ? bl.cov[5] : 0));
  Serial.printf("[ML] Skor D2 = %.2f\n", skorD2);

  Serial.print("[STATUS] ");

  if (status == 0) {
    Serial.println("AMAN");
  }
  else if (status == 1) {
    Serial.println("WASPADA");
  }
  else {
    Serial.println("BAHAYA");
  }

  Serial.printf(
    "[SYSTEM] Aman berturut-turut: %d\n",
    amanBerturut
  );

  
  masukDeepSleep(interval);
}

// =====================================================
// LOOP
// =====================================================

void loop() {
  
}