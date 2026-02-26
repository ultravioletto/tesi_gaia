/*
  GAIA - OSC Monitor & Visualizer
  Riceve messaggi OSC /gaia (24 float) dall'ESP32
  e li visualizza come anello interattivo

  Libreria necessaria: oscP5 (installa da Sketch → Import Library → Manage Libraries)

  Viste disponibili (premi i tasti numerici per cambiare):
    1 → ANELLO (default): visualizzazione circolare dei 24 sensori
    2 → BARRE: grafico a barre verticali
    3 → HEATMAP: griglia colorata
    4 → RAW: testo con tutti i valori numerici

  Altri comandi:
    SPAZIO → pausa/riprendi
    r      → reset min/max
    s      → screenshot (salva PNG nella cartella dello sketch)
    +/-    → zoom scala valori
    h      → mostra/nascondi help overlay
*/

import oscP5.*;
import netP5.*;

// ── Configurazione OSC ──────────────────────────────────────
final int OSC_PORT = 9000;
final String OSC_ADDRESS = "/gaia";
final int NUM_CHANNELS = 24;

// ── Dati sensori ────────────────────────────────────────────
float[] values = new float[NUM_CHANNELS];
float[] valuesSmooth = new float[NUM_CHANNELS];  // smoothed per visualizzazione
float[] valuesMin = new float[NUM_CHANNELS];
float[] valuesMax = new float[NUM_CHANNELS];
float[][] history = new float[NUM_CHANNELS][200]; // storia per trail
int historyIndex = 0;

// ── Stato ───────────────────────────────────────────────────
OscP5 oscP5;
int viewMode = 1;          // 1=anello, 2=barre, 3=heatmap, 4=raw
boolean paused = false;
boolean showHelp = true;
float valueScale = 1.0;
float smoothFactor = 0.3;  // 0=lento, 1=istantaneo

// ── Contatori ───────────────────────────────────────────────
int packetsReceived = 0;
int lastPacketTime = 0;
float fps = 0;
int packetRate = 0;
int packetsLastSecond = 0;
int lastRateCheck = 0;

// ── Colori ──────────────────────────────────────────────────
color bgColor = color(20, 20, 30);
color textColor = color(200, 200, 210);
color accentColor = color(0, 200, 180);
color warmColor = color(255, 100, 50);
color coolColor = color(50, 100, 255);

void setup() {
  size(1000, 700);
  smooth(8);
  textFont(createFont("Consolas", 12));

  // Inizializza OSC
  oscP5 = new OscP5(this, OSC_PORT);

  // Inizializza arrays
  for (int i = 0; i < NUM_CHANNELS; i++) {
    values[i] = 0;
    valuesSmooth[i] = 0;
    valuesMin[i] = Float.MAX_VALUE;
    valuesMax[i] = 0;
    for (int j = 0; j < history[i].length; j++) {
      history[i][j] = 0;
    }
  }

  println("GAIA OSC Monitor avviato sulla porta " + OSC_PORT);
  println("In attesa di messaggi " + OSC_ADDRESS + "...");
}

void draw() {
  background(bgColor);

  // Aggiorna smoothing
  if (!paused) {
    for (int i = 0; i < NUM_CHANNELS; i++) {
      valuesSmooth[i] = lerp(valuesSmooth[i], values[i], smoothFactor);
    }
  }

  // Calcola packet rate
  if (millis() - lastRateCheck >= 1000) {
    packetRate = packetsLastSecond;
    packetsLastSecond = 0;
    lastRateCheck = millis();
  }

  // Disegna vista corrente
  switch (viewMode) {
    case 1: drawRingView(); break;
    case 2: drawBarView(); break;
    case 3: drawHeatmapView(); break;
    case 4: drawRawView(); break;
  }

  // Header
  drawHeader();

  // Help overlay
  if (showHelp) drawHelp();

  // Aggiorna storia
  if (!paused && frameCount % 2 == 0) {
    for (int i = 0; i < NUM_CHANNELS; i++) {
      history[i][historyIndex] = valuesSmooth[i];
    }
    historyIndex = (historyIndex + 1) % history[0].length;
  }
}

// ══════════════════════════════════════════════════════════════
// RICEZIONE OSC
// ══════════════════════════════════════════════════════════════
void oscEvent(OscMessage msg) {
  if (msg.checkAddrPattern(OSC_ADDRESS)) {
    if (!paused) {
      for (int i = 0; i < NUM_CHANNELS && i < msg.typetag().length(); i++) {
        values[i] = msg.get(i).floatValue() * valueScale;

        // Aggiorna min/max
        if (values[i] < valuesMin[i]) valuesMin[i] = values[i];
        if (values[i] > valuesMax[i]) valuesMax[i] = values[i];
      }
    }
    packetsReceived++;
    packetsLastSecond++;
    lastPacketTime = millis();
  }
}

// ══════════════════════════════════════════════════════════════
// VISTA 1: ANELLO
// ══════════════════════════════════════════════════════════════
void drawRingView() {
  float cx = width / 2;
  float cy = height / 2 + 30;
  float radiusInner = 120;
  float radiusOuter = 250;

  // Anello di sfondo
  noFill();
  stroke(50);
  strokeWeight(1);
  ellipse(cx, cy, radiusInner * 2, radiusInner * 2);
  ellipse(cx, cy, radiusOuter * 2, radiusOuter * 2);

  // Linee guida
  for (int i = 0; i < NUM_CHANNELS; i++) {
    float angle = map(i, 0, NUM_CHANNELS, -HALF_PI, TWO_PI - HALF_PI);
    float x1 = cx + cos(angle) * radiusInner;
    float y1 = cy + sin(angle) * radiusInner;
    float x2 = cx + cos(angle) * radiusOuter;
    float y2 = cy + sin(angle) * radiusOuter;
    stroke(40);
    strokeWeight(0.5);
    line(x1, y1, x2, y2);
  }

  // Trova il valore massimo per normalizzare
  float maxVal = 1;
  for (int i = 0; i < NUM_CHANNELS; i++) {
    if (valuesSmooth[i] > maxVal) maxVal = valuesSmooth[i];
  }

  // Disegna i segmenti dell'anello
  for (int i = 0; i < NUM_CHANNELS; i++) {
    float angle = map(i, 0, NUM_CHANNELS, -HALF_PI, TWO_PI - HALF_PI);
    float nextAngle = map(i + 1, 0, NUM_CHANNELS, -HALF_PI, TWO_PI - HALF_PI);
    float midAngle = (angle + nextAngle) / 2;

    float norm = constrain(valuesSmooth[i] / max(maxVal, 1), 0, 1);
    float r = radiusInner + (radiusOuter - radiusInner) * norm;

    // Colore basato sull'intensità
    color c = lerpColor(coolColor, warmColor, norm);

    // Arco del segmento
    strokeWeight(0);
    fill(c, 180);
    arc(cx, cy, r * 2, r * 2, angle + 0.02, nextAngle - 0.02);

    // Copri il centro
    fill(bgColor);
    noStroke();
    ellipse(cx, cy, radiusInner * 2 - 4, radiusInner * 2 - 4);

    // Label del canale
    float labelR = radiusOuter + 20;
    float lx = cx + cos(midAngle) * labelR;
    float ly = cy + sin(midAngle) * labelR;
    fill(textColor, 150);
    textAlign(CENTER, CENTER);
    textSize(9);
    text(i + 1, lx, ly);

    // Valore numerico
    float valR = radiusInner + (radiusOuter - radiusInner) * 0.5;
    float vx = cx + cos(midAngle) * valR;
    float vy = cy + sin(midAngle) * valR;
    fill(255, norm * 255);
    textSize(8);
    text(int(valuesSmooth[i]), vx, vy);
  }

  // Centro: info
  fill(textColor);
  textAlign(CENTER, CENTER);
  textSize(16);
  text("GAIA", cx, cy - 15);
  textSize(10);
  fill(accentColor);
  text("max: " + int(maxVal), cx, cy + 5);
  fill(textColor, 120);
  text(packetRate + " pkt/s", cx, cy + 20);
}

// ══════════════════════════════════════════════════════════════
// VISTA 2: BARRE
// ══════════════════════════════════════════════════════════════
void drawBarView() {
  float barWidth = (width - 100) / (float) NUM_CHANNELS;
  float barMaxHeight = height - 180;
  float baseY = height - 60;

  float maxVal = 1;
  for (int i = 0; i < NUM_CHANNELS; i++) {
    if (valuesSmooth[i] > maxVal) maxVal = valuesSmooth[i];
  }

  for (int i = 0; i < NUM_CHANNELS; i++) {
    float x = 50 + i * barWidth;
    float norm = constrain(valuesSmooth[i] / max(maxVal, 1), 0, 1);
    float h = norm * barMaxHeight;

    // Barra
    color c = lerpColor(coolColor, warmColor, norm);
    fill(c, 200);
    noStroke();
    rect(x + 2, baseY - h, barWidth - 4, h, 2, 2, 0, 0);

    // Min/max indicator
    if (valuesMax[i] > 0) {
      float maxH = constrain(valuesMax[i] / max(maxVal, 1), 0, 1) * barMaxHeight;
      stroke(warmColor, 80);
      strokeWeight(1);
      line(x + 2, baseY - maxH, x + barWidth - 2, baseY - maxH);
    }

    // Label canale
    fill(textColor, 150);
    noStroke();
    textAlign(CENTER);
    textSize(9);
    text(i + 1, x + barWidth / 2, baseY + 15);

    // Valore
    fill(255, 180);
    textSize(8);
    text(int(valuesSmooth[i]), x + barWidth / 2, baseY - h - 8);
  }

  // Asse Y
  stroke(50);
  strokeWeight(1);
  line(45, baseY, 45, 80);
  for (int i = 0; i <= 5; i++) {
    float y = baseY - (barMaxHeight * i / 5.0);
    line(40, y, 45, y);
    fill(textColor, 100);
    textAlign(RIGHT);
    textSize(8);
    text(int(maxVal * i / 5), 38, y + 3);
  }
}

// ══════════════════════════════════════════════════════════════
// VISTA 3: HEATMAP
// ══════════════════════════════════════════════════════════════
void drawHeatmapView() {
  int cols = 6;
  int rows = 4;
  float cellW = (width - 100) / (float) cols;
  float cellH = (height - 200) / (float) rows;
  float startX = 50;
  float startY = 100;

  float maxVal = 1;
  for (int i = 0; i < NUM_CHANNELS; i++) {
    if (valuesSmooth[i] > maxVal) maxVal = valuesSmooth[i];
  }

  for (int i = 0; i < NUM_CHANNELS; i++) {
    int col = i % cols;
    int row = i / cols;
    float x = startX + col * cellW;
    float y = startY + row * cellH;

    float norm = constrain(valuesSmooth[i] / max(maxVal, 1), 0, 1);
    color c = lerpColor(color(20, 20, 40), warmColor, norm);

    // Cella
    fill(c);
    stroke(bgColor);
    strokeWeight(2);
    rect(x, y, cellW, cellH, 4);

    // Numero canale
    fill(255, 100 + norm * 155);
    textAlign(CENTER, CENTER);
    textSize(18);
    text("CH" + (i + 1), x + cellW / 2, y + cellH / 2 - 12);

    // Valore
    textSize(22);
    fill(255, 200);
    text(int(valuesSmooth[i]), x + cellW / 2, y + cellH / 2 + 15);

    // Min/Max sotto
    textSize(8);
    fill(coolColor, 120);
    text("min:" + int(valuesMin[i] == Float.MAX_VALUE ? 0 : valuesMin[i])
       + "  max:" + int(valuesMax[i]),
       x + cellW / 2, y + cellH - 12);
  }

  // Trail / timeline in basso
  float trailY = startY + rows * cellH + 20;
  float trailH = height - trailY - 30;
  if (trailH > 30) {
    fill(textColor, 80);
    textAlign(LEFT);
    textSize(10);
    text("TIMELINE (tutti i canali sovrapposti)", startX, trailY - 5);

    for (int ch = 0; ch < NUM_CHANNELS; ch++) {
      float norm = constrain(valuesSmooth[ch] / max(maxVal, 1), 0, 1);
      stroke(lerpColor(coolColor, warmColor, norm), 60);
      strokeWeight(1);
      noFill();
      beginShape();
      for (int j = 0; j < history[ch].length; j++) {
        int idx = (historyIndex + j) % history[ch].length;
        float hx = map(j, 0, history[ch].length, startX, width - 50);
        float hy = map(history[ch][idx], 0, max(maxVal, 1), trailY + trailH, trailY);
        vertex(hx, hy);
      }
      endShape();
    }
  }
}

// ══════════════════════════════════════════════════════════════
// VISTA 4: RAW (testo)
// ══════════════════════════════════════════════════════════════
void drawRawView() {
  float x = 50;
  float y = 100;
  float lineH = 22;

  textAlign(LEFT);
  textSize(12);

  // Intestazione
  fill(accentColor);
  text("CH    VALUE      MIN        MAX        RANGE      BAR", x, y);
  y += 5;
  stroke(50);
  line(x, y, width - 50, y);
  y += lineH;

  float maxVal = 1;
  for (int i = 0; i < NUM_CHANNELS; i++) {
    if (valuesSmooth[i] > maxVal) maxVal = valuesSmooth[i];
  }

  for (int i = 0; i < NUM_CHANNELS; i++) {
    float norm = constrain(valuesSmooth[i] / max(maxVal, 1), 0, 1);
    color c = lerpColor(coolColor, warmColor, norm);

    // Numero canale
    fill(textColor);
    textSize(12);
    String chStr = (i + 1 < 10 ? " " : "") + (i + 1);
    text("CH" + chStr, x, y);

    // Valore corrente
    fill(c);
    text(nf(valuesSmooth[i], 1, 1), x + 55, y);

    // Min
    fill(coolColor, 150);
    text(nf(valuesMin[i] == Float.MAX_VALUE ? 0 : valuesMin[i], 1, 0), x + 140, y);

    // Max
    fill(warmColor, 150);
    text(nf(valuesMax[i], 1, 0), x + 220, y);

    // Range
    float range = valuesMax[i] - (valuesMin[i] == Float.MAX_VALUE ? 0 : valuesMin[i]);
    fill(textColor, 120);
    text(nf(range, 1, 0), x + 300, y);

    // Barra grafica
    float barW = 300 * norm;
    fill(c, 150);
    noStroke();
    rect(x + 380, y - 10, barW, 12, 2);

    // Sfondo barra
    noFill();
    stroke(50);
    rect(x + 380, y - 10, 300, 12, 2);

    y += lineH;
  }
}

// ══════════════════════════════════════════════════════════════
// HEADER (comune a tutte le viste)
// ══════════════════════════════════════════════════════════════
void drawHeader() {
  // Sfondo header
  fill(15, 15, 25);
  noStroke();
  rect(0, 0, width, 55);

  // Titolo
  textAlign(LEFT);
  textSize(16);
  fill(accentColor);
  text("GAIA OSC Monitor", 15, 22);

  // Vista corrente
  textSize(10);
  fill(textColor, 150);
  String[] viewNames = {"", "ANELLO", "BARRE", "HEATMAP", "RAW"};
  text("Vista: " + viewNames[viewMode], 15, 42);

  // Status
  textAlign(RIGHT);
  textSize(10);

  // Connessione
  boolean connected = (millis() - lastPacketTime) < 2000;
  if (packetsReceived == 0) {
    fill(warmColor);
    text("IN ATTESA DI DATI...", width - 15, 16);
  } else if (connected) {
    fill(accentColor);
    text("CONNESSO", width - 15, 16);
  } else {
    fill(warmColor);
    text("NESSUN DATO da " + ((millis() - lastPacketTime) / 1000) + "s", width - 15, 16);
  }

  // Contatori
  fill(textColor, 120);
  text("pkts: " + packetsReceived + "  |  rate: " + packetRate + " Hz  |  scale: " + nf(valueScale, 1, 1), width - 15, 32);

  // Pausa indicator
  if (paused) {
    fill(warmColor);
    textSize(12);
    text("⏸ PAUSA", width - 15, 48);
  }

  // Separatore
  stroke(50);
  strokeWeight(1);
  line(0, 55, width, 55);
}

// ══════════════════════════════════════════════════════════════
// HELP OVERLAY
// ══════════════════════════════════════════════════════════════
void drawHelp() {
  float hx = width - 220;
  float hy = 65;

  fill(0, 0, 0, 180);
  noStroke();
  rect(hx, hy, 210, 165, 6);

  fill(accentColor);
  textAlign(LEFT);
  textSize(11);
  text("COMANDI", hx + 10, hy + 18);

  textSize(9);
  fill(textColor, 180);
  float ly = hy + 35;
  float lh = 14;
  text("1-4    Cambia vista", hx + 10, ly); ly += lh;
  text("SPAZIO Pausa/Riprendi", hx + 10, ly); ly += lh;
  text("r      Reset min/max", hx + 10, ly); ly += lh;
  text("s      Screenshot PNG", hx + 10, ly); ly += lh;
  text("+/-    Scala valori", hx + 10, ly); ly += lh;
  text("h      Mostra/nascondi help", hx + 10, ly); ly += lh;
  ly += 5;
  fill(textColor, 100);
  text("OSC: " + OSC_ADDRESS + " porta " + OSC_PORT, hx + 10, ly); ly += lh;
  text("Canali: " + NUM_CHANNELS + " float", hx + 10, ly);
}

// ══════════════════════════════════════════════════════════════
// INPUT
// ══════════════════════════════════════════════════════════════
void keyPressed() {
  switch (key) {
    case '1': viewMode = 1; break;
    case '2': viewMode = 2; break;
    case '3': viewMode = 3; break;
    case '4': viewMode = 4; break;
    case ' ': paused = !paused; break;
    case 'r':
    case 'R':
      for (int i = 0; i < NUM_CHANNELS; i++) {
        valuesMin[i] = Float.MAX_VALUE;
        valuesMax[i] = 0;
      }
      println("Min/Max resettati");
      break;
    case 's':
    case 'S':
      saveFrame("gaia_screenshot_####.png");
      println("Screenshot salvato");
      break;
    case '+':
    case '=':
      valueScale *= 1.5;
      println("Scala: " + valueScale);
      break;
    case '-':
      valueScale /= 1.5;
      println("Scala: " + valueScale);
      break;
    case 'h':
    case 'H':
      showHelp = !showHelp;
      break;
  }
}
