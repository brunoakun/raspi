#include <Arduino.h>
#include <M5Dial.h>

static long lastPosition = 0;

void drawCounter(long value) {
    M5Dial.Display.fillScreen(BLACK);
    M5Dial.Display.setTextDatum(middle_center);

    M5Dial.Display.setTextColor(CYAN);
    M5Dial.Display.setTextSize(2);
    M5Dial.Display.drawString("M5Dial V1.1", M5Dial.Display.width() / 2, 70);

    M5Dial.Display.setTextColor(WHITE);
    M5Dial.Display.setTextSize(4);
    M5Dial.Display.drawString(String(value), M5Dial.Display.width() / 2, M5Dial.Display.height() / 2);

    M5Dial.Display.setTextColor(DARKGREY);
    M5Dial.Display.setTextSize(1.5);
    M5Dial.Display.drawString("Gira o pulsa", M5Dial.Display.width() / 2, 180);
}

void setup() {
    auto cfg = M5.config();
    M5Dial.begin(cfg, true, false);

    M5Dial.Display.setBrightness(80);
    Serial.begin(115200);
    Serial.println("M5Stack Dial V1.1 iniciado");

    lastPosition = M5Dial.Encoder.read();
    drawCounter(lastPosition);
}

void loop() {
    M5Dial.update();

    long newPosition = M5Dial.Encoder.read();
    if (newPosition != lastPosition) {
        lastPosition = newPosition;
        M5Dial.Speaker.tone(4000, 15);
        Serial.printf("Encoder: %ld\n", lastPosition);
        drawCounter(lastPosition);
    }

    if (M5Dial.BtnA.wasPressed()) {
        M5Dial.Encoder.write(0);
        lastPosition = 0;
        M5Dial.Speaker.tone(2500, 40);
        Serial.println("Boton pulsado: contador a 0");
        drawCounter(lastPosition);
    }
}
