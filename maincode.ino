
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ======================================================
// WIFI CONFIGURATION
// ======================================================

const char* ssid     = "######";
const char* password = "######";

// ======================================================
// CIRCUITDIGEST API
// ======================================================

String apiKey     = "######";
String mobile     = "91######";
String templateID = "103";

// ======================================================
// LCD
// ======================================================

LiquidCrystal_I2C lcd(0x27, 16, 2);

// ======================================================
// PIN DEFINITIONS
// ======================================================

#define BTN_CHANGE  D5
#define BTN_OK      D6
#define RELAY_PIN   D7

// ======================================================
// TIMING
// ======================================================

#define LONG_PRESS_MS     5000
#define LONG_PRESS_MAX_MS 5500   // window: 5.0s to 5.5s only

// ======================================================
// GLOBAL VARIABLES
// ======================================================

String generatedOTP = "";
String enteredOTP   = "";

int currentDigit  = 0;
int digitPosition = 0;

bool lastChangeState    = HIGH;
bool lastOKState        = HIGH;

unsigned long okPressTime    = 0;
bool          okIsHeld       = false;
bool          longPressFired = false;

int wrongAttempts = 0;

bool otpSent = false;   // track if OTP has been sent (entry mode active)

// ======================================================
// SETUP
// ======================================================

void setup()
{
  Serial.begin(115200);

  randomSeed(micros());

  Wire.begin(D2, D1);
  lcd.init();
  lcd.backlight();

  pinMode(BTN_CHANGE, INPUT_PULLUP);
  pinMode(BTN_OK,     INPUT_PULLUP);

  pinMode(RELAY_PIN, OUTPUT);

  // DEFAULT: HIGH = Lock ENGAGED
  digitalWrite(RELAY_PIN, HIGH);

  // ====================================================
  // WIFI
  // ====================================================

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Connecting WiFi");

  WiFi.begin(ssid, password);

  int dots = 0;

  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    lcd.setCursor(dots % 16, 1);
    lcd.print(".");
    dots++;
  }

  Serial.println("WiFi Connected");

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("WiFi Connected!");
  lcd.setCursor(0, 1);
  lcd.print(WiFi.localIP());

  delay(2000);

  showHomeScreen();
}

// ======================================================
// MAIN LOOP
// ======================================================

void loop()
{
  bool changeState = digitalRead(BTN_CHANGE);
  bool okState     = digitalRead(BTN_OK);

  unsigned long now = millis();

  // ====================================================
  // CHANGE BUTTON - CYCLE DIGIT (only in entry mode)
  // ====================================================

  if (changeState == LOW && lastChangeState == HIGH)
  {
    if (otpSent)
    {
      currentDigit = (currentDigit + 1) % 10;
      updateOTPDisplay();
    }
    delay(150);
  }

  // ====================================================
  // OK BUTTON PRESSED DOWN
  // ====================================================

  if (okState == LOW && lastOKState == HIGH)
  {
    okPressTime    = now;
    okIsHeld       = true;
    longPressFired = false;
  }

  // ====================================================
  // OK BUTTON HELD - CHECK FOR LONG PRESS WINDOW
  // ====================================================

  if (okState == LOW && okIsHeld)
  {
    unsigned long held = now - okPressTime;

    // Trigger ONCE when held crosses 5 seconds
    if (held >= LONG_PRESS_MS && !longPressFired)
    {
      longPressFired = true;

      // Visual feedback immediately at 5s
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Sending OTP...");

      generateOTP();
      sendOTP();

      // Reset entry state
      enteredOTP    = "";
      digitPosition = 0;
      currentDigit  = 0;
      wrongAttempts = 0;
      otpSent       = true;

      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Enter OTP:");

      updateOTPDisplay();
    }
  }

  // ====================================================
  // OK BUTTON RELEASED
  // ====================================================

  if (okState == HIGH && lastOKState == LOW)
  {
    if (okIsHeld)
    {
      okIsHeld = false;

      // SHORT PRESS = digit confirm (only in entry mode, no long press fired)
      if (!longPressFired && otpSent)
      {
        enteredOTP += String(currentDigit);
        digitPosition++;
        currentDigit = 0;

        Serial.print("Digit added. OTP so far: ");
        Serial.println(enteredOTP);

        if (digitPosition < 4)
        {
          updateOTPDisplay();
        }
        else
        {
          verifyOTP();
        }
      }
    }
  }

  // SAVE STATES
  lastChangeState = changeState;
  lastOKState     = okState;
}

// ======================================================
// GENERATE OTP
// ======================================================

void generateOTP()
{
  generatedOTP = "";

  for (int i = 0; i < 4; i++)
  {
    generatedOTP += String(random(1, 10));
  }

  Serial.print("Generated OTP: ");
  Serial.println(generatedOTP);
}

// ======================================================
// SEND OTP SMS
// ======================================================

void sendOTP()
{
  if (WiFi.status() != WL_CONNECTED)
  {
    Serial.println("WiFi Not Connected");

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("WiFi Lost!");
    lcd.setCursor(0, 1);
    lcd.print("Reconnecting...");

    WiFi.begin(ssid, password);

    int wait = 0;

    while (WiFi.status() != WL_CONNECTED && wait < 20)
    {
      delay(500);
      wait++;
    }

    if (WiFi.status() != WL_CONNECTED)
    {
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("No WiFi!");
      lcd.setCursor(0, 1);
      lcd.print("Try Again Later");
      delay(2000);
      return;
    }
  }

  WiFiClient client;
  HTTPClient http;

  String url =
    "http://www.circuitdigest.cloud/api/v1/send_sms?ID="
    + templateID;

  http.begin(client, url);
  http.addHeader("Content-Type",  "application/json");
  http.addHeader("Authorization", apiKey);

  String payload =
    "{\"mobiles\":\"" + mobile +
    "\",\"var1\":\"OTP: "  + generatedOTP +
    "\",\"var2\":\"ESP8266 Smart Lock\"}";

  Serial.println("Posting to API...");
  Serial.println("Payload: " + payload);

  int httpCode = http.POST(payload);

  Serial.print("HTTP Response Code: ");
  Serial.println(httpCode);

  if (httpCode > 0)
  {
    String response = http.getString();
    Serial.println("Response: " + response);

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("OTP SENT!");
    lcd.setCursor(0, 1);
    lcd.print("Check Your SMS");
  }
  else
  {
    Serial.println("HTTP POST Failed");

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("SMS FAILED!");
    lcd.setCursor(0, 1);
    lcd.print("Hold OK 5s Again");
  }

  http.end();
  delay(2000);
}

// ======================================================
// UPDATE OTP DISPLAY
// ======================================================

void updateOTPDisplay()
{
  lcd.setCursor(0, 1);
  lcd.print("                ");   // clear line
  lcd.setCursor(0, 1);
  lcd.print(">");

  // Show confirmed digits as *
  for (int i = 0; i < (int)enteredOTP.length(); i++)
  {
    lcd.print("*");
  }

  // Show current digit being selected
  lcd.print(currentDigit);
}

// ======================================================
// VERIFY OTP
// ======================================================

void verifyOTP()
{
  Serial.println("=======================");
  Serial.print("Entered:   ");
  Serial.println(enteredOTP);
  Serial.print("Generated: ");
  Serial.println(generatedOTP);
  Serial.println("=======================");

  lcd.clear();

  // ====================================================
  // CORRECT OTP
  // ====================================================

  if (enteredOTP == generatedOTP)
  {
    Serial.println(">>> ACCESS GRANTED <<<");

    lcd.setCursor(0, 0);
    lcd.print("ACCESS GRANTED!");
    lcd.setCursor(0, 1);
    lcd.print("Opening Door...");

    delay(1500);

    // =================================================
    // RELAY LOW = UNLOCK (Active LOW relay)
    // =================================================
    digitalWrite(RELAY_PIN, LOW);

    Serial.println("Relay -> LOW (Door Open)");

    // COUNTDOWN
    for (int i = 15; i >= 1; i--)
    {
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("DOOR IS OPEN");
      lcd.setCursor(0, 1);
      lcd.print("Locking in ");
      lcd.print(i);
      lcd.print("s ");
      delay(1000);
    }

    // =================================================
    // RELAY HIGH = LOCK (Back to default)
    // =================================================
    digitalWrite(RELAY_PIN, HIGH);

    Serial.println("Relay -> HIGH (Door Locked)");

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("DOOR LOCKED");
    lcd.setCursor(0, 1);
    lcd.print("Stay Safe!");

    delay(2000);

    // FULL RESET
    wrongAttempts = 0;
    enteredOTP    = "";
    generatedOTP  = "";
    digitPosition = 0;
    currentDigit  = 0;
    otpSent       = false;

    showHomeScreen();
  }

  // ====================================================
  // WRONG OTP
  // ====================================================

  else
  {
    wrongAttempts++;

    Serial.print("Wrong attempt #");
    Serial.println(wrongAttempts);

    // ==================================================
    // RETRIES REMAINING
    // ==================================================

    if (wrongAttempts < 3)
    {
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("WRONG OTP!");
      lcd.setCursor(0, 1);
      lcd.print("Left: ");
      lcd.print(3 - wrongAttempts);
      lcd.print(" Hold OK=New");

      delay(2500);

      enteredOTP    = "";
      digitPosition = 0;
      currentDigit  = 0;

      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Enter OTP:");

      updateOTPDisplay();
    }

    // ==================================================
    // 3 STRIKES - SYSTEM LOCKED
    // ==================================================

    else
    {
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("LOCKED OUT!");
      lcd.setCursor(0, 1);
      lcd.print("Hold OK 5s=Reset");

      delay(4000);

      wrongAttempts = 0;
      enteredOTP    = "";
      generatedOTP  = "";
      digitPosition = 0;
      currentDigit  = 0;
      otpSent       = false;

      showHomeScreen();
    }
  }
}

// ======================================================
// HOME SCREEN
// ======================================================

void showHomeScreen()
{
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Smart Lock Ready");
  lcd.setCursor(0, 1);
  lcd.print("Hold OK for 5s");
}