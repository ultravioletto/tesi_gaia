/*
  GAIA - ESP32 OSC Bridge
  Riceve 24 valori capacitivi da Arduino Mega via Serial
  e li invia come messaggio OSC unico via WiFi UDP

  Formato in ingresso (da Arduino): $val1,val2,...,val24\n
  Formato in uscita (OSC):          /gaia  f f f ... (24 float)

  Collegamento hardware:
  Arduino TX1 (pin 18) → resistenza 1kΩ → ESP32 RX2 (GPIO16)
  + resistenza 2kΩ dal punto di giunzione a GND (partitore 5V→3.3V)
  GND comune

  Librerie necessarie (installare da Library Manager):
  - WiFi (inclusa nel core ESP32)
  - OSC by Adrian Freed & Yotam Mann (cerca "OSC" nel Library Manager)

  ── COMANDI DEBUG (via Serial Monitor USB) ──
  Invia questi caratteri dal monitor seriale:
    't' → SELF-TEST: genera e invia 24 valori simulati via OSC
          (non serve Arduino collegato, testa WiFi + OSC + TD)
    'i' → INFO: mostra stato WiFi, IP, contatori pacchetti, uptime
    'p' → PING: invia pacchetto OSC con tutti 999
    'z' → ZERO: invia pacchetto OSC con tutti 0
    'v' → VERBOSE toggle: stampa ogni pacchetto ricevuto su USB
    'l' → LAST: mostra l'ultimo pacchetto ricevuto
    'w' → WIFI: forza riconnessione WiFi
    'h' → HELP: mostra lista comandi
*/



/*
Board: "ESP32S3 Dev Module"
USB CDC On Boot: Enabled
Upload Mode: "USB-OTG (TinyUSB)" oppure "USB-CDC"
Flash Size: 16MB
PSRAM: OPI PSRAM

*/
#include <WiFi.h>
#include <WiFiUdp.h>
#include <OSCMessage.h>

// ── Configurazione WiFi ─────────────────────────────────────
const char* WIFI_SSID     = "Vodafone-casanostra";      // ← modifica
const char* WIFI_PASSWORD = "brunoygaia";   // ← modifica

// ── Configurazione OSC ──────────────────────────────────────
const char* TD_IP   = "192.168.1.9";  // ← IP del PC con TouchDesigner
const int   TD_PORT = 9000;             // ← porta OSC In in TouchDesigner

// ── Configurazione seriale da Arduino ───────────────────────
#define ARDUINO_SERIAL Serial2
#define ARDUINO_RX_PIN 16
#define ARDUINO_TX_PIN 17
#define SERIAL_BAUD    115200

// ── Costanti ────────────────────────────────────────────────
const int NUM_CHANNELS = 24;
const int BUFFER_SIZE  = 256;

// ── Variabili globali ───────────────────────────────────────
WiFiUDP udp;
char rxBuffer[BUFFER_SIZE];
int  rxIndex = 0;
bool synced  = false;

float sensorValues[NUM_CHANNELS];

// ── LED di stato ────────────────────────────────────────────
const int LED_PIN = 2;

// ── Stato debug ─────────────────────────────────────────────
bool verboseMode    = false;  // stampa ogni pacchetto su USB
bool selfTestMode   = false;  // genera dati finti internamente

// ── Contatori diagnostici ───────────────────────────────────
unsigned long packetsReceived  = 0;  // pacchetti validi da Arduino
unsigned long packetsSent      = 0;  // pacchetti OSC inviati
unsigned long packetsDropped   = 0;  // pacchetti scartati (parse error)
unsigned long bytesReceived    = 0;  // byte totali da seriale
unsigned long lastPacketTime   = 0;  // millis() ultimo pacchetto valido
unsigned long wifiReconnects   = 0;  // quante volte ha riconnesso WiFi
unsigned long bootTime         = 0;

// ══════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  ARDUINO_SERIAL.begin(SERIAL_BAUD, SERIAL_8N1, ARDUINO_RX_PIN, ARDUINO_TX_PIN);

  connectWiFi();
  udp.begin(TD_PORT);

  bootTime = millis();

  Serial.println(F("═══════════════════════════════════════"));
  Serial.println(F("  GAIA - ESP32 OSC Bridge"));
  Serial.println(F("  Invia 'h' per lista comandi debug"));
  Serial.println(F("═══════════════════════════════════════"));
}

// ══════════════════════════════════════════════════════════════
void loop() {
  // ── Comandi debug da USB ──────────────────────────────────
  handleSerialCommands();

  // ── Self-test mode ────────────────────────────────────────
  if (selfTestMode) {
    generateAndSendTestData();
    delay(50);
    return;
  }

  // ── Controllo WiFi ────────────────────────────────────────
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
  }

  // ── Lettura seriale da Arduino ────────────────────────────
  while (ARDUINO_SERIAL.available()) {
    char c = ARDUINO_SERIAL.read();
    bytesReceived++;

    if (c == '$') {
      rxIndex = 0;
      synced = true;
      continue;
    }

    if (!synced) continue;

    if (c == '\n') {
      rxBuffer[rxIndex] = '\0';
      processLine();
      synced = false;
      continue;
    }

    if (rxIndex < BUFFER_SIZE - 1) {
      rxBuffer[rxIndex++] = c;
    } else {
      synced = false;
      packetsDropped++;
      if (verboseMode) Serial.println(F("[DROP] buffer overflow"));
    }
  }
}

// ══════════════════════════════════════════════════════════════
// Parsing della riga e invio OSC
// ══════════════════════════════════════════════════════════════
void processLine() {
  int channel = 0;
  char* token = strtok(rxBuffer, ",");

  while (token != NULL && channel < NUM_CHANNELS) {
    sensorValues[channel] = (float)atol(token);
    channel++;
    token = strtok(NULL, ",");
  }

  if (channel != NUM_CHANNELS) {
    packetsDropped++;
    if (verboseMode) {
      Serial.print(F("[DROP] canali ricevuti: "));
      Serial.println(channel);
    }
    return;
  }

  packetsReceived++;
  lastPacketTime = millis();

  sendOSC();

  if (verboseMode) {
    Serial.print(F("[RX #"));
    Serial.print(packetsReceived);
    Serial.print(F("] "));
    for (int i = 0; i < NUM_CHANNELS; i++) {
      Serial.print((long)sensorValues[i]);
      if (i < NUM_CHANNELS - 1) Serial.print(',');
    }
    Serial.println();
  }

  digitalWrite(LED_PIN, !digitalRead(LED_PIN));
}

// ══════════════════════════════════════════════════════════════
// Invio messaggio OSC
// ══════════════════════════════════════════════════════════════
void sendOSC() {
  if (WiFi.status() != WL_CONNECTED) return;

  OSCMessage msg("/gaia");
  for (int i = 0; i < NUM_CHANNELS; i++) {
    msg.add(sensorValues[i]);
  }

  udp.beginPacket(TD_IP, TD_PORT);
  msg.send(udp);
  udp.endPacket();
  msg.empty();

  packetsSent++;
}

// ══════════════════════════════════════════════════════════════
// Invio pacchetto con valore fisso (ping/zero)
// ══════════════════════════════════════════════════════════════
void sendSpecialOSC(float fillValue) {
  for (int i = 0; i < NUM_CHANNELS; i++) {
    sensorValues[i] = fillValue;
  }
  sendOSC();
  Serial.print(F("[SENT] /gaia con tutti "));
  Serial.println((int)fillValue);
}

// ══════════════════════════════════════════════════════════════
// Self-test: genera onda sinusoidale e invia via OSC
// (non serve Arduino collegato)
// ══════════════════════════════════════════════════════════════
void generateAndSendTestData() {
  float phase = (float)(millis() % 5000) / 5000.0 * 2.0 * PI;

  for (int i = 0; i < NUM_CHANNELS; i++) {
    float angle = (float)i / NUM_CHANNELS * 2.0 * PI;
    float diff = angle - phase;
    float intensity = exp(-3.0 * diff * diff);
    sensorValues[i] = intensity * 500.0 + random(0, 10);
  }

  sendOSC();
  digitalWrite(LED_PIN, !digitalRead(LED_PIN));

  if (verboseMode) {
    Serial.print(F("[TEST #"));
    Serial.print(packetsSent);
    Serial.print(F("] peak @ ch"));
    // Trova il canale con valore massimo
    int maxCh = 0;
    for (int i = 1; i < NUM_CHANNELS; i++) {
      if (sensorValues[i] > sensorValues[maxCh]) maxCh = i;
    }
    Serial.print(maxCh + 1);
    Serial.print(F(" = "));
    Serial.println((int)sensorValues[maxCh]);
  }
}

// ══════════════════════════════════════════════════════════════
// Gestione comandi debug via Serial USB
// ══════════════════════════════════════════════════════════════
void handleSerialCommands() {
  if (!Serial.available()) return;

  char cmd = Serial.read();

  switch (cmd) {
    case 't':
      selfTestMode = !selfTestMode;
      Serial.print(F("\n>> Self-test: "));
      Serial.println(selfTestMode ? F("ON (onda simulata → OSC)") : F("OFF"));
      break;

    case 'i':
      printInfo();
      break;

    case 'p':
      Serial.println(F("\n>> PING"));
      sendSpecialOSC(999.0);
      break;

    case 'z':
      Serial.println(F("\n>> ZERO"));
      sendSpecialOSC(0.0);
      break;

    case 'v':
      verboseMode = !verboseMode;
      Serial.print(F("\n>> Verbose: "));
      Serial.println(verboseMode ? F("ON") : F("OFF"));
      break;

    case 'l':
      printLastPacket();
      break;

    case 'w':
      Serial.println(F("\n>> Riconnessione WiFi forzata..."));
      WiFi.disconnect();
      delay(100);
      connectWiFi();
      break;

    case 'h':
      printHelp();
      break;

    default:
      break;
  }
}

// ══════════════════════════════════════════════════════════════
// Stampa info di stato
// ══════════════════════════════════════════════════════════════
void printInfo() {
  unsigned long uptime = (millis() - bootTime) / 1000;
  unsigned long hrs = uptime / 3600;
  unsigned long mins = (uptime % 3600) / 60;
  unsigned long secs = uptime % 60;

  Serial.println(F("\n══════════ STATO ESP32 ══════════"));

  // WiFi
  Serial.print(F("WiFi: "));
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print(F("CONNESSO a "));
    Serial.println(WIFI_SSID);
    Serial.print(F("  IP locale:  "));
    Serial.println(WiFi.localIP());
    Serial.print(F("  RSSI:       "));
    Serial.print(WiFi.RSSI());
    Serial.println(F(" dBm"));
  } else {
    Serial.println(F("DISCONNESSO"));
  }
  Serial.print(F("  Riconnessioni: "));
  Serial.println(wifiReconnects);

  // OSC
  Serial.print(F("OSC dest: "));
  Serial.print(TD_IP);
  Serial.print(F(":"));
  Serial.println(TD_PORT);

  // Contatori
  Serial.println(F("── Contatori ──"));
  Serial.print(F("  Pacchetti ricevuti (OK):  "));
  Serial.println(packetsReceived);
  Serial.print(F("  Pacchetti inviati (OSC):  "));
  Serial.println(packetsSent);
  Serial.print(F("  Pacchetti scartati:       "));
  Serial.println(packetsDropped);
  Serial.print(F("  Byte seriale totali:      "));
  Serial.println(bytesReceived);

  // Timing
  Serial.println(F("── Timing ──"));
  Serial.print(F("  Uptime: "));
  Serial.print(hrs);
  Serial.print(F("h "));
  Serial.print(mins);
  Serial.print(F("m "));
  Serial.print(secs);
  Serial.println(F("s"));

  if (lastPacketTime > 0) {
    Serial.print(F("  Ultimo pacchetto: "));
    Serial.print((millis() - lastPacketTime) / 1000.0, 1);
    Serial.println(F(" sec fa"));

    if (packetsReceived > 0 && uptime > 0) {
      Serial.print(F("  Rate medio: "));
      Serial.print((float)packetsReceived / uptime, 1);
      Serial.println(F(" pkt/sec"));
    }
  } else {
    Serial.println(F("  Nessun pacchetto ricevuto ancora"));
  }

  // Modo corrente
  Serial.print(F("Modo: "));
  Serial.println(selfTestMode ? F("SELF-TEST") : F("BRIDGE"));
  Serial.println(F("═════════════════════════════════"));
}

// ══════════════════════════════════════════════════════════════
// Stampa ultimo pacchetto ricevuto
// ══════════════════════════════════════════════════════════════
void printLastPacket() {
  Serial.println(F("\n── Ultimo pacchetto ──"));
  if (packetsReceived == 0 && !selfTestMode) {
    Serial.println(F("  Nessun pacchetto ricevuto ancora"));
    return;
  }
  for (int i = 0; i < NUM_CHANNELS; i++) {
    Serial.print(F("  CH"));
    if (i + 1 < 10) Serial.print('0');
    Serial.print(i + 1);
    Serial.print(F(": "));
    Serial.println((long)sensorValues[i]);
  }
}

// ══════════════════════════════════════════════════════════════
// Connessione WiFi
// ══════════════════════════════════════════════════════════════
void connectWiFi() {
  Serial.print(F("Connessione a "));
  Serial.print(WIFI_SSID);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(F("."));
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.print(F("Connesso! IP: "));
    Serial.println(WiFi.localIP());
    Serial.print(F("RSSI: "));
    Serial.print(WiFi.RSSI());
    Serial.println(F(" dBm"));
    digitalWrite(LED_PIN, HIGH);
    wifiReconnects++;
  } else {
    Serial.println(F("\nConnessione fallita, riprovo al prossimo ciclo..."));
    digitalWrite(LED_PIN, LOW);
  }
}

// ══════════════════════════════════════════════════════════════
// Help
// ══════════════════════════════════════════════════════════════
void printHelp() {
  Serial.println(F("\n══════════ GAIA ESP32 - COMANDI ══════════"));
  Serial.println(F("  t → Self-test toggle (onda simulata → OSC)"));
  Serial.println(F("  i → Info stato (WiFi, contatori, uptime)"));
  Serial.println(F("  p → Ping (invia tutti 999 via OSC)"));
  Serial.println(F("  z → Zero (invia tutti 0 via OSC)"));
  Serial.println(F("  v → Verbose toggle (stampa ogni pacchetto)"));
  Serial.println(F("  l → Last (mostra ultimo pacchetto)"));
  Serial.println(F("  w → WiFi reconnect forzato"));
  Serial.println(F("  h → Questa lista"));
  Serial.println(F("══════════════════════════════════════════"));
}
