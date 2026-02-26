# GAIA - Capacitive Sensor Ring

Sistema di lettura e visualizzazione in tempo reale di un array circolare di 24 sensori capacitivi.

## Architettura

```
[ 24 sensori capacitivi ]
         |
  [ Arduino Mega ]  ──Serial1 (115200)──>  [ ESP32 ]  ──WiFi/OSC UDP──>  [ TouchDesigner ]
   lettura sensori                         bridge OSC                     visualizzazione
   pin 22-45                               /gaia (24 float)              anello interattivo
```

## Struttura progetto

```
TESI GAIA/
├── arduino/
│   └── arduinomega.gaia/
│       └── arduinomega.gaia.ino    # Lettura 24 sensori capacitivi
├── esp32/
│   └── esp32_osc_bridge/
│       └── esp32_osc_bridge.ino    # Bridge seriale → OSC over WiFi
└── touch/                          # Progetto TouchDesigner (WIP)
```

## Hardware

- **Arduino Mega 2560** - lettura sensori capacitivi (libreria CapacitiveSensor)
- **ESP32** - bridge WiFi, invia dati OSC al client
- **24 sensori capacitivi** disposti ad anello, collegati ai pin 22-45 del Mega
- **Partitore resistivo** (1kΩ + 2kΩ) sulla linea seriale Arduino→ESP32 per level shifting 5V→3.3V

### Collegamento Arduino → ESP32

```
Arduino TX1 (pin 18) ── 1kΩ ──┬── ESP32 GPIO16 (RX2)
                               │
                              2kΩ
                               │
                              GND
```

## Protocollo di comunicazione

### Arduino → ESP32 (Serial, 115200 baud)

Formato pacchetto: `$val1,val2,...,val24\n`

- `$` = sync byte (inizio pacchetto)
- 24 valori interi separati da virgola
- `\n` = fine pacchetto

### ESP32 → TouchDesigner (OSC over UDP)

- Indirizzo: `/gaia`
- Argomenti: 24 float (un valore per sensore)
- Porta di default: 9000

## Setup

### Arduino Mega

1. Installare la libreria **CapacitiveSensor** dal Library Manager
2. Aprire `arduino/arduinomega.gaia/arduinomega.gaia.ino`
3. Upload sulla board

### ESP32

1. Installare la libreria **OSC** di Adrian Freed & Yotam Mann dal Library Manager
2. Aprire `esp32/esp32_osc_bridge/esp32_osc_bridge.ino`
3. Configurare `WIFI_SSID`, `WIFI_PASSWORD` e `TD_IP` nel codice
4. Upload sulla board

### TouchDesigner

1. Creare un **OSC In CHOP** sulla porta 9000
2. I 24 canali arrivano come sample nell'indirizzo `/gaia`

## Debug

Entrambe le board accettano comandi via Serial Monitor USB.

### Comandi Arduino

| Cmd | Funzione |
|-----|----------|
| `t` | Modo test - genera onda sinusoidale simulata |
| `r` | Torna a lettura reale sensori |
| `s` | Statistiche min/max/media per canale |
| `p` | Ping - invia pacchetto con tutti 999 |
| `z` | Zero - invia pacchetto con tutti 0 |
| `d` | Debug dettagliato con barre visuali |
| `h` | Help |

### Comandi ESP32

| Cmd | Funzione |
|-----|----------|
| `t` | Self-test - genera e invia dati simulati via OSC |
| `i` | Info - stato WiFi, contatori, uptime |
| `v` | Verbose - stampa ogni pacchetto in transito |
| `l` | Last - mostra ultimo pacchetto ricevuto |
| `p` | Ping - invia OSC con tutti 999 |
| `z` | Zero - invia OSC con tutti 0 |
| `w` | Riconnessione WiFi forzata |
| `h` | Help |

## Test senza hardware

Puoi testare ogni pezzo della catena in isolamento:

1. **Arduino solo**: invia `t` dal Serial Monitor per generare dati simulati su Serial1
2. **ESP32 solo** (senza Arduino): invia `t` per generare dati finti e inviarli via OSC
3. **Catena completa**: invia `p` dall'Arduino per verificare che il valore 999 arrivi fino a TouchDesigner
