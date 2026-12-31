// ARAC KARTI: Wi-Fi CSI gecidi + sensorler + Firebase
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <ESP_I2S.h>

// ===== Sensoru bagladikca false yerine true yaz =====
const bool PIEZO_VAR = true;
const bool IVME_VAR  = true;
const bool MIK_VAR   = true;
const bool LORA_VAR  = false;

const char* WIFI_ADI   = "Robot";
const char* WIFI_SIFRE = "fatma.6333";   // hotspot sifreni yaz
const char* URL = "https://deprem-6164c-default-rtdb.europe-west1.firebasedatabase.app/robot.json";

WiFiUDP udp;
I2SClass mik;
HardwareSerial E32(2);

volatile int csiSonuc = 0, csiHareket = 0, piezoTepe = 0;
volatile float csiDeger = 0, ivmeTepe = 0, sesSeviye = 0;
char loraMesaj[101] = "";
volatile unsigned long loraZaman = 0;
bool ivmeHazir = false, mikHazir = false;

void ivmeYaz(byte kayit, byte deger) {
  Wire.beginTransmission(0x53);
  Wire.write(kayit);
  Wire.write(deger);
  Wire.endTransmission();
}

void ivmeOku() {
  Wire.beginTransmission(0x53);
  Wire.write(0x32);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(0x53, 6) != 6) return;
  float kare = 0;
  for (int i = 0; i < 3; i++) {
    uint8_t dusuk = Wire.read(), yuksek = Wire.read();
    float g = (int16_t)(dusuk | (yuksek << 8)) * 0.0039f;
    kare += g * g;
  }
  float sarsinti = fabsf(sqrtf(kare) - 1.0f);   // duruyorken 0'a yakin
  if (sarsinti > ivmeTepe) ivmeTepe = sarsinti;
}

void mikOku() {
  static int32_t veri[256];
  int n = mik.readBytes((char*)veri, sizeof(veri)) / 4;
  if (n <= 0) return;
  int64_t toplam = 0, fark = 0;
  for (int i = 0; i < n; i++) toplam += veri[i] >> 14;
  int32_t ort = toplam / n;
  for (int i = 0; i < n; i++) fark += abs((veri[i] >> 14) - ort);
  float s = fark / n;
  if (s > sesSeviye) sesSeviye = s;
}

void loraOku() {
  static char satir[101];
  static int boy = 0;
  while (E32.available()) {
    char c = E32.read();
    if (c == '\n') {
      satir[boy] = 0;
      strcpy(loraMesaj, satir);
      loraZaman = millis();
      boy = 0;
    } else if (c >= 32 && c != '"' && c != '\\' && boy < 100) {
      satir[boy++] = c;
    }
  }
}

void sensorGorevi(void*) {
  while (true) {
    if (PIEZO_VAR) piezoTepe = max((int)piezoTepe, (int)analogRead(35));
    if (ivmeHazir) ivmeOku();
    if (mikHazir) mikOku();
    if (LORA_VAR) loraOku();
    delay(5);
  }
}

void gonderGorevi(void*) {
  while (true) {
    delay(2000);
    if (WiFi.status() != WL_CONNECTED) continue;

    String j = "{\"sensorler\":{\"zaman\":{\".sv\":\"timestamp\"}";
    if (PIEZO_VAR) j += ",\"titresim\":" + String(piezoTepe);
    if (ivmeHazir) j += ",\"ivme\":" + String(ivmeTepe, 3);
    if (mikHazir)  j += ",\"ses\":" + String(sesSeviye, 0);
    if (LORA_VAR) {
      bool var = loraZaman && millis() - loraZaman < 5000;
      j += ",\"lora\":\"" + String(var ? loraMesaj : "YOK") + "\"";
    }
    j += "}";
    if (csiSonuc) {
      j += ",\"csi\":{\"hareket\":" + String(csiHareket) + ",\"deger\":" + String(csiDeger, 4) +
           ",\"zaman\":{\".sv\":\"timestamp\"}}";
    }
    j += "}";
    piezoTepe = 0;
    ivmeTepe = 0;
    sesSeviye = 0;
    csiSonuc = 0;
    csiHareket = 0;

    WiFiClientSecure istemci;
    istemci.setInsecure();
    HTTPClient http;
    if (http.begin(istemci, URL)) {
      Serial.println("Firebase -> " + String(http.sendRequest("PATCH", j)));
      Serial.println(j);
      http.end();
    }
  }
}

void setup() {
  
  Serial.begin(115200);

  if (IVME_VAR) {
    Wire.begin(21, 22);
    Wire.beginTransmission(0x53);
    ivmeHazir = Wire.endTransmission() == 0;
    if (ivmeHazir) { ivmeYaz(0x2D, 0x08); ivmeYaz(0x31, 0x08); }
    Serial.println(ivmeHazir ? "Ivmeolcer hazir" : "Ivmeolcer BULUNAMADI");
  }
  if (MIK_VAR) {
    mik.setPins(26, 25, -1, 32);   // SCK, WS, -, SD
    mikHazir = mik.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_32BIT,
                         I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT);
    Serial.println(mikHazir ? "Mikrofon hazir" : "Mikrofon BASLAMADI");
  }
  if (LORA_VAR) {
    pinMode(13, OUTPUT); digitalWrite(13, LOW);   // M0
    pinMode(27, OUTPUT); digitalWrite(27, LOW);   // M1
    delay(500);
    E32.begin(9600, SERIAL_8N1, 16, 17);
  }

  WiFi.mode(WIFI_AP_STA);
    WiFi.mode(WIFI_STA);
  int sayi = WiFi.scanNetworks();
  for (int i = 0; i < sayi; i++) Serial.println("Ag: " + WiFi.SSID(i));
  WiFi.begin(WIFI_ADI, WIFI_SIFRE);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println(" Internet var");
  WiFi.softAP("CSI_TX", "12345678", WiFi.channel());
  WiFi.setSleep(false);
  udp.begin(3333);
  xTaskCreate(sensorGorevi, "sensor", 4096, NULL, 1, NULL);
  xTaskCreate(gonderGorevi, "gonder", 12000, NULL, 1, NULL);
}

void loop() {
  if (!udp.parsePacket()) { delay(1); return; }
  char b[32];
  int n = udp.read(b, 31);
  while (udp.available()) udp.read();
  if (n <= 0) return;
  b[n] = 0;

  int h;
  float d;
  if (sscanf(b, "D,%d,%f", &h, &d) == 2) {
    if (h) csiHareket = 1;
    csiDeger = d;
    csiSonuc++;
  } else {
    udp.beginPacket(udp.remoteIP(), udp.remotePort());
    udp.write('k');
    udp.endPacket();
  }
}