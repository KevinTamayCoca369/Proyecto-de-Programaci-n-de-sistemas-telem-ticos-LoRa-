#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>
#include <LoRa.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "SPIFFS.h"
#include "FS.h"

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// TTGO LoRa32 v1.3
#define LORA_SCK   5
#define LORA_MISO  19
#define LORA_MOSI  27
#define LORA_SS    18
#define LORA_RST   23
#define LORA_DIO0  26
#define FREQ       915E6

// Wi-Fi / Servidor
#define WIFI_SSID   "[b]"
#define WIFI_PASS   "Alex4nd3r!!"
#define SERVER_HOST "192.168.0.102"   // IP de tu laptop
#define SERVER_PORT 8000
#define SERVER_PATH "/ingest"

const char* QUEUE_FILE = "/queue.txt";
unsigned long lastWiFiCheck = 0;
unsigned long lastFlushTry  = 0;

// ---- Helpers OLED ----
void oledHeader(const String& line) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0,0);
  display.println(line);
}

void oledBigValues(int co_idx, int aq_idx) {
  // Línea grande: CO actual (valor recibido)
  display.setTextSize(2);               // texto grande
  display.setCursor(0,16);
  display.print("CO:");
  if (co_idx < 100) display.print(" "); // alineación simple
  display.println(co_idx);

  // Línea mediana: AQ actual (valor recibido)
  display.setTextSize(1);
  display.setCursor(0,40);
  display.print("AQ:");
  display.println(aq_idx);
}

const char* levelName(int idx){
  if (idx < 200) return "Adecuado";
  if (idx < 400) return "Moderado";
  if (idx < 650) return "Peligroso";
  return "Critico";
}

void oledFooter(int rssi, bool wifiOK, int co_idx) {
  // Estado (semáforo textual) + RSSI + Wi-Fi
  display.setTextSize(1);
  display.setCursor(64,40);
  display.print(levelName(co_idx));     // semáforo textual basado en CO

  display.setCursor(0,54);
  display.print("RSSI:");
  display.print(rssi);
  display.print("  ");
  display.print(wifiOK ? "WiFi OK" : "WiFi OFF");

  display.display();
}

// ---- Helpers Wi-Fi / cola ----
bool wifiConnected(){ return (WiFi.status() == WL_CONNECTED); }

void wifiEnsure() {
  if (wifiConnected()) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 8000) {
    delay(250);
  }
}

String serverURL() {
  String url = "http://";
  url += SERVER_HOST; url += ":"; url += SERVER_PORT; url += SERVER_PATH;
  return url;
}

void queueAppend(const String& line) {
  File f = SPIFFS.open(QUEUE_FILE, FILE_APPEND);
  if(!f) return;
  f.println(line);
  f.close();
}

void queueFlushOnce() {
  File f = SPIFFS.open(QUEUE_FILE, FILE_READ);
  if(!f) return;
  std::vector<String> lines;
  while(f.available()){
    String ln = f.readStringUntil('\n'); ln.trim();
    if(ln.length()) lines.push_back(ln);
  }
  f.close();
  if(lines.empty()) return;

  HTTPClient http;
  String url = serverURL();
  std::vector<String> remain;

  for(auto &ln : lines){
    if(!wifiConnected()){ remain.push_back(ln); break; }
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    int code = http.POST(ln);
    http.end();
    if(code != 200){ remain.push_back(ln); break; }
  }
  SPIFFS.remove(QUEUE_FILE);
  if(!remain.empty()){
    File w = SPIFFS.open(QUEUE_FILE, FILE_WRITE);
    for(auto &ln : remain) w.println(ln);
    w.close();
  }
}

// ---- LoRa payload ----
bool parsePayload(const String& s, int &co_idx, int &aq_idx){
  // Espera "CdddQddd\n"
  int cPos = s.indexOf('C');
  int qPos = s.indexOf('Q');
  if(cPos<0 || qPos<0 || qPos<=cPos) return false;
  if(qPos+4 > (int)s.length()) return false;
  String c3 = s.substring(cPos+1, cPos+4);
  String q3 = s.substring(qPos+1, qPos+4);
  co_idx = c3.toInt();
  aq_idx = q3.toInt();
  return true;
}

void setup(){
  Serial.begin(115200);

  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) while(1);
  display.clearDisplay(); display.display();

  if(!SPIFFS.begin(true)){ oledHeader("SPIFFS ERROR"); display.display(); while(1); }

  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_SS);
  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);
  LoRa.setSPIFrequency(4E6);
  if(!LoRa.begin(FREQ)){ oledHeader("LoRa ERROR (RX)"); display.display(); while(1); }
  LoRa.setSpreadingFactor(9);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.enableCrc();

  wifiEnsure();
  oledHeader("LoRa OK - RX");
  display.setCursor(0,12); display.println(wifiConnected()?"WiFi OK":"WiFi ...");
  display.display();
}

void loop(){
  if(millis() - lastWiFiCheck > 5000){
    lastWiFiCheck = millis();
    if(!wifiConnected()) wifiEnsure();
  }
  if(wifiConnected() && millis() - lastFlushTry > 7000){
    lastFlushTry = millis();
    queueFlushOnce();
  }

  int sz = LoRa.parsePacket();
  if(!sz) return;

  String s="";
  while(LoRa.available()) s += (char)LoRa.read();
  int rssi = LoRa.packetRssi();

  int co_idx=0, aq_idx=0;
  if(parsePayload(s, co_idx, aq_idx)){
    // 1) OLED: valor actual recibido (grande) + estado + RSSI + Wi-Fi
    oledHeader("RX LoRa  (valor actual)");
    oledBigValues(co_idx, aq_idx);
    oledFooter(rssi, wifiConnected(), co_idx);

    // 2) JSON hacia servidor (sin timestamp; lo pone FastAPI)
    String json = String("{\"co_idx\":")+co_idx+",\"aq_idx\":"+aq_idx+",\"rssi\":"+rssi+"}";

    bool sent = false;
    if(wifiConnected()){
      HTTPClient http;
      String url = serverURL();
      http.begin(url);
      http.addHeader("Content-Type", "application/json");
      int code = http.POST(json);
      http.end();
      sent = (code == 200);
    }
    if(!sent) queueAppend(json);
  }
}
