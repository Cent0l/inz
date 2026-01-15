#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Keypad.h>

// ===== LCD I2C =====
LiquidCrystal_I2C lcd(0x27, 16, 2);  // jeśli masz 0x3F, zmień tutaj

// ===== KLAWIATURA 4x4 =====
const byte ROWS = 4;
const byte COLS = 4;

char keys[ROWS][COLS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};

// P1..P4 -> D2..D5, P5..P8 -> D6..D9 (dopasuj do swojego podłączenia)
byte rowPins[ROWS] = {2, 3, 4, 5}; // P1..P4
byte colPins[COLS] = {6, 7, 8, 9}; // P5..P8

Keypad klawiatura = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

// ===== CZUJNIK WILGOTNOŚCI =====
const byte SOIL_PIN = A0;
const int RAW_MIN = 100;   // sucha gleba (skalibruj pod siebie)
const int RAW_MAX = 1000;  // mokra gleba (skalibruj pod siebie)

const uint8_t  BURST_SAMPLES   = 20;
const uint16_t SAMPLE_DELAY_MS = 5;

// ===== PRZEKAŹNIK (pompa) =====
const byte RELAY_PIN = 10;
// większość modułów ma logikę „aktywny stan niski”
const bool RELAY_ACTIVE_LOW = true;

void relayOn()  { digitalWrite(RELAY_PIN, RELAY_ACTIVE_LOW ? LOW : HIGH); }
void relayOff() { digitalWrite(RELAY_PIN, RELAY_ACTIVE_LOW ? HIGH : LOW); }

// ===== LOGIKA PROGU I TRYBÓW =====
int moistureThresholdPct = 40;  // domyślny próg wilgotności (w %)

// tryby pracy:
enum Mode {
  MODE_IDLE,          // normalny ekran
  MODE_SET_THRESHOLD  // wpisywanie progu po A
};

Mode currentMode = MODE_IDLE;

// bufor wpisywanej liczby progu
char thresholdBuf[4] = "";  // max 3 cyfry + terminator
uint8_t thresholdLen = 0;

// ---------- Funkcje pomocnicze ----------

int readSoilRaw() {
  long acc = 0;
  for (uint8_t i = 0; i < BURST_SAMPLES; i++) {
    acc += analogRead(SOIL_PIN);
    delay(SAMPLE_DELAY_MS);
  }
  return (int)(acc / BURST_SAMPLES);
}

// RAW -> procent (0..100), im większy, tym bardziej mokro
int rawToPercent(int raw) {
  int r = raw;
  if (r < RAW_MIN) r = RAW_MIN;
  if (r > RAW_MAX) r = RAW_MAX;

  float pct = 100.0f * (r - RAW_MIN) / float(RAW_MAX - RAW_MIN);
  int ipct = (int)(pct + 0.5f);
  if (ipct < 0)   ipct = 0;
  if (ipct > 100) ipct = 100;
  return ipct;
}

void showSoilOnLCD(int raw, int pct) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Wilg: ");
  if (pct < 10) lcd.print(' ');
  lcd.print(pct);
  lcd.print('%');

  lcd.setCursor(0, 1);
  lcd.print("RAW: ");
  lcd.print(raw);

  Serial.print(F("soilRaw="));
  Serial.print(raw);
  Serial.print(F("  soilPct="));
  Serial.print(pct);
  Serial.println('%');
}

// ekran główny
void showHomeScreen() {
  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Prog: ");
  if (moistureThresholdPct < 10)   lcd.print(' ');
  if (moistureThresholdPct < 100)  lcd.print(' ');
  lcd.print(moistureThresholdPct);
  lcd.print('%');

  lcd.setCursor(0,1);
  lcd.print("*=pomiar D=rec");
}

// wejście w tryb ustawiania progu
void enterSetThresholdMode() {
  currentMode = MODE_SET_THRESHOLD;
  thresholdLen = 0;
  thresholdBuf[0] = '\0';

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Ustaw prog (%)");
  lcd.setCursor(0,1);
  lcd.print("0-100, #:OK");
}

// obsługa wpisywania progu w trybie MODE_SET_THRESHOLD
void handleThresholdInput(char k) {
  if (k >= '0' && k <= '9') {
    // dodaj cyfrę, max 3
    if (thresholdLen < 3) {
      thresholdBuf[thresholdLen++] = k;
      thresholdBuf[thresholdLen] = '\0';

      // pokaż na LCD
      lcd.setCursor(0,1);
      lcd.print("Wartosc:    ");
      lcd.setCursor(9,1);
      lcd.print(thresholdBuf);
    }
  } else if (k == '*') {
    // kasowanie wpisu
    thresholdLen = 0;
    thresholdBuf[0] = '\0';
    lcd.setCursor(0,1);
    lcd.print("Wartosc:    ");
  } else if (k == '#') {
    // zatwierdzenie
    if (thresholdLen == 0) {
      lcd.setCursor(0,1);
      lcd.print("Podaj 0-100  ");
      return;
    }
    int val = atoi(thresholdBuf);
    if (val < 0 || val > 100) {
      lcd.setCursor(0,1);
      lcd.print("Zla wartosc! ");
      delay(1000);
      enterSetThresholdMode(); // ponowna prośba
    } else {
      moistureThresholdPct = val;
      lcd.clear();
      lcd.setCursor(0,0);
      lcd.print("Prog ustawiony");
      lcd.setCursor(0,1);
      lcd.print("na ");
      lcd.print(moistureThresholdPct);
      lcd.print('%');
      delay(1500);
      currentMode = MODE_IDLE;
      showHomeScreen();
    }
  }
  // inne klawisze w tym trybie ignorujemy
}

// ręczne podlewanie (D) – zawsze
void manualWaterOnce() {
  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Reczne podlew.");
  lcd.setCursor(0,1);
  lcd.print("ON 1s");
  relayOn();
  delay(1000);
  relayOff();
  lcd.setCursor(0,1);
  lcd.print("OFF          ");
  delay(1000);
  showHomeScreen();
}

// pomiar + automatyczne podlewanie wg progu (po *)
void measureAndAutoWaterIfNeeded() {
  int raw = readSoilRaw();
  int pct = rawToPercent(raw);

  showSoilOnLCD(raw, pct);

  delay(800);  // chwila na przeczytanie wyniku

  if (pct < moistureThresholdPct) {
    // za sucho -> podlewamy
    lcd.setCursor(0,0);
    lcd.print("Zbyt sucho   ");
    lcd.setCursor(0,1);
    lcd.print("Podlewam 1s  ");
    relayOn();
    delay(1000);
    relayOff();
    delay(800);
  } else {
    // OK, bez podlewania
    lcd.setCursor(0,0);
    lcd.print("Wilg OK      ");
    lcd.setCursor(0,1);
    lcd.print("Bez podlew.  ");
    delay(1000);
  }

  showHomeScreen();
}

// ---------- SETUP / LOOP ----------

void setup() {
  Serial.begin(9600);

  lcd.init();
  lcd.backlight();

  pinMode(SOIL_PIN, INPUT);

  pinMode(RELAY_PIN, OUTPUT);
  relayOff();

  currentMode = MODE_IDLE;
  showHomeScreen();
}

void loop() {
  char k = klawiatura.getKey();
  if (!k) {
    delay(5);
    return;
  }

  Serial.print("Key: ");
  Serial.println(k);

  if (currentMode == MODE_SET_THRESHOLD) {
    handleThresholdInput(k);
    return;
  }

  // MODE_IDLE
  if (k == '*') {
    // pomiar + ewentualne podlewanie wg progu
    measureAndAutoWaterIfNeeded();
  }
  else if (k == 'A') {
    // ustawianie progu
    enterSetThresholdMode();
  }
  else if (k == 'D') {
    // ręczne podlewanie – zawsze
    manualWaterOnce();
  }
  else {
    // inne klawisze – tylko info
    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("Klawisz: ");
    lcd.print(k);
    delay(700);
    showHomeScreen();
  }

  delay(5);
}
