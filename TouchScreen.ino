#include <Arduino.h>
#include <Adafruit_ILI9341.h>
#include <Wire.h>

constexpr uint8_t kUpButton = 2;
constexpr uint8_t kDownButton = 3;
constexpr uint8_t kLowerLimit = 4;
constexpr uint8_t kMotorPwm = 5;
constexpr uint8_t kMotorIn1 = 6;
constexpr uint8_t kMotorIn2 = 7;
constexpr uint8_t kMotorStandby = 8;
constexpr uint8_t kUpperLimit = 9;
constexpr uint8_t kStopButton = A0;
constexpr uint8_t kTftCs = 10;
constexpr uint8_t kTftDc = A1;
constexpr uint8_t kFaultLed = A2;  // Optional external LED with series resistor.

constexpr uint8_t kTouchAddress = 0x38;
constexpr uint8_t kTouchStatusRegister = 0x02;
constexpr uint32_t kTouchPollMs = 20;
constexpr uint32_t kTouchReleaseMs = 50;

constexpr int16_t kScreenWidth = 240;
constexpr int16_t kScreenHeight = 320;
constexpr int16_t kButtonX = 16;
constexpr int16_t kButtonWidth = 208;
constexpr int16_t kButtonHeight = 68;
constexpr int16_t kTopButtonY = 132;
constexpr int16_t kBottomButtonY = 216;
constexpr uint16_t kBackground = 0x08A4;
constexpr uint16_t kStatusBackground = 0x19A8;
constexpr uint16_t kButtonColor = 0x04D2;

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
enum class FloorRequest { None, Top, Bottom };

Adafruit_ILI9341 display(kTftCs, kTftDc);

CommandButton upButton(kUpButton);
CommandButton downButton(kDownButton);
State state = State::Idle;
bool buttonsArmed = false;
bool waitingForDeparture = false;
uint32_t startedAt = 0;
uint32_t lastTouchPollAt = 0;
uint32_t touchReleasedAt = 0;
bool measuringTouchRelease = false;
uint8_t lastIdlePosition = 0xFF;

// Forward declaration keeps the sketch compatible with Arduino's preprocessing.
FloorRequest readFloorTouch(uint32_t now);

void showStatus(const __FlashStringHelper* label, uint16_t color,
                const __FlashStringHelper* detail) {
  display.fillRect(16, 44, 208, 70, kStatusBackground);
  display.setTextColor(color);
  display.setTextSize(2);
  display.setCursor(26, 59);
  display.print(label);
  if (detail != nullptr) {
    display.setTextColor(ILI9341_WHITE);
    display.setTextSize(1);
    display.setCursor(26, 88);
    display.print(detail);
  }
}

void drawFloorButton(int16_t y, int16_t labelWidth, const __FlashStringHelper* label) {
  display.fillRoundRect(kButtonX, y, kButtonWidth, kButtonHeight, 9, kButtonColor);
  display.setTextColor(ILI9341_WHITE);
  display.setTextSize(3);
  display.setCursor((kScreenWidth - labelWidth) / 2, y + (kButtonHeight - 24) / 2);
  display.print(label);
}

void drawPanel() {
  display.fillScreen(kBackground);
  display.setTextWrap(false);
  display.setTextColor(ILI9341_WHITE);
  display.setTextSize(2);
  display.setCursor(16, 15);
  display.print(F("Elevator"));
  drawFloorButton(kTopButtonY, 3 * 18, F("TOP"));
  drawFloorButton(kBottomButtonY, 6 * 18, F("BOTTOM"));
}

void showIdleStatus(bool lowerOpen, bool upperOpen) {
  const uint8_t position = lowerOpen ? 1 : (upperOpen ? 2 : 0);
  if (position == lastIdlePosition) {
    return;
  }
  lastIdlePosition = position;
  if (lowerOpen) {
    showStatus(F("Bottom limit"), ILI9341_WHITE, F("Select TOP to move"));
  } else if (upperOpen) {
    showStatus(F("Top limit"), ILI9341_WHITE, F("Select BOTTOM to move"));
  } else {
    showStatus(F("Between floors"), ILI9341_WHITE, F("Select a floor"));
  }
}

bool hitFloorButton(int16_t x, int16_t y, int16_t top) {
  return x >= kButtonX && x < kButtonX + kButtonWidth &&
         y >= top && y < top + kButtonHeight;
}

FloorRequest readFloorTouch(uint32_t now) {
  if (now - lastTouchPollAt < kTouchPollMs) {
    return FloorRequest::None;
  }
  lastTouchPollAt = now;

  // Read count and the first contact in one checked I2C transaction.
  Wire.beginTransmission(kTouchAddress);
  Wire.write(kTouchStatusRegister);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(kTouchAddress, uint8_t{5}) != 5) {
    measuringTouchRelease = false;
    return FloorRequest::None;
  }

  const uint8_t contacts = Wire.read() & 0x0F;
  const uint8_t xHigh = Wire.read();
  const uint8_t xLow = Wire.read();
  const uint8_t yHigh = Wire.read();
  const uint8_t yLow = Wire.read();

  if (contacts == 0) {
    if (!measuringTouchRelease) {
      measuringTouchRelease = true;
      touchReleasedAt = now;
    }
    return FloorRequest::None;
  }

  // Require a fresh tap after startup, arrival, or an invalid I2C read.
  const bool freshTouch = measuringTouchRelease && now - touchReleasedAt >= kTouchReleaseMs;
  measuringTouchRelease = false;
  const uint8_t event = xHigh >> 6;
  if (!freshTouch || contacts != 1 || (event != 0 && event != 2)) {
    return FloorRequest::None;
  }

  const uint16_t rawX = (static_cast<uint16_t>(xHigh & 0x0F) << 8) | xLow;
  const uint16_t rawY = (static_cast<uint16_t>(yHigh & 0x0F) << 8) | yLow;
  if (rawX >= kScreenWidth || rawY >= kScreenHeight) {
    return FloorRequest::None;
  }

  // The FT6206-compatible sensor is reversed on both axes at TFT rotation 0.
  const int16_t x = kScreenWidth - 1 - rawX;
  const int16_t y = kScreenHeight - 1 - rawY;
  if (hitFloorButton(x, y, kTopButtonY)) {
    return FloorRequest::Top;
  }
  if (hitFloorButton(x, y, kBottomButtonY)) {
    return FloorRequest::Bottom;
  }
  return FloorRequest::None;
}

void stopMotor() {
  digitalWrite(kMotorStandby, LOW);
  analogWrite(kMotorPwm, 0);
  digitalWrite(kMotorIn1, LOW);
  digitalWrite(kMotorIn2, LOW);
}

void enterFault(const __FlashStringHelper* reason) {
  stopMotor();
  state = State::Fault;
  digitalWrite(kFaultLed, HIGH);
  Serial.print(F("FAULT: "));
  Serial.println(reason);
  showStatus(F("Fault - reset Uno"), ILI9341_YELLOW, reason);
}

bool interlocksOk(bool lowerOpen, bool upperOpen) {
  if (digitalRead(kStopButton) == HIGH) {
    enterFault(F("STOP circuit open"));
    return false;
  }
  if (lowerOpen && upperOpen) {
    enterFault(F("Both limit circuits open"));
    return false;
  }
  return true;
}

void startMovement(bool up) {
  buttonsArmed = false;
  measuringTouchRelease = false;
  lastIdlePosition = 0xFF;
  const __FlashStringHelper* motionLabel = up ? F("Moving up") : F("Moving down");
  showStatus(motionLabel, ILI9341_CYAN, nullptr);

  // Finish the display update with the motor off, then recheck the switches.
  const bool lowerOpen = digitalRead(kLowerLimit) == HIGH;
  const bool upperOpen = digitalRead(kUpperLimit) == HIGH;
  if (!interlocksOk(lowerOpen, upperOpen) || (up ? upperOpen : lowerOpen)) {
    return;
  }

  state = up ? State::MovingUp : State::MovingDown;
  startedAt = millis();
  waitingForDeparture = up ? lowerOpen : upperOpen;

  digitalWrite(kMotorIn1, up ? HIGH : LOW);
  digitalWrite(kMotorIn2, up ? LOW : HIGH);
  analogWrite(kMotorPwm, kMotorSpeed);
  digitalWrite(kMotorStandby, HIGH);
  Serial.println(motionLabel);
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
  pinMode(kFaultLed, OUTPUT);
  digitalWrite(kFaultLed, LOW);

  Serial.begin(9600);
  Wire.begin();
  Wire.setWireTimeout(3000, true);
  display.begin();
  display.setRotation(0);
  drawPanel();

  const uint32_t now = millis();
  upButton.begin(now);
  downButton.begin(now);
  Serial.println(F("Elevator controller started"));
}

void loop() {
  if (state == State::Fault) {
    return;
  }

  // NC switches are closed to ground at rest. An open circuit reads HIGH.
  const bool lowerOpen = digitalRead(kLowerLimit) == HIGH;
  const bool upperOpen = digitalRead(kUpperLimit) == HIGH;
  if (!interlocksOk(lowerOpen, upperOpen)) {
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
    const FloorRequest touch = readFloorTouch(now);
    const bool goTop = touch == FloorRequest::Top || (buttonsArmed && upPressed);
    const bool goBottom = touch == FloorRequest::Bottom || (buttonsArmed && downPressed);
    if (goTop != goBottom && !(goTop ? upperOpen : lowerOpen)) {
      startMovement(goTop);
    } else {
      showIdleStatus(lowerOpen, upperOpen);
    }
    return;
  }

  const bool movingUp = state == State::MovingUp;
  const bool destinationOpen = movingUp ? upperOpen : lowerOpen;
  const bool departureOpen = movingUp ? lowerOpen : upperOpen;

  if (destinationOpen) {
    stopMotor();
    state = State::Idle;
    showIdleStatus(lowerOpen, upperOpen);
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
