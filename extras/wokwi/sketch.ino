#define PIN_LUZ    34
#define PIN_BUZZER 25

int luzMinima = 20;  // % (depois virá do backend)

int lerLuzPercent() {
  int bruto = analogRead(PIN_LUZ);          // 0..4095
  return 100 - map(bruto, 0, 4095, 0, 100); // 100% = claro, 0% = escuro
}

void sirene() {
  tone(PIN_BUZZER, 660); delay(300);
  tone(PIN_BUZZER, 880); delay(300);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUZZER, OUTPUT);
  analogReadResolution(12);
}

void loop() {
  int luz = lerLuzPercent();
  Serial.printf("Luz: %d %%\n", luz);

  if (luz < luzMinima) {
    sirene();
  } else {
    noTone(PIN_BUZZER);
    delay(500);
  }
}
