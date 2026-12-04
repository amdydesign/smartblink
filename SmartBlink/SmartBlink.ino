/*
 * Smart Blink - firmware for the RootMaker (ESP32-S3) desk lamp
 * by Amdy
 *
 * Works on its own (no network needed):
 *   - RAD60 radar: lamp fades in when someone is at the desk,
 *     fades out after OFF_DELAY with nobody there.
 *   - Touch4 in the base: tap = on/off, slide = brightness,
 *     hold = warm / neutral / cool white.
 *   - Knock on the lamp (RootMaker's built-in accelerometer):
 *     2 knocks = on/off, 3 knocks = next colour,
 *     5 knocks = presence radar on/off (green blink = on, red = off).
 *
 * Optional Home Assistant via MQTT (auto discovery):
 *   light, presence sensor, auto mode switch, off delay.
 *
 * Wi-Fi / MQTT setup: switch the lamp on 3 times in a row
 * (unplug-plug, less than 10 s apart). It opens the Wi-Fi network
 * "SmartBlink-XXXX" - connect with a phone and fill in the form.
 *
 * Libraries: Ryzobee, Yoke (RyzoBee), WiFiManager (tzapu),
 * PubSubClient, ArduinoJson. Board core: arduino-esp32 3.3.x, ESP32S3.
 */

#define BOARD_RYZOBEE_ROOTMAKER (1)
#include "Ryzobee.h"
#include <ryzobee_yoke.hpp>
#include <yoke_rgbw/yoke_rgbw.hpp>
#include <yoke_rad60/yoke_rad60.hpp>
#include <yoke_touch4/yoke_touch4.hpp>

#include <WiFi.h>
#include <WiFiManager.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <ArduinoOTA.h>
#include "esp_system.h"
#include "portal.h"

// ============================================================
//  HARDWARE CONFIG - change here if you wire it differently
// ============================================================
static const char* PORT_LEDS  = "rs_port1";   // TRGBW first, then RGBW modules
static const char* PORT_RADAR = "rs_port2";   // RAD60
static const char* PORT_TOUCH = "rs_port3";   // Touch4
// All LEDs show the same colour, so the firmware always drives the biggest tray (8 LEDs).
// Data for LEDs that are not connected simply leaves the end of the chain - harmless.
// Works without changes for every tray: 4x RGBW (4), TRGBW + 2x RGBW (5), TRGBW + 5x RGBW (8).
static const int   LED_COUNT  = 8;            // TRGBW = 3 LEDs, each RGBW = 1 LED
static const bool  TOUCH_REVERSED = false;    // flip if sliding works the wrong way

// ============================================================
//  BEHAVIOUR DEFAULTS
// ============================================================
static const uint32_t DEFAULT_OFF_DELAY_S = 120;  // 2 min without presence -> off
static const uint16_t DEFAULT_RADAR_RANGE_CM = 200; // radar sees people up to 2 m
static const uint32_t FADE_IN_MS    = 1200;
static const uint32_t FADE_OUT_MS   = 2500;
static const uint32_t FADE_AUTO_OFF_MS = 6000;    // slow fade when nobody is there
static const uint32_t TAP_MAX_MS    = 450;
static const uint32_t HOLD_MS       = 700;
static const uint32_t HOLD_REPEAT_MS = 1000;
// Touch: rubbing / sliding must never toggle the lamp
static const uint32_t TOUCH_RELEASE_MS = 120;   // finger counts as lifted only after 120 ms of no touch
                                                // (bridges gaps between the copper strips while sliding)
static const uint32_t TAP_MIN_MS     = 40;      // shorter contacts (1 poll = 40 ms) are noise, not a tap
static const uint32_t TAP_CONFIRM_MS = 250;     // a tap fires only if no new touch follows within 250 ms
static const uint32_t RUB_LOCK_MS    = 800;     // after rubbing / sliding: no taps for 0.8 s
static const uint32_t KNOCK_TOUCH_GUARD_MS = 1500; // knocks ignored this long after any touch
static const uint16_t MIRED_MIN = 153, MIRED_MAX = 500;   // 6500 K .. 2000 K
static const uint16_t WHITE_PRESETS[] = { 370, 250, 166 }; // 2700 K, 4000 K, 6000 K
static const uint8_t  KNOCK_DEFAULT_SENS = 8;     // 1 (hard knock) .. 12 (light tap)
static const uint32_t KNOCK_GAP_MS = 550;         // max pause between knocks in one series

// Knock colour cycle: 3 whites (mireds) then colours (r,g,b)
struct Preset { bool white; uint16_t ct; uint8_t r, g, b; };
static const Preset PRESETS[] = {
  { true, 370, 0, 0, 0 },     // warm white
  { true, 250, 0, 0, 0 },     // neutral white
  { true, 166, 0, 0, 0 },     // cool white
  { false, 0, 255, 110, 20 }, // amber
  { false, 0, 255, 40, 90 },  // pink
  { false, 0, 40, 80, 255 },  // blue
  { false, 0, 20, 220, 160 }, // teal
};
static const int PRESET_COUNT = sizeof(PRESETS) / sizeof(PRESETS[0]);

// ============================================================
Ryzobee board;
Yoke_rgbw   leds;
Yoke_rad60  radar(UART_NUM_1);
Yoke_touch4 touch(UART_NUM_2);
Preferences prefs;
WiFiManager wm;
WiFiClient  netClient;
PubSubClient mqtt(netClient);

bool ledsOk = false, radarOk = false, touchOk = false;

// ---------- light state ----------
enum ColorMode : uint8_t { MODE_WHITE = 0, MODE_RGB = 1 };
struct LightState {
  bool on = false;
  uint8_t brightness = 180;     // 1..255
  uint16_t mireds = 370;
  ColorMode mode = MODE_WHITE;
  uint8_t r = 255, g = 140, b = 60;
} light;

bool autoMode = true;
uint32_t offDelayS = DEFAULT_OFF_DELAY_S;
uint16_t radarRangeCm = DEFAULT_RADAR_RANGE_CM;
bool knockEnabled = true;
uint8_t knockSens = KNOCK_DEFAULT_SENS;
bool knockOk = false;
uint32_t lastTouchMs = 0;
uint8_t knockAddr = 0x19;
int presetIndex = 0;

// ---------- survives a crash / brown-out / ESD reset (not a power cut) ----------
#define RTC_MAGIC 0xB11C0141UL
struct RtcLight { uint32_t magic; bool on; };
RTC_NOINIT_ATTR RtcLight rtcLight;
esp_reset_reason_t bootReason = ESP_RST_UNKNOWN;

const char* resetReasonText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:  return "power-on";
    case ESP_RST_EXT:      return "external pin";
    case ESP_RST_SW:       return "software";
    case ESP_RST_PANIC:    return "crash (panic)";
    case ESP_RST_INT_WDT:  return "watchdog (int)";
    case ESP_RST_TASK_WDT: return "watchdog (task)";
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_DEEPSLEEP:return "deep sleep";
    case ESP_RST_BROWNOUT: return "brown-out (power dip)";
    case ESP_RST_PWR_GLITCH: return "power glitch";
    case ESP_RST_SDIO:     return "sdio";
    default:               return "unknown";
  }
}

// ---------- presence ----------
bool presence = false;         // debounced (stays true for offDelay after last detection)
uint32_t lastSeenMs = 0;
bool manualHold = false;        // user switched off while someone is there -> no auto-on

// ---------- fade ----------
float level = 0.0f;             // current output 0..1 (linear, before gamma)
float fadeFrom = 0.0f, fadeTo = 0.0f;
uint32_t fadeStart = 0, fadeLen = 1;

// ---------- network ----------
String devId, baseTopic, hostName;
char mqttHost[64] = "", mqttUser[32] = "", mqttPass[64] = "";
uint16_t mqttPort = 1883;
bool portalActive = false;
uint32_t lastMqttTry = 0;
bool stateDirty = false;
uint32_t lastSaveMs = 0, settingsDirtyMs = 0;

// ============================================================
//  Settings
// ============================================================
void loadSettings() {
  prefs.begin("blink", true);
  light.brightness = prefs.getUChar("bri", 180);
  light.mireds     = prefs.getUShort("ct", 370);
  light.mode       = (ColorMode)prefs.getUChar("mode", MODE_WHITE);
  light.r = prefs.getUChar("r", 255); light.g = prefs.getUChar("g", 140); light.b = prefs.getUChar("b", 60);
  autoMode  = prefs.getBool("auto", true);
  offDelayS = prefs.getUInt("dly2", DEFAULT_OFF_DELAY_S);
  radarRangeCm = prefs.getUShort("range", DEFAULT_RADAR_RANGE_CM);
  knockEnabled = prefs.getBool("knock", true);
  knockSens = prefs.getUChar("ksens", KNOCK_DEFAULT_SENS);
  presetIndex = prefs.getUChar("preset", 0) % PRESET_COUNT;
  prefs.getString("mh", mqttHost, sizeof(mqttHost));
  prefs.getString("mu", mqttUser, sizeof(mqttUser));
  prefs.getString("mp", mqttPass, sizeof(mqttPass));
  mqttPort = prefs.getUShort("mport", 1883);
  prefs.end();
  if (light.brightness == 0) light.brightness = 180;
}

void saveSettings() {
  prefs.begin("blink", false);
  prefs.putUChar("bri", light.brightness);
  prefs.putUShort("ct", light.mireds);
  prefs.putUChar("mode", light.mode);
  prefs.putUChar("r", light.r); prefs.putUChar("g", light.g); prefs.putUChar("b", light.b);
  prefs.putBool("auto", autoMode);
  prefs.putUInt("dly2", offDelayS);
  prefs.putUShort("range", radarRangeCm);
  prefs.putBool("knock", knockEnabled);
  prefs.putUChar("ksens", knockSens);
  prefs.putUChar("preset", presetIndex);
  prefs.end();
}

void markSettingsDirty() { settingsDirtyMs = millis() ? millis() : 1; }

void saveMqttSettings() {
  prefs.begin("blink", false);
  prefs.putString("mh", mqttHost);
  prefs.putString("mu", mqttUser);
  prefs.putString("mp", mqttPass);
  prefs.putUShort("mport", mqttPort);
  prefs.end();
}

// ============================================================
//  LED output
// ============================================================
void baseColor(uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& w) {
  if (light.mode == MODE_RGB) {
    r = light.r; g = light.g; b = light.b; w = 0;
    return;
  }
  // White from the W channel, tinted with RGB towards warm or cool.
  w = 255; r = g = b = 0;
  const float mid = 250.0f;                 // ~4000 K = plain W channel
  if (light.mireds > mid) {
    float t = (light.mireds - mid) / (MIRED_MAX - mid);
    r = (uint8_t)(200 * t); g = (uint8_t)(70 * t);
  } else {
    float t = (mid - light.mireds) / (mid - MIRED_MIN);
    b = (uint8_t)(180 * t); g = (uint8_t)(50 * t);
  }
}

void renderLeds() {
  if (!ledsOk) return;
  uint8_t r, g, b, w;
  baseColor(r, g, b, w);
  float lv = level * level;                 // simple perceptual curve
  // while ON never go fully dark: lowest brightness still glows a little
  if (light.on && fadeTo > 0 && lv < 2.5f / 255.0f) lv = 2.5f / 255.0f;
  auto sc = [&](uint8_t c) -> uint8_t { return (uint8_t)(c * lv + 0.5f); };
  leds.setColor(sc(r), sc(g), sc(b), sc(w));
  leds.show();
}

void startFade(float target, uint32_t ms) {
  fadeFrom = level; fadeTo = target;
  fadeStart = millis(); fadeLen = ms ? ms : 1;
}

float targetLevel() { return light.on ? light.brightness / 255.0f : 0.0f; }

void updateFade() {
  static uint32_t lastRender = 0;
  uint32_t now = millis();
  float t = (now - fadeStart) / (float)fadeLen;
  if (t > 1.0f) t = 1.0f;
  float e = t * t * (3 - 2 * t);            // smoothstep
  float nl = fadeFrom + (fadeTo - fadeFrom) * e;
  if (fabsf(nl - level) > 0.0005f || now - lastRender > 1000) {
    level = nl;
    renderLeds();
    lastRender = now;
  }
}

// Change helpers --------------------------------------------------
void setOn(bool on, uint32_t fadeMs) {
  light.on = on;
  startFade(targetLevel(), fadeMs);
  stateDirty = true;
}

void applyLevelNow() {                       // brightness / colour change while on
  startFade(targetLevel(), 150);
  stateDirty = true;
  markSettingsDirty();
}

static const uint8_t MIN_USEFUL_BRIGHTNESS = 64;  // below ~25 % (about 6 % light) a toggle counts as "off"
static const uint8_t RESTORE_BRIGHTNESS = 150;

void userSetOn(bool on) {
  if (on) {
    lastSeenMs = millis();                   // give the user a full delay
    manualHold = false;
    if (!light.on && light.brightness < MIN_USEFUL_BRIGHTNESS) light.brightness = RESTORE_BRIGHTNESS;
    setOn(true, FADE_IN_MS);
  } else {
    if (presence) manualHold = true;         // don't switch back on while still sitting there
    setOn(false, FADE_OUT_MS);
  }
}

// tap / double knock: a lamp dimmed almost to nothing counts as off -> switch it on properly
void toggleLight() {
  if (light.on && light.brightness < MIN_USEFUL_BRIGHTNESS) {
    light.brightness = RESTORE_BRIGHTNESS;
    lastSeenMs = millis(); manualHold = false;
    startFade(targetLevel(), FADE_IN_MS);
    stateDirty = true; markSettingsDirty();
    return;
  }
  userSetOn(!light.on);
}

// ============================================================
//  Presence (RAD60)
// ============================================================
void updatePresence() {
  if (!radarOk) return;
  uint32_t now = millis();
  bool raw = radar.isDetected();
  if (raw) lastSeenMs = now;
  bool newPresence = raw || (presence && (now - lastSeenMs) < offDelayS * 1000UL);

  if (newPresence != presence) {
    presence = newPresence;
    stateDirty = true;
    if (presence) {
      if (autoMode && !light.on && !manualHold) setOn(true, FADE_IN_MS);
    } else {
      manualHold = false;
      if (autoMode && light.on) setOn(false, FADE_AUTO_OFF_MS);
    }
  }
}

// ============================================================
//  Touch (Touch4): tap / slide / hold
// ============================================================
float padPosition(uint8_t mask) {
  float sum = 0; int n = 0;
  for (int i = 0; i < 4; i++) if (mask & (1 << i)) { sum += i; n++; }
  float p = n ? sum / n : -1;
  return (TOUCH_REVERSED && n) ? 3.0f - p : p;
}

void updateTouch() {
  if (!touchOk) return;
  static bool down = false, sliding = false, holdFired = false;
  static uint32_t downMs = 0, lastHoldMs = 0, lastMaskMs = 0;
  static uint32_t pendingTapMs = 0;          // a short contact waiting to be confirmed as a tap
  static uint32_t noTapUntil = 0;            // rubbing / sliding lock
  static float startPos = 0, lastStepPos = 0;
  static uint8_t holdIndex = 0;

  uint8_t mask = touch.getTouchMask() & 0x0F;
  uint32_t now = millis();
  if (mask) { lastTouchMs = now; lastMaskMs = now; }  // knocks caused by touching the base are ignored

  // pending tap: fire it only if the finger stayed away (a rub = several quick contacts)
  if (pendingTapMs && !down && now - pendingTapMs >= TAP_CONFIRM_MS) {
    pendingTapMs = 0;
    if ((int32_t)(now - noTapUntil) >= 0) {
      Serial.println("TOUCH tap -> toggle");
      toggleLight();
    }
  }

  if (mask && !down) {                       // finger down
    if (pendingTapMs) {                      // new contact right after a short one = rubbing, not a tap
      pendingTapMs = 0;
      noTapUntil = now + RUB_LOCK_MS;
      Serial.println("TOUCH rubbing - tap cancelled");
    }
    down = true; sliding = false; holdFired = false;
    downMs = now; startPos = lastStepPos = padPosition(mask);
    return;
  }
  if (!mask && down && now - lastMaskMs < TOUCH_RELEASE_MS) return;  // short gap (between strips): still down
  if (mask && down) {                        // finger still there
    float pos = padPosition(mask);
    if (!sliding && fabsf(pos - startPos) >= 0.9f) {
      sliding = true;
      if (!light.on) { light.brightness = 20; userSetOn(true); }
    }
    if (sliding) {
      float d = pos - lastStepPos;
      if (fabsf(d) >= 0.5f) {                // one pad step = ~25 % brightness
        int nb = (int)light.brightness + (int)(d * 64);
        light.brightness = (uint8_t)constrain(nb, 5, 255);
        lastStepPos = pos;
        applyLevelNow();
      }
    } else if (now - downMs >= HOLD_MS && (!holdFired || now - lastHoldMs >= HOLD_REPEAT_MS)) {
      // hold: step through warm / neutral / cool white
      holdFired = true; lastHoldMs = now;
      holdIndex = (holdIndex + 1) % 3;
      light.mode = MODE_WHITE;
      light.mireds = WHITE_PRESETS[holdIndex];
      if (!light.on) userSetOn(true); else applyLevelNow();
    }
    return;
  }
  if (!mask && down) {                       // finger up (no touch for TOUCH_RELEASE_MS)
    down = false;
    uint32_t contact = lastMaskMs - downMs;  // real contact time, without the release delay
    if (sliding || holdFired) {
      noTapUntil = now + RUB_LOCK_MS;        // end of a slide / hold never counts as a tap
    } else if (contact >= TAP_MIN_MS && contact <= TAP_MAX_MS) {
      pendingTapMs = now;                    // confirmed in TAP_CONFIRM_MS if no new touch follows
    }                                        // shorter blips = noise, longer = nothing
  }
}

// ============================================================
//  Knock (LIS2DW12 accelerometer on RootMaker, tap detection)
//  2 knocks = on/off, 3 knocks = next colour preset, 5 knocks = radar auto mode on/off
// ============================================================
bool accWrite(uint8_t reg, uint8_t val) {
  TwoWire& w = board.maker.getWire();
  w.beginTransmission(knockAddr);
  w.write(reg); w.write(val);
  return w.endTransmission() == 0;
}

bool accRead(uint8_t reg, uint8_t& val) {
  TwoWire& w = board.maker.getWire();
  w.beginTransmission(knockAddr);
  w.write(reg);
  if (w.endTransmission(false) != 0) return false;
  if (w.requestFrom((int)knockAddr, 1) != 1) return false;
  val = w.read();
  return true;
}

// Knock = short spike of acceleration above the slowly-tracked resting value.
// All 400 Hz samples are read from the sensor FIFO, so short knocks are not missed.
float knockThresholdMg() { return 40.0f + (12 - (int)knockSens) * 60.0f; }  // sens 8 -> 280 mg
float accPeakMg = 0;                   // biggest spike since last diagnostics line

void applyKnockThreshold() {}          // threshold is computed in software

void setupKnock() {
  uint8_t who = 0;
  for (uint8_t a : { (uint8_t)0x19, (uint8_t)0x18 }) {
    knockAddr = a;
    if (accRead(0x0F, who) && who == 0x44) { knockOk = true; break; }
  }
  if (!knockOk) return;
  accWrite(0x21, 0x0C);                // CTRL2: BDU + register auto-increment
  accWrite(0x20, 0x74);                // CTRL1: 400 Hz, high performance
  accWrite(0x25, 0x04);                // CTRL6: +-2 g, low noise
  accWrite(0x2E, 0xC0);                // FIFO_CTRL: continuous mode
}

bool readAccSamples(void (*cb)(float, float, float)) {
  uint8_t n = 0;
  if (!accRead(0x2F, n)) return false; // FIFO_SAMPLES
  n &= 0x3F;
  TwoWire& w = board.maker.getWire();
  while (n--) {
    w.beginTransmission(knockAddr);
    w.write(0x28);
    if (w.endTransmission(false) != 0) return false;
    if (w.requestFrom((int)knockAddr, 6) != 6) return false;
    int16_t raw[3];
    for (int i = 0; i < 3; i++) { uint8_t lo = w.read(), hi = w.read(); raw[i] = (int16_t)((hi << 8) | lo) >> 2; }
    cb(raw[0] * 0.244f, raw[1] * 0.244f, raw[2] * 0.244f);   // mg (14-bit, 2 g)
  }
  return true;
}

uint32_t knockEventMs = 0;
bool knockEvent = false;
void onAccSample(float x, float y, float z) {
  static float bx = 0, by = 0, bz = 0;
  static bool init = false;
  static uint32_t lastHit = 0;
  if (!init) { bx = x; by = y; bz = z; init = true; }
  float dx = x - bx, dy = y - by, dz = z - bz;
  float dev = sqrtf(dx * dx + dy * dy + dz * dz);
  bx += 0.02f * dx; by += 0.02f * dy; bz += 0.02f * dz;    // slow resting value (gravity)
  if (dev > accPeakMg) accPeakMg = dev;
  uint32_t now = millis();
  if (dev > knockThresholdMg() && now - lastHit > 150) { lastHit = now; knockEvent = true; }
}

// short colour blink as feedback, then back to normal output
void flashFeedback(uint8_t r, uint8_t g, uint8_t b, int times) {
  if (!ledsOk) return;
  for (int i = 0; i < times; i++) {
    leds.setColor(r, g, b, 0); leds.show(); delay(180);
    leds.setColor(0, 0, 0, 0); leds.show(); delay(150);
  }
  renderLeds();
}

void toggleAutoMode() {
  autoMode = !autoMode;
  manualHold = false;
  if (autoMode) flashFeedback(0, 160, 40, 2);     // green x2 = radar ON
  else flashFeedback(170, 20, 0, 1);              // red x1  = radar OFF
  Serial.printf("Presence radar auto mode: %s\r\n", autoMode ? "ON" : "OFF");
  markSettingsDirty(); stateDirty = true;
}

void nextPreset() {
  presetIndex = (presetIndex + 1) % PRESET_COUNT;
  const Preset& p = PRESETS[presetIndex];
  if (p.white) { light.mode = MODE_WHITE; light.mireds = p.ct; }
  else { light.mode = MODE_RGB; light.r = p.r; light.g = p.g; light.b = p.b; }
  if (!light.on) userSetOn(true); else applyLevelNow();
}

void updateKnock() {
  if (!knockOk || !knockEnabled) return;
  static uint8_t count = 0;
  static uint32_t lastTapMs = 0;
  uint32_t now = millis();
  knockEvent = false;
  readAccSamples(onAccSample);
  if (now - lastTouchMs < KNOCK_TOUCH_GUARD_MS) { // finger on / just left the touch field (rubbing shakes the lamp)
    if (knockEvent) Serial.println("KNOCK ignored (touch)");
    count = 0;
    return;
  }
  if (knockEvent) { count++; lastTapMs = now; Serial.printf("KNOCK %d\n", count); }
  if (count && now - lastTapMs > KNOCK_GAP_MS) {
    if (count == 2) toggleLight();
    else if (count == 3) nextPreset();
    else if (count == 5 || count == 6) toggleAutoMode(); // 4 knocks: ignored on purpose
    else if (count > 6) Serial.printf("KNOCK series of %d ignored (vibration, not knocks)\n", count);
    count = 0;                                    // a single knock is ignored (desk bumps)
  }
}

// radar range: people farther than this are ignored (moving and sitting still)
void applyRadarRange() {
  if (!radarOk) return;
  bool ok = radar.setMotionNear(10) && radar.setMotionFar(radarRangeCm) &&
            radar.setBreathNear(10) && radar.setBreathFar(radarRangeCm);
  Serial.printf("Radar range %u cm: %s\r\n", radarRangeCm, ok ? "ok" : "FAILED");
}

// ============================================================
//  MQTT / Home Assistant
// ============================================================
String t(const char* s) { return baseTopic + s; }

void addDevice(JsonDocument& d) {
  JsonObject dev = d["dev"].to<JsonObject>();
  dev["ids"][0] = devId;
  dev["name"] = "Smart Blink";
  dev["mf"] = "Amdy";
  dev["mdl"] = "Smart Blink (RootMaker)";
  dev["sw"] = "1.5.0";
}

void publishDiscovery() {
  char buf[900];
  {
    JsonDocument d;
    d["name"] = nullptr;
    d["uniq_id"] = devId + "_light";
    d["schema"] = "json";
    d["cmd_t"] = t("/light/set");
    d["stat_t"] = t("/light/state");
    d["avty_t"] = t("/status");
    d["brightness"] = true;
    JsonArray modes = d["supported_color_modes"].to<JsonArray>();
    modes.add("color_temp"); modes.add("rgb");
    d["min_mirs"] = MIRED_MIN; d["max_mirs"] = MIRED_MAX;
    addDevice(d);
    serializeJson(d, buf);
    mqtt.publish(("homeassistant/light/" + devId + "/config").c_str(), buf, true);
  }
  {
    JsonDocument d;
    d["name"] = "Presence";
    d["uniq_id"] = devId + "_presence";
    d["dev_cla"] = "occupancy";
    d["stat_t"] = t("/presence");
    d["avty_t"] = t("/status");
    addDevice(d);
    serializeJson(d, buf);
    mqtt.publish(("homeassistant/binary_sensor/" + devId + "/config").c_str(), buf, true);
  }
  {
    JsonDocument d;
    d["name"] = "Auto on/off (presence)";
    d["uniq_id"] = devId + "_auto";
    d["cmd_t"] = t("/auto/set");
    d["stat_t"] = t("/auto/state");
    d["avty_t"] = t("/status");
    d["icon"] = "mdi:motion-sensor";
    addDevice(d);
    serializeJson(d, buf);
    mqtt.publish(("homeassistant/switch/" + devId + "/config").c_str(), buf, true);
  }
  {
    JsonDocument d;
    d["name"] = "Off delay";
    d["uniq_id"] = devId + "_delay";
    d["cmd_t"] = t("/delay/set");
    d["stat_t"] = t("/delay/state");
    d["avty_t"] = t("/status");
    d["min"] = 1; d["max"] = 60; d["step"] = 1;
    d["unit_of_meas"] = "min";
    d["mode"] = "box";
    d["icon"] = "mdi:timer-outline";
    addDevice(d);
    serializeJson(d, buf);
    mqtt.publish(("homeassistant/number/" + devId + "/config").c_str(), buf, true);
  }
  {
    JsonDocument d;
    d["name"] = "Knock control";
    d["uniq_id"] = devId + "_knock";
    d["cmd_t"] = t("/knock/set");
    d["stat_t"] = t("/knock/state");
    d["avty_t"] = t("/status");
    d["icon"] = "mdi:gesture-double-tap";
    addDevice(d);
    serializeJson(d, buf);
    mqtt.publish(("homeassistant/switch/" + devId + "_knock/config").c_str(), buf, true);
  }
  {
    JsonDocument d;
    d["name"] = "Knock sensitivity";
    d["uniq_id"] = devId + "_ksens";
    d["cmd_t"] = t("/ksens/set");
    d["stat_t"] = t("/ksens/state");
    d["avty_t"] = t("/status");
    d["min"] = 1; d["max"] = 12; d["step"] = 1;
    d["mode"] = "slider";
    d["icon"] = "mdi:vibrate";
    addDevice(d);
    serializeJson(d, buf);
    mqtt.publish(("homeassistant/number/" + devId + "_ksens/config").c_str(), buf, true);
  }
  {
    JsonDocument d;
    d["name"] = "Radar range";
    d["uniq_id"] = devId + "_range";
    d["cmd_t"] = t("/range/set");
    d["stat_t"] = t("/range/state");
    d["avty_t"] = t("/status");
    d["min"] = 0.5; d["max"] = 5; d["step"] = 0.5;
    d["unit_of_meas"] = "m";
    d["mode"] = "slider";
    d["icon"] = "mdi:radar";
    addDevice(d);
    serializeJson(d, buf);
    mqtt.publish(("homeassistant/number/" + devId + "_range/config").c_str(), buf, true);
  }
  {
    JsonDocument d;
    d["name"] = "Last reset";
    d["uniq_id"] = devId + "_reset";
    d["stat_t"] = t("/reset");
    d["avty_t"] = t("/status");
    d["ent_cat"] = "diagnostic";
    d["icon"] = "mdi:restart-alert";
    addDevice(d);
    serializeJson(d, buf);
    mqtt.publish(("homeassistant/sensor/" + devId + "_reset/config").c_str(), buf, true);
  }
}

void publishState() {
  if (!mqtt.connected()) return;
  char buf[200];
  JsonDocument d;
  d["state"] = light.on ? "ON" : "OFF";
  d["brightness"] = light.brightness;
  if (light.mode == MODE_RGB) {
    d["color_mode"] = "rgb";
    JsonObject c = d["color"].to<JsonObject>();
    c["r"] = light.r; c["g"] = light.g; c["b"] = light.b;
  } else {
    d["color_mode"] = "color_temp";
    d["color_temp"] = light.mireds;
  }
  serializeJson(d, buf);
  mqtt.publish(t("/light/state").c_str(), buf, true);
  mqtt.publish(t("/presence").c_str(), presence ? "ON" : "OFF", true);
  mqtt.publish(t("/auto/state").c_str(), autoMode ? "ON" : "OFF", true);
  mqtt.publish(t("/delay/state").c_str(), String(offDelayS / 60).c_str(), true);
  mqtt.publish(t("/knock/state").c_str(), knockEnabled ? "ON" : "OFF", true);
  mqtt.publish(t("/ksens/state").c_str(), String(knockSens).c_str(), true);
  mqtt.publish(t("/range/state").c_str(), String(radarRangeCm / 100.0f, 1).c_str(), true);
}

void onMqtt(char* topic, byte* payload, unsigned int len) {
  String tp(topic);
  String msg; msg.reserve(len);
  for (unsigned int i = 0; i < len; i++) msg += (char)payload[i];

  if (tp == t("/light/set")) {
    JsonDocument d;
    if (deserializeJson(d, msg)) return;
    uint32_t fade = d["transition"].is<float>() ? (uint32_t)(d["transition"].as<float>() * 1000) : 0;
    if (d["brightness"].is<int>()) light.brightness = constrain(d["brightness"].as<int>(), 1, 255);
    if (d["color_temp"].is<int>()) {
      light.mode = MODE_WHITE;
      light.mireds = constrain(d["color_temp"].as<int>(), MIRED_MIN, MIRED_MAX);
    }
    if (d["color"].is<JsonObject>()) {
      light.mode = MODE_RGB;
      light.r = d["color"]["r"] | 255; light.g = d["color"]["g"] | 255; light.b = d["color"]["b"] | 255;
    }
    markSettingsDirty();
    const char* st = d["state"] | "";
    if (!strcmp(st, "ON")) {
      if (!light.on) { lastSeenMs = millis(); manualHold = false; setOn(true, fade ? fade : FADE_IN_MS); }
      else applyLevelNow();
    } else if (!strcmp(st, "OFF")) {
      if (presence) manualHold = true;
      setOn(false, fade ? fade : FADE_OUT_MS);
    } else if (light.on) applyLevelNow();
    stateDirty = true;
  } else if (tp == t("/auto/set")) {
    autoMode = (msg == "ON");
    markSettingsDirty(); stateDirty = true;
  } else if (tp == t("/delay/set")) {
    int m = constrain(msg.toInt(), 1, 60);
    offDelayS = m * 60;
    markSettingsDirty(); stateDirty = true;
  } else if (tp == t("/knock/set")) {
    knockEnabled = (msg == "ON");
    markSettingsDirty(); stateDirty = true;
  } else if (tp == t("/range/set")) {
    float m = constrain(msg.toFloat(), 0.5f, 5.0f);
    radarRangeCm = (uint16_t)(m * 100 + 0.5f);
    applyRadarRange();
    markSettingsDirty(); stateDirty = true;
  } else if (tp == t("/ksens/set")) {
    knockSens = (uint8_t)constrain(msg.toInt(), 1, 12);
    if (knockOk) applyKnockThreshold();
    markSettingsDirty(); stateDirty = true;
  }
}

void handleMqtt() {
  if (mqttHost[0] == 0 || WiFi.status() != WL_CONNECTED) return;
  if (mqtt.connected()) { mqtt.loop(); return; }
  uint32_t now = millis();
  if (now - lastMqttTry < 5000) return;
  lastMqttTry = now;
  mqtt.setServer(mqttHost, mqttPort);
  bool ok = mqttUser[0]
    ? mqtt.connect(hostName.c_str(), mqttUser, mqttPass, t("/status").c_str(), 1, true, "offline")
    : mqtt.connect(hostName.c_str(), t("/status").c_str(), 1, true, "offline");
  if (!ok) return;
  mqtt.publish(t("/status").c_str(), "online", true);
  mqtt.subscribe(t("/light/set").c_str());
  mqtt.subscribe(t("/auto/set").c_str());
  mqtt.subscribe(t("/delay/set").c_str());
  mqtt.subscribe(t("/knock/set").c_str());
  mqtt.subscribe(t("/ksens/set").c_str());
  mqtt.subscribe(t("/range/set").c_str());
  publishDiscovery();
  mqtt.publish(t("/reset").c_str(), resetReasonText(bootReason), true);
  publishState();
}

// ============================================================
//  Wi-Fi setup (triple power-on opens the setup network)
// ============================================================
WiFiManagerParameter pSection("<div class='sb-sec'>Home Assistant &middot; optional</div>");
WiFiManagerParameter pHost("mqtt_host", "MQTT server", "", 63, "placeholder='192.168.1.10'");
WiFiManagerParameter pHostHint("<div class='sb-small'>IP of your Home Assistant. Leave empty if you don't use it.</div>");
WiFiManagerParameter pPort("mqtt_port", "MQTT port", "1883", 6, "inputmode='numeric'");
WiFiManagerParameter pUser("mqtt_user", "MQTT user", "", 31, "placeholder='user' autocapitalize='none'");
WiFiManagerParameter pPass("mqtt_pass", "MQTT password", "", 63, "placeholder='password' type='password'");

void onPortalSave() {
  strlcpy(mqttHost, pHost.getValue(), sizeof(mqttHost));
  strlcpy(mqttUser, pUser.getValue(), sizeof(mqttUser));
  strlcpy(mqttPass, pPass.getValue(), sizeof(mqttPass));
  mqttPort = atoi(pPort.getValue()); if (!mqttPort) mqttPort = 1883;
  saveMqttSettings();
}

bool checkTriplePowerOn() {
  // only real unplug-plug cycles count; crash / brown-out / ESD resets must not open the setup network
  if (bootReason != ESP_RST_POWERON) return false;
  prefs.begin("boot", false);
  uint8_t n = prefs.getUChar("n", 0) + 1;
  prefs.putUChar("n", n);
  prefs.end();
  return n >= 3;
}

void clearBootCounter() {
  prefs.begin("boot", false); prefs.putUChar("n", 0); prefs.end();
}

void setupNetwork(bool forcePortal) {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(hostName.c_str());
  pHost.setValue(mqttHost, 63);
  pUser.setValue(mqttUser, 31);
  pPass.setValue(mqttPass, 63);
  pPort.setValue(String(mqttPort).c_str(), 6);
  wm.addParameter(&pSection);
  wm.addParameter(&pHost); wm.addParameter(&pHostHint); wm.addParameter(&pPort);
  wm.addParameter(&pUser); wm.addParameter(&pPass);
  wm.setSaveParamsCallback(onPortalSave);
  wm.setConfigPortalBlocking(false);
  wm.setConfigPortalTimeout(600);           // AP closes after 10 min, lamp keeps working
  wm.setTitle("SmartBlink");
  // look of the setup page (portal.h): SmartBlink by Amdy, lamp drawing, powered by RootMaker / RyzoBee
  wm.setCustomHeadElement(PORTAL_HEAD);
  wm.setCustomBodyFooter(PORTAL_FOOTER);
  static std::vector<const char*> menu = { "wifi", "exit" };
  wm.setMenu(menu);
  wm.setShowInfoErase(false);
  wm.setShowInfoUpdate(false);
  String ap = "SmartBlink-" + devId.substring(devId.length() - 4);
  if (forcePortal) {
    wm.startConfigPortal(ap.c_str());
    portalActive = true;
  } else {
    // try saved Wi-Fi; no portal if nothing saved (works fully offline)
    WiFi.begin();
  }
  ArduinoOTA.setHostname(hostName.c_str());
  ArduinoOTA.begin();
  mqtt.setBufferSize(1024);
  mqtt.setCallback(onMqtt);
}

void portalBlink() {                         // soft blue pulse while setup network is open
  if (!ledsOk) return;
  float p = (sinf(millis() / 400.0f) + 1) * 0.5f;
  leds.setColor(0, 0, (uint8_t)(20 + 80 * p), 0);
  leds.show();
}

// ============================================================
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nSmart Blink 1.5.0 starting");

  bootReason = esp_reset_reason();
  bool unexpectedReset = bootReason != ESP_RST_POWERON && bootReason != ESP_RST_SW &&
                         bootReason != ESP_RST_DEEPSLEEP && bootReason != ESP_RST_UNKNOWN;
  bool wasOn = rtcLight.magic == RTC_MAGIC && rtcLight.on;
  Serial.printf("Reset reason: %s%s\n", resetReasonText(bootReason),
                unexpectedReset ? (wasOn ? " - lamp was on, restoring" : " - lamp was off") : "");

  bool forcePortal = checkTriplePowerOn();
  loadSettings();

  uint64_t mac = ESP.getEfuseMac();
  char id[13]; snprintf(id, sizeof(id), "%012llx", (unsigned long long)mac);
  devId = String("smartblink_") + String(id).substring(6);
  baseTopic = "smartblink/" + String(id).substring(6);
  hostName = "smartblink-" + String(id).substring(8);

  board.maker.begin(false, false, false, false);

  auto* pl = board.maker.useport(PORT_LEDS);
  if (pl && leds.begin(pl) == YOKE_PORT_ERROR_NONE && leds.setNumLeds(LED_COUNT)) {
    ledsOk = true;
    leds.setColor(0, 0, 0, 0); leds.show();
  }
  Serial.printf("LEDs: %s (%d)\n", ledsOk ? "ok" : "FAILED", LED_COUNT);

  auto* pr = board.maker.useport(PORT_RADAR);
  radarOk = pr && radar.begin(pr) == YOKE_PORT_ERROR_NONE;
  if (radarOk) applyRadarRange();
  Serial.printf("Radar: %s\n", radarOk ? "ok" : "FAILED");

  Touch4Config tc;
  tc.poll_interval_ms = 40;                  // fast enough for sliding
  auto* pt = board.maker.useport(PORT_TOUCH);
  touchOk = pt && touch.begin(pt, true, tc) == YOKE_PORT_ERROR_NONE;
  Serial.printf("Touch4: %s\n", touchOk ? "ok" : "FAILED");

  setupKnock();
  Serial.printf("Knock sensor: %s (0x%02X)\n", knockOk ? "ok" : "FAILED", knockAddr);

  setupNetwork(forcePortal);
  if (forcePortal) Serial.println("Setup network open");

  if (unexpectedReset && wasOn) {            // glitch while lit: come back on quickly, no fade from dark
    light.on = true;
    lastSeenMs = millis();
    startFade(targetLevel(), 300);
    stateDirty = true;
  }
  rtcLight.magic = RTC_MAGIC;
  rtcLight.on = light.on;
}

void loop() {
  uint32_t now = millis();

  static bool bootCleared = false;
  if (!bootCleared && now > 10000) { clearBootCounter(); bootCleared = true; }

  if (portalActive) {
    wm.process();
    if (!wm.getConfigPortalActive()) { portalActive = false; startFade(targetLevel(), 300); }
  }

  updatePresence();
  updateTouch();
  updateKnock();
  rtcLight.on = light.on;                    // remembered across crash / brown-out resets
  if (portalActive && !light.on) portalBlink(); else updateFade();

  ArduinoOTA.handle();
  handleMqtt();
  if (stateDirty) { publishState(); stateDirty = false; }

  // diagnostics on USB serial (115200): touch raw values + radar
  static uint32_t lastDiag = 0;
  if (now - lastDiag > 250) {
    lastDiag = now;
    if (touchOk)
      Serial.printf("TOUCH conn=%d mask=%X raw=%5u %5u %5u %5u | ", touch.isConnected(), touch.getTouchMask(),
                    touch.getRawData(0), touch.getRawData(1), touch.getRawData(2), touch.getRawData(3));
    else
      Serial.print("TOUCH not found | ");
    if (radarOk)
      Serial.printf("RADAR det=%d targets=%u dist=%u | AUTO %s%s | LIGHT %s lvl=%.2f | ",
                    radar.isDetected(), radar.getTargetCount(), radar.getTargetDistance(0),
                    autoMode ? "on" : "OFF", manualHold ? " (hold: switched off by hand)" : "",
                    light.on ? "on" : "off", level);
    else
      Serial.printf("RADAR not found | LIGHT %s lvl=%.2f | ", light.on ? "on" : "off", level);
    if (knockOk) Serial.printf("ACC peak=%4.0f mg (knock above %.0f)\r\n", accPeakMg, knockThresholdMg());
    else Serial.print("ACC not found\r\n");
    accPeakMg = 0;
  }

  // write settings to flash at most every 5 s after a change
  if (settingsDirtyMs && now - settingsDirtyMs > 5000) { saveSettings(); settingsDirtyMs = 0; }

  delay(10);
}