#define PIN_LUZ    34
#define PIN_BUZZER 25

void bipRapido() {
  tone(PIN_BUZZER, 2000, 60);  // 2 kHz por 60 ms
  delay(80);
  noTone(PIN_BUZZER);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUZZER, OUTPUT);
  analogReadResolution(12);

  Serial.println("Teste do buzzer...");
  bipRapido();
  Serial.println("Teste do sensor de luz (tampe e destampe o sensor):");
}

void loop() {
  int bruto = analogRead(PIN_LUZ);  // 0..4095
  int pct   = 100 - map(bruto, 0, 4095, 0, 100);
  Serial.printf("bruto: %4d | luz: %3d %%\n", bruto, pct);
  delay(300);
}
