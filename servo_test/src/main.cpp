#include <Arduino.h>
#include <ESP32Servo.h>

constexpr int SERVO_PIN = 12;
constexpr int SERVO_POSITION_A = 0;
constexpr int SERVO_POSITION_B = 90;
constexpr unsigned long POSITION_HOLD_MS = 2000;

Servo testServo;

void setup() {
  Serial.begin(115200);
  testServo.attach(SERVO_PIN);
  testServo.write(SERVO_POSITION_A);
  Serial.println("Servo test started: alternating between 0 and 90 degrees.");
}

void loop() {
  testServo.write(SERVO_POSITION_A);
  Serial.println("Servo position: 0 degrees");
  delay(POSITION_HOLD_MS);

  testServo.write(SERVO_POSITION_B);
  Serial.println("Servo position: 90 degrees");
  delay(POSITION_HOLD_MS);
}
