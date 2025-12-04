#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <DHT.h>
#include <ESP32Servo.h>
#include <LiquidCrystal_I2C.h>
#include <SPI.h>
#include <MFRC522.h>

// ********** PINES **********
#define RELAY1   26
#define RELAY2   27
#define RELAY3   14
#define PIR_PIN  33
#define DHT_PIN   16
#define SERVO_PIN 25

// Motor
#define IN1  2
#define IN2  4
#define ENA  5

// RFID (PINES CORREGIDOS)
#define SS_PIN 21  // SDA / SS
#define RST_PIN 22    // Reset

MFRC522 mfrc522(SS_PIN, RST_PIN);

// LCD I2C
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ********** ESTADOS **********
const bool ACTIVE_LOW = true;
bool relay2State = false;
bool relay3State = false;
bool motorState = false;

String currentUser = "Desconocido";

// ----------------------------
// CONTROL DE PUERTA
// ----------------------------

enum DoorMode { AUTOMATIC, MANUAL, RFID_LOCKED };
DoorMode doorMode = AUTOMATIC;

unsigned long rfidLockStart = 0;
const unsigned long RFID_LOCK_TIME = 4000;

Servo doorServo;
int doorAngle = 0;
const int OPEN_ANGLE = 90;
const int CLOSED_ANGLE = 0;

void setDoor(bool open, DoorMode source) {

  if (doorMode == RFID_LOCKED && source != RFID_LOCKED) return;

  if (doorMode == MANUAL && source == AUTOMATIC) return;

  doorAngle = open ? OPEN_ANGLE : CLOSED_ANGLE;
  doorServo.write(doorAngle);

  if (source == RFID_LOCKED) {
    doorMode = RFID_LOCKED;
    rfidLockStart = millis();
  }
  else if (source == MANUAL) {
    doorMode = MANUAL;
  }
  else if (source == AUTOMATIC) {
    if (doorMode != MANUAL && doorMode != RFID_LOCKED)
      doorMode = AUTOMATIC;
  }
}

void updateRFIDLock() {
  if (doorMode == RFID_LOCKED) {
    if (millis() - rfidLockStart >= RFID_LOCK_TIME) {
      doorMode = AUTOMATIC;
    }
  }
}

// -----------------------------------------------------

inline void writeRelay(uint8_t pin, bool on) {
  digitalWrite(pin, ACTIVE_LOW ? !on : on);
}

// PIR
const unsigned long PIR_HOLD_MS = 15000;
unsigned long lastMotionMs = 0;
bool pirDetected = false;

// DHT11
#define DHTTYPE DHT11
DHT dht(DHT_PIN, DHTTYPE);
float lastTemp = NAN, lastHum = NAN;
unsigned long lastDhtRead = 0;
const unsigned long DHT_INTERVAL = 2000;

// MOTOR
void motorControl(bool on, int speed = 255) {
  if (on) {
    digitalWrite(ENA, HIGH);
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);
    ledcWrite(0, speed);
  } else {
    digitalWrite(ENA, LOW);
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
  }
}

// WiFi
const char* WIFI_SSID = "Huawei de Samy";
const char* WIFI_PASS = "samy12344";
WebServer server(80);

bool isWiFiConnected = false;

void checkWiFiConnection() {
  if (WiFi.status() != WL_CONNECTED && isWiFiConnected)
    WiFi.reconnect();
  if (WiFi.status() == WL_CONNECTED)
    isWiFiConnected = true;
}

// HTML
String htmlPage() {
  String s;
  s.reserve(4000);

  s += F(
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>ESP32 Control</title>"
    "<style>"
    "body{font-family:sans-serif;max-width:720px;margin:24px auto;padding:0 12px}"
    ".card{border:1px solid #ccc;border-radius:12px;padding:16px;margin:12px 0}"
    "button{padding:10px 16px;border-radius:10px;border:1px solid #999;cursor:pointer;margin:4px 6px}"
    ".on{background:#dff5d8}.off{background:#ffe3e3}"
    "</style></head><body>"

    "<h2>Casa Inteligente</h2>"

    "<div class='card'><h3>Usuario RFID</h3>"
    "Actual: <b id='usr'>--</b></div>"

    "<div class='card'><h3>Ambiente</h3>"
    "Temperatura: <b id='t'>--</b> °C<br>"
    "Humedad: <b id='h'>--</b> %<br>"
    "PIR: <b id='pir'>--</b></div>"

    "<div class='card'><h3>Focos</h3>"
    "<p>Foco 1 (PIR): Automático</p>"
    "Foco 2: <b id='r2'>--</b><br>"
    "<button onclick=\"act('r2','on')\" class='on'>Encender</button>"
    "<button onclick=\"act('r2','off')\" class='off'>Apagar</button><br><br>"
    "Foco 3: <b id='r3'>--</b><br>"
    "<button onclick=\"act('r3','on')\" class='on'>Encender</button>"
    "<button onclick=\"act('r3','off')\" class='off'>Apagar</button></div>"

    "<div class='card'><h3>Modo de Puerta</h3>"
    "Modo actual: <b id='mode'>--</b><br><br>"
    "<button onclick=\"fetch('/mode/manual').then(load)\" class='on'>Manual</button>"
    "<button onclick=\"fetch('/mode/auto').then(load)\" class='off'>Automático</button></div>"

    "<div class='card'><h3>Puerta</h3>"
    "Ángulo: <b id='ang'>--</b>°<br>"
    "<button onclick=\"fetch('/door/open').then(load)\" class='on'>Abrir</button>"
    "<button onclick=\"fetch('/door/close').then(load)\" class='off'>Cerrar</button></div>"

    "<div class='card'><h3>Motor</h3>"
    "Estado: <b id='motorState'>--</b><br>"
    "<button onclick=\"act('motor','on')\" class='on'>Encender</button>"
    "<button onclick=\"act('motor','off')\" class='off'>Apagar</button></div>"

    "<script>"
    "function act(r,a){fetch('/'+r+'/'+a).then(load)}"
    "async function load(){"
    "const r=await fetch('/status');const j=await r.json();"
    "document.getElementById('usr').textContent=j.user;"
    "document.getElementById('t').textContent=j.temp;"
    "document.getElementById('h').textContent=j.hum;"
    "document.getElementById('pir').textContent=j.pir?'Movimiento':'Sin movimiento';"
    "document.getElementById('r2').textContent=j.r2?'ENCENDIDO':'APAGADO';"
    "document.getElementById('r3').textContent=j.r3?'ENCENDIDO':'APAGADO';"
    "document.getElementById('ang').textContent=j.doorAngle;"
    "document.getElementById('motorState').textContent=j.motor;"
    "document.getElementById('mode').textContent=j.mode;"
    "}"
    "load();setInterval(load,3000);"
    "</script></body></html>"
  );
  return s;
}

void handleStatus() {
  StaticJsonDocument<256> doc;

  doc["temp"] = lastTemp;
  doc["hum"]  = lastHum;
  doc["pir"]  = pirDetected;
  doc["r2"]   = relay2State;
  doc["r3"]   = relay3State;
  doc["doorAngle"] = doorAngle;
  doc["motor"] = motorState ? "ENCENDIDO" : "APAGADO";
  doc["user"] = currentUser;

  if (doorMode == AUTOMATIC) doc["mode"] = "Automático";
  else if (doorMode == MANUAL) doc["mode"] = "Manual";
  else doc["mode"] = "RFID";

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleRoot() {
  server.send(200, "text/html", htmlPage());
}

void handleRelayPath(uint8_t idx, const String& action) {
  bool *statePtr = (idx == 2) ? &relay2State : &relay3State;
  uint8_t pin = (idx == 2) ? RELAY2 : RELAY3;

  *statePtr = (action == "on");
  writeRelay(pin, *statePtr);
  server.send(200, "text/plain", "OK");
}

void handleMotor(const String& action) {
  if (action == "on") {
    motorState = true;
    motorControl(true);
  } else {
    motorState = false;
    motorControl(false);
  }
  server.send(200, "text/plain", "OK");
}

void handleDoor(const String& action) {
  if (action == "open") setDoor(true, MANUAL);
  else if (action == "close") setDoor(false, MANUAL);
  else {
    server.send(400, "text/plain", "Acción inválida");
    return;
  }
  server.send(200, "text/plain", "OK");
}

void handleMode(const String& m) {
  if (m == "manual") {
    doorMode = MANUAL;
  } else {
    doorMode = AUTOMATIC;
  }
  server.send(200, "text/plain", "OK");
}

// RFID
String uidToName(String uid) {
  if (uid == "d31fff2c") return "Jona";
  if (uid == "a43b24") return "Sam";
  return "Desconocido";
}

void setupRFID() {
  SPI.begin();  
  mfrc522.PCD_Init();
}

void loopRFID() {
  if (!mfrc522.PICC_IsNewCardPresent()) return;
  if (!mfrc522.PICC_ReadCardSerial()) return;

  String uid = "";
  for (byte i = 0; i < mfrc522.uid.size; i++)
    uid += String(mfrc522.uid.uidByte[i], HEX);

  currentUser = uidToName(uid);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Usuario:");
  lcd.setCursor(0, 1);
  lcd.print(currentUser);

  setDoor(true, RFID_LOCKED);
  delay(2000);
  setDoor(false, RFID_LOCKED);

  mfrc522.PICC_HaltA();
}

// SETUP
void setup() {
  Serial.begin(115200);
  delay(200);

  // PINES
  pinMode(RELAY1, OUTPUT);
  pinMode(RELAY2, OUTPUT);
  pinMode(RELAY3, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(ENA, OUTPUT);
  pinMode(PIR_PIN, INPUT);

  writeRelay(RELAY1, false);
  writeRelay(RELAY2, false);
  writeRelay(RELAY3, false);

  // DHT
  dht.begin();

  // SERVO
  doorServo.attach(SERVO_PIN, 500, 2400);
  doorServo.write(CLOSED_ANGLE);

  // LCD
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Esperando...");

  // RFID SPI
  SPI.begin(18, 19, 23); // SCK, MISO, MOSI
  setupRFID();

  // WIFI
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  // SERVIDOR
  server.on("/", handleRoot);
  server.on("/status", handleStatus);

  server.on("/r2/on", [](){ handleRelayPath(2, "on"); });
  server.on("/r2/off", [](){ handleRelayPath(2, "off"); });
  server.on("/r3/on", [](){ handleRelayPath(3, "on"); });
  server.on("/r3/off", [](){ handleRelayPath(3, "off"); });

  server.on("/door/open", [](){ handleDoor("open"); });
  server.on("/door/close", [](){ handleDoor("close"); });

  server.on("/motor/on", [](){ handleMotor("on"); });
  server.on("/motor/off", [](){ handleMotor("off"); });

  server.on("/mode/manual", [](){ handleMode("manual"); });
  server.on("/mode/auto", [](){ handleMode("auto"); });

  server.begin();
}

// LOOP PRINCIPAL
void loop() {

  updateRFIDLock();
  checkWiFiConnection();
  server.handleClient();
  loopRFID();

  // PIR
  int pir = digitalRead(PIR_PIN);
  if (pir == HIGH) {
    pirDetected = true;
    lastMotionMs = millis();
  } else {
    pirDetected = (millis() - lastMotionMs) < 1000;
  }

  bool relay1On = (millis() - lastMotionMs) < PIR_HOLD_MS;
  writeRelay(RELAY1, relay1On);

  // DHT
  if (millis() - lastDhtRead >= DHT_INTERVAL) {
    lastDhtRead = millis();
    float t = dht.readTemperature();
    float h = dht.readHumidity();

    if (!isnan(t)) lastTemp = t;
    if (!isnan(h)) lastHum = h;
  }
}
