#include <CapacitiveSensor.h>

/*
  GAIA - Array di 24 sensori capacitivi disposti ad anello
  Arduino Mega → ESP32 via Serial1 (TX1 pin 18)

  Formato output: $val1,val2,val3,...,val24\n
  - '$' = carattere di sincronizzazione inizio pacchetto
  - 24 valori interi separati da virgola
  - '\n' = fine pacchetto

  Pinout sensori:
  CH1  = pin 22    CH13 = pin 34
  CH2  = pin 23    CH14 = pin 35
  CH3  = pin 24    CH15 = pin 36
  CH4  = pin 25    CH16 = pin 37
  CH5  = pin 26    CH17 = pin 38
  CH6  = pin 27    CH18 = pin 39
  CH7  = pin 28    CH19 = pin 40
  CH8  = pin 29    CH20 = pin 41
  CH9  = pin 30    CH21 = pin 42
  CH10 = pin 31    CH22 = pin 43
  CH11 = pin 32    CH23 = pin 44
  CH12 = pin 33    CH24 = pin 45

  Collegamento ad ESP32:
  Arduino TX1 (pin 18) → resistenza 1kΩ → ESP32 RX (GPIO16)
  + resistenza 2kΩ dal punto di giunzione a GND (partitore 5V→3.3V)
  GND comune

  ── COMANDI DEBUG (via Serial Monitor USB) ──
  Invia questi caratteri dal monitor seriale:
    't' → modalità TEST: genera 24 valori simulati (onda sinusoidale)
          utile per testare ESP32 e TouchDesigner senza sensori collegati
    'r' → modalità REAL: torna alla lettura reale dei sensori
    's' → STATS: stampa statistiche (min/max/media per ogni canale)
    'p' → PING: invia un pacchetto con tutti valori a 999 (per verificare ricezione)
    'z' → ZERO: invia un pacchetto con tutti valori a 0 (per verificare baseline)
    'd' → DEBUG toggle: attiva/disattiva stampa dettagliata per canale su USB
    'h' → HELP: mostra lista comandi
*/

// ── Configurazione sensori ──────────────────────────────────
const int SEND_PIN = 5;
const int NUM_CHANNELS = 24;
const int RECEIVE_PINS[NUM_CHANNELS] = {
  22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
  34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45
};

const int NUM_SAMPLES = 15;
const int TIMEOUT_MS = 20;

// ── Oggetti sensore ─────────────────────────────────────────
CapacitiveSensor* sensors[NUM_CHANNELS];

// ── Buffer per costruire la riga prima di inviarla ──────────
char txBuffer[256];

// ── Stato debug ─────────────────────────────────────────────
bool testMode     = false;  // true = genera dati simulati
bool debugPrint   = false;  // true = stampa dettagliata su USB
unsigned long frameCount    = 0;
unsigned long loopStartTime = 0;

// ── Statistiche per canale ──────────────────────────────────
long statMin[NUM_CHANNELS];
long statMax[NUM_CHANNELS];
long statSum[NUM_CHANNELS];
unsigned long statCount = 0;

// ══════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  Serial1.begin(115200);

  // Inizializzazione sensori
  for (int i = 0; i < NUM_CHANNELS; i++) {
    sensors[i] = new CapacitiveSensor(SEND_PIN, RECEIVE_PINS[i]);
    sensors[i]->set_CS_AutocaL_Millis(0xFFFFFFFF);
    sensors[i]->set_CS_Timeout_Millis(TIMEOUT_MS);
  }

  resetStats();

  Serial.println(F("═══════════════════════════════════════"));
  Serial.println(F("  GAIA - 24ch capacitive ring"));
  Serial.println(F("  Invia 'h' per lista comandi debug"));
  Serial.println(F("═══════════════════════════════════════"));
  delay(1000);

  loopStartTime = millis();
}

// ══════════════════════════════════════════════════════════════
void loop() {
  // ── Controlla comandi debug da Serial USB ─────────────────
  handleSerialCommands();

  long values[NUM_CHANNELS];

  // ── Lettura valori (reali o simulati) ─────────────────────
  if (testMode) {
    generateTestData(values);
  } else {
    readSensors(values);
  }

  // ── Aggiorna statistiche ──────────────────────────────────
  updateStats(values);

  // ── Costruzione e invio pacchetto ─────────────────────────
  buildPacket(values);

  Serial1.print(txBuffer);

  // ── Output su USB ─────────────────────────────────────────
  if (debugPrint) {
    printDebugDetailed(values);
  } else {
    Serial.print(txBuffer);
  }

  frameCount++;
  delay(50);  // ~20 Hz
}

// ══════════════════════════════════════════════════════════════
// Lettura reale dei sensori
// ══════════════════════════════════════════════════════════════
void readSensors(long* values) {
  for (int i = 0; i < NUM_CHANNELS; i++) {
    values[i] = sensors[i]->capacitiveSensor(NUM_SAMPLES);

    if (values[i] < 0) {
      values[i] = 0;
      pinMode(RECEIVE_PINS[i], OUTPUT);
      digitalWrite(RECEIVE_PINS[i], LOW);
      pinMode(RECEIVE_PINS[i], INPUT);
    }
  }
}

// ══════════════════════════════════════════════════════════════
// Generazione dati di test (onda sinusoidale che ruota)
// Simula un "tocco" che si sposta lungo l'anello
// ══════════════════════════════════════════════════════════════
void generateTestData(long* values) {
  float phase = (float)(millis() % 5000) / 5000.0 * 2.0 * PI;

  for (int i = 0; i < NUM_CHANNELS; i++) {
    float angle = (float)i / NUM_CHANNELS * 2.0 * PI;
    float diff = angle - phase;
    // Gaussiana centrata sulla posizione corrente del "tocco"
    float intensity = exp(-3.0 * diff * diff);
    values[i] = (long)(intensity * 500.0) + random(0, 10);  // + rumore
  }
}

// ══════════════════════════════════════════════════════════════
// Costruzione pacchetto: $v1,v2,...,v24\n
// ══════════════════════════════════════════════════════════════
void buildPacket(long* values) {
  int pos = 0;
  txBuffer[pos++] = '$';

  for (int i = 0; i < NUM_CHANNELS; i++) {
    if (i > 0) txBuffer[pos++] = ',';
    char numStr[12];
    ltoa(values[i], numStr, 10);
    int len = strlen(numStr);
    memcpy(&txBuffer[pos], numStr, len);
    pos += len;
  }

  txBuffer[pos++] = '\n';
  txBuffer[pos] = '\0';
}

// ══════════════════════════════════════════════════════════════
// Invio pacchetto speciale (ping/zero)
// ══════════════════════════════════════════════════════════════
void sendSpecialPacket(long fillValue) {
  long values[NUM_CHANNELS];
  for (int i = 0; i < NUM_CHANNELS; i++) values[i] = fillValue;
  buildPacket(values);
  Serial1.print(txBuffer);
  Serial.print(F("[SPECIAL] "));
  Serial.print(txBuffer);
}

// ══════════════════════════════════════════════════════════════
// Gestione comandi debug via Serial USB
// ══════════════════════════════════════════════════════════════
void handleSerialCommands() {
  if (!Serial.available()) return;

  char cmd = Serial.read();

  switch (cmd) {
    case 't':
      testMode = true;
      Serial.println(F("\n>> MODO TEST attivato (dati simulati)"));
      Serial.println(F("   Onda sinusoidale che ruota sull'anello"));
      break;

    case 'r':
      testMode = false;
      Serial.println(F("\n>> MODO REALE attivato (sensori)"));
      break;

    case 's':
      printStats();
      break;

    case 'p':
      Serial.println(F("\n>> PING: invio pacchetto con tutti 999"));
      sendSpecialPacket(999);
      break;

    case 'z':
      Serial.println(F("\n>> ZERO: invio pacchetto con tutti 0"));
      sendSpecialPacket(0);
      break;

    case 'd':
      debugPrint = !debugPrint;
      Serial.print(F("\n>> Debug dettagliato: "));
      Serial.println(debugPrint ? F("ON") : F("OFF"));
      break;

    case 'h':
      printHelp();
      break;

    default:
      break;
  }
}

// ══════════════════════════════════════════════════════════════
// Stampa dettagliata per debug
// ══════════════════════════════════════════════════════════════
void printDebugDetailed(long* values) {
  Serial.print(F("frame:"));
  Serial.print(frameCount);

  float elapsed = (millis() - loopStartTime) / 1000.0;
  if (elapsed > 0) {
    Serial.print(F(" fps:"));
    Serial.print(frameCount / elapsed, 1);
  }

  Serial.print(testMode ? F(" [TEST] ") : F(" [REAL] "));

  for (int i = 0; i < NUM_CHANNELS; i++) {
    Serial.print(F("CH"));
    if (i + 1 < 10) Serial.print('0');
    Serial.print(i + 1);
    Serial.print(F(":"));

    // Barra visuale proporzionale (max 10 caratteri)
    int bars = constrain(map(values[i], 0, 500, 0, 10), 0, 10);
    for (int b = 0; b < bars; b++) Serial.print('#');
    for (int b = bars; b < 10; b++) Serial.print('.');

    Serial.print(F(" "));
    Serial.print(values[i]);
    Serial.print(F("\t"));
  }
  Serial.println();
}

// ══════════════════════════════════════════════════════════════
// Statistiche
// ══════════════════════════════════════════════════════════════
void resetStats() {
  for (int i = 0; i < NUM_CHANNELS; i++) {
    statMin[i] = 999999;
    statMax[i] = 0;
    statSum[i] = 0;
  }
  statCount = 0;
}

void updateStats(long* values) {
  for (int i = 0; i < NUM_CHANNELS; i++) {
    if (values[i] < statMin[i]) statMin[i] = values[i];
    if (values[i] > statMax[i]) statMax[i] = values[i];
    statSum[i] += values[i];
  }
  statCount++;
}

void printStats() {
  Serial.println(F("\n══════════ STATISTICHE SENSORI ══════════"));
  Serial.print(F("Campioni raccolti: "));
  Serial.println(statCount);

  float elapsed = (millis() - loopStartTime) / 1000.0;
  Serial.print(F("Tempo trascorso: "));
  Serial.print(elapsed, 1);
  Serial.println(F(" sec"));

  if (statCount > 0) {
    Serial.print(F("Frame rate medio: "));
    Serial.print(frameCount / elapsed, 1);
    Serial.println(F(" Hz"));
  }

  Serial.println(F("CH\tMIN\tMAX\tMEDIA\tRANGE"));
  Serial.println(F("──\t───\t───\t─────\t─────"));

  for (int i = 0; i < NUM_CHANNELS; i++) {
    Serial.print(i + 1);
    Serial.print(F("\t"));
    Serial.print(statMin[i]);
    Serial.print(F("\t"));
    Serial.print(statMax[i]);
    Serial.print(F("\t"));
    if (statCount > 0) {
      Serial.print(statSum[i] / (long)statCount);
    } else {
      Serial.print(F("-"));
    }
    Serial.print(F("\t"));
    Serial.println(statMax[i] - statMin[i]);
  }

  Serial.println(F("═════════════════════════════════════════"));
  Serial.println(F("(le statistiche si accumulano, riavvia per reset)"));
}

// ══════════════════════════════════════════════════════════════
// Help
// ══════════════════════════════════════════════════════════════
void printHelp() {
  Serial.println(F("\n══════════ GAIA - COMANDI DEBUG ══════════"));
  Serial.println(F("  t → Modo TEST (dati simulati, onda rotante)"));
  Serial.println(F("  r → Modo REALE (lettura sensori)"));
  Serial.println(F("  s → Statistiche (min/max/media per canale)"));
  Serial.println(F("  p → Ping (invia pacchetto tutti 999)"));
  Serial.println(F("  z → Zero (invia pacchetto tutti 0)"));
  Serial.println(F("  d → Debug dettagliato toggle (barra visuale)"));
  Serial.println(F("  h → Questa lista"));
  Serial.println(F("══════════════════════════════════════════"));
}
