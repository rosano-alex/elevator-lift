#include <Arduino.h>

constexpr uint8_t kUpButton = 2;
constexpr uint8_t kDownButton = 3;
constexpr uint8_t kLowerLimit = 4;
constexpr uint8_t kMotorPwm = 5;
constexpr uint8_t kMotorIn1 = 6;
constexpr uint8_t kMotorIn2 = 7;
constexpr uint8_t kMotorStandby = 8;
constexpr uint8_t kUpperLimit = 9;
constexpr uint8_t kStopButton = 10;

constexpr uint8_t kMotorSpeed = 255;  // 0–255. Use a slow geared drive.
constexpr uint32_t kButtonDebounceMs = 30;
constexpr uint32_t kDepartureTimeoutMs = 1000;
constexpr uint32_t kTravelTimeoutMs = 6000;

class CommandButton {
 public:
  explicit CommandButton(uint8_t pin) : pin_(pin) {}

  void begin(uint32_t now) {
    pinMode(pin_, INPUT_PULLUP);
    rawPressed_ = digitalRead(pin_) == LOW;
    stablePressed_ = rawPressed_;
    changedAt_ = now;
  }

  bool newPress(uint32_t now) {
    const bool pressed = digitalRead(pin_) == LOW;
    if (pressed != rawPressed_) {
      rawPressed_ = pressed;
      changedAt_ = now;
    }
    if (stablePressed_ != rawPressed_ && now - changedAt_ >= kButtonDebounceMs) {
      stablePressed_ = rawPressed_;
      return stablePressed_;
    }
    return false;
  }

  bool released() const { return !rawPressed_ && !stablePressed_; }
  bool rawPressed() const { return rawPressed_; }

 private:
  const uint8_t pin_;
  bool rawPressed_ = false;
  bool stablePressed_ = false;
  uint32_t changedAt_ = 0;
};

enum class State { Idle, MovingUp, MovingDown, Fault };

CommandButton upButton(kUpButton);
CommandButton downButton(kDownButton);
State state = State::Idle;
bool buttonsArmed = false;
bool waitingForDeparture = false;
uint32_t startedAt = 0;

void stopMotor() {
  digitalWrite(kMotorStandby, LOW);
  analogWrite(kMotorPwm, 0);
  digitalWrite(kMotorIn1, LOW);
  digitalWrite(kMotorIn2, LOW);
}

void enterFault(const __FlashStringHelper* reason) {
  stopMotor();
  state = State::Fault;
  digitalWrite(LED_BUILTIN, HIGH);
  Serial.print(F("FAULT: "));
  Serial.println(reason);
}

void startMovement(bool up, bool departureLimitOpen, uint32_t now) {
  state = up ? State::MovingUp : State::MovingDown;
  startedAt = now;
  waitingForDeparture = departureLimitOpen;
  buttonsArmed = false;

  digitalWrite(kMotorIn1, up ? HIGH : LOW);
  digitalWrite(kMotorIn2, up ? LOW : HIGH);
  analogWrite(kMotorPwm, kMotorSpeed);
  digitalWrite(kMotorStandby, HIGH);
  Serial.println(up ? F("Moving up") : F("Moving down"));
}

void setup() {
  pinMode(kMotorStandby, OUTPUT);
  digitalWrite(kMotorStandby, LOW);
  pinMode(kMotorPwm, OUTPUT);
  pinMode(kMotorIn1, OUTPUT);
  pinMode(kMotorIn2, OUTPUT);
  stopMotor();

  pinMode(kLowerLimit, INPUT_PULLUP);
  pinMode(kUpperLimit, INPUT_PULLUP);
  pinMode(kStopButton, INPUT_PULLUP);
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);

  const uint32_t now = millis();
  upButton.begin(now);
  downButton.begin(now);
  Serial.begin(9600);
  Serial.println(F("Elevator controller started"));
}

void loop() {
  if (state == State::Fault) {
    return;
  }

  // NC switches are closed to ground at rest. An open circuit reads HIGH.
  const bool lowerOpen = digitalRead(kLowerLimit) == HIGH;
  const bool upperOpen = digitalRead(kUpperLimit) == HIGH;
  if (digitalRead(kStopButton) == HIGH) {
    enterFault(F("STOP circuit open"));
    return;
  }
  if (lowerOpen && upperOpen) {
    enterFault(F("Both limit circuits open"));
    return;
  }

  const uint32_t now = millis();
  const bool upPressed = upButton.newPress(now);
  const bool downPressed = downButton.newPress(now);

  if (state == State::Idle) {
    if (upButton.released() && downButton.released()) {
      buttonsArmed = true;
    }
    if (upButton.rawPressed() && downButton.rawPressed()) {
      buttonsArmed = false;
    }
    if (buttonsArmed && upPressed && !upperOpen) {
      startMovement(true, lowerOpen, now);
    } else if (buttonsArmed && downPressed && !lowerOpen) {
      startMovement(false, upperOpen, now);
    }
    return;
  }

  const bool movingUp = state == State::MovingUp;
  const bool destinationOpen = movingUp ? upperOpen : lowerOpen;
  const bool departureOpen = movingUp ? lowerOpen : upperOpen;

  if (destinationOpen) {
    stopMotor();
    state = State::Idle;
    Serial.println(movingUp ? F("Upper limit open") : F("Lower limit open"));
    return;
  }

  // The departure switch must close again as the car moves away from it.
  if (!departureOpen) {
    waitingForDeparture = false;
  }
  if (waitingForDeparture && now - startedAt >= kDepartureTimeoutMs) {
    enterFault(F("Departure limit stayed open"));
  } else if (now - startedAt >= kTravelTimeoutMs) {
    enterFault(F("Travel timed out"));
  }
}
