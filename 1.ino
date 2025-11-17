#include <Adafruit_NeoPixel.h>

// === PINY / SPRZĘT ===
#define LED_PIN     9        // NeoPixel DIN -> D9
#define LED_COUNT   8
#define BTN_MEAS    10       // Przycisk pomiaru: D10 <-> GND (INPUT_PULLUP)
#define BTN_PUMP    13       // Przycisk pompy:  D13 <-> GND (INPUT_PULLUP)
#define SOIL_PIN    A2       // Sonda gleby

// Pompa/zawór sterowany DWOMA pinami (EcoDuino/Free Life)
#define PUMP1_PIN   5        // ON = HIGH
#define PUMP2_PIN   6        // ON = HIGH

// === ZAKRES SUROWY (mapujemy 100..1000 -> 0..100%) ===
const int RAW_MIN = 100;
const int RAW_MAX = 1000;

// === WYŚWIETLANIE ===
const unsigned long MEASURE_DISPLAY_MS = 2000;  // jak długo świecić wynik
const uint8_t BRIGHTNESS = 60;

// UŚREDNIANIE POMIARU
const uint8_t  BURST_SAMPLES   = 20;
const uint16_t SAMPLE_DELAY_MS = 5;

// Kierunek paska: false = LED0..LED7, true = LED7..LED0
const bool REVERSE_BAR = false;

Adafruit_NeoPixel strip(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

// --- POMOCNICZE ---
static inline bool btnPressed(uint8_t pin) { return digitalRead(pin) == LOW; }

void pumpWrite(bool on){
  digitalWrite(PUMP1_PIN, on ? HIGH : LOW);
  digitalWrite(PUMP2_PIN, on ? HIGH : LOW);
}

void runPumpFor(unsigned long ms){
  pumpWrite(true);
  delay(ms);
  pumpWrite(false);
}

int readSoilRaw() {
  long acc = 0;
  for (uint8_t i=0;i<BURST_SAMPLES;i++) {
    acc += analogRead(SOIL_PIN);
    delay(SAMPLE_DELAY_MS);
  }
  return (int)(acc / BURST_SAMPLES);
}

// Mapowanie 100..1000 -> 0..100% (większy = bardziej mokro)
int toPercent(int raw) {
  if (raw < RAW_MIN) raw = RAW_MIN;
  if (raw > RAW_MAX) raw = RAW_MAX;
  float pct = 100.0f * (raw - RAW_MIN) / float(RAW_MAX - RAW_MIN);
  int ipct = (int)(pct + 0.5f);
  if (ipct < 0) ipct = 0; if (ipct > 100) ipct = 100;
  return ipct;
}

// Gradient kolorów: 0% = czerwony, 100% = zielony (po drodze żółty)
uint32_t colorForPercent(int pct) {
  float h = 120.0f * (pct / 100.0f);   // 0..120
  float c = 1.0f;
  float x = c * (1 - fabs(fmod(h / 60.0f, 2) - 1));
  float r,g,b;
  if (h < 60.0f) { r=c; g=x; b=0; }
  else           { r=x; g=c; b=0; }
  uint8_t R = (uint8_t)(r*255), G=(uint8_t)(g*255), B=(uint8_t)(b*255);
  return strip.Color(R,G,B);
}

// Liczba diod: >=70% → 8; co 10% mniej → -1 dioda; 0% → 0
uint8_t ledsForPercent(int pct) {
  if (pct <= 0) return 0;
  if (pct >= 70) return LED_COUNT;     // 8
  return (uint8_t)((pct / 10) + 1);    // 1..7
}

// Ustaw słupek + kolor, z opcją odwrócenia kierunku
void showPercentBar(int pct) {
  uint32_t col = colorForPercent(pct);
  uint8_t on = ledsForPercent(pct);

  for (uint8_t i = 0; i < LED_COUNT; i++) {
    uint8_t idx = REVERSE_BAR ? (LED_COUNT - 1 - i) : i;
    strip.setPixelColor(idx, (i < on) ? col : 0);
  }
  strip.show();
}

void clearStrip() { strip.clear(); strip.show(); }

// --- SETUP / LOOP ---
void setup() {
  strip.begin();
  strip.setBrightness(BRIGHTNESS);
  clearStrip();

  pinMode(BTN_MEAS, INPUT_PULLUP);
  pinMode(BTN_PUMP, INPUT_PULLUP);

  pinMode(PUMP1_PIN, OUTPUT);
  pinMode(PUMP2_PIN, OUTPUT);
  pumpWrite(false); // pompa/valve wyłączona na starcie

  Serial.begin(115200);
  Serial.println(F("BTN_MEAS=D10, BTN_PUMP=D13, NeoPixel=D9, Soil=A2, Valve=D5+D6(HIGH=ON)"));
  Serial.print(F("[RANGE] RAW_MIN=")); Serial.print(RAW_MIN);
  Serial.print(F("  RAW_MAX="));       Serial.println(RAW_MAX);
}

void loop() {
  static bool lastMeas = true; // HIGH = nie wciśnięty (INPUT_PULLUP)
  static bool lastPump = true;

  bool m = btnPressed(BTN_MEAS);
  bool p = btnPressed(BTN_PUMP);

  // --- POMIAR po kliknięciu BTN_MEAS (D10) ---
  if (m && lastMeas) {
    int raw = readSoilRaw();
    int pct = toPercent(raw);
    Serial.print(F("soilRaw:")); Serial.print(raw);
    Serial.print(F("  soilPct:")); Serial.println(pct);

    showPercentBar(pct);
    delay(MEASURE_DISPLAY_MS);
    clearStrip();
  }

  // --- POMPA/ZAWÓR: BTN_PUMP (D13) -> impuls 1 s ---
  if (p && lastPump) {
    Serial.println(F("[VALVE] ON for 1000 ms"));
    runPumpFor(2000);
    Serial.println(F("[VALVE] OFF"));
  }

  lastMeas = m;
  lastPump = p;

  delay(5);
}
