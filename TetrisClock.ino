/*******************************************************************
    Tetris clock that fetches its time Using the EzTimeLibrary

    For use with the ESP32 or TinyPICO
 *                                                                 *
    Written by Brian Lough
    YouTube: https://www.youtube.com/brianlough
    Tindie: https://www.tindie.com/stores/brianlough/
    Twitter: https://twitter.com/witnessmenow
 *******************************************************************/

// ----------------------------
// Standard Libraries - Already Installed if you have ESP32 set up
// ----------------------------

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <Update.h>

// ----------------------------
// Additional Libraries - each one of these will need to be installed.
// ----------------------------

// Double buffering: gezeichnet wird in einen unsichtbaren Puffer, der
// erst fertig auf einmal umgeschaltet wird. Zusammen mit der eigenen
// Animations-Task wird die Bildwiederholung nie mehr durchs Zeichnen
// ausgebremst -> kein Zittern waehrend die Steine fallen.
#define double_buffer

#include <PxMatrix.h>
// The library for controlling the LED Matrix
// https://github.com/2dom/PxMatrix

// Adafruit GFX library is a dependancy for the PxMatrix Library
// https://github.com/adafruit/Adafruit-GFX-Library

// V17: install the matching TetrisMatrixDraw.cpp/.h from this package.
// The library assigns different colours to stones sharing an edge.
#include "TetrisMatrixDraw.h"
#include "ClockDrop.h"
#include "PanelLayout.h"
// https://github.com/toblum/TetrisAnimation

#include <ezTime.h>
// Library used for getting the time and adjusting for DST
// https://github.com/ropg/ezTime

#include <ArduinoOTA.h>
// Flashen per WLAN aus der Arduino IDE. Bestandteil des ESP32-Cores.

#include <WiFiManager.h>
// WLAN-Einrichtung per Captive Portal ("TetrisClock-Setup").
// https://github.com/tzapu/WiFiManager

#include <MQTT.h>
// MQTT-Anbindung an Home Assistant.
// Install via Library Manager: "MQTT" von 256dpi (256dpi/arduino-mqtt)

// WireGuard-ESP32-Arduino 0.1.5 (ciniml / Kenta Ida).
// Fuer den hier verwendeten ESP32 Arduino Core 2.0.17 wird die Bibliothek
// bewusst direkt eingebunden.
#include <WireGuard-ESP32.h>
#define TETRIS_HAS_WIREGUARD 1

// lwIP-Zugriff fuer das optionale Split-Routing von WireGuard.
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"

#include <time.h>
#include <esp_system.h>
// esp_system.h: esp_reset_reason() fuer die Statuszeile der WebGUI.

#include "soc/rtc_cntl_reg.h"
// Needed to disable the brownout detector below. This board's power
// supply dips enough under load (WiFi TX bursts + the LED matrix
// switching current at the same time) to trigger it.
// Dauerhafte Loesung ist Hardware: Elko >=1000 uF am Panel, 100 uF am ESP32.

// ---- Stuff to configure ----

// Name des WLAN-Setup-Access-Points von WiFiManager.
#define WIFI_MANAGER_AP_NAME "TetrisClock-Setup"

// Hostname for mDNS - the clock is reachable at http://<MDNS_HOSTNAME>.local
#define MDNS_HOSTNAME "tetrisuhr"

// Standard-Zeitzone fuer den allerersten Start.
#define DEFAULT_TIMEZONE "Europe/Berlin"
// Lokal hinterlegte Regel fuer Deutschland: funktioniert ohne Onlinedienst.
#define TZ_POSIX_DE "CET-1CEST,M3.5.0,M10.5.0/3"

// Standard-MQTT-Basistopic, aenderbar in der WebGUI.
#define MQTT_DEFAULT_BASE "ihmSelbst/tetrisuhr"
#define FW_SEMVER "3.0.2"

// Laufzeit-Einstellungen (WebGUI / MQTT), persistiert in NVS.
// Die Werte hier sind nur die Vorgaben fuer den allerersten Start.

// 12-Stunden-Format (AM/PM) statt 24h.
bool twelveHourFormat = false;

// true: jede Minute werden alle Ziffern neu aufgebaut.
bool forceRefresh = false;

// Zeitzone (tz database), z. B. Europe/Berlin.
String timezoneString = DEFAULT_TIMEZONE;
// true, solange eine andere Zone als Europe/Berlin noch nicht online
// geladen werden konnte (bis dahin laeuft CET/CEST als Fallback).
bool tzLookupPending = false;
unsigned long lastTzRetryMs = 0;
const unsigned long TZ_RETRY_MS = 600000UL; // 10 Minuten

// ---- Display modes ----
#define MODE_TETRIS 0
#define MODE_MARIO 1
#define MODE_MATRIXRAIN 2
#define MODE_INVADERS 3
#define MODE_NIXIE 4
#define MODE_SPLITFLAP 5
#define MODE_CLASSIC 6
#define MODE_NEG 7
#define MODE_POS 8
#define MODE_RETRO 9
#define MODE_COUNT 10
bool dynamicFall = false;
int displayMode = MODE_TETRIS;

// LED brightness, 10-255 (0 would be unreadable/looks "broken").
uint8_t displayBrightness = 90;

// Mindest-Fallgeschwindigkeit in Prozent der Normalgeschwindigkeit
// (100 = alle gleich schnell, 50 = manche halb so schnell, ...)
int minFallPct = 50;

// Nachtabsenkung mit weichem Uebergang
bool nightEnabled = false;
int nightStart = 22;          // Stunde, ab der gedimmt wird
int nightEnd = 6;             // Stunde, ab der wieder hell wird
uint8_t nightBrightness = 20; // Helligkeit nachts
int fadeMinutes = 30;         // Dauer des Uebergangs
uint8_t currentBrightness = 0;

// ---- MQTT / Home Assistant ----
// Feste char-Arrays statt String: die 256dpi-MQTT-Bibliothek speichert bei
// begin() nur den rohen Zeiger auf den Hostnamen, keine eigene Kopie.
bool mqttEnabled = false;
char mqttHost[40] = "";
uint16_t mqttPort = 1883;
char mqttUser[24] = "";
char mqttPass[32] = "";
char mqttBase[32] = MQTT_DEFAULT_BASE;
bool mqttDiscovery = true;
bool mqttLegacyCleared = false;
unsigned long lastMqttAttemptMs = 0;
unsigned long mqttRetryDelayMs = 5000;
unsigned long lastMqttDiscoveryMs = 0;
volatile bool mqttReconfigureRequested = false;
volatile bool wgRemoteReconfigureRequested = false;

// ---- Firmware-Update / Home Assistant ----
// Manifest und Firmware liegen auf Home Assistant. Der ESP32 holt sie selbst
// (Pull-OTA). Fehler bleiben seriell und beeinflussen Uhr/Matrix nicht.
char otaManifestUrl[192] = "";
char otaFirmwareUrl[192] = "";
char otaLatestVersion[32] = FW_SEMVER;
char otaFirmwareMd5[33] = "";
volatile bool otaInstallRequested = false;
bool otaBusy = false;
bool otaWebUploadSuccess = false;
unsigned long lastOtaManifestCheckMs = 0;
const unsigned long OTA_MANIFEST_INTERVAL_MS = 300000UL; // 5 Minuten
const unsigned long OTA_STALL_TIMEOUT_MS = 10000UL;

// ---- WireGuard (optional / fehlertolerant) ----
// Leere Zugangsdaten bedeuten: WireGuard bleibt aus. Ein Fehler hier darf
// niemals Anzeige, lokale WebGUI, OTA oder MQTT im lokalen Netz blockieren.
bool wgEnabled = false;
char wgLocalIp[16] = "10.8.0.2";
char wgPrivateKey[64] = "";
char wgEndpoint[80] = "";
uint16_t wgEndpointPort = 51820;
char wgPeerPublicKey[64] = "";
// Routing:
// AUTO  = bevorzugt lokalen WLAN-Zugriff; wenn MQTT/HA nicht lokal erreichbar
//         ist, wird automatisch Full-Tunnel verwendet.
// SPLIT = nur das Tunnel-Subnetz geht durch WireGuard.
// FULL  = gesamter Verkehr ausserhalb des lokalen WLAN-Subnetzes geht durch WG.
enum WgRoutingMode : uint8_t {
  WG_ROUTE_AUTO  = 0,
  WG_ROUTE_SPLIT = 1,
  WG_ROUTE_FULL  = 2
};
uint8_t wgRoutingMode = WG_ROUTE_AUTO;
bool wgEffectiveFullTunnel = false;                  // aktuell angewandte Entscheidung
char wgMask[16] = "255.255.255.0";
bool wgStarted = false;
bool wgRestartRequired = false;
IPAddress wgEndpointIp;                              // aktuell genutzte Endpoint-IP
IPAddress wgLocalIpAtStart;                          // WLAN-IP beim letzten wg.begin()
bool wgNeedsReinit = false;                          // WLAN war weg -> Tunnel neu aufbauen
unsigned long lastWgAttemptMs = 0;
unsigned long lastWgDnsCheckMs = 0;
const unsigned long WG_DNS_CHECK_MS = 600000UL;      // DynDNS alle 10 min pruefen
unsigned long wgRetryDelayMs = 15000;
bool wgSerialNoLibShown = false;
bool wgSerialConfigShown = false;
bool wgSerialStartupDiagShown = false;
bool wgSerialWaitTimeShown = false;
#if TETRIS_HAS_WIREGUARD
static WireGuard wg;
#endif

// Anzeigedauer der "Fertig"-Animationen (Sekunden), MQTT-konfigurierbar
// und in Flash persistiert.
uint16_t washerDoneSec = 15;
uint16_t dryerDoneSec = 15;
uint16_t dishwasherDoneSec = 15;
uint16_t doorbellDoneSec = 8;
// -----------------------------

// ----- Wiring -------
#define P_LAT 22
#define P_A 19
#define P_B 23
#define P_C 18
#define P_D 5
#define P_E 15
#define P_OE 21 // Konfig 3 im PinTestNr (OE=21, MOSI=13)


// Firmware-Kennung - wird als ALLERERSTE Zeile im Serial Monitor
// ausgegeben. So sieht man sofort, ob wirklich diese Version geflasht wurde.
#define FW_VERSION "TetrisClock v" FW_SEMVER

// Bildwiederholung (displayTask, Core 1, Prio 5) und Zeichnen
// (animationTask, Core 0, Prio 1) laufen in eigenen FreeRTOS-Tasks,
// nicht in Timer-ISRs: PxMatrix::display() nutzt SPI mit Mutex.
#define DISPLAY_SHOW_TIME 30          // same value PinTest uses
#define ANIMATION_INTERVAL_MS 50      // 50ms-Takt, Ziffern fallen pixelweise
TaskHandle_t displayTaskHandle = NULL;
SemaphoreHandle_t displayMutex = NULL;
volatile bool animationEnabled = false;

// Sperrt den Zeichenpuffer und den gemeinsam genutzten Anzeige-Zustand
// gegen gleichzeitigen Zugriff von loop() und animationTask.
#define DISPLAY_LOCK()   xSemaphoreTake(displayMutex, portMAX_DELAY)
#define DISPLAY_UNLOCK() xSemaphoreGive(displayMutex)

// Kompakter RGB565-Farbaufbau fuer die Hausgeraete-Animationen.
#define RGB565(r,g,b) ((uint16_t)((((uint16_t)(r)&0xF8)<<8)|(((uint16_t)(g)&0xFC)<<3)|((uint16_t)(b)>>3)))

// Sample both separator pixels at the graphics driver, after composition.
// PxMatrix::getPixel() is a stub. This reads the drawing commands instead.
uint8_t panelId=CLOCK_PANEL_DEFAULT;
class ClockPanel : public Adafruit_GFX {
  PxMATRIX *matrix=nullptr;
  PanelLayout layout=panels[CLOCK_PANEL_DEFAULT];
public:
  ClockPanel(): Adafruit_GFX(64,32) {}
  void begin(){
    layout=panels[panelId];
    static PxMATRIX hw(layout.width,layout.height,P_LAT,P_OE,P_A,P_B,P_C,P_D,P_E);
    matrix=&hw;
    matrix->setPanelsWidth(layout.modules());
    matrix->begin(layout.scan(),SPI_BUS_CLK,13,SPI_BUS_MISO,SPI_BUS_SS);
    matrix->clearDisplay(false);
    matrix->clearDisplay(true);
  }
  void setBrightness(uint8_t b){matrix->setBrightness(b);}
  void display(uint16_t t){matrix->display(t);}
  void clearDisplay(){matrix->clearDisplay();}
  void retroCell(int x,int y,uint16_t c,uint16_t shade){
    int size=2*layout.scale();
    for(int j=0;j<size;j++) for(int i=0;i<size;i++)
      matrix->drawPixel(layout.x(x)+i,layout.y(y)+j,
                        PanelLayout::inset(i,j,size)?shade:c);
  }
  int16_t probeX=-1,upper=0,lower=0;
  uint16_t topColor=0,bottomColor=0;
  uint32_t frames=0;
  void sampleAt(int x,int a,int b){probeX=x;upper=a;lower=b;}
  void drawPixel(int16_t x,int16_t y,uint16_t c) override {
    if(x==probeX){
      if(y==upper) topColor=c;
      if(y==lower) bottomColor=c;
    }
    if(x<0||y<0||x>=64||y>=32) return;
    int xx=layout.x(x),yy=layout.y(y);
    matrix->drawPixel(xx,yy,c);
    if(layout.scale()==2){
      matrix->drawPixel(xx+1,yy,c);
      matrix->drawPixel(xx,yy+1,c);
      matrix->drawPixel(xx+1,yy+1,c);
    }
  }
  void showBuffer(){
    matrix->showBuffer();
    ++frames;
  }
};
ClockPanel display;

WiFiManager wifiManager;
WebServer server(80);
Preferences preferences;

// MQTT-Verbindung (eigener WiFiClient, unabhaengig vom Webserver).
WiFiClient mqttNet;
MQTTClient mqttClient(1024);

TetrisMatrixDraw tetris(display); // Main clock
TetrisMatrixDraw tetris2(display); // The "M" of AM/PM
TetrisMatrixDraw tetris3(display); // The "P" or "A" of AM/PM

// myTZ wird ausschliesslich aus dem loop()-Task benutzt (loop, Webserver,
// MQTT-Callback). Der Animations-Task liest nur lastDisplayedTime/-AmPm.
Timezone myTZ;
unsigned long oneSecondLoopDue = 0;

bool showColon = true;
volatile bool finishedAnimating = false;
bool displayIntro = true;

String lastDisplayedTime = "";
String lastDisplayedAmPm = "";

// Set while a status message (WiFi setup / no WiFi) is being shown,
// so the animation task leaves it alone instead of overdrawing it.
volatile bool suppressAnimation = false;
bool wifiLostMessageShown = false;

// Zaehlt jede Bildwiederholung des displayTask; wird alle 10 s als
// "Refresh/s=..." seriell ausgegeben.
volatile uint32_t displayRefreshCount = 0;

void animationHandler(); // defined further down

// ---- Overlays: Hausgeraete, Klingel und HA-Lauftext ----
enum OverlayMode : uint8_t {
  OVERLAY_NONE,
  OVERLAY_WASHER,
  OVERLAY_DRYER,
  OVERLAY_DISHWASHER,
  OVERLAY_DOORBELL,
  OVERLAY_SCROLL
};
OverlayMode overlayMode = OVERLAY_NONE;
unsigned long overlayStartedMs = 0, overlayUntilMs = 0;
uint8_t doorbellCount = 1;

// Lauftext-Einstellungen (Home Assistant)
char scrollText[161] = "";
uint16_t scrollSpeedMs = 60;       // ms pro Pixel
uint8_t scrollRepeats = 1;
uint8_t scrollColorIndex = 0;      // 0 weiss, 1 rot, 2 gruen, 3 blau, 4 gelb, 5 cyan, 6 magenta

// Aktuell laufender Text: eigene Kopie, damit HA bereits den naechsten Text
// setzen kann, ohne den sichtbaren Lauftext mitten im Durchlauf zu veraendern.
char activeScrollText[161] = "";
uint16_t activeScrollSpeedMs = 60;
uint8_t activeScrollRepeats = 1;
uint8_t activeScrollColorIndex = 0;
uint16_t activeScrollWidth = 0;

struct OverlayRequest {
  OverlayMode mode;
  unsigned long durationMs;
  char text[161];
  uint16_t speedMs;
  uint8_t repeats;
  uint8_t colorIndex;
};
OverlayRequest overlayQueue[4];
uint8_t overlayQueueCount = 0;

void requestOverlay(OverlayMode mode, unsigned long durationMs);
void requestScrollOverlay(const char* text);
void cancelScrollOverlay();
void triggerAppliance(OverlayMode mode, uint16_t seconds);
void drawWasherOverlay(unsigned long now);
void drawDryerOverlay(unsigned long now);
void drawDishwasherOverlay(unsigned long now);
void drawDoorbellOverlay(unsigned long now);
void drawScrollOverlay(unsigned long now);
void mqttSetup();
void mqttLoop();
void mqttPublishDiscovery();
void mqttPublishState();
void mqttCallback(String &topic, String &payload);
void wireGuardLoop(bool forceNow = false);
const char* wireGuardStatusText();
String modeName(uint8_t m);
int modeByName(const String &v);
String chipSerialShort();
void resetFaceState();
void setMatrixTime();
uint8_t calcBrightness();

// ---- "Matrix Rain" mode state ----
#define RAIN_COLS 16
int rainY[RAIN_COLS];
bool rainInitialised = false;

void drawMatrixRainMode() {
  if (!rainInitialised) {
    for (int i = 0; i < RAIN_COLS; i++) {
      rainY[i] = random(-32, 0);
    }
    rainInitialised = true;
  }

  display.clearDisplay();

  for (int i = 0; i < RAIN_COLS; i++) {
    int x = i * 4;
    rainY[i]++;
    if (rainY[i] > 40) {
      rainY[i] = random(-20, 0);
    }
    if (rainY[i] >= 0 && rainY[i] < 32) {
      display.drawPixel(x, rainY[i], tetris.tetrisGREEN);
    }
    int trailY = rainY[i] - 4;
    if (trailY >= 0 && trailY < 32) {
      display.drawPixel(x, trailY, 0x0320); // dim green trail
    }
  }

  // Grosse Uhrzeit (Schriftgroesse 2 = 12x16 Pixel pro Zeichen), mit
  // schwarzem Hintergrund. Quelle ist lastDisplayedTime (von setMatrixTime()
  // unter DISPLAY_LOCK gesetzt) - kein Zugriff auf myTZ aus diesem Task.
  String t = lastDisplayedTime;
  t.trim();
  if (t.length()) {
    int w = t.length() * 12 - 2;
    int tx = (64 - w) / 2;
    int ty = twelveHourFormat ? 5 : 8;
    display.fillRect(tx - 2, ty - 2, w + 4, 20, tetris.tetrisBLACK);
    display.setTextColor(tetris.tetrisWHITE);
    display.setTextSize(2);
    display.setCursor(tx, ty);
    int colonX=tx+12*t.indexOf(':')+4;
    t.replace(':',' ');
    display.print(t);
    display.sampleAt(colonX,ty+4,ty+10);
    uint16_t ink=showColon?tetris.tetrisWHITE:tetris.tetrisBLACK;
    display.fillRect(colonX,ty+4,3,3,ink);
    display.fillRect(colonX,ty+10,3,3,ink);
    if (twelveHourFormat && lastDisplayedAmPm.length()) {
      display.fillRect(25, 22, 15, 9, tetris.tetrisBLACK);
      display.setTextSize(1);
      display.setCursor(27, 23);
      display.print(lastDisplayedAmPm);
    }
  }

#ifdef double_buffer
  display.showBuffer();
#endif
}

// ---- Mario face (64x32, RGB565, 50 ms per frame) ----
// Original Mario sprites from jnthas/mariobros-clock assets.h (MIT license):
// https://github.com/jnthas/mariobros-clock/blob/main/assets.h
// Unmodified 13x16 idle and 17x16 jump pixel and palette data. PxMatrix
// draws them with the source's sky pixels treated as transparent.
/*
MIT License

Copyright (c) 2022 Jonathas Barbosa

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
const uint16_t SKY_COLOR = 0x000E;
const uint16_t _MASK = SKY_COLOR;
const uint16_t M_RED = 0xF801;
const uint16_t M_SKIN = 0xfd28;
const uint16_t M_SHOES = 0xC300;
const uint16_t M_SHIRT = 0x7BCF;
const uint16_t M_HAIR = 0x0000;
const uint16_t MARIO_IDLE [] PROGMEM = {

_MASK, _MASK, _MASK, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, M_RED,

M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, _MASK, _MASK, _MASK, M_HAIR, M_HAIR, M_HAIR, M_SKIN,
M_SKIN, M_HAIR, M_SKIN, M_SKIN, _MASK, _MASK, _MASK, _MASK, M_HAIR, M_SKIN, M_HAIR, M_SKIN, M_SKIN, M_SKIN, M_HAIR, M_SKIN,

M_SKIN, M_SKIN, M_SKIN, _MASK, _MASK, M_HAIR, M_SKIN, M_HAIR, M_HAIR, M_SKIN, M_SKIN, M_SKIN, M_HAIR, M_SKIN, M_SKIN, M_SKIN,

M_SKIN, _MASK, M_HAIR, M_HAIR, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_HAIR, M_HAIR, M_HAIR, M_HAIR, M_HAIR, _MASK, _MASK, _MASK,

_MASK, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_SKIN, _MASK, _MASK, _MASK, _MASK, M_SHIRT, M_SHIRT, M_RED,
M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, _MASK, _MASK, _MASK, _MASK, _MASK, M_SHIRT, M_SHIRT, M_SHIRT, M_RED, M_SHIRT, M_SHIRT, M_RED,

M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, _MASK, M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, M_RED, M_RED, M_RED, M_RED, M_SHIRT, M_SHIRT, M_SHIRT,

M_SHIRT, M_SHIRT, M_SKIN, M_SKIN, M_SHIRT, M_RED, M_SKIN, M_RED, M_RED, M_SKIN, M_RED, M_SHIRT, M_SKIN, M_SKIN, M_SKIN, M_SKIN,
M_SKIN, M_SKIN, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_RED, M_RED,

M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_SKIN, M_SKIN, M_SKIN, _MASK, _MASK, M_RED, M_RED, M_RED, M_RED, _MASK,

M_RED, M_RED, M_RED, M_RED, _MASK, _MASK, _MASK, M_SHOES, M_SHOES, M_SHOES, M_SHOES, _MASK, _MASK, _MASK, M_SHOES, M_SHOES,

M_SHOES, M_SHOES, _MASK, M_SHOES, M_SHOES, M_SHOES, M_SHOES, M_SHOES, _MASK, _MASK, _MASK, M_SHOES, M_SHOES, M_SHOES, M_SHOES, M_SHOES

};
const uint16_t MARIO_JUMP [] PROGMEM = {

_MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, M_SKIN, M_SKIN, M_SKIN,

M_SKIN, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, _MASK, M_SKIN, M_SKIN,

M_SKIN, M_SKIN, _MASK, _MASK, _MASK, _MASK, _MASK, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED,
M_SKIN, M_SKIN, M_SKIN, _MASK, _MASK, _MASK, _MASK, _MASK, M_HAIR, M_HAIR, M_HAIR, M_SKIN, M_SKIN, M_HAIR, M_SKIN, M_SKIN,

M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, _MASK, _MASK, _MASK, _MASK, M_HAIR, M_SKIN, M_HAIR, M_SKIN, M_SKIN, M_SKIN, M_HAIR, M_SKIN,

M_SKIN, M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, _MASK, _MASK, _MASK, _MASK, M_HAIR, M_SKIN, M_HAIR, M_HAIR, M_SKIN, M_SKIN, M_SKIN,

M_HAIR, M_SKIN, M_SKIN, M_SKIN, M_SHIRT, M_SHIRT, _MASK, _MASK, _MASK, _MASK, M_HAIR, M_HAIR, M_SKIN, M_SKIN, M_SKIN, M_SKIN,
M_HAIR, M_HAIR, M_HAIR, M_HAIR, M_SHIRT, M_SHIRT, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, M_SKIN, M_SKIN, M_SKIN,

M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_SHIRT, M_SHIRT, _MASK, _MASK, _MASK, _MASK, M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, M_RED,

M_SHIRT, M_SHIRT, M_SHIRT, M_RED, M_SHIRT, M_SHIRT, _MASK, _MASK, _MASK, _MASK, M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT,
M_SHIRT, M_RED, M_SHIRT, M_SHIRT, M_SHIRT, M_RED, M_RED, _MASK, M_SHOES, M_SHOES, M_SKIN, M_SKIN, M_SHIRT, M_SHIRT, M_SHIRT, M_SHIRT,

M_SHIRT, M_SHIRT, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, _MASK, M_SHOES, M_SHOES, M_SKIN, M_SKIN, M_SKIN, M_SKIN, M_RED,

M_RED, M_SHIRT, M_RED, M_RED, M_SKIN, M_RED, M_RED, M_SKIN, M_RED, M_SHOES, M_SHOES, M_SHOES, _MASK, M_SKIN, M_SKIN, M_SHOES,

M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_SHOES, M_SHOES, M_SHOES, _MASK, _MASK, M_SHOES,
M_SHOES, M_SHOES, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_SHOES, M_SHOES, M_SHOES, _MASK, M_SHOES,

M_SHOES, M_SHOES, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, M_RED, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK,

M_SHOES, M_SHOES, _MASK, M_RED, M_RED, M_RED, M_RED, M_RED, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK, _MASK

};
// Digits only, always four positions: HHMM (leading space for 12h).
String marioShownTime = "";
String marioNextTime = "";  // frozen target of the current animation
String marioQueuedTime = ""; // latest reading if NTP changes mid-animation
uint8_t marioFrame = 0;
uint8_t marioTargets[4];
uint8_t marioTargetCount = 0;
uint8_t marioTargetPos = 0;
uint8_t marioPhase = 0; // 0 idle, 1 approach, 2 jump, 3 return
int marioX = 4;
bool marioInJump = false;
bool marioTimeReady = false;
const uint8_t marioBlockX[4] = {4, 17, 35, 48};

String marioFourDigits(String value) {
  value.replace(":", "");
  while (value.length() < 4) value = " " + value;
  if (value.length() > 4) value = value.substring(value.length() - 4);
  return value;
}

void marioStartChanges(const String &value) {
  marioNextTime = value;
  marioTargetCount = 0;
  marioTargetPos = 0;
  // Right to left: minute ones, minute tens, hour ones, hour tens.
  for (int i = 3; i >= 0; --i)
    if (marioShownTime[i] != value[i]) marioTargets[marioTargetCount++] = i;
  if (marioTargetCount) {
    marioPhase = 1;
    marioFrame = 0;
    marioInJump = true;
  }
}

void marioRequestTime(const String &value) {
  String digits = marioFourDigits(value);
  if (!marioTimeReady) {
    marioShownTime = digits;
    marioNextTime = digits;
    marioQueuedTime = digits;
    marioTimeReady = true;
  } else {
    marioQueuedTime = digits;
    if (!marioInJump && digits != marioShownTime) marioStartChanges(digits);
  }
}

void drawMarioSprite(int x, int y, bool jumping) {
  const uint16_t *sprite = jumping ? MARIO_JUMP : MARIO_IDLE;
  const int sourceWidth = jumping ? 17 : 13;
  const int width = jumping ? 12 : 10;
  const int height = 12;
  for (int row = 0; row < height; ++row)
    for (int col = 0; col < width; ++col) {
      uint16_t color = pgm_read_word(sprite + (row * 16 / height) * sourceWidth + col * sourceWidth / width);
      if (color != SKY_COLOR) display.drawPixel(x + col, y + row, color);
    }
}

// Wide 5x7 glyphs inside each 12x12 tile (previously 3x5).
const uint8_t marioDigits[10][7] = {
  {14,17,19,21,25,17,14}, // 0
  {4,12,4,4,4,4,14},       // 1
  {14,17,1,2,4,8,31},      // 2
  {30,1,1,14,1,1,30},      // 3
  {2,6,10,18,31,2,2},      // 4
  {31,16,16,30,1,1,30},    // 5
  {14,16,16,30,17,17,14},  // 6
  {31,1,2,4,8,8,8},        // 7
  {14,17,17,14,17,17,14},  // 8
  {14,17,17,15,1,1,14}    // 9
};
void drawMarioBlock(int x, int y, char digit) {
  // Warm cream/gold tiles with a dark number, like the reference clock.
  // The source's 19x19 blocks cannot fit four across a 64px panel.
  const uint16_t rim = 0x92A3;
  const uint16_t face = 0xFE0F;
  const uint16_t highlight = 0xFF95;
  const uint16_t shadow = 0xC3C8;
  const uint16_t ink = 0x18A2;
  display.fillRect(x, y, 12, 12, rim);
  display.fillRect(x + 1, y + 1, 10, 9, face);
  display.drawFastHLine(x + 2, y + 1, 8, highlight);
  display.drawFastHLine(x + 1, y + 10, 10, shadow);
  display.drawPixel(x + 2, y + 2, rim);
  display.drawPixel(x + 9, y + 2, rim);
  display.drawPixel(x + 2, y + 9, rim);
  display.drawPixel(x + 9, y + 9, rim);
  if (digit >= '0' && digit <= '9') {
    for (int row = 0; row < 7; ++row)
      for (int col = 0; col < 5; ++col)
        if (marioDigits[digit - '0'][row] & (16 >> col))
          display.drawPixel(x + 3 + col, y + 2 + row, ink);
  } else {
    display.drawPixel(x+5,y+3,ink);
    display.drawPixel(x+6,y+3,ink);
    display.drawPixel(x+7,y+4,ink);
    display.drawPixel(x+6,y+5,ink);
    display.drawPixel(x+6,y+7,ink);
  }
}

// Dim only scenery colours; blocks, clock digits and Mario stay readable.
uint16_t dimMarioBackground(uint16_t color) {
  // 30% of the original scenery brightness; v17 used 70%.
  uint16_t red = ((color >> 11) & 31) * 3 / 10;
  uint16_t green = ((color >> 5) & 63) * 3 / 10;
  uint16_t blue = (color & 31) * 3 / 10;
  return (red << 11) | (green << 5) | blue;
}

void drawMarioLandscape() {
  // Background layers sized specifically for the 64x32 panel.
  display.fillScreen(dimMarioBackground(0x0015));
  // Small white clouds on the left and right, partially behind the blocks.
  const uint16_t cloud = dimMarioBackground(0xFFFF);
  const uint16_t cloudShade = dimMarioBackground(0xC69F);
  display.fillRect(0, 14, 9, 3, cloud);
  display.fillRect(2, 12, 5, 2, cloud);
  display.drawFastHLine(0, 17, 7, cloudShade);
  display.fillRect(56, 15, 8, 3, cloud);
  display.fillRect(59, 13, 5, 2, cloud);
  display.drawFastHLine(58, 18, 6, cloudShade);

  // Low hills stay behind Mario's 16px silhouette.
  const uint16_t hill = dimMarioBackground(0x04E1);
  const uint16_t hillLight = dimMarioBackground(0xB7E9);
  display.fillTriangle(0, 22, 0, 29, 16, 29, hill);
  display.fillTriangle(48, 29, 63, 21, 63, 29, hill);
  display.drawPixel(5, 26, hillLight);
  display.drawPixel(8, 27, hillLight);
  display.drawPixel(57, 25, hillLight);
  display.drawPixel(60, 25, hillLight);
  // Two rows of red-brown ground bricks with dark joints.
  display.fillRect(0, 30, 64, 2, dimMarioBackground(0xC2C2));
  for (int x = 0; x < 64; x += 8) {
    display.drawPixel(x, 30, dimMarioBackground(0x5961));
    display.drawPixel(x + 4, 31, dimMarioBackground(0x5961));
  }
}

void drawMarioFace() {
  if (!marioTimeReady) return;
  static const uint8_t jumpY[20] = {
    0,0,1,1,2,3,3,4,4,4,4,4,3,3,2,2,1,1,0,0
  };
  int up = 0;
  int bounceIndex = -1;
  int bounce = 0;
  bool jumping = false;
  if (marioPhase == 1) { // walk to the next changed digit
    int targetX = marioBlockX[marioTargets[marioTargetPos]];
    if (marioX < targetX) marioX = min(marioX + 2, targetX);
    else if (marioX > targetX) marioX = max(marioX - 2, targetX);
    if (marioX == targetX) { marioPhase = 2; marioFrame = 0; }
  } else if (marioPhase == 2) {
    uint8_t index = marioTargets[marioTargetPos];
    jumping = true;
    up = jumpY[marioFrame];
    if (marioFrame == 8) {
      // Only this digit changes when its own block is struck.
      marioShownTime.setCharAt(index, marioNextTime[index]);
    }
    if (marioFrame >= 8 && marioFrame <= 11) {
      bounceIndex = index;
      bounce = marioFrame <= 9 ? 2 : 1;
    }
    if (++marioFrame == 20) {
      marioFrame = 0;
      if (++marioTargetPos < marioTargetCount) marioPhase = 1;
      else marioPhase = 3;
    }
  } else if (marioPhase == 3) { // walk home once, after all jumps
    marioX = max(4, marioX - 2);
    if (marioX == 4) {
      marioPhase = 0;
      marioInJump = false;
      if (marioQueuedTime != marioShownTime) marioStartChanges(marioQueuedTime);
    }
  }

  drawMarioLandscape();
  // Scaled original sprite: 10x12 standing, 12x12 jumping.
  drawMarioSprite(jumping ? marioX - 1 : marioX, 18 - up, jumping);
  for (int i = 0; i < 4; ++i)
    drawMarioBlock(marioBlockX[i], 2 - (i == bounceIndex ? bounce : 0), marioShownTime[i]);
  if (showColon) {
    display.fillRect(31, 4, 2, 2, 0xFFDF);
    display.fillRect(31, 9, 2, 2, 0xFFDF);
  }
  display.showBuffer();
}

// ---- New faces: all use the same four-digit HHMM snapshot. ----
String faceDigits(String clockTime) {
  String digits = marioFourDigits(clockTime);
  if (digits[0] == ' ') digits.setCharAt(0, '0');
  return digits;
}

void faceDigit(char digit, int x, int y, int scale, uint16_t ink,
               int clipTop = 0, int clipBottom = 32) {
  if (digit < '0' || digit > '9') return;
  for (int row = 0; row < 7; ++row)
    for (int col = 0; col < 5; ++col)
      if (marioDigits[digit - '0'][row] & (16 >> col))
        for (int yy = 0; yy < scale; ++yy)
          for (int xx = 0; xx < scale; ++xx)
            if (y + row * scale + yy >= clipTop &&
                y + row * scale + yy < clipBottom)
              display.drawPixel(x + col * scale + xx,
                                y + row * scale + yy, ink);
}

const uint8_t faceX[4] = {0, 16, 34, 50};
String arcadeShown = "", arcadeNext = "", arcadeQueued = "";
uint8_t arcadeTargets[4], arcadeCount = 0, arcadePos = 0;
uint8_t arcadePhase = 0, arcadeFrame = 0;
int arcadePlayerX = 3;
bool arcadeReady = false;

void arcadeBeginChanges(const String &target) {
  arcadeNext = target;
  arcadeCount = 0;
  arcadePos = 0;
  // The minute units are shot first, followed by tens and hours.
  for (int i = 3; i >= 0; --i)
    if (arcadeShown[i] != target[i]) arcadeTargets[arcadeCount++] = i;
  if (arcadeCount) { arcadePhase = 1; arcadeFrame = 0; }
}

void arcadeRequestTime(const String &clockTime) {
  String target = faceDigits(clockTime);
  if (!arcadeReady) {
    arcadeShown = arcadeNext = arcadeQueued = target;
    arcadeReady = true;
  } else {
    arcadeQueued = target;
    if (arcadePhase == 0 && target != arcadeShown) arcadeBeginChanges(target);
  }
}

void drawArcadeInvader(int x, int y, char digit, uint16_t hull) {
  if (y < -19 || y >= 32) return;
  display.fillRect(x + 3, y + 2, 2, 3, hull);
  display.fillRect(x + 9, y + 2, 2, 3, hull);
  display.fillRect(x + 2, y + 5, 10, 2, hull);
  display.fillRect(x + 1, y + 7, 12, 10, hull);
  display.fillRect(x, y + 12, 2, 4, hull);
  display.fillRect(x + 12, y + 12, 2, 4, hull);
  display.fillRect(x + 2, y + 17, 3, 2, hull);
  display.fillRect(x + 9, y + 17, 3, 2, hull);
  // A dark number panel gives all four alien silhouettes a legible digit.
  display.fillRect(x + 3, y + 8, 8, 9, 0x0001);
  faceDigit(digit, x + 4, y + 9, 1, 0xFFE0);
}

void drawArcadeFace() {
  if (!arcadeReady) return;
  const uint16_t hulls[4] = {0x07E0, 0x07FF, 0xF81F, 0xFC80};
  if (arcadePhase == 1) {
    int targetX = faceX[arcadeTargets[arcadePos]] + 3;
    if (arcadePlayerX < targetX) arcadePlayerX = min(arcadePlayerX + 2, targetX);
    else if (arcadePlayerX > targetX) arcadePlayerX = max(arcadePlayerX - 2, targetX);
    if (arcadePlayerX == targetX) { arcadePhase = 2; arcadeFrame = 0; }
  } else if (arcadePhase == 2) {
    if (++arcadeFrame > 6) { arcadePhase = 3; arcadeFrame = 0; }
  } else if (arcadePhase == 3) {
    if (++arcadeFrame > 6) { arcadePhase = 4; arcadeFrame = 0; }
  } else if (arcadePhase == 4) {
    if (++arcadeFrame > 14) {
      uint8_t hit = arcadeTargets[arcadePos];
      arcadeShown.setCharAt(hit, arcadeNext[hit]);
      arcadeFrame = 0;
      arcadePhase = (++arcadePos < arcadeCount) ? 1 : 5;
    }
  } else if (arcadePhase == 5) {
    arcadePlayerX = max(3, arcadePlayerX - 2);
    if (arcadePlayerX == 3) {
      arcadePhase = 0;
      if (arcadeQueued != arcadeShown) arcadeBeginChanges(arcadeQueued);
    }
  }

  display.fillScreen(0x0000);
  // Fixed, dim starfield with no random flicker.
  const uint8_t stars[][2] = {{7,23},{13,3},{27,22},{31,2},{47,24},{59,2}};
  for (unsigned i = 0; i < sizeof(stars) / sizeof(stars[0]); ++i)
    display.drawPixel(stars[i][0], stars[i][1], 0x4208);
  for (int i = 0; i < 4; ++i) {
    bool hit = arcadePhase >= 2 && arcadePhase <= 4 &&
               arcadeTargets[arcadePos] == i;
    if (hit && arcadePhase == 3) {
      int cx = faceX[i] + 7;
      display.drawFastHLine(cx - 5, 11, 11, 0xFFE0);
      display.drawFastVLine(cx, 6, 11, 0xF800);
      display.drawPixel(cx - 3, 7, 0xFFFF);
      display.drawPixel(cx + 3, 16, 0xFFFF);
    } else {
      int y = (hit && arcadePhase == 4) ? -19 + arcadeFrame * 20 / 14 : 1;
      drawArcadeInvader(faceX[i], y,
                        (hit && arcadePhase == 4) ? arcadeNext[i] : arcadeShown[i],
                        hulls[i]);
    }
  }
  if (arcadePhase == 2)
    display.fillRect(arcadePlayerX + 3, 25 - arcadeFrame * 2, 2, 4, 0xFFFF);
  display.fillRect(arcadePlayerX + 2, 26, 3, 2, 0x07E0);
  display.fillRect(arcadePlayerX, 28, 7, 3, 0x07E0);
  if (showColon) {
    display.fillRect(31, 8, 2, 2, 0xFFE0);
    display.fillRect(31, 15, 2, 2, 0xFFE0);
  }
  display.showBuffer();
}

// Soft orange halo, dark glass, central electrode and bright 10x14 digits.
void drawNixieFace() {
  String digits = faceDigits(lastDisplayedTime);
  if (digits.length() != 4) return;
  display.fillScreen(0x0800);
  const uint8_t tubes[4] = {1, 17, 33, 49};
  for (int i = 0; i < 4; ++i) {
    int x = tubes[i];
    display.fillRoundRect(x, 2, 14, 27, 3, 0x1800);
    display.drawRoundRect(x, 2, 14, 27, 3, 0x7980);
    display.drawFastVLine(x + 2, 5, 15, 0x3180);
    display.drawFastHLine(x + 3, 26, 8, 0xFB00);
    faceDigit('8', x + 2, 8, 2, 0x2080);
    // One-pixel halo, followed by the sharp bright filament.
    faceDigit(digits[i], x + 2, 7, 2, 0x9300);
    faceDigit(digits[i], x + 2, 8, 2, 0xFF40);
  }
  if (showColon) {
    display.drawPixel(31, 11, 0xFB00);
    display.drawPixel(31, 19, 0xFB00);
  }
  display.showBuffer();
}

String flapShown = "", flapTarget = "";
uint8_t flapFrame[4] = {0,0,0,0};
char flapOld[4] = {'0','0','0','0'};
bool flapReady = false;

void flapRequestTime(const String &clockTime) {
  String target = faceDigits(clockTime);
  if (!flapReady) {
    flapShown = flapTarget = target;
    flapReady = true;
    return;
  }
  flapTarget = target;
  for (int i = 0; i < 4; ++i)
    if (flapFrame[i] == 0 && flapShown[i] != flapTarget[i]) {
      flapOld[i] = flapShown[i];
      flapFrame[i] = 1;
    }
}

void drawSplitFlapFace() {
  if (!flapReady) return;
  display.fillScreen(0x0000);
  const uint8_t slots[4] = {1, 17, 33, 49};
  for (int i = 0; i < 4; ++i) {
    int x = slots[i];
    display.fillRoundRect(x, 3, 14, 25, 2, 0x2104);
    display.drawRoundRect(x, 3, 14, 25, 2, 0x52AA);
    display.drawFastVLine(x + 1, 5, 21, 0x1082);
    char top = flapShown[i], bottom = flapShown[i];
    int topMin = 7, bottomMax = 23;
    if (flapFrame[i]) {
      uint8_t frame = flapFrame[i]++;
      if (frame <= 6) {
        top = flapOld[i];
        bottom = flapOld[i];
        topMin = 7 + frame;
      } else {
        top = flapTarget[i];
        bottom = flapTarget[i];
        bottomMax = 16 + (frame - 6);
      }
      if (flapFrame[i] > 13) {
        flapShown.setCharAt(i, flapTarget[i]);
        flapFrame[i] = 0;
        top = bottom = flapShown[i];
        topMin = 7;
        bottomMax = 23;
      }
    }
    faceDigit(top, x + 2, 8, 2, 0xFFFF, topMin, 16);
    faceDigit(bottom, x + 2, 8, 2, 0xC618, 16, bottomMax);
    display.drawFastHLine(x + 1, 16, 12, 0x0000);
    display.drawPixel(x + 1, 15, 0x8410);
    display.drawPixel(x + 12, 15, 0x8410);
    if (flapFrame[i] == 0 && flapShown[i] != flapTarget[i]) {
      flapOld[i] = flapShown[i];
      flapFrame[i] = 1;
    }
  }
  if (showColon) {
    display.fillRect(31, 10, 2, 2, 0xFFFF);
    display.fillRect(31, 19, 2, 2, 0xFFFF);
  }
  display.showBuffer();
}
ClockDrop dropFace;
const uint16_t facePalette[]={0xff35,0xffff,0xf904,0x07e4,0x24ff,0xffe0,0xfc40,0x07ff,0xb21f,0x9de1,0x9ff9,0xffff};
const char *const faceColors[]={"Warmweiss","Weiss","Rot","Gruen","Blau","Gelb","Orange","Tuerkis","Violett","Retro-Gruen","Mint (Vorlage)","Klassisch (mehrfarbig)"};
uint8_t faceTint[4]={0,7,9,10};
int tintCount(int index){return index==3?12:11;}

// Mix RGB565 components independently so LCD ghost segments preserve hue.
uint16_t clockMixColor(uint16_t a, uint16_t b, uint8_t amount) {
  uint32_t t=amount, u=255-t;
  return (((((a>>11)&31)*u+((b>>11)&31)*t+127)/255)<<11)
       | (((((a>>5)&63)*u+((b>>5)&63)*t+127)/255)<<5)
       | ((((a&31)*u+(b&31)*t+127)/255));
}
int lcdLastMode=-1;
uint8_t lcdLast[4]={0xff,0xff,0xff,0xff}, lcdPrevious[4]={};
uint32_t lcdChanged[4]={};

void drawExtraFace(){
  if(lastDisplayedTime.length()!=5) return;
  const char digits[]={lastDisplayedTime[0],lastDisplayedTime[1],lastDisplayedTime[3],lastDisplayedTime[4]};
  const bool blocks=displayMode==MODE_RETRO || displayMode==MODE_TETRIS;
  const bool positive=displayMode==MODE_POS;
  uint16_t tint=displayMode==MODE_TETRIS?0xffff:facePalette[faceTint[displayMode-MODE_CLASSIC]];
  if(blocks){
    display.fillScreen(0);
    uint32_t now=millis();
    // Retro uses the exact block font and geometry of the supplied YAML;
    // the optional Tetris animation shows the same path in multiple colors.
    dropFace.request(digits,now,minFallPct);
    dropFace.step(now);
    static const uint16_t blockColors[]={0x07ff,0xffe0,0xf81f,0x001f,0xfc40,0x07e0,0xf800};
    dropFace.render(now,[&](int x,int y,int ink,bool flash){
      int x0=max(x,0), y0=max(y,0), x1=min(x+ClockDrop::CELL,64), y1=min(y+ClockDrop::CELL,32);
      if(x0>=x1||y0>=y1) return;
      bool colorful=displayMode==MODE_TETRIS || faceTint[3]==11;
      uint16_t c=colorful?blockColors[ink-1]:tint;
      if(flash) c=0xffff;
      if(!flash && displayMode==MODE_RETRO)
        display.retroCell(x,y,c,clockMixColor(0,c,115));
      else display.fillRect(x0,y0,x1-x0,y1-y0,c);
    });
    if(showColon){
      uint16_t dot=clockMixColor(0,tint,191);
      display.fillRect(30,8,4,4,dot);
      display.fillRect(30,20,4,4,dot);
    }
    if(twelveHourFormat && lastDisplayedAmPm.length()){
      bool am=lastDisplayedAmPm[0]=='A';
      display.drawFastVLine(30,0,5,tint);
      display.drawFastHLine(30,0,4,tint);
      display.drawFastHLine(30,2,4,tint);
      display.drawFastVLine(33,0,am?5:3,tint);
    }
    display.showBuffer();
    lcdLastMode=-1;
    return;
  }

  // The original 128x64 design uses 2x scaling; these are its
  // logical 64x32 coordinates after centering and halving.
  const int left[]={1,16,35,50};
  static const uint8_t masks[]={63,6,91,79,102,109,125,7,127,111};
  static const int sx[]={1,10,10,1,0,0,1}, sy[]={0,3,16,26,16,3,13};
  static const int sw[]={11,3,3,11,3,3,11}, sh[]={3,10,10,3,10,10,3};
  uint16_t bg=positive?clockMixColor(0,tint,170):0;
  uint16_t fg=positive?clockMixColor(0,tint,40):tint;
  display.fillScreen(bg);
  uint32_t now=millis();
  bool changedMode=lcdLastMode!=displayMode;
  lcdLastMode=displayMode;
  for(int d=0;d<4;d++){
    uint8_t current=digits[d]>='0'&&digits[d]<='9'?masks[digits[d]-'0']:0;
    if(changedMode||lcdLast[d]==0xff){lcdLast[d]=lcdPrevious[d]=current;lcdChanged[d]=now;}
    else if(lcdLast[d]!=current){lcdPrevious[d]=lcdLast[d];lcdLast[d]=current;lcdChanged[d]=now;}
    uint32_t age=now-lcdChanged[d];
    for(int k=0;k<7;k++){
      bool active=current&(1<<k);
      int level=active?255:displayMode==MODE_CLASSIC?0:46;
      if(!active&&displayMode!=MODE_CLASSIC&&(lcdPrevious[d]&(1<<k))&&age<300)
        level+=166*(300-age)/300;
      if(!level) continue;
      uint16_t c=clockMixColor(bg,fg,level);
      int x=left[d]+sx[k],y=2+sy[k],w=sw[k],h=sh[k];
      if(w>h){display.fillRect(x+1,y,w-2,h,c);display.fillRect(x,y+1,w,1,c);}
      else{display.fillRect(x,y+1,w,h-2,c);display.fillRect(x+1,y,1,h,c);}
    }
  }
  if(showColon){
    uint16_t dot=fg;
    display.fillRect(30,9,3,3,dot);display.fillRect(30,20,3,3,dot);
  }
  if(twelveHourFormat && lastDisplayedAmPm.length()){
    bool am=lastDisplayedAmPm[0]=='A';
    display.drawFastVLine(30,2,5,fg);
    display.drawFastHLine(30,2,4,fg);
    display.drawFastHLine(30,4,4,fg);
    display.drawFastVLine(33,2,am?5:3,fg);
  }
  display.showBuffer();
}

// Setzt alle Zustaende der Zifferblaetter zurueck (Moduswechsel, 12/24h,
// Zeitzone). Aufruf nur unter DISPLAY_LOCK.
void resetFaceState() {
  dropFace.ready=false;
  lcdLastMode=-1;
  lastDisplayedTime = "";
  lastDisplayedAmPm = "";
  finishedAnimating = false;
  marioTimeReady = false;
  marioInJump = false;
  marioFrame = 0;
  marioPhase = 0;
  marioX = 4;
  arcadeReady = false;
  arcadePhase = 0;
  arcadePlayerX = 3;
  flapReady = false;
  for (int i = 0; i < 4; ++i) flapFrame[i] = 0;
  rainInitialised = false;
}

// ---- Hausgeraete-Overlays ----
float now2rad(unsigned long ms, unsigned long periodMs) {
  return (2.0f * 3.14159265f * (float)(ms % periodMs)) / (float)periodMs;
}

// Zeichnet Text horizontal exakt zentriert ueber die volle 64px-Breite.
void drawCenteredText(const char* text, int y, uint16_t color) {
  display.setTextSize(1);
  int16_t x1, y1;
  uint16_t w, h;
  display.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
  int x = (64 - (int)w) / 2 - (int)x1;
  if (x < 0) x = 0;
  display.setTextColor(color);
  display.setCursor(x, y);
  display.print(text);
}

void drawWasherOverlay(unsigned long now) {
  display.fillScreen(RGB565(4, 10, 22));
  uint16_t body = RGB565(30, 80, 150);
  uint16_t rim = RGB565(190, 215, 255);
  uint16_t glass = RGB565(8, 16, 34);
  display.fillRoundRect(3, 1, 58, 21, 4, body);
  display.fillCircle(32, 11, 10, rim);
  display.fillCircle(32, 11, 8, glass);
  float a = now2rad(now, 1400);
  for (uint8_t i = 0; i < 3; i++) {
    float ai = a + i * 2.094395f; // 120 Grad versetzt
    int x = 32 + (int)roundf(cosf(ai) * 5.0f);
    int y = 11 + (int)roundf(sinf(ai) * 5.0f);
    uint16_t c = (i == 0) ? RGB565(255, 190, 60) : (i == 1) ? RGB565(255, 255, 255) : RGB565(120, 200, 255);
    display.fillCircle(x, y, 2, c);
  }
  display.fillRect(6, 3, 3, 2, RGB565(255, 255, 255));
  display.fillRect(11, 3, 3, 2, RGB565(255, 80, 80));
  bool blink = ((now / 500) % 2) == 0;
  drawCenteredText("FERTIG", 24, blink ? RGB565(120, 230, 140) : RGB565(40, 90, 55));
  display.showBuffer();
}

void drawDryerOverlay(unsigned long now) {
  display.fillScreen(RGB565(20, 8, 4));
  uint16_t body = RGB565(180, 90, 20);
  uint16_t rim = RGB565(255, 210, 160);
  uint16_t glass = RGB565(40, 18, 6);
  display.fillRoundRect(3, 1, 58, 21, 4, body);
  display.fillCircle(32, 11, 10, rim);
  display.fillCircle(32, 11, 8, glass);
  float a = now2rad(now, 900);
  for (uint8_t i = 0; i < 4; i++) {
    float ai = a + i * 1.5708f; // 90 Grad versetzt
    int x = 32 + (int)roundf(cosf(ai) * 6.0f);
    int y = 11 + (int)roundf(sinf(ai) * 6.0f);
    uint16_t c = (i % 2 == 0) ? RGB565(255, 140, 40) : RGB565(255, 210, 120);
    display.fillCircle(x, y, 2, c);
  }
  bool blink = ((now / 500) % 2) == 0;
  drawCenteredText("FERTIG", 24, blink ? RGB565(255, 180, 80) : RGB565(90, 60, 25));
  display.showBuffer();
}

void drawDishwasherOverlay(unsigned long now) {
  display.fillScreen(RGB565(4, 16, 20));
  uint16_t body = RGB565(20, 110, 130), rim = RGB565(150, 230, 240);
  display.fillRoundRect(3, 1, 58, 18, 3, body);
  display.drawRoundRect(3, 1, 58, 18, 3, rim);
  display.fillRect(6, 4, 52, 3, RGB565(10, 60, 75));
  float a = now2rad(now, 700);
  int ax = 32 + (int)roundf(cosf(a) * 10.0f);
  int ay = 11 + (int)roundf(sinf(a) * 3.0f);
  display.drawLine(32, 11, ax, ay, RGB565(230, 250, 255));
  display.fillCircle(32, 11, 2, RGB565(255, 255, 255));
  for (uint8_t i = 0; i < 3; i++) {
    float d = now2rad(now + i * 220UL, 700);
    int dx = 10 + i * 22 + (int)roundf(sinf(d) * 3.0f);
    display.fillCircle(dx, 17, 1, RGB565(150, 220, 255));
  }
  bool blink = ((now / 500) % 2) == 0;
  drawCenteredText("FERTIG", 24, blink ? RGB565(140, 240, 255) : RGB565(30, 90, 100));
  display.showBuffer();
}

void drawBellIcon(int cx, int topY, int r, uint16_t color) {
  display.fillCircle(cx, topY + r, r, color);
  display.fillRect(cx - r, topY + r, r * 2 + 1, r, color);
  display.fillRect(cx - r - 1, topY + 2 * r, r * 2 + 3, 2, color);
  display.fillCircle(cx, topY + 2 * r + 4, 2, color);
}

void drawDoorbellOverlay(unsigned long now) {
  display.fillScreen(RGB565(18, 14, 2));
  bool ring = ((now / 220) % 2) == 0;
  uint16_t gold = ring ? RGB565(255, 205, 60) : RGB565(170, 130, 20);
  uint8_t count = doorbellCount > 4 ? 4 : doorbellCount;
  int size = count > 2 ? 4 : 6;
  int spacing = 64 / (count + 1);
  for (uint8_t i = 0; i < count; i++) {
    int cx = spacing * (i + 1);
    drawBellIcon(cx, 3, size, gold);
  }
  if (count > 1) {
    String label = "KLINGEL x" + String(count);
    drawCenteredText(label.c_str(), 24, RGB565(255, 225, 140));
  } else {
    drawCenteredText("KLINGEL", 24, RGB565(255, 225, 140));
  }
  display.showBuffer();
}

uint16_t scrollColor565(uint8_t idx) {
  switch (idx) {
    case 1: return RGB565(255, 70, 70);
    case 2: return RGB565(70, 255, 90);
    case 3: return RGB565(80, 140, 255);
    case 4: return RGB565(255, 225, 60);
    case 5: return RGB565(70, 240, 255);
    case 6: return RGB565(255, 80, 230);
    default: return RGB565(255, 255, 255);
  }
}

const char* scrollColorName(uint8_t idx) {
  switch (idx) {
    case 1: return "Rot";
    case 2: return "Gruen";
    case 3: return "Blau";
    case 4: return "Gelb";
    case 5: return "Cyan";
    case 6: return "Magenta";
    default: return "Weiss";
  }
}

uint8_t scrollColorByName(const String &value) {
  if (value.equalsIgnoreCase("Rot")) return 1;
  if (value.equalsIgnoreCase("Gruen") || value.equalsIgnoreCase("Grün")) return 2;
  if (value.equalsIgnoreCase("Blau")) return 3;
  if (value.equalsIgnoreCase("Gelb")) return 4;
  if (value.equalsIgnoreCase("Cyan")) return 5;
  if (value.equalsIgnoreCase("Magenta")) return 6;
  return 0;
}

// Muss unter DISPLAY_LOCK aufgerufen werden.
void activateScrollOverlay(const char* text, uint16_t speedMs, uint8_t repeats, uint8_t colorIndex) {
  strlcpy(activeScrollText, text ? text : "", sizeof(activeScrollText));
  activeScrollSpeedMs = constrain(speedMs, (uint16_t)20, (uint16_t)250);
  activeScrollRepeats = constrain(repeats, (uint8_t)1, (uint8_t)5);
  activeScrollColorIndex = colorIndex <= 6 ? colorIndex : 0;

  // Adafruit-GFX Standardfont: 5 Pixel Zeichen + 1 Pixel Abstand.
  activeScrollWidth = (uint16_t)strlen(activeScrollText) * 6U;
  if (activeScrollWidth < 1) activeScrollWidth = 1;
  unsigned long distance = 64UL + activeScrollWidth;
  unsigned long cycleMs = distance * (unsigned long)activeScrollSpeedMs;
  unsigned long durationMs = cycleMs * (unsigned long)activeScrollRepeats;

  overlayMode = OVERLAY_SCROLL;
  overlayStartedMs = millis();
  overlayUntilMs = overlayStartedMs + durationMs;
  suppressAnimation = false;
}

void drawScrollOverlay(unsigned long now) {
  display.fillScreen(tetris.tetrisBLACK);
  if (!activeScrollText[0]) {
    display.showBuffer();
    return;
  }

  unsigned long elapsed = now - overlayStartedMs;
  unsigned long distance = 64UL + activeScrollWidth;
  unsigned long step = elapsed / (activeScrollSpeedMs ? activeScrollSpeedMs : 1);
  int x = 64 - (int)(step % distance);

  display.setTextSize(1);
  display.setTextColor(scrollColor565(activeScrollColorIndex));
  display.setCursor(x, 12);
  display.print(activeScrollText);
  display.showBuffer();
}

// HA-Lauftext benutzt dieselbe Overlay-Warteschlange wie die Hausgeraete.
void requestScrollOverlay(const char* text) {
  if (!text || !*text) return;

  DISPLAY_LOCK();
  if (overlayMode == OVERLAY_NONE) {
    activateScrollOverlay(text, scrollSpeedMs, scrollRepeats, scrollColorIndex);
  } else if (overlayQueueCount < 4) {
    OverlayRequest &r = overlayQueue[overlayQueueCount++];
    r.mode = OVERLAY_SCROLL;
    r.durationMs = 0; // wird beim Start aus Text/Tempo/Wiederholungen berechnet
    strlcpy(r.text, text, sizeof(r.text));
    r.speedMs = scrollSpeedMs;
    r.repeats = scrollRepeats;
    r.colorIndex = scrollColorIndex;
  }
  DISPLAY_UNLOCK();
}

void cancelScrollOverlay() {
  DISPLAY_LOCK();

  // Wartende Lauftexte entfernen, andere Overlays bleiben erhalten.
  uint8_t dst = 0;
  for (uint8_t i = 0; i < overlayQueueCount; ++i) {
    if (overlayQueue[i].mode != OVERLAY_SCROLL) {
      if (dst != i) overlayQueue[dst] = overlayQueue[i];
      dst++;
    }
  }
  overlayQueueCount = dst;

  if (overlayMode == OVERLAY_SCROLL) {
    overlayMode = OVERLAY_NONE;
    overlayStartedMs = overlayUntilMs = 0;
    activeScrollText[0] = '\0';
    lastDisplayedTime = "";
    finishedAnimating = false;
  }

  DISPLAY_UNLOCK();
}

// Legt eine neue Ueberlagerung an, oder verlaengert/staerkt eine laufende
// Klingel-Anzeige. Andere Ueberlagerungen werden angehaengt (max. 4).
void requestOverlay(OverlayMode mode, unsigned long durationMs) {
  DISPLAY_LOCK();
  if (mode == OVERLAY_DOORBELL && overlayMode == OVERLAY_DOORBELL) {
    doorbellCount = doorbellCount < 4 ? doorbellCount + 1 : 4;
    overlayUntilMs = millis() + durationMs;
    DISPLAY_UNLOCK();
    return;
  }
  if (overlayMode == OVERLAY_NONE) {
    overlayMode = mode;
    overlayStartedMs = millis();
    overlayUntilMs = overlayStartedMs + durationMs;
    if (mode == OVERLAY_DOORBELL) doorbellCount = 1;
    suppressAnimation = false;
  } else if (overlayQueueCount < 4) {
    OverlayRequest &r = overlayQueue[overlayQueueCount++];
    r.mode = mode;
    r.durationMs = durationMs;
    r.text[0] = '\0';
    r.speedMs = 0;
    r.repeats = 0;
    r.colorIndex = 0;
  }
  DISPLAY_UNLOCK();
}

void triggerAppliance(OverlayMode mode, uint16_t seconds) {
  requestOverlay(mode, (unsigned long)seconds * 1000UL);
}

// Zeichnet den naechsten Frame. Wird alle ANIMATION_INTERVAL_MS von
// animationTask() aufgerufen, der dabei bereits displayMutex haelt.
uint32_t animTick = 0;
void animationHandler()
{
  if (suppressAnimation) {
    return;
  }
  if (overlayMode != OVERLAY_NONE) {
    unsigned long now = millis();
    switch (overlayMode) {
      case OVERLAY_WASHER: drawWasherOverlay(now); break;
      case OVERLAY_DRYER: drawDryerOverlay(now); break;
      case OVERLAY_DISHWASHER: drawDishwasherOverlay(now); break;
      case OVERLAY_DOORBELL: drawDoorbellOverlay(now); break;
      case OVERLAY_SCROLL: drawScrollOverlay(now); break;
      default: break;
    }
    return;
  }
  // One complete blink per second, independent of MQTT and NTP polling.
  showColon=(millis()/500UL)%2==0;
  static const int8_t upper[]={10,4,0,8,11,10,9,9,9,8};
  static const int8_t lower[]={18,9,0,15,19,19,20,20,20,20};
  if(displayMode==MODE_TETRIS && dynamicFall) display.sampleAt(31,8,20);
  else display.sampleAt(displayMode==MODE_TETRIS && twelveHourFormat?23:31,
                        upper[displayMode],lower[displayMode]);
  animTick++;
  // Buchstaben (Intro, AM/PM) bewegen sich nur jeden 2. Takt = 100ms,
  // die Ziffern dafuer pixelweise in jedem Takt.
  bool oddTick = (animTick & 1);
  tetris.holdStep = displayIntro ? oddTick : false;
  tetris2.holdStep = oddTick;
  tetris3.holdStep = oddTick;

  if (displayIntro) {
    if (!finishedAnimating) {
#ifdef double_buffer
      display.fillScreen(tetris.tetrisBLACK);
#else
      display.clearDisplay();
#endif
      finishedAnimating = tetris.drawText(1, 21);
#ifdef double_buffer
      display.showBuffer();
#endif
    }
  } else if (displayMode == MODE_MARIO) {
    drawMarioFace();
  } else if (displayMode == MODE_MATRIXRAIN) {
    if (!oddTick) drawMatrixRainMode();
  } else if (displayMode == MODE_INVADERS) {
    drawArcadeFace();
  } else if (displayMode == MODE_NIXIE) {
    drawNixieFace();
  } else if (displayMode == MODE_SPLITFLAP) {
    drawSplitFlapFace();
  } else if (displayMode >= MODE_CLASSIC || (displayMode == MODE_TETRIS && dynamicFall)) {
    drawExtraFace();
  } else {
    // MODE_TETRIS - mit Double Buffer wird jeder Frame komplett neu
    // gezeichnet (auch der Doppelpunkt), das ist flackerfrei.
#ifdef double_buffer
    display.fillScreen(tetris.tetrisBLACK);
#else
    display.clearDisplay();
#endif
    if (twelveHourFormat) {
      bool tetris1Done = tetris.drawNumbers(-6, 26, showColon);
      bool tetris2Done = tetris2.drawText(56, 25);
      bool tetris3Done = false;
      // Only draw the top letter once the bottom letter is finished.
      if (tetris2Done) {
        tetris3Done = tetris3.drawText(56, 15);
      }
      if (tetris1Done && tetris2Done && tetris3Done) finishedAnimating = true;
    } else {
      if (tetris.drawNumbers(2, 26, showColon)) finishedAnimating = true;
    }
#ifdef double_buffer
    display.showBuffer();
#endif
  }
}

// Refresh-Task (Core 1, Prio 5): gibt nur den sichtbaren Puffer aus,
// zeichnet nichts und wartet auf nichts -> gleichmaessige Bildwiederholung.
void displayTask(void *param) {
  for (;;) {
    display.display(DISPLAY_SHOW_TIME);
    displayRefreshCount++;
    vTaskDelay(1); // let loop()/WiFi breathe, ~1ms
  }
}

// Animations-Task (Core 0, Prio 1): zeichnet alle ANIMATION_INTERVAL_MS
// den naechsten Frame in den unsichtbaren Puffer.
TaskHandle_t animationTaskHandle = NULL;
void animationTask(void *param) {
  TickType_t lastWake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(ANIMATION_INTERVAL_MS));
    if (animationEnabled) {
      DISPLAY_LOCK();
      animationHandler();
      DISPLAY_UNLOCK();
    }
  }
}

void drawIntro(int x = 0, int y = 0)
{
  tetris.drawChar("P", x, y, tetris.tetrisCYAN);
  tetris.drawChar("o", x + 5, y, tetris.tetrisMAGENTA);
  tetris.drawChar("w", x + 11, y, tetris.tetrisYELLOW);
  tetris.drawChar("e", x + 17, y, tetris.tetrisGREEN);
  tetris.drawChar("r", x + 22, y, tetris.tetrisBLUE);
  tetris.drawChar("e", x + 27, y, tetris.tetrisRED);
  tetris.drawChar("d", x + 32, y, tetris.tetrisWHITE);
  tetris.drawChar(" ", x + 37, y, tetris.tetrisMAGENTA);
  tetris.drawChar("b", x + 42, y, tetris.tetrisYELLOW);
  tetris.drawChar("y", x + 47, y, tetris.tetrisGREEN);
}

void drawConnecting(int x = 0, int y = 0)
{
  tetris.drawChar("C", x, y, tetris.tetrisCYAN);
  tetris.drawChar("o", x + 5, y, tetris.tetrisMAGENTA);
  tetris.drawChar("n", x + 11, y, tetris.tetrisYELLOW);
  tetris.drawChar("n", x + 17, y, tetris.tetrisGREEN);
  tetris.drawChar("e", x + 22, y, tetris.tetrisBLUE);
  tetris.drawChar("c", x + 27, y, tetris.tetrisRED);
  tetris.drawChar("t", x + 32, y, tetris.tetrisWHITE);
  tetris.drawChar("i", x + 37, y, tetris.tetrisMAGENTA);
  tetris.drawChar("n", x + 42, y, tetris.tetrisYELLOW);
  tetris.drawChar("g", x + 47, y, tetris.tetrisGREEN);
}

// *********************************************************************
// Status messages (WiFi setup / no WiFi)
// *********************************************************************
void showMessage(const char* line1, const char* line2, uint16_t color) {
  DISPLAY_LOCK();
#ifdef double_buffer
  display.fillScreen(tetris.tetrisBLACK);
#else
  display.clearDisplay();
#endif
  display.setTextColor(color);
  display.setTextSize(1);
  display.setCursor(2, 4);
  display.print(line1);
  if (line2 != NULL) {
    display.setCursor(2, 18);
    display.print(line2);
  }
#ifdef double_buffer
  display.showBuffer();
#endif
  DISPLAY_UNLOCK();
}

// Wird vom WiFiManager aufgerufen, sobald das Setup-Portal startet.
void onWifiPortalStart(WiFiManager *wm) {
  (void)wm;
  showMessage("WLAN SETUP", "TetrisClock", tetris.tetrisYELLOW);
}

// Called regularly from loop() once normal operation has started, to
// catch the WiFi dropping out later (not just at boot).
void checkWifiStatus() {
  bool connected = (WiFi.status() == WL_CONNECTED);
  if (!connected && !wifiLostMessageShown) {
    wifiLostMessageShown = true;
    suppressAnimation = true;
    showMessage("KEIN WLAN", NULL, tetris.tetrisRED);
  } else if (connected && wifiLostMessageShown) {
    wifiLostMessageShown = false;
    DISPLAY_LOCK();
    lastDisplayedTime = ""; // force a full redraw once we resume
    finishedAnimating = false;
    suppressAnimation = false;
    DISPLAY_UNLOCK();
  }
}

// *********************************************************************
// Settings persistence (NVS / Preferences)
// *********************************************************************
void loadSettings() {
  preferences.begin("tetrisclock", true); // read-only
  panelId=preferences.getUChar("panel",CLOCK_PANEL_DEFAULT);
  if(panelId>=panelCount) panelId=CLOCK_PANEL_DEFAULT;
  twelveHourFormat = preferences.getBool("h12", false);
  dynamicFall = preferences.getBool("dynFall",false);
  if(preferences.getBytesLength("faceTint")==sizeof(faceTint))
    preferences.getBytes("faceTint",faceTint,sizeof(faceTint));
  for(int d=0;d<4;d++) if(faceTint[d]>=tintCount(d)) faceTint[d]=0;
  forceRefresh = preferences.getBool("forceRefresh", false);
  timezoneString = preferences.getString("tz", DEFAULT_TIMEZONE);
  displayMode = preferences.getInt("mode", MODE_TETRIS);
  if (displayMode < MODE_TETRIS || displayMode > MODE_RETRO) displayMode = MODE_TETRIS;
  displayBrightness = preferences.getUChar("brightness", 90);
  minFallPct = preferences.getInt("minFall", 50);
  nightEnabled = preferences.getBool("nightOn", false);
  nightStart = preferences.getInt("nightStart", 22);
  nightEnd = preferences.getInt("nightEnd", 6);
  nightBrightness = preferences.getUChar("nightBri", 20);
  fadeMinutes = preferences.getInt("fadeMin", 30);
  if (minFallPct != 100 && minFallPct != 50 && minFallPct != 33) minFallPct = 50;
  if (nightStart < 0 || nightStart > 23) nightStart = 22;
  if (nightEnd < 0 || nightEnd > 23) nightEnd = 6;
  if (nightBrightness < 3) nightBrightness = 3;
  if (fadeMinutes < 0 || fadeMinutes > 180) fadeMinutes = 30;
  if (timezoneString.length() == 0) timezoneString = DEFAULT_TIMEZONE;

  // MQTT / Home-Assistant-Einstellungen
  mqttEnabled = preferences.getBool("mqttEn", false);
  strlcpy(mqttHost, preferences.getString("mqttHost", "").c_str(), sizeof(mqttHost));
  mqttPort = preferences.getUShort("mqttPort", 1883);
  strlcpy(mqttUser, preferences.getString("mqttUser", "").c_str(), sizeof(mqttUser));
  strlcpy(mqttPass, preferences.getString("mqttPass", "").c_str(), sizeof(mqttPass));
  strlcpy(mqttBase, preferences.getString("mqttBase", MQTT_DEFAULT_BASE).c_str(), sizeof(mqttBase));
  mqttDiscovery = preferences.getBool("mqttDisc", true);
  if (!mqttBase[0]) strlcpy(mqttBase, MQTT_DEFAULT_BASE, sizeof(mqttBase));
  if (mqttPort < 1) mqttPort = 1883;

  // OTA / Home Assistant
  strlcpy(otaManifestUrl, preferences.getString("otaManifest", "").c_str(), sizeof(otaManifestUrl));
  strlcpy(otaFirmwareUrl, preferences.getString("otaFirmware", "").c_str(), sizeof(otaFirmwareUrl));
  strlcpy(otaFirmwareMd5, preferences.getString("otaMd5", "").c_str(), sizeof(otaFirmwareMd5));
  strlcpy(otaLatestVersion, preferences.getString("otaLatest", FW_SEMVER).c_str(), sizeof(otaLatestVersion));
  if (!otaLatestVersion[0]) strlcpy(otaLatestVersion, FW_SEMVER, sizeof(otaLatestVersion));


  // WireGuard-Einstellungen
  wgEnabled = preferences.getBool("wgEn", false);
  strlcpy(wgLocalIp, preferences.getString("wgIp", "10.8.0.2").c_str(), sizeof(wgLocalIp));
  strlcpy(wgPrivateKey, preferences.getString("wgPriv", "").c_str(), sizeof(wgPrivateKey));
  strlcpy(wgEndpoint, preferences.getString("wgEndp", "").c_str(), sizeof(wgEndpoint));
  wgEndpointPort = preferences.getUShort("wgPort", 51820);
  strlcpy(wgPeerPublicKey, preferences.getString("wgPub", "").c_str(), sizeof(wgPeerPublicKey));
  // Ab v3.3.0 ist AUTO der Standard. Alte wgFull-Werte werden nur noch als
  // Legacy-Key behalten; wenn wgRoute noch nicht existiert, wird AUTO verwendet.
  if (preferences.isKey("wgRoute")) {
    wgRoutingMode = preferences.getUChar("wgRoute", WG_ROUTE_AUTO);
    if (wgRoutingMode > WG_ROUTE_FULL) wgRoutingMode = WG_ROUTE_AUTO;
  } else {
    wgRoutingMode = WG_ROUTE_AUTO;
  }
  strlcpy(wgMask, preferences.getString("wgMask", "255.255.255.0").c_str(), sizeof(wgMask));
  if (wgEndpointPort < 1) wgEndpointPort = 51820;

  // Anzeigedauer der Hausgeraete-"Fertig"-Animationen
  washerDoneSec = preferences.getUShort("washerSec", 15);
  dryerDoneSec = preferences.getUShort("dryerSec", 15);
  dishwasherDoneSec = preferences.getUShort("dishSec", 15);
  doorbellDoneSec = preferences.getUShort("bellSec", 8);
  if (washerDoneSec < 1 || washerDoneSec > 300) washerDoneSec = 15;
  if (dryerDoneSec < 1 || dryerDoneSec > 300) dryerDoneSec = 15;
  if (dishwasherDoneSec < 1 || dishwasherDoneSec > 300) dishwasherDoneSec = 15;
  if (doorbellDoneSec < 1 || doorbellDoneSec > 120) doorbellDoneSec = 8;

  // Home-Assistant-Lauftext
  strlcpy(scrollText, preferences.getString("scrollTxt", "").c_str(), sizeof(scrollText));
  scrollSpeedMs = preferences.getUShort("scrollSpd", 60);
  scrollRepeats = preferences.getUChar("scrollRep", 1);
  scrollColorIndex = preferences.getUChar("scrollCol", 0);
  scrollSpeedMs = constrain(scrollSpeedMs, (uint16_t)20, (uint16_t)250);
  scrollRepeats = constrain(scrollRepeats, (uint8_t)1, (uint8_t)5);
  if (scrollColorIndex > 6) scrollColorIndex = 0;

  // Defensive: NVS liefert 0 statt Default, wenn ein Schluessel unter einem
  // anderen Typ existiert. Helligkeit 0 = Panel dauerhaft dunkel.
  if (displayBrightness < 10) {
    Serial.print("WARNUNG: displayBrightness war ");
    Serial.print(displayBrightness);
    Serial.println(" (NVS defekt/leer?) - erzwinge 90");
    displayBrightness = 90;
  }
  Serial.print("Geladene Einstellungen: mode=");
  Serial.print(displayMode);
  Serial.print(" brightness=");
  Serial.println(displayBrightness);

  preferences.end();
}

void saveSettings() {
  preferences.begin("tetrisclock", false); // read-write
  preferences.putBool("h12", twelveHourFormat);
  preferences.putBool("dynFall",dynamicFall);
  preferences.putBytes("faceTint",faceTint,sizeof(faceTint));
  preferences.putBool("forceRefresh", forceRefresh);
  preferences.putString("tz", timezoneString);
  preferences.putInt("mode", displayMode);
  preferences.putUChar("brightness", displayBrightness);
  preferences.putInt("minFall", minFallPct);
  preferences.putBool("nightOn", nightEnabled);
  preferences.putInt("nightStart", nightStart);
  preferences.putInt("nightEnd", nightEnd);
  preferences.putUChar("nightBri", nightBrightness);
  preferences.putInt("fadeMin", fadeMinutes);
  preferences.putBool("mqttEn", mqttEnabled);
  preferences.putString("mqttHost", mqttHost);
  preferences.putUShort("mqttPort", mqttPort);
  preferences.putString("mqttUser", mqttUser);
  preferences.putString("mqttPass", mqttPass);
  preferences.putString("mqttBase", mqttBase);
  preferences.putBool("mqttDisc", mqttDiscovery);
  preferences.putString("otaManifest", otaManifestUrl);
  preferences.putString("otaFirmware", otaFirmwareUrl);
  preferences.putString("otaMd5", otaFirmwareMd5);
  preferences.putString("otaLatest", otaLatestVersion);
  preferences.putBool("wgEn", wgEnabled);
  preferences.putString("wgIp", wgLocalIp);
  preferences.putString("wgPriv", wgPrivateKey);
  preferences.putString("wgEndp", wgEndpoint);
  preferences.putUShort("wgPort", wgEndpointPort);
  preferences.putString("wgPub", wgPeerPublicKey);
  preferences.putUChar("wgRoute", wgRoutingMode);
  // Legacy-Key fuer Downgrade-Kompatibilitaet: AUTO wird als Split gespeichert.
  preferences.putBool("wgFull", wgRoutingMode == WG_ROUTE_FULL);
  preferences.putString("wgMask", wgMask);
  preferences.putUShort("washerSec", washerDoneSec);
  preferences.putUShort("dryerSec", dryerDoneSec);
  preferences.putUShort("dishSec", dishwasherDoneSec);
  preferences.putUShort("bellSec", doorbellDoneSec);
  preferences.putString("scrollTxt", scrollText);
  preferences.putUShort("scrollSpd", scrollSpeedMs);
  preferences.putUChar("scrollRep", scrollRepeats);
  preferences.putUChar("scrollCol", scrollColorIndex);
  preferences.end();
}


// *********************************************************************
// Zeit / Zeitzone
// *********************************************************************
// Europe/Berlin (und leer) wird immer lokal per POSIX-Regel gesetzt - ohne
// Onlinedienst. Andere Zonen brauchen den ezTime-Dienst (timezoned.rop.nl);
// schlaegt der fehl, bleibt die bisher aktive Regel unveraendert.
// Nur aus dem loop()-Task aufrufen.
bool applyTimezone(const String &requested) {
  if (requested.length() == 0 || requested.equalsIgnoreCase("Europe/Berlin")) {
    myTZ.setPosix(TZ_POSIX_DE);
    return true;
  }
  if (timeStatus() != timeSet || WiFi.status() != WL_CONNECTED) return false;
  if (myTZ.setLocation(requested)) return true;
  Serial.print("[TIME] Zeitzonen-Lookup fehlgeschlagen fuer ");
  Serial.print(requested);
  Serial.println(" - bisherige Regel bleibt aktiv.");
  return false;
}

// *********************************************************************
// WireGuard - komplett optionale Nebenfunktion
// *********************************************************************
bool parseIPv4Text(const char* text, IPAddress &out) {
  if (!text || !*text) return false;
  int a, b, c, d;
  char tail;
  if (sscanf(text, "%d.%d.%d.%d%c", &a, &b, &c, &d, &tail) != 4) return false;
  if (a < 0 || a > 255 || b < 0 || b > 255 || c < 0 || c > 255 || d < 0 || d > 255) return false;
  out = IPAddress(a, b, c, d);
  return true;
}

bool wireGuardConfigComplete() {
  IPAddress tmp;
  return wgEnabled && parseIPv4Text(wgLocalIp, tmp) && wgPrivateKey[0] && wgEndpoint[0] && wgPeerPublicKey[0] && wgEndpointPort > 0;
}

const char* wireGuardStatusText() {
  // WebGUI bewusst neutral halten; technische Ursachen nur per Serial.
  if (!wgEnabled) return "aus";
#if TETRIS_HAS_WIREGUARD
  if (wgStarted && wg.is_initialized()) return "aktiv";
#endif
  return "inaktiv";
}

const char* wireGuardRoutingModeText() {
  switch (wgRoutingMode) {
    case WG_ROUTE_SPLIT: return "Split";
    case WG_ROUTE_FULL:  return "Full";
    default:             return "Auto";
  }
}

bool ipInSubnet(const IPAddress &ip, const IPAddress &netIp, const IPAddress &mask) {
  for (uint8_t i = 0; i < 4; ++i) {
    if ((ip[i] & mask[i]) != (netIp[i] & mask[i])) return false;
  }
  return true;
}

// Extrahiert nur Host/IP aus einer HTTP(S)-URL.
// Beispiel: http://192.0.2.10:8123/local/x -> 192.0.2.10
bool extractHostFromUrl(const char *url, String &host) {
  if (!url || !*url) return false;
  String u(url);
  u.trim();
  int scheme = u.indexOf("://");
  int start = (scheme >= 0) ? scheme + 3 : 0;
  int end = u.indexOf('/', start);
  String authority = (end >= 0) ? u.substring(start, end) : u.substring(start);
  int at = authority.lastIndexOf('@');
  if (at >= 0) authority = authority.substring(at + 1);

  // IPv6 wird hier bewusst nicht behandelt; das Projekt nutzt IPv4.
  int colon = authority.indexOf(':');
  if (colon >= 0) authority = authority.substring(0, colon);
  authority.trim();
  if (!authority.length()) return false;
  host = authority;
  return true;
}

bool resolveHostIPv4(const String &host, IPAddress &out) {
  if (!host.length()) return false;
  IPAddress ip;
  if (parseIPv4Text(host.c_str(), ip)) {
    out = ip;
    return true;
  }
  if (!WiFi.hostByName(host.c_str(), ip)) return false;
  if (ip == IPAddress(0, 0, 0, 0)) return false;
  out = ip;
  return true;
}

// Liefert den fuer AUTO wichtigsten HA/MQTT-Zielhost.
// MQTT hat Vorrang; falls nicht konfiguriert, wird die OTA-Manifest-URL benutzt.
bool wireGuardAutoTargetHost(String &host, const char* &source) {
  if (mqttEnabled && mqttHost[0]) {
    host = String(mqttHost);
    host.trim();
    if (host.length()) {
      source = "MQTT";
      return true;
    }
  }

  if (otaManifestUrl[0]) {
    if (extractHostFromUrl(otaManifestUrl, host)) {
      source = "OTA/HA";
      return true;
    }
  }

  source = "keins";
  return false;
}

// AUTO-Entscheidung:
// - Ziel im aktuellen WLAN-Subnetz -> Split
// - Ziel im WireGuard-Tunnel-Subnetz -> Split
// - Ziel ausserhalb beider Netze -> Full
// - Ziel vorhanden, aber lokal nicht aufloesbar -> Full (typisch: nur ueber VPN)
// - kein Ziel konfiguriert -> Split (sicherer Standard fuer NTP/Internet)
bool wireGuardAutoWantsFullTunnel(bool verbose) {
  String targetHost;
  const char *source = nullptr;
  if (!wireGuardAutoTargetHost(targetHost, source)) {
    if (verbose) Serial.println("[WG] Auto-Routing: kein MQTT/HA-Ziel konfiguriert -> Split.");
    return false;
  }

  IPAddress targetIp;
  if (!resolveHostIPv4(targetHost, targetIp)) {
    if (verbose) {
      Serial.print("[WG] Auto-Routing: ");
      Serial.print(source);
      Serial.print("-Host ");
      Serial.print(targetHost);
      Serial.println(" lokal nicht aufloesbar -> Full-Tunnel.");
    }
    return true;
  }

  IPAddress wlanIp = WiFi.localIP();
  IPAddress wlanMask = WiFi.subnetMask();
  if (ipInSubnet(targetIp, wlanIp, wlanMask)) {
    if (verbose) {
      Serial.print("[WG] Auto-Routing: ");
      Serial.print(source);
      Serial.print(" ");
      Serial.print(targetIp.toString());
      Serial.println(" liegt im lokalen WLAN -> Split.");
    }
    return false;
  }

  IPAddress tunnelIp, tunnelMask;
  if (parseIPv4Text(wgLocalIp, tunnelIp)) {
    if (!parseIPv4Text(wgMask, tunnelMask)) tunnelMask = IPAddress(255,255,255,0);
    if (ipInSubnet(targetIp, tunnelIp, tunnelMask)) {
      if (verbose) {
        Serial.print("[WG] Auto-Routing: ");
        Serial.print(source);
        Serial.print(" ");
        Serial.print(targetIp.toString());
        Serial.println(" liegt im Tunnel-Subnetz -> Split.");
      }
      return false;
    }
  }

  if (verbose) {
    Serial.print("[WG] Auto-Routing: ");
    Serial.print(source);
    Serial.print(" ");
    Serial.print(targetIp.toString());
    Serial.println(" ist nicht lokal -> Full-Tunnel.");
  }
  return true;
}

bool wireGuardUseFullTunnel(bool verbose = false) {
  if (wgRoutingMode == WG_ROUTE_FULL) return true;
  if (wgRoutingMode == WG_ROUTE_SPLIT) return false;
  return wireGuardAutoWantsFullTunnel(verbose);
}

// Loest den Endpoint (DynDNS oder IP) auf. Blockiert maximal fuer die
// DNS-Timeout-Zeit des Cores und wird nur selten aufgerufen.
bool wireGuardResolveEndpoint(IPAddress &out) {
  IPAddress ip;
  if (!WiFi.hostByName(wgEndpoint, ip)) return false;
  if (ip == IPAddress(0, 0, 0, 0)) return false;
  out = ip;
  return true;
}

#if TETRIS_HAS_WIREGUARD
// Split-Routing: Die Library legt das WG-Interface mit /32 an und macht es
// zur Default-Route. Hier wird die Netzmaske auf das Tunnel-Subnetz gesetzt
// und die Default-Route wieder auf das WLAN gelegt. wg.end() stellt spaeter
// die bei begin() gemerkte Default-Route (= WLAN) wieder her.
void wireGuardApplySplitRouting(const IPAddress &tunnelIp) {
  IPAddress mask;
  if (!parseIPv4Text(wgMask, mask)) mask = IPAddress(255, 255, 255, 0);
  uint32_t tunAddr = (uint32_t)tunnelIp;
  uint32_t staAddr = (uint32_t)WiFi.localIP();
  struct netif *wgIf = nullptr;
  struct netif *staIf = nullptr;
  for (struct netif *n = netif_list; n != nullptr; n = n->next) {
    uint32_t a = ip4_addr_get_u32(netif_ip4_addr(n));
    if (a == tunAddr) wgIf = n;
    else if (a == staAddr) staIf = n;
  }
  if (!wgIf || !staIf) {
    Serial.println("[WG] Split-Routing nicht moeglich (Interface nicht gefunden) - voller Tunnel bleibt aktiv.");
    return;
  }
  ip4_addr_t m;
  ip4_addr_set_u32(&m, (uint32_t)mask);
  netif_set_netmask(wgIf, &m);
  netif_set_default(staIf);
  Serial.print("[WG] Split-Routing aktiv: nur ");
  Serial.print(wgLocalIp);
  Serial.print("/");
  Serial.print(mask.toString());
  Serial.println(" durch den Tunnel, NTP/Internet direkt ueber WLAN.");
}
#endif

void wireGuardLoop(bool forceNow) {
  // WireGuard darf die Uhr niemals blockieren oder einen Displayfehler erzeugen.
  // Diagnose ausschliesslich seriell; geheime Keys werden niemals ausgegeben.

  if (!wgSerialStartupDiagShown) {
    IPAddress diagIp;
    bool ipOk = parseIPv4Text(wgLocalIp, diagIp);

    Serial.println("[WG] --- Diagnose ---");
    Serial.printf("[WG] Aktiviert: %s\n", wgEnabled ? "JA" : "NEIN");
    Serial.printf("[WG] Library: OK (WireGuard-ESP32 eingebunden)\n");
    Serial.printf("[WG] WLAN: %s\n", WiFi.status() == WL_CONNECTED ? "verbunden" : "nicht verbunden");
    Serial.print("[WG] Tunnel-IP: ");
    Serial.print(wgLocalIp[0] ? wgLocalIp : "(leer)");
    Serial.printf(" [%s]\n", ipOk ? "OK" : "UNGUELTIG");
    Serial.print("[WG] Endpoint: ");
    Serial.println(wgEndpoint[0] ? wgEndpoint : "(fehlt)");
    Serial.printf("[WG] Port: %u\n", wgEndpointPort);
    Serial.printf("[WG] Routing-Modus: %s\n", wireGuardRoutingModeText());
    if (wgRoutingMode == WG_ROUTE_AUTO) {
      Serial.println("[WG] Auto-Routing entscheidet beim Tunnelaufbau anhand MQTT/HA und WLAN-Subnetz.");
    }
    Serial.printf("[WG] Private Key: %s\n", wgPrivateKey[0] ? "vorhanden" : "FEHLT");
    Serial.printf("[WG] Peer Public Key: %s\n", wgPeerPublicKey[0] ? "vorhanden" : "FEHLT");
    Serial.printf("[WG] Systemzeit: %s\n", timeStatus() == timeSet ? "synchronisiert" : "noch NICHT synchronisiert");
    Serial.printf("[WG] Konfiguration komplett: %s\n", wireGuardConfigComplete() ? "JA" : "NEIN");
    if (wgRestartRequired) Serial.println("[WG] Hinweis: Neustart wegen geaenderter VPN-Konfiguration erforderlich.");
    Serial.println("[WG] ----------------");
    wgSerialStartupDiagShown = true;
  }

  if (!wgEnabled) return;
  if (wgRestartRequired) return;
  if (WiFi.status() != WL_CONNECTED) {
#if TETRIS_HAS_WIREGUARD
    // Beim Reconnect setzt der WLAN-Treiber u. a. die Default-Route neu und
    // die WLAN-IP kann sich aendern -> Tunnel danach einmal neu aufbauen.
    if (wg.is_initialized()) wgNeedsReinit = true;
#endif
    return;
  }

#if !TETRIS_HAS_WIREGUARD
  if (!wgSerialNoLibShown) {
    Serial.println("[WG] WireGuard-Bibliothek nicht eingebunden; VPN bleibt deaktiviert.");
    wgSerialNoLibShown = true;
  }
  return;
#else
  // Der WireGuard-Handshake enthaelt einen Zeitstempel. Mit ungesetzter Uhr
  // (1970) lehnt die Gegenstelle ihn ab -> erst nach NTP-Sync starten.
  if (timeStatus() != timeSet) {
    if (!wgSerialWaitTimeShown) {
      Serial.println("[WG] Warte auf NTP-Zeit, Start folgt automatisch.");
      wgSerialWaitTimeShown = true;
    }
    return;
  }

  if (wg.is_initialized()) {
    wgStarted = true;
    unsigned long nowMs = millis();
    bool localIpChanged = !(WiFi.localIP() == wgLocalIpAtStart);
    if (wgNeedsReinit || localIpChanged) {
      Serial.println(localIpChanged
                     ? "[WG] WLAN-IP geaendert - Tunnel wird neu aufgebaut."
                     : "[WG] WLAN-Neuverbindung erkannt - Tunnel wird neu aufgebaut.");
    } else {
      // DynDNS: nur neu aufbauen, wenn sich die Endpoint-IP wirklich geaendert hat.
      if (nowMs - lastWgDnsCheckMs < WG_DNS_CHECK_MS) return;
      lastWgDnsCheckMs = nowMs;
      IPAddress resolved;
      if (!wireGuardResolveEndpoint(resolved)) {
        Serial.println("[WG] DNS-Pruefung des Endpoints fehlgeschlagen - Tunnel bleibt unveraendert.");
        return;
      }
      if (resolved == wgEndpointIp) return;
      Serial.print("[WG] Endpoint-IP geaendert (");
      Serial.print(wgEndpointIp.toString());
      Serial.print(" -> ");
      Serial.print(resolved.toString());
      Serial.println("), Tunnel wird neu aufgebaut.");
    }
    wg.end();
    wgStarted = false;
    wgNeedsReinit = false;
    lastWgAttemptMs = 0;
    forceNow = true;
  }

  if (!wireGuardConfigComplete()) {
    if (!wgSerialConfigShown) {
      IPAddress tmp;
      Serial.println("[WG] Start abgebrochen: Konfiguration unvollstaendig.");
      if (!parseIPv4Text(wgLocalIp, tmp)) Serial.println("[WG] Ursache: Tunnel-IP fehlt oder ist ungueltig.");
      if (!wgPrivateKey[0]) Serial.println("[WG] Ursache: Private Key fehlt.");
      if (!wgEndpoint[0]) Serial.println("[WG] Ursache: Endpoint fehlt.");
      if (!wgPeerPublicKey[0]) Serial.println("[WG] Ursache: Peer Public Key fehlt.");
      if (!wgEndpointPort) Serial.println("[WG] Ursache: Endpoint-Port fehlt.");
      wgSerialConfigShown = true;
    }
    return;
  }
  wgSerialConfigShown = false;

  unsigned long nowMs = millis();
  if (!forceNow && lastWgAttemptMs && (nowMs - lastWgAttemptMs < wgRetryDelayMs)) return;
  lastWgAttemptMs = nowMs;

  IPAddress tunnelIp;
  if (!parseIPv4Text(wgLocalIp, tunnelIp)) return;

  IPAddress endpointIp;
  if (!wireGuardResolveEndpoint(endpointIp)) {
    wgRetryDelayMs = min(wgRetryDelayMs * 2UL, 300000UL);
    Serial.print("[WG] Endpoint nicht aufloesbar. Neuer Versuch in ms: ");
    Serial.println(wgRetryDelayMs);
    return;
  }
  String endpointText = endpointIp.toString();

  Serial.print("[WG] Initialisierung zu ");
  Serial.print(wgEndpoint);
  Serial.print(" (");
  Serial.print(endpointText);
  Serial.print("):");
  Serial.println(wgEndpointPort);

  bool ok = wg.begin(tunnelIp, wgPrivateKey, endpointText.c_str(), wgPeerPublicKey, wgEndpointPort);
  if (ok) {
    wgStarted = true;
    wgEndpointIp = endpointIp;
    wgLocalIpAtStart = WiFi.localIP();
    wgNeedsReinit = false;
    lastWgDnsCheckMs = millis();
    wgRetryDelayMs = 15000;
    wgEffectiveFullTunnel = wireGuardUseFullTunnel(true);
    if (!wgEffectiveFullTunnel) wireGuardApplySplitRouting(tunnelIp);
    Serial.print("[WG] Effektives Routing: ");
    Serial.println(wgEffectiveFullTunnel ? "Full-Tunnel" : "Split-Tunnel");
    Serial.print("[WG] WireGuard-Interface initialisiert, Tunnel-IP ");
    Serial.println(wgLocalIp);
    Serial.println("[WG] Achtung: 'Interface initialisiert' bestaetigt noch keinen erfolgreichen Peer-Handshake.");
  } else {
    wgStarted = false;
    wgRetryDelayMs = min(wgRetryDelayMs * 2UL, 300000UL);
    Serial.print("[WG] Initialisierung fehlgeschlagen. Neuer Versuch in ms: ");
    Serial.println(wgRetryDelayMs);
  }
#endif
}


// Forward declarations fuer Funktionen, die weiter unten definiert sind.
String mqttTopic(const char* suffix);
void mqttPublish(const String &topic, const String &payload, bool retained);
String htmlEscape(const String &in);

// *********************************************************************
// Firmware-Update / Pull-OTA
// *********************************************************************
String otaJsonEscape(const String &in) {
  String out = in;
  out.replace("\\", "\\\\");
  out.replace("\"", "\\\"");
  return out;
}

void mqttPublishOtaState(bool inProgress = false, int percentage = -1) {
  if (!mqttClient.connected()) return;
  String p = "{\"installed_version\":\"" FW_SEMVER "\",\"latest_version\":\"";
  p += otaJsonEscape(String(otaLatestVersion));
  p += "\",\"title\":\"Tetris-Uhr Firmware\",\"in_progress\":";
  p += inProgress ? "true" : "false";
  if (percentage >= 0) {
    p += ",\"update_percentage\":";
    p += String(constrain(percentage, 0, 100));
  }
  p += "}";
  mqttPublish(mqttTopic("update/state"), p, true);
}

// Sehr kleiner JSON-Extractor fuer unser eigenes firmware.json.
// Erwartet z.B. {"version":"3.2.3","url":"http://HA-IP:8123/local/tetrisuhr/firmware.bin","md5":"..."}
bool otaJsonString(const String &json, const char *key, String &value) {
  String tag = "\"" + String(key) + "\"";
  int p = json.indexOf(tag);
  if (p < 0) return false;
  p = json.indexOf(':', p + tag.length());
  if (p < 0) return false;
  p++;
  while (p < (int)json.length() && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) p++;
  if (p >= (int)json.length() || json[p] != '"') return false;
  p++;
  String out;
  bool esc = false;
  for (; p < (int)json.length(); ++p) {
    char c = json[p];
    if (esc) {
      if (c == 'n') out += '\n';
      else if (c == 'r') out += '\r';
      else if (c == 't') out += '\t';
      else out += c;
      esc = false;
    } else if (c == '\\') {
      esc = true;
    } else if (c == '"') {
      value = out;
      return true;
    } else {
      out += c;
    }
  }
  return false;
}

bool otaIsMd5Hex(const String &s) {
  if (s.length() != 32) return false;
  for (size_t i = 0; i < s.length(); ++i) {
    char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

bool otaCheckManifest(bool verbose = true) {
  if (!otaManifestUrl[0] || WiFi.status() != WL_CONNECTED || otaBusy) return false;

  HTTPClient http;
  http.setConnectTimeout(1800);
  http.setTimeout(2500);
  if (!http.begin(otaManifestUrl)) {
    if (verbose) Serial.println("[OTA] Manifest-URL konnte nicht geoeffnet werden.");
    return false;
  }

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    if (verbose) {
      Serial.print("[OTA] Manifest HTTP ");
      Serial.println(code);
    }
    http.end();
    return false;
  }

  String json = http.getString();
  http.end();

  String ver, url, md5;
  if (!otaJsonString(json, "version", ver) || !otaJsonString(json, "url", url) ||
      !ver.length() || !url.length()) {
    if (verbose) Serial.println("[OTA] Manifest ungueltig: version/url fehlt.");
    return false;
  }

  // Der ESP32-Core vergleicht die MD5 in Kleinbuchstaben.
  if (otaJsonString(json, "md5", md5)) {
    md5.trim();
    md5.toLowerCase();
    if (!otaIsMd5Hex(md5)) {
      if (verbose) Serial.println("[OTA] Manifest: md5 ungueltig - wird ignoriert.");
      md5 = "";
    }
  }

  bool changed = strcmp(otaLatestVersion, ver.c_str()) != 0 ||
                 strcmp(otaFirmwareUrl, url.c_str()) != 0 ||
                 strcmp(otaFirmwareMd5, md5.c_str()) != 0;
  strlcpy(otaLatestVersion, ver.c_str(), sizeof(otaLatestVersion));
  strlcpy(otaFirmwareUrl, url.c_str(), sizeof(otaFirmwareUrl));
  strlcpy(otaFirmwareMd5, md5.c_str(), sizeof(otaFirmwareMd5));

  if (changed) {
    preferences.begin("tetrisclock", false);
    preferences.putString("otaLatest", otaLatestVersion);
    preferences.putString("otaFirmware", otaFirmwareUrl);
    preferences.putString("otaMd5", otaFirmwareMd5);
    preferences.end();
  }

  mqttPublishOtaState(false);
  if (verbose) {
    Serial.print("[OTA] Manifest: aktuell=");
    Serial.print(FW_SEMVER);
    Serial.print(" verfuegbar=");
    Serial.print(otaLatestVersion);
    Serial.println(otaFirmwareMd5[0] ? " (mit MD5)" : " (ohne MD5)");
  }
  return true;
}

// Gemeinsamer Fehlerausgang: laufendes Update verwerfen, damit spaetere
// Updates (Pull-OTA oder Browser) nicht mit "already running" scheitern.
bool otaFailInstall(HTTPClient &http, bool updateStarted) {
  if (updateStarted) Update.abort();
  http.end();
  otaBusy = false;
  mqttPublishOtaState(false);
  return false;
}

bool otaInstallFromUrl() {
  if (otaBusy) return false;
  if (!otaFirmwareUrl[0]) {
    Serial.println("[OTA] Keine Firmware-URL hinterlegt.");
    mqttPublishOtaState(false);
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[OTA] Kein WLAN - Update abgebrochen.");
    mqttPublishOtaState(false);
    return false;
  }

  otaBusy = true;
  mqttPublishOtaState(true, 0);
  Serial.print("[OTA] Download: ");
  Serial.println(otaFirmwareUrl);

  HTTPClient http;
  http.setConnectTimeout(2500);
  http.setTimeout(10000);
  if (!http.begin(otaFirmwareUrl)) {
    Serial.println("[OTA] Firmware-URL konnte nicht geoeffnet werden.");
    otaBusy = false;
    mqttPublishOtaState(false);
    return false;
  }

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.print("[OTA] Firmware HTTP ");
    Serial.println(code);
    return otaFailInstall(http, false);
  }

  int total = http.getSize();
  if (total == 0) {
    Serial.println("[OTA] Firmware-Datei ist leer.");
    return otaFailInstall(http, false);
  }

  if (!Update.begin(total > 0 ? (size_t)total : UPDATE_SIZE_UNKNOWN)) {
    Serial.print("[OTA] Update.begin fehlgeschlagen: ");
    Update.printError(Serial);
    return otaFailInstall(http, false);
  }

  // setMD5() erst NACH begin(): begin() setzt die Ziel-MD5 zurueck.
  if (otaFirmwareMd5[0] && !Update.setMD5(otaFirmwareMd5)) {
    Serial.println("[OTA] Ungueltige MD5-Angabe - Update abgebrochen.");
    return otaFailInstall(http, true);
  }

  WiFiClient *stream = http.getStreamPtr();
  uint8_t buf[1024];
  size_t writtenTotal = 0;
  unsigned long lastProgress = 0;
  unsigned long lastDataMs = millis();
  bool failed = false;

  while (http.connected() && (total < 0 || writtenTotal < (size_t)total)) {
    size_t avail = stream->available();
    if (!avail) {
      if (millis() - lastDataMs > OTA_STALL_TIMEOUT_MS) {
        Serial.println("[OTA] Download-Stall >10 s - Update abgebrochen.");
        failed = true;
        break;
      }
      delay(1);
      continue;
    }
    size_t n = avail > sizeof(buf) ? sizeof(buf) : avail;
    int got = stream->readBytes(buf, n);
    if (got <= 0) continue;
    size_t wr = Update.write(buf, (size_t)got);
    if (wr != (size_t)got) {
      Serial.print("[OTA] Flash-Schreibfehler: ");
      Update.printError(Serial);
      failed = true;
      break;
    }
    writtenTotal += wr;
    lastDataMs = millis();

    unsigned long now = millis();
    if (now - lastProgress >= 500) {
      lastProgress = now;
      int pct = (total > 0) ? (int)((writtenTotal * 100UL) / (size_t)total) : 0;
      mqttPublishOtaState(true, pct);
    }
    delay(0);
  }

  if (failed || (total > 0 && writtenTotal != (size_t)total)) {
    Serial.printf("[OTA] Download unvollstaendig (%u/%d Bytes) - Update verworfen.\n",
                  (unsigned)writtenTotal, total);
    return otaFailInstall(http, true);
  }

  http.end();

  if (!Update.end(true)) {
    Serial.print("[OTA] Update ungueltig (MD5/Image): ");
    Update.printError(Serial);
    Update.abort();
    otaBusy = false;
    mqttPublishOtaState(false);
    return false;
  }

  mqttPublishOtaState(true, 100);
  Serial.println("[OTA] Update erfolgreich. Neustart.");
  delay(500);
  ESP.restart();
  return true;
}

String otaPageHtml() {
  String h;
  h.reserve(4200);
  h += F("<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>");
  h += F("<title>Tetris-Uhr Update</title><style>body{font-family:Arial;max-width:760px;margin:30px auto;padding:0 16px;background:#111;color:#eee}fieldset{border:1px solid #555;margin:18px 0;padding:16px}input{width:100%;box-sizing:border-box;padding:9px;margin:5px 0 12px;background:#222;color:#fff;border:1px solid #666}button{padding:10px 16px}code{color:#8fd}.muted{color:#999;font-size:.88em}</style></head><body>");
  h += F("<h2>Tetris-Uhr Firmware Update</h2><p>Installiert: <b>" FW_SEMVER "</b><br>Verfuegbar: <b>");
  h += htmlEscape(String(otaLatestVersion));
  h += F("</b></p>");
  h += F("<fieldset><legend>Home Assistant Pull-OTA</legend><form method='post' action='/update/config'>");
  h += F("<label>Manifest-URL</label><input name='manifest' value='");
  h += htmlEscape(String(otaManifestUrl));
  h += F("' placeholder='http://HA-IP:8123/local/tetrisuhr/firmware.json'>");
  h += F("<label>Firmware-URL (wird normalerweise aus dem Manifest gelesen)</label><input name='firmware' value='");
  h += htmlEscape(String(otaFirmwareUrl));
  h += F("' placeholder='http://HA-IP:8123/local/tetrisuhr/firmware.bin'>");
  h += F("<p class='muted'>Optional im Manifest: <code>\"md5\":\"...\"</code> (32 Hex-Zeichen). Aktuell: ");
  h += otaFirmwareMd5[0] ? F("MD5 wird geprueft") : F("keine MD5");
  h += F("</p><button type='submit'>Speichern & Manifest pruefen</button></form>");
  h += F("<form method='post' action='/update/install' style='margin-top:12px'><button type='submit'>Jetzt von HA installieren</button></form></fieldset>");
  h += F("<fieldset><legend>Browser-Fallback</legend><form method='POST' action='/update' enctype='multipart/form-data'>");
  h += F("<input type='file' name='firmware' accept='.bin' required><button type='submit'>BIN hochladen & installieren</button></form></fieldset>");
  h += F("<p><a href='/' style='color:#8fd'>Zurueck zur Uhr</a></p>");
  h += F("</body></html>");
  return h;
}

void handleUpdatePage() {
  server.send(200, "text/html", otaPageHtml());
}

void handleUpdateConfig() {
  if (server.hasArg("manifest")) strlcpy(otaManifestUrl, server.arg("manifest").c_str(), sizeof(otaManifestUrl));
  if (server.hasArg("firmware")) strlcpy(otaFirmwareUrl, server.arg("firmware").c_str(), sizeof(otaFirmwareUrl));
  saveSettings();
  otaCheckManifest(true);
  server.sendHeader("Location", "/update");
  server.send(303, "text/plain", "");
}


void handleUpdateInstall() {
  if (otaBusy) {
    server.send(409, "text/plain", "Update laeuft bereits");
    return;
  }
  otaInstallRequested = true;
  server.send(202, "text/plain", "Update angefordert. Status siehe MQTT/Serial.");
}

void handleWebUpdateUpload() {
  HTTPUpload &upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    otaWebUploadSuccess = false;
    otaBusy = true;
    Serial.print("[OTA-WEB] Upload startet: ");
    Serial.println(upload.filename);
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!Update.hasError()) {
      size_t wr = Update.write(upload.buf, upload.currentSize);
      if (wr != upload.currentSize) Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (!Update.hasError() && Update.end(true)) {
      otaWebUploadSuccess = true;
      Serial.printf("[OTA-WEB] Erfolgreich: %u Bytes\n", upload.totalSize);
    } else {
      Serial.print("[OTA-WEB] Fehlgeschlagen: ");
      Update.printError(Serial);
      Update.abort();
    }
    otaBusy = false;
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    otaBusy = false;
    Serial.println("[OTA-WEB] Upload abgebrochen.");
  }
}

void handleWebUpdateDone() {
  if (otaWebUploadSuccess) {
    server.send(200, "text/html", "<html><body><h3>Update erfolgreich - Neustart...</h3></body></html>");
    delay(400);
    ESP.restart();
  } else {
    server.send(500, "text/plain", "Update fehlgeschlagen. Uhr laeuft mit alter Firmware weiter.");
  }
}

// *********************************************************************
// MQTT / Home Assistant
// *********************************************************************
String chipSerialShort() {
  uint64_t mac = ESP.getEfuseMac();
  char buf[9];
  snprintf(buf, sizeof(buf), "%08X", (uint32_t)mac);
  return String(buf);
}

// Menschlich lesbarer MQTT-Verbindungsstatus fuer die Statuszeile der WebGUI.
const char* mqttStatusText() {
  if (!mqttEnabled) return "aus";
  if (!mqttHost[0]) return "kein Broker eingetragen";
  return mqttClient.connected() ? "verbunden" : "getrennt";
}

const char* const TETRIS_MODE_NAMES[MODE_COUNT] = {"Tetris", "Mario", "Matrix-Regen", "Space Invaders", "Nixie", "Split-Flap", "Klassisch", "LCD negativ", "LCD positiv", "Retro-Fallblock"};
String modeName(uint8_t m) { return (m < MODE_COUNT) ? String(TETRIS_MODE_NAMES[m]) : String(TETRIS_MODE_NAMES[0]); }
int modeByName(const String &v) {
  for (uint8_t i = 0; i < MODE_COUNT; i++) if (v.equalsIgnoreCase(TETRIS_MODE_NAMES[i])) return i;
  return -1;
}

String uniqueMqttBase() {
  return String("ihmSelbst/tetrisuhr/") + chipSerialShort();
}

void ensureUniqueMqttBase() {
  String current = String(mqttBase);
  current.trim();

  // Alte gemeinsame Basistopics automatisch migrieren.
  if (!current.length() ||
      current.equalsIgnoreCase("tetrisuhr/stefan") ||
      current.equalsIgnoreCase("tetrisuhr/ihmSelbst") ||
      current.equalsIgnoreCase("ihmSelbst/tetrisuhr")) {
    String u = uniqueMqttBase();
    strlcpy(mqttBase, u.c_str(), sizeof(mqttBase));
    preferences.begin("tetrisclock", false);
    preferences.putString("mqttBase", mqttBase);
    preferences.end();
    Serial.print("[MQTT] Basistopic migriert auf: ");
    Serial.println(mqttBase);
  }
}

String mqttTopic(const char* suffix) { return String(mqttBase) + "/" + suffix; }
void mqttPublish(const String &topic, const String &payload, bool retained = true) {
  if (mqttClient.connected()) mqttClient.publish(topic, payload, retained, 0);
}
String haDeviceKey() {
  return String("tetrisuhr_") + chipSerialShort();
}

String haDeviceTetris() {
  String key = haDeviceKey();
  String name = String("Tetris-Uhr ") + chipSerialShort();
  return "\"device\":{\"identifiers\":[\"" + key + "\"],\"name\":\"" + name +
         "\",\"manufacturer\":\"ihmSelbst\",\"model\":\"Tetris-Uhr ESP32\",\"sw_version\":\"" FW_SEMVER "\"}";
}

void publishHaConfigT(const char* component, const char* objectId, const String &payloadIn) {
  String key = haDeviceKey();
  String payload = payloadIn;
  payload.replace("\"unique_id\":\"tetrisuhr_", "\"unique_id\":\"" + key + "_");
  mqttPublish(String("homeassistant/") + component + "/" + key + "/" + objectId + "/config",
              payload, true);
}

// Entfernt einmalig die retained Discovery-/State-Topics der alten
// Babyfon/VAD-Entitaeten (bis v3.2.2), damit in HA keine verwaisten
// Entitaeten zurueckbleiben. Leere retained Nachricht = Topic geloescht.
void mqttClearLegacyTopics() {
  if (mqttLegacyCleared || !mqttClient.connected()) return;
  static const char* const legacyConfigs[] = {
    "switch/tetrisuhr/babyfon", "switch/tetrisuhr/vad", "binary_sensor/tetrisuhr/voice",
    "sensor/tetrisuhr/audio_peak", "number/tetrisuhr/vad_threshold", "number/tetrisuhr/vad_release"
  };
  static const char* const legacyStates[] = {
    "babyfon/state", "vad/state", "vad/active", "vad/peak", "vad/threshold/state", "vad/release/state"
  };
  for (const char* c : legacyConfigs) mqttPublish(String("homeassistant/") + c + "/config", String(""), true);

  // Alte Discovery-Pfade vor der Multi-Device-Umstellung entfernen.
  static const char* const oldObjects[] = {
    "mode","brightness","h12","night","timezone",
    "washer","dryer","dishwasher","doorbell",
    "washer_done_duration","dryer_done_duration","dishwasher_done_duration","doorbell_done_duration",
    "force_refresh","min_fall","night_start","night_end","night_brightness","night_fade",
    "ip","heap","uptime","rssi","firmware",
    "mqtt_enabled","mqtt_discovery","mqtt_host","mqtt_port","mqtt_user","mqtt_password","mqtt_base",
    "ota_manifest","ota_firmware_url",
    "vpn_enabled","vpn_route","vpn_local_ip","vpn_endpoint","vpn_port","vpn_private_key","vpn_peer_public_key","vpn_mask",
    "auris","auris_detect","auris_detected","auris_level","auris_threshold","auris_release",
    "scroll_text","scroll_speed","scroll_repeats","scroll_color","scroll_show","scroll_cancel"
  };
  static const char* const components[] = {
    "select","number","switch","text","button","sensor","binary_sensor","update"
  };
  for (const char* comp : components) {
    for (const char* obj : oldObjects) {
      mqttPublish(String("homeassistant/") + comp + "/tetrisuhr/" + obj + "/config", String(""), true);
    }
  }
  for (const char* s : legacyStates) mqttPublish(mqttTopic(s), String(""), true);

  // Falls auf dieser physischen Uhr zuvor einmal die Auris-Firmware lief:
  // retained Discovery-Einträge dieser Geräte-ID gezielt entfernen.
  String key = haDeviceKey();
  static const char* const staleAuris[][2] = {
    {"switch", "auris"},
    {"switch", "auris_detect"},
    {"binary_sensor", "auris_detected"},
    {"sensor", "auris_level"},
    {"number", "auris_threshold"},
    {"number", "auris_release"}
  };
  for (const auto &e : staleAuris) {
    mqttPublish(String("homeassistant/") + e[0] + "/" + key + "/" + e[1] + "/config",
                String(""), true);
  }

  mqttLegacyCleared = true;
}

String wgRouteStateText() {
  switch (wgRoutingMode) {
    case WG_ROUTE_SPLIT: return "Nur VPN-Subnetz";
    case WG_ROUTE_FULL:  return "Gesamter Verkehr über VPN";
    default:             return "Automatisch";
  }
}

void mqttPublishAllConfigState() {
  if (!mqttClient.connected()) return;

  mqttPublish(mqttTopic("force_refresh/state"), forceRefresh ? "ON" : "OFF");
  mqttPublish(mqttTopic("min_fall/state"), String(minFallPct));
  mqttPublish(mqttTopic("night/start/state"), String(nightStart));
  mqttPublish(mqttTopic("night/end/state"), String(nightEnd));
  mqttPublish(mqttTopic("night/brightness/state"), String(nightBrightness));
  mqttPublish(mqttTopic("night/fade/state"), String(fadeMinutes));

  mqttPublish(mqttTopic("mqtt/enabled/state"), mqttEnabled ? "ON" : "OFF");
  mqttPublish(mqttTopic("mqtt/discovery/state"), mqttDiscovery ? "ON" : "OFF");
  mqttPublish(mqttTopic("mqtt/host/state"), String(mqttHost));
  mqttPublish(mqttTopic("mqtt/port/state"), String(mqttPort));
  mqttPublish(mqttTopic("mqtt/user/state"), String(mqttUser));
  mqttPublish(mqttTopic("mqtt/base/state"), String(mqttBase));

  mqttPublish(mqttTopic("ota/manifest/state"), String(otaManifestUrl));
  mqttPublish(mqttTopic("ota/firmware_url/state"), String(otaFirmwareUrl));

  mqttPublish(mqttTopic("vpn/enabled/state"), wgEnabled ? "ON" : "OFF");
  mqttPublish(mqttTopic("vpn/route/state"), wgRouteStateText());
  mqttPublish(mqttTopic("vpn/local_ip/state"), String(wgLocalIp));
  mqttPublish(mqttTopic("vpn/endpoint/state"), String(wgEndpoint));
  mqttPublish(mqttTopic("vpn/port/state"), String(wgEndpointPort));
  mqttPublish(mqttTopic("vpn/peer_public_key/state"), String(wgPeerPublicKey));
  mqttPublish(mqttTopic("vpn/mask/state"), String(wgMask));

  mqttPublish(mqttTopic("scroll/text/state"), String(scrollText));
  mqttPublish(mqttTopic("scroll/speed/state"), String(scrollSpeedMs));
  mqttPublish(mqttTopic("scroll/repeats/state"), String(scrollRepeats));
  mqttPublish(mqttTopic("scroll/color/state"), String(scrollColorName(scrollColorIndex)));
}

void mqttPublishDiscovery() {
  if (!mqttDiscovery || !mqttClient.connected()) return;
  String b = mqttBase, d = haDeviceTetris();
  String avail = ",\"availability_topic\":\"" + b + "/status\"," + d + "}";
  String modeOptions = "[";
  for (uint8_t i = 0; i < MODE_COUNT; i++) { if (i) modeOptions += ","; modeOptions += "\"" + String(TETRIS_MODE_NAMES[i]) + "\""; }
  modeOptions += "]";
  publishHaConfigT("select", "mode", "{\"name\":\"Anzeigemodus\",\"unique_id\":\"tetrisuhr_mode\",\"command_topic\":\"" + b + "/mode/set\",\"state_topic\":\"" + b + "/mode/state\",\"options\":" + modeOptions + avail);
  publishHaConfigT("number", "brightness", "{\"name\":\"Helligkeit\",\"unique_id\":\"tetrisuhr_brightness\",\"command_topic\":\"" + b + "/brightness/set\",\"state_topic\":\"" + b + "/brightness/state\",\"min\":10,\"max\":255,\"mode\":\"slider\"" + avail);
  publishHaConfigT("switch", "h12", "{\"name\":\"12-Stunden-Format\",\"unique_id\":\"tetrisuhr_h12\",\"command_topic\":\"" + b + "/h12/set\",\"state_topic\":\"" + b + "/h12/state\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\"" + avail);
  publishHaConfigT("switch", "dyn_fall", "{\"name\":\"Tetris dynamischer Fall\",\"unique_id\":\"tetrisuhr_dyn_fall\",\"command_topic\":\"" + b + "/dyn_fall/set\",\"state_topic\":\"" + b + "/dyn_fall/state\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\"" + avail);
  publishHaConfigT("switch", "night", "{\"name\":\"Nachtabsenkung\",\"unique_id\":\"tetrisuhr_night\",\"command_topic\":\"" + b + "/night/set\",\"state_topic\":\"" + b + "/night/state\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\"" + avail);
  publishHaConfigT("text", "timezone", "{\"name\":\"Zeitzone\",\"unique_id\":\"tetrisuhr_timezone\",\"command_topic\":\"" + b + "/timezone/set\",\"state_topic\":\"" + b + "/timezone/state\"" + avail);
  publishHaConfigT("button", "washer", "{\"name\":\"Waschmaschine fertig\",\"unique_id\":\"tetrisuhr_washer\",\"command_topic\":\"" + b + "/washer/set\",\"payload_press\":\"PRESS\",\"icon\":\"mdi:washing-machine\"" + avail);
  publishHaConfigT("button", "dryer", "{\"name\":\"Trockner fertig\",\"unique_id\":\"tetrisuhr_dryer\",\"command_topic\":\"" + b + "/dryer/set\",\"payload_press\":\"PRESS\",\"icon\":\"mdi:tumble-dryer\"" + avail);
  publishHaConfigT("button", "dishwasher", "{\"name\":\"Spuelmaschine fertig\",\"unique_id\":\"tetrisuhr_dishwasher\",\"command_topic\":\"" + b + "/dishwasher/set\",\"payload_press\":\"PRESS\",\"icon\":\"mdi:dishwasher\"" + avail);
  publishHaConfigT("button", "doorbell", "{\"name\":\"Klingel\",\"unique_id\":\"tetrisuhr_doorbell\",\"command_topic\":\"" + b + "/doorbell/set\",\"payload_press\":\"PRESS\",\"icon\":\"mdi:bell-ring\"" + avail);
  publishHaConfigT("number", "washer_done_duration", "{\"name\":\"Waschmaschine Anzeigedauer\",\"unique_id\":\"tetrisuhr_washer_dur\",\"command_topic\":\"" + b + "/washer/done_duration/set\",\"state_topic\":\"" + b + "/washer/done_duration/state\",\"min\":1,\"max\":300,\"unit_of_measurement\":\"s\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "dryer_done_duration", "{\"name\":\"Trockner Anzeigedauer\",\"unique_id\":\"tetrisuhr_dryer_dur\",\"command_topic\":\"" + b + "/dryer/done_duration/set\",\"state_topic\":\"" + b + "/dryer/done_duration/state\",\"min\":1,\"max\":300,\"unit_of_measurement\":\"s\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "dishwasher_done_duration", "{\"name\":\"Spuelmaschine Anzeigedauer\",\"unique_id\":\"tetrisuhr_dish_dur\",\"command_topic\":\"" + b + "/dishwasher/done_duration/set\",\"state_topic\":\"" + b + "/dishwasher/done_duration/state\",\"min\":1,\"max\":300,\"unit_of_measurement\":\"s\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "doorbell_done_duration", "{\"name\":\"Klingel Anzeigedauer\",\"unique_id\":\"tetrisuhr_bell_dur\",\"command_topic\":\"" + b + "/doorbell/done_duration/set\",\"state_topic\":\"" + b + "/doorbell/done_duration/state\",\"min\":1,\"max\":120,\"unit_of_measurement\":\"s\",\"entity_category\":\"config\"" + avail);
  // ---- Lauftext aus Home Assistant ----
  publishHaConfigT("text", "scroll_text", "{\"name\":\"Lauftext\",\"unique_id\":\"tetrisuhr_scroll_text\",\"command_topic\":\"" + b + "/scroll/text/set\",\"state_topic\":\"" + b + "/scroll/text/state\",\"min\":0,\"max\":160,\"mode\":\"text\",\"icon\":\"mdi:message-text-outline\"" + avail);
  publishHaConfigT("number", "scroll_speed", "{\"name\":\"Lauftext Geschwindigkeit\",\"unique_id\":\"tetrisuhr_scroll_speed\",\"command_topic\":\"" + b + "/scroll/speed/set\",\"state_topic\":\"" + b + "/scroll/speed/state\",\"min\":20,\"max\":250,\"step\":5,\"unit_of_measurement\":\"ms\",\"mode\":\"slider\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "scroll_repeats", "{\"name\":\"Lauftext Wiederholungen\",\"unique_id\":\"tetrisuhr_scroll_repeats\",\"command_topic\":\"" + b + "/scroll/repeats/set\",\"state_topic\":\"" + b + "/scroll/repeats/state\",\"min\":1,\"max\":5,\"step\":1,\"mode\":\"box\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("select", "scroll_color", "{\"name\":\"Lauftext Farbe\",\"unique_id\":\"tetrisuhr_scroll_color\",\"command_topic\":\"" + b + "/scroll/color/set\",\"state_topic\":\"" + b + "/scroll/color/state\",\"options\":[\"Weiss\",\"Rot\",\"Gruen\",\"Blau\",\"Gelb\",\"Cyan\",\"Magenta\"],\"entity_category\":\"config\"" + avail);
  publishHaConfigT("button", "scroll_show", "{\"name\":\"Lauftext anzeigen\",\"unique_id\":\"tetrisuhr_scroll_show\",\"command_topic\":\"" + b + "/scroll/show\",\"payload_press\":\"PRESS\",\"icon\":\"mdi:play\"" + avail);
  publishHaConfigT("button", "scroll_cancel", "{\"name\":\"Lauftext abbrechen\",\"unique_id\":\"tetrisuhr_scroll_cancel\",\"command_topic\":\"" + b + "/scroll/cancel\",\"payload_press\":\"PRESS\",\"icon\":\"mdi:stop\"" + avail);

  // ---- Alle WebGUI-Einstellungen auch in Home Assistant ----
  publishHaConfigT("switch", "force_refresh", "{\"name\":\"Ziffern jede Minute neu aufbauen\",\"unique_id\":\"tetrisuhr_force_refresh\",\"command_topic\":\"" + b + "/force_refresh/set\",\"state_topic\":\"" + b + "/force_refresh/state\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("select", "min_fall", "{\"name\":\"Minimale Fallgeschwindigkeit\",\"unique_id\":\"tetrisuhr_min_fall\",\"command_topic\":\"" + b + "/min_fall/set\",\"state_topic\":\"" + b + "/min_fall/state\",\"options\":[\"33\",\"50\",\"100\"],\"entity_category\":\"config\"" + avail);

  publishHaConfigT("number", "night_start", "{\"name\":\"Nachtabsenkung Start\",\"unique_id\":\"tetrisuhr_night_start\",\"command_topic\":\"" + b + "/night/start/set\",\"state_topic\":\"" + b + "/night/start/state\",\"min\":0,\"max\":23,\"step\":1,\"unit_of_measurement\":\"h\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "night_end", "{\"name\":\"Nachtabsenkung Ende\",\"unique_id\":\"tetrisuhr_night_end\",\"command_topic\":\"" + b + "/night/end/set\",\"state_topic\":\"" + b + "/night/end/state\",\"min\":0,\"max\":23,\"step\":1,\"unit_of_measurement\":\"h\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "night_brightness", "{\"name\":\"Nacht-Helligkeit\",\"unique_id\":\"tetrisuhr_night_brightness\",\"command_topic\":\"" + b + "/night/brightness/set\",\"state_topic\":\"" + b + "/night/brightness/state\",\"min\":3,\"max\":255,\"step\":1,\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "night_fade", "{\"name\":\"Nachtabsenkung Übergang\",\"unique_id\":\"tetrisuhr_night_fade\",\"command_topic\":\"" + b + "/night/fade/set\",\"state_topic\":\"" + b + "/night/fade/state\",\"min\":0,\"max\":180,\"step\":1,\"unit_of_measurement\":\"min\",\"entity_category\":\"config\"" + avail);

  publishHaConfigT("switch", "mqtt_enabled", "{\"name\":\"MQTT aktiviert\",\"unique_id\":\"tetrisuhr_mqtt_enabled\",\"command_topic\":\"" + b + "/mqtt/enabled/set\",\"state_topic\":\"" + b + "/mqtt/enabled/state\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("switch", "mqtt_discovery", "{\"name\":\"MQTT Discovery\",\"unique_id\":\"tetrisuhr_mqtt_discovery\",\"command_topic\":\"" + b + "/mqtt/discovery/set\",\"state_topic\":\"" + b + "/mqtt/discovery/state\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("text", "mqtt_host", "{\"name\":\"MQTT Host\",\"unique_id\":\"tetrisuhr_mqtt_host\",\"command_topic\":\"" + b + "/mqtt/host/set\",\"state_topic\":\"" + b + "/mqtt/host/state\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "mqtt_port", "{\"name\":\"MQTT Port\",\"unique_id\":\"tetrisuhr_mqtt_port\",\"command_topic\":\"" + b + "/mqtt/port/set\",\"state_topic\":\"" + b + "/mqtt/port/state\",\"min\":1,\"max\":65535,\"step\":1,\"mode\":\"box\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("text", "mqtt_user", "{\"name\":\"MQTT Benutzer\",\"unique_id\":\"tetrisuhr_mqtt_user\",\"command_topic\":\"" + b + "/mqtt/user/set\",\"state_topic\":\"" + b + "/mqtt/user/state\",\"entity_category\":\"config\"" + avail);
  // Passwort absichtlich ohne state_topic: Geheimnis wird niemals per MQTT zurückgesendet.
  publishHaConfigT("text", "mqtt_password", "{\"name\":\"MQTT Passwort setzen\",\"unique_id\":\"tetrisuhr_mqtt_password\",\"command_topic\":\"" + b + "/mqtt/password/set\",\"mode\":\"password\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("text", "mqtt_base", "{\"name\":\"MQTT Basistopic\",\"unique_id\":\"tetrisuhr_mqtt_base\",\"command_topic\":\"" + b + "/mqtt/base/set\",\"state_topic\":\"" + b + "/mqtt/base/state\",\"entity_category\":\"config\"" + avail);

  publishHaConfigT("text", "ota_manifest", "{\"name\":\"OTA Manifest URL\",\"unique_id\":\"tetrisuhr_ota_manifest\",\"command_topic\":\"" + b + "/ota/manifest/set\",\"state_topic\":\"" + b + "/ota/manifest/state\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("text", "ota_firmware_url", "{\"name\":\"OTA Firmware URL\",\"unique_id\":\"tetrisuhr_ota_firmware_url\",\"command_topic\":\"" + b + "/ota/firmware_url/set\",\"state_topic\":\"" + b + "/ota/firmware_url/state\",\"entity_category\":\"config\"" + avail);

  publishHaConfigT("switch", "vpn_enabled", "{\"name\":\"WireGuard aktiviert\",\"unique_id\":\"tetrisuhr_vpn_enabled\",\"command_topic\":\"" + b + "/vpn/enabled/set\",\"state_topic\":\"" + b + "/vpn/enabled/state\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("select", "vpn_route", "{\"name\":\"WireGuard Routing\",\"unique_id\":\"tetrisuhr_vpn_route\",\"command_topic\":\"" + b + "/vpn/route/set\",\"state_topic\":\"" + b + "/vpn/route/state\",\"options\":[\"Automatisch\",\"Nur VPN-Subnetz\",\"Gesamter Verkehr über VPN\"],\"entity_category\":\"config\"" + avail);
  publishHaConfigT("text", "vpn_local_ip", "{\"name\":\"WireGuard Tunnel-IP\",\"unique_id\":\"tetrisuhr_vpn_local_ip\",\"command_topic\":\"" + b + "/vpn/local_ip/set\",\"state_topic\":\"" + b + "/vpn/local_ip/state\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("text", "vpn_endpoint", "{\"name\":\"WireGuard Endpoint\",\"unique_id\":\"tetrisuhr_vpn_endpoint\",\"command_topic\":\"" + b + "/vpn/endpoint/set\",\"state_topic\":\"" + b + "/vpn/endpoint/state\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("number", "vpn_port", "{\"name\":\"WireGuard Endpoint-Port\",\"unique_id\":\"tetrisuhr_vpn_port\",\"command_topic\":\"" + b + "/vpn/port/set\",\"state_topic\":\"" + b + "/vpn/port/state\",\"min\":1,\"max\":65535,\"step\":1,\"mode\":\"box\",\"entity_category\":\"config\"" + avail);
  // Private Key absichtlich ohne state_topic.
  publishHaConfigT("text", "vpn_private_key", "{\"name\":\"WireGuard Private Key setzen\",\"unique_id\":\"tetrisuhr_vpn_private_key\",\"command_topic\":\"" + b + "/vpn/private_key/set\",\"mode\":\"password\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("text", "vpn_peer_public_key", "{\"name\":\"WireGuard Peer Public Key\",\"unique_id\":\"tetrisuhr_vpn_peer_public_key\",\"command_topic\":\"" + b + "/vpn/peer_public_key/set\",\"state_topic\":\"" + b + "/vpn/peer_public_key/state\",\"entity_category\":\"config\"" + avail);
  publishHaConfigT("text", "vpn_mask", "{\"name\":\"WireGuard Tunnel-Netzmaske\",\"unique_id\":\"tetrisuhr_vpn_mask\",\"command_topic\":\"" + b + "/vpn/mask/set\",\"state_topic\":\"" + b + "/vpn/mask/state\",\"entity_category\":\"config\"" + avail);

  publishHaConfigT("sensor", "ip", "{\"name\":\"IP-Adresse\",\"unique_id\":\"tetrisuhr_ip\",\"state_topic\":\"" + b + "/ip/state\",\"entity_category\":\"diagnostic\"" + avail);
  publishHaConfigT("sensor", "heap", "{\"name\":\"Freier Heap\",\"unique_id\":\"tetrisuhr_heap\",\"state_topic\":\"" + b + "/diagnostic/heap\",\"unit_of_measurement\":\"B\",\"entity_category\":\"diagnostic\"" + avail);
  publishHaConfigT("sensor", "uptime", "{\"name\":\"Uptime\",\"unique_id\":\"tetrisuhr_uptime\",\"state_topic\":\"" + b + "/diagnostic/uptime\",\"unit_of_measurement\":\"s\",\"device_class\":\"duration\",\"entity_category\":\"diagnostic\"" + avail);
  publishHaConfigT("sensor", "rssi", "{\"name\":\"WLAN RSSI\",\"unique_id\":\"tetrisuhr_rssi\",\"state_topic\":\"" + b + "/diagnostic/rssi\",\"unit_of_measurement\":\"dBm\",\"device_class\":\"signal_strength\",\"entity_category\":\"diagnostic\"" + avail);
  publishHaConfigT("update", "firmware", "{\"name\":\"Firmware\",\"unique_id\":\"tetrisuhr_firmware_update\",\"title\":\"Tetris-Uhr Firmware\",\"device_class\":\"firmware\",\"state_topic\":\"" + b + "/update/state\",\"command_topic\":\"" + b + "/update/install\",\"payload_install\":\"INSTALL\"" + avail);
}


void mqttPublishState() {
  if (!mqttClient.connected()) return;
  mqttPublish(mqttTopic("status"), "online");
  mqttPublish(mqttTopic("mode/state"), modeName(displayMode));
  mqttPublish(mqttTopic("brightness/state"), String(displayBrightness));
  mqttPublish(mqttTopic("h12/state"), twelveHourFormat ? "ON" : "OFF");
  mqttPublish(mqttTopic("dyn_fall/state"), dynamicFall ? "ON" : "OFF");
  mqttPublish(mqttTopic("night/state"), nightEnabled ? "ON" : "OFF");
  mqttPublish(mqttTopic("timezone/state"), timezoneString);
  mqttPublish(mqttTopic("washer/done_duration/state"), String(washerDoneSec));
  mqttPublish(mqttTopic("dryer/done_duration/state"), String(dryerDoneSec));
  mqttPublish(mqttTopic("dishwasher/done_duration/state"), String(dishwasherDoneSec));
  mqttPublish(mqttTopic("doorbell/done_duration/state"), String(doorbellDoneSec));
  mqttPublishAllConfigState();
  mqttPublish(mqttTopic("ip/state"), WiFi.localIP().toString());
  mqttPublish(mqttTopic("diagnostic/heap"), String(ESP.getFreeHeap()), false);
  mqttPublish(mqttTopic("diagnostic/uptime"), String(millis() / 1000UL), false);
  mqttPublish(mqttTopic("diagnostic/rssi"), String(WiFi.RSSI()), false);
  mqttPublishOtaState(otaBusy);
}

void mqttCallback(String &topicIn, String &payloadIn) {
  size_t baseLen = strlen(mqttBase);
  if (topicIn.length() <= baseLen + 1 || !topicIn.startsWith(mqttBase) || topicIn[baseLen] != '/') return;
  String s = topicIn.substring(baseLen + 1);
  String v = payloadIn; v.trim();
  bool on = v.equalsIgnoreCase("ON") || v == "1" || v.equalsIgnoreCase("true");

  if (s == "mode/set") {
    int m = modeByName(v);
    if (m >= 0) {
      DISPLAY_LOCK();
      if (m != displayMode) {
        displayMode = m;
        resetFaceState();
        if (!suppressAnimation) setMatrixTime();
      }
      DISPLAY_UNLOCK();
      saveSettings();
      mqttPublish(mqttTopic("mode/state"), modeName(displayMode));
    }
  } else if (s == "brightness/set") {
    uint8_t nb = (uint8_t)constrain(v.toInt(), 10, 255);
    DISPLAY_LOCK();
    displayBrightness = nb;
    currentBrightness = calcBrightness();
    display.setBrightness(currentBrightness);
    DISPLAY_UNLOCK();
    saveSettings();
    mqttPublish(mqttTopic("brightness/state"), String(displayBrightness));
  } else if (s == "dyn_fall/set") {
    DISPLAY_LOCK();
    if (on != dynamicFall) {
      dynamicFall = on;
      resetFaceState();
      if (!suppressAnimation) setMatrixTime();
    }
    DISPLAY_UNLOCK();
    saveSettings();
    mqttPublish(mqttTopic("dyn_fall/state"), dynamicFall ? "ON" : "OFF");
  } else if (s == "h12/set") {
    DISPLAY_LOCK();
    if (on != twelveHourFormat) {
      twelveHourFormat = on;
      resetFaceState();
      if (!suppressAnimation) setMatrixTime();
    }
    DISPLAY_UNLOCK();
    saveSettings();
    mqttPublish(mqttTopic("h12/state"), twelveHourFormat ? "ON" : "OFF");
  } else if (s == "night/set") {
    nightEnabled = on;
    saveSettings();
    mqttPublish(mqttTopic("night/state"), nightEnabled ? "ON" : "OFF");
  } else if (s == "timezone/set") {
    if (v.length() && v != timezoneString) {
      if (applyTimezone(v)) {
        timezoneString = v;
        tzLookupPending = false;
        saveSettings();
      }
    }
    // Immer den tatsaechlich aktiven Wert zurueckmelden (HA-Textfeld springt
    // bei ungueltiger Eingabe zurueck).
    mqttPublish(mqttTopic("timezone/state"), timezoneString);
  } else if (s == "force_refresh/set") {
    forceRefresh = on;
    saveSettings();
    mqttPublish(mqttTopic("force_refresh/state"), forceRefresh ? "ON" : "OFF");
  } else if (s == "min_fall/set") {
    int n = v.toInt();
    if (n == 33 || n == 50 || n == 100) {
      minFallPct = n;
      DISPLAY_LOCK();
      tetris.maxSlowFactor = (100 + minFallPct / 2) / minFallPct;
      DISPLAY_UNLOCK();
      saveSettings();
    }
    mqttPublish(mqttTopic("min_fall/state"), String(minFallPct));
  } else if (s == "night/start/set") {
    nightStart = constrain(v.toInt(), 0, 23);
    saveSettings();
    mqttPublish(mqttTopic("night/start/state"), String(nightStart));
  } else if (s == "night/end/set") {
    nightEnd = constrain(v.toInt(), 0, 23);
    saveSettings();
    mqttPublish(mqttTopic("night/end/state"), String(nightEnd));
  } else if (s == "night/brightness/set") {
    nightBrightness = (uint8_t)constrain(v.toInt(), 3, 255);
    saveSettings();
    mqttPublish(mqttTopic("night/brightness/state"), String(nightBrightness));
  } else if (s == "night/fade/set") {
    fadeMinutes = constrain(v.toInt(), 0, 180);
    saveSettings();
    mqttPublish(mqttTopic("night/fade/state"), String(fadeMinutes));
  } else if (s == "mqtt/enabled/set") {
    mqttEnabled = on;
    saveSettings();
    mqttPublish(mqttTopic("mqtt/enabled/state"), mqttEnabled ? "ON" : "OFF");
    mqttReconfigureRequested = true;
  } else if (s == "mqtt/discovery/set") {
    mqttDiscovery = on;
    saveSettings();
    mqttPublish(mqttTopic("mqtt/discovery/state"), mqttDiscovery ? "ON" : "OFF");
    if (mqttDiscovery) mqttPublishDiscovery();
  } else if (s == "mqtt/host/set") {
    if (v.length()) strlcpy(mqttHost, v.c_str(), sizeof(mqttHost));
    saveSettings();
    mqttPublish(mqttTopic("mqtt/host/state"), String(mqttHost));
    mqttReconfigureRequested = true;
  } else if (s == "mqtt/port/set") {
    mqttPort = (uint16_t)constrain(v.toInt(), 1, 65535);
    saveSettings();
    mqttPublish(mqttTopic("mqtt/port/state"), String(mqttPort));
    mqttReconfigureRequested = true;
  } else if (s == "mqtt/user/set") {
    strlcpy(mqttUser, v.c_str(), sizeof(mqttUser));
    saveSettings();
    mqttPublish(mqttTopic("mqtt/user/state"), String(mqttUser));
    mqttReconfigureRequested = true;
  } else if (s == "mqtt/password/set") {
    // Leer bedeutet: vorhandenes Passwort beibehalten.
    if (v.length()) {
      strlcpy(mqttPass, v.c_str(), sizeof(mqttPass));
      saveSettings();
      mqttReconfigureRequested = true;
    }
  } else if (s == "mqtt/base/set") {
    String nb = v;
    while (nb.endsWith("/")) nb.remove(nb.length() - 1);
    nb.trim();
    if (nb.length()) {
      strlcpy(mqttBase, nb.c_str(), sizeof(mqttBase));
      saveSettings();
      mqttReconfigureRequested = true;
    }
  } else if (s == "ota/manifest/set") {
    strlcpy(otaManifestUrl, v.c_str(), sizeof(otaManifestUrl));
    saveSettings();
    mqttPublish(mqttTopic("ota/manifest/state"), String(otaManifestUrl));
    lastOtaManifestCheckMs = 0;
  } else if (s == "ota/firmware_url/set") {
    strlcpy(otaFirmwareUrl, v.c_str(), sizeof(otaFirmwareUrl));
    saveSettings();
    mqttPublish(mqttTopic("ota/firmware_url/state"), String(otaFirmwareUrl));
  } else if (s == "vpn/enabled/set") {
    wgEnabled = on;
    saveSettings();
    mqttPublish(mqttTopic("vpn/enabled/state"), wgEnabled ? "ON" : "OFF");
    wgRemoteReconfigureRequested = true;
  } else if (s == "vpn/route/set") {
    if (v.equalsIgnoreCase("Automatisch")) wgRoutingMode = WG_ROUTE_AUTO;
    else if (v.equalsIgnoreCase("Nur VPN-Subnetz")) wgRoutingMode = WG_ROUTE_SPLIT;
    else if (v.equalsIgnoreCase("Gesamter Verkehr über VPN")) wgRoutingMode = WG_ROUTE_FULL;
    saveSettings();
    mqttPublish(mqttTopic("vpn/route/state"), wgRouteStateText());
    wgRemoteReconfigureRequested = true;
  } else if (s == "vpn/local_ip/set") {
    IPAddress chk;
    if (parseIPv4Text(v.c_str(), chk)) {
      strlcpy(wgLocalIp, v.c_str(), sizeof(wgLocalIp));
      saveSettings();
      wgRemoteReconfigureRequested = true;
    }
    mqttPublish(mqttTopic("vpn/local_ip/state"), String(wgLocalIp));
  } else if (s == "vpn/endpoint/set") {
    if (v.length()) {
      strlcpy(wgEndpoint, v.c_str(), sizeof(wgEndpoint));
      saveSettings();
      wgRemoteReconfigureRequested = true;
    }
    mqttPublish(mqttTopic("vpn/endpoint/state"), String(wgEndpoint));
  } else if (s == "vpn/port/set") {
    wgEndpointPort = (uint16_t)constrain(v.toInt(), 1, 65535);
    saveSettings();
    mqttPublish(mqttTopic("vpn/port/state"), String(wgEndpointPort));
    wgRemoteReconfigureRequested = true;
  } else if (s == "vpn/private_key/set") {
    if (v.length()) {
      strlcpy(wgPrivateKey, v.c_str(), sizeof(wgPrivateKey));
      saveSettings();
      wgRemoteReconfigureRequested = true;
    }
  } else if (s == "vpn/peer_public_key/set") {
    strlcpy(wgPeerPublicKey, v.c_str(), sizeof(wgPeerPublicKey));
    saveSettings();
    mqttPublish(mqttTopic("vpn/peer_public_key/state"), String(wgPeerPublicKey));
    wgRemoteReconfigureRequested = true;
  } else if (s == "vpn/mask/set") {
    IPAddress chk;
    if (parseIPv4Text(v.c_str(), chk)) {
      strlcpy(wgMask, v.c_str(), sizeof(wgMask));
      saveSettings();
      wgRemoteReconfigureRequested = true;
    }
    mqttPublish(mqttTopic("vpn/mask/state"), String(wgMask));
  } else if (s == "scroll/text/set") {
    String text = v;
    if (text.length() > 160) text = text.substring(0, 160);
    strlcpy(scrollText, text.c_str(), sizeof(scrollText));
    saveSettings();
    mqttPublish(mqttTopic("scroll/text/state"), String(scrollText), true);
    if (scrollText[0]) requestScrollOverlay(scrollText);
  } else if (s == "scroll/speed/set") {
    scrollSpeedMs = (uint16_t)constrain(v.toInt(), 20, 250);
    saveSettings();
    mqttPublish(mqttTopic("scroll/speed/state"), String(scrollSpeedMs), true);
  } else if (s == "scroll/repeats/set") {
    scrollRepeats = (uint8_t)constrain(v.toInt(), 1, 5);
    saveSettings();
    mqttPublish(mqttTopic("scroll/repeats/state"), String(scrollRepeats), true);
  } else if (s == "scroll/color/set") {
    scrollColorIndex = scrollColorByName(v);
    saveSettings();
    mqttPublish(mqttTopic("scroll/color/state"), String(scrollColorName(scrollColorIndex)), true);
  } else if (s == "scroll/show") {
    if (scrollText[0]) requestScrollOverlay(scrollText);
  } else if (s == "scroll/cancel") {
    cancelScrollOverlay();
  } else if (s == "washer/set") {
    triggerAppliance(OVERLAY_WASHER, washerDoneSec);
  } else if (s == "dryer/set") {
    triggerAppliance(OVERLAY_DRYER, dryerDoneSec);
  } else if (s == "dishwasher/set") {
    triggerAppliance(OVERLAY_DISHWASHER, dishwasherDoneSec);
  } else if (s == "doorbell/set") {
    triggerAppliance(OVERLAY_DOORBELL, doorbellDoneSec);
  } else if (s == "washer/done_duration/set") {
    washerDoneSec = (uint16_t)constrain(v.toInt(), 1, 300);
    saveSettings();
    mqttPublish(mqttTopic("washer/done_duration/state"), String(washerDoneSec));
  } else if (s == "dryer/done_duration/set") {
    dryerDoneSec = (uint16_t)constrain(v.toInt(), 1, 300);
    saveSettings();
    mqttPublish(mqttTopic("dryer/done_duration/state"), String(dryerDoneSec));
  } else if (s == "dishwasher/done_duration/set") {
    dishwasherDoneSec = (uint16_t)constrain(v.toInt(), 1, 300);
    saveSettings();
    mqttPublish(mqttTopic("dishwasher/done_duration/state"), String(dishwasherDoneSec));
  } else if (s == "doorbell/done_duration/set") {
    doorbellDoneSec = (uint16_t)constrain(v.toInt(), 1, 120);
    saveSettings();
    mqttPublish(mqttTopic("doorbell/done_duration/state"), String(doorbellDoneSec));
  } else if (s == "update/install") {
    if (v.equalsIgnoreCase("INSTALL") && !otaBusy) {
      otaInstallRequested = true;
      Serial.println("[OTA] Installationsbefehl von Home Assistant empfangen.");
    }
  }
}

void mqttSetup() {
  mqttClient.begin(mqttHost, mqttPort, mqttNet);
  mqttClient.onMessage(mqttCallback);
  String will = mqttTopic("status");
  mqttClient.setWill(will.c_str(), "offline", true, 0);
}

void mqttLoop() {
  if (!mqttEnabled || !mqttHost[0]) {
    if (mqttClient.connected()) mqttClient.disconnect();
    return;
  }
  mqttClient.loop();
  if (mqttClient.connected()) {
    static unsigned long lastDiag = 0;
    unsigned long now = millis();
    if (now - lastDiag >= 60000UL) {
      lastDiag = now;
      mqttPublish(mqttTopic("diagnostic/heap"), String(ESP.getFreeHeap()), false);
      mqttPublish(mqttTopic("diagnostic/uptime"), String(now / 1000UL), false);
      mqttPublish(mqttTopic("diagnostic/rssi"), String(WiFi.RSSI()), false);
    }
    // Discovery alle 5 Minuten erneut senden (heilt HA-Neustarts).
    if (mqttDiscovery && (now - lastMqttDiscoveryMs >= 300000UL)) {
      lastMqttDiscoveryMs = now;
      mqttPublishDiscovery();
    }
    return;
  }
  unsigned long now = millis();
  if (now - lastMqttAttemptMs < mqttRetryDelayMs) return;
  lastMqttAttemptMs = now;
  String id = "tetrisuhr-" + chipSerialShort();
  bool ok = mqttUser[0] ? mqttClient.connect(id.c_str(), mqttUser, mqttPass) : mqttClient.connect(id.c_str());
  if (ok) {
    mqttRetryDelayMs = 5000;
    static const char* const subs[] = {
      "mode/set", "brightness/set", "dyn_fall/set", "h12/set", "night/set", "timezone/set",
      "force_refresh/set", "min_fall/set",
      "night/start/set", "night/end/set", "night/brightness/set", "night/fade/set",
      "scroll/text/set", "scroll/speed/set", "scroll/repeats/set", "scroll/color/set",
      "scroll/show", "scroll/cancel",
      "washer/set", "dryer/set", "dishwasher/set", "doorbell/set",
      "washer/done_duration/set", "dryer/done_duration/set",
      "dishwasher/done_duration/set", "doorbell/done_duration/set",
      "update/install", "ota/manifest/set", "ota/firmware_url/set",
      "mqtt/enabled/set", "mqtt/discovery/set", "mqtt/host/set", "mqtt/port/set",
      "mqtt/user/set", "mqtt/password/set", "mqtt/base/set",
      "vpn/enabled/set", "vpn/route/set", "vpn/local_ip/set", "vpn/endpoint/set",
      "vpn/port/set", "vpn/private_key/set", "vpn/peer_public_key/set", "vpn/mask/set"
    };
    for (const char* sfx : subs) mqttClient.subscribe(mqttTopic(sfx));
    mqttClearLegacyTopics();
    mqttPublishDiscovery();
    mqttPublishState();
    lastMqttDiscoveryMs = now;
    Serial.print("[MQTT] Verbunden als ");
    Serial.print(id);
    Serial.print(", Broker ");
    Serial.print(mqttHost);
    Serial.print(":");
    Serial.println(mqttPort);
  } else {
    mqttRetryDelayMs = mqttRetryDelayMs < 30000 ? 30000 : 60000;
    Serial.print("[MQTT] Verbindung fehlgeschlagen, lastError=");
    Serial.println(mqttClient.lastError());
  }
}

// *********************************************************************
// Web GUI
// *********************************************************************
String htmlEscape(const String &in) {
  String out = in;
  out.replace("&", "&amp;");
  out.replace("<", "&lt;");
  out.replace(">", "&gt;");
  out.replace("\"", "&quot;");
  out.replace("'", "&#39;");
  return out;
}

void handleRoot() {
  String html;
  html.reserve(11000);
  html += F("<!DOCTYPE html><html lang=\"de\"><head><meta charset=\"utf-8\">");
  html += F("<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
  html += F("<title>Tetris-Uhr</title><style>");
  html += F("body{font-family:sans-serif;background:#111;color:#eee;max-width:480px;margin:40px auto;padding:0 16px;}");
  html += F("h1{font-size:1.4em;} fieldset{border:1px solid #444;border-radius:8px;margin-bottom:16px;padding:12px 16px;}");
  html += F("legend{padding:0 6px;color:#9cf;} label{display:block;margin:10px 0;}");
  html += F("input[type=text],input[type=password],input[type=number],select{width:100%;padding:6px;box-sizing:border-box;background:#222;color:#eee;border:1px solid #555;border-radius:4px;}");
  html += F("input[type=checkbox]{transform:scale(1.3);margin-right:8px;}");
  html += F("input[type=range]{width:100%;}");
  html += F("button{padding:10px 18px;border:0;border-radius:6px;background:#2a7;color:#fff;font-size:1em;cursor:pointer;margin-top:6px;}");
  html += F("button.danger{background:#a33;}");
  html += F("footer{margin-top:30px;text-align:center;color:#777;font-size:0.9em;}");
  html += F(".status{display:flex;gap:9px;flex-wrap:wrap;margin:14px 0 22px 0;}");
  html += F(".pill{background:#0c121b;border:1px solid #344258;padding:7px 10px;border-radius:99px;color:#93a4b8;font-size:0.85em;}");
  html += F("</style></head><body>");
  html += F("<h1>Tetris-Uhr Einstellungen</h1>");
  html += F("<div class=\"status\" id=\"status\">");
  html += F("<span class=\"pill\" id=\"st-wifi\">WLAN …</span>");
  html += F("<span class=\"pill\" id=\"st-mqtt\">MQTT …</span>");
  html += F("<span class=\"pill\" id=\"st-mode\">Modus …</span>");
  html += F("<span class=\"pill\" id=\"st-appliance\">Animation …</span>");
  html += F("<span class=\"pill\" id=\"st-vpn\">VPN …</span>");
  html += F("<span class=\"pill\" id=\"st-uptime\">Uptime …</span>");
  html += F("</div>");
  html += F("<script>");
  html += F("async function refreshStatus(){try{const s=await fetch('/api/state').then(r=>r.json());");
  html += F("document.getElementById('st-wifi').textContent='WLAN '+s.ip+' · '+s.rssi+' dBm';");
  html += F("document.getElementById('st-mqtt').textContent='MQTT '+s.mqttStatus;");
  html += F("document.getElementById('st-mode').textContent='Modus '+s.mode+' · Helligkeit '+s.brightness;");
  html += F("document.getElementById('st-appliance').textContent='Animation: '+s.overlay;");
  html += F("document.getElementById('st-vpn').textContent='VPN '+s.vpn;");
  html += F("document.getElementById('st-uptime').textContent='Uptime '+s.uptime+' s · Heap '+s.heap+' B · Reset '+s.resetReason+' · Zeit '+(s.timeSynced?'OK':'nicht synchron');");
  html += F("}catch(e){}}");
  html += F("refreshStatus();setInterval(refreshStatus,5000);");
  html += F("function quickSet(key,val){fetch('/api/quick-set',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:key+'='+encodeURIComponent(val)});}");
  html += F("</script>");

  html += F("<form method=\"POST\" action=\"/save\">");

  html += F("<fieldset><legend>Uhrzeit</legend>");
  html += F("<label><input type=\"checkbox\" name=\"h12\" onchange=\"quickSet('h12',this.checked?1:0)\"");
  if (twelveHourFormat) html += F(" checked");
  html += F("> 12-Stunden-Format (AM/PM)</label>");

  html += F("<label>Zeitzone<br><input type=\"text\" name=\"tz\" value=\"");
  html += htmlEscape(timezoneString);
  html += F("\"></label>");
  html += F("<div style=\"font-size:0.85em;color:#999;\">Liste: <a style=\"color:#9cf\" href=\"https://en.wikipedia.org/wiki/List_of_tz_database_time_zones\" target=\"_blank\">tz database</a>. Europe/Berlin funktioniert offline, andere Zonen brauchen den ezTime-Onlinedienst.</div>");
  html += F("</fieldset>");

  html += F("<fieldset><legend>Animation</legend>");
  html += F("<label><input type=\"checkbox\" name=\"forceRefresh\" onchange=\"quickSet('forceRefresh',this.checked?1:0)\"");
  if (forceRefresh) html += F(" checked");
  html += F("> Alle Ziffern neu aufbauen (nur Tetris ohne dynamischen Fall)</label>");
  html += F("<label>Mindest-Fallgeschwindigkeit<br><select name=\"minFall\">");
  {
    const int opts[] = {100, 50, 33};
    const char *names[] = {"100 % (alle Ziffern gleich schnell)", "50 %", "33 % (Aufbau dauert bis ~45 s)"};
    for (int i = 0; i < 3; i++) {
      html += F("<option value=\"");
      html += String(opts[i]);
      html += "\"";
      if (minFallPct == opts[i]) html += F(" selected");
      html += ">";
      html += names[i];
      html += F("</option>");
    }
  }
  html += F("</select></label>");
  html += F("<div style=\"font-size:0.85em;color:#999;\">Bei Reihenabbau bewegen sich alle geänderten Ziffern gleichzeitig. 100 % ist am schnellsten.</div>");
  html += F("</fieldset>");

  html += F("<fieldset><legend>Anzeige</legend>");
  html += F("<label>Modus<br><select name=\"mode\" onchange=\"quickSet('mode',this.value)\">");
  for (uint8_t m = 0; m < MODE_COUNT; m++) {
    html += F("<option value=\"");
    html += String(m);
    html += "\"";
    if (displayMode == m) html += F(" selected");
    html += ">";
    html += TETRIS_MODE_NAMES[m];
    html += F("</option>");
  }
  html += F("</select></label>");
  html += F("<label><input type='checkbox' name='dynFall' onchange=\"quickSet('dynFall',this.checked?1:0)\"");
  if(dynamicFall) html += F(" checked");
  html += F("> Tetris mit dynamischem Fall und Reihenabbau</label>");
  for(int d=0;d<4;d++){
    html += "<label>Farbe " + modeName(MODE_CLASSIC+d) + "<select name='tint"+String(d)+"' onchange=\"quickSet(this.name,this.value)\">";
    for(int k=0;k<tintCount(d);k++){
      html += "<option value='"+String(k)+"'";
      if(faceTint[d]==k) html += F(" selected");
      html += ">"+String(faceColors[k])+"</option>";
    }
    html += F("</select></label>");
  }

  html += F("<label>Helligkeit (10-255)<br><input type=\"range\" min=\"10\" max=\"255\" name=\"brightness\" value=\"");
  html += String(displayBrightness);
  html += F("\" oninput=\"this.nextElementSibling.value=this.value\" onchange=\"quickSet('brightness',this.value)\"> <output>");
  html += String(displayBrightness);
  html += F("</output></label>");
  html += F("<div style=\"font-size:0.85em;color:#999;\">Modus und Helligkeit wirken sofort, ohne „Speichern“.</div>");
  html += F("</fieldset>");

  html += F("<fieldset><legend>Nachtabsenkung</legend>");
  html += F("<label><input type=\"checkbox\" name=\"nightOn\" onchange=\"quickSet('nightOn',this.checked?1:0)\"");
  if (nightEnabled) html += F(" checked");
  html += F("> Nachts dunkler</label>");
  html += F("<label>Beginn (Stunde)<br><select name=\"nightStart\">");
  for (int h = 0; h < 24; h++) {
    html += F("<option value=\"");
    html += String(h);
    html += "\"";
    if (h == nightStart) html += F(" selected");
    html += ">";
    html += String(h);
    html += F(":00</option>");
  }
  html += F("</select></label>");
  html += F("<label>Ende (Stunde)<br><select name=\"nightEnd\">");
  for (int h = 0; h < 24; h++) {
    html += F("<option value=\"");
    html += String(h);
    html += "\"";
    if (h == nightEnd) html += F(" selected");
    html += ">";
    html += String(h);
    html += F(":00</option>");
  }
  html += F("</select></label>");
  html += F("<label>Helligkeit nachts (3-255)<br><input type=\"range\" min=\"3\" max=\"255\" name=\"nightBri\" value=\"");
  html += String(nightBrightness);
  html += F("\" oninput=\"this.nextElementSibling.value=this.value\"> <output>");
  html += String(nightBrightness);
  html += F("</output></label>");
  html += F("<label>Übergang (Minuten, 0-180)<br><input type=\"text\" inputmode=\"numeric\" name=\"fadeMin\" value=\"");
  html += String(fadeMinutes);
  html += F("\"></label>");
  html += F("<div style=\"font-size:0.85em;color:#999;\">Ab Beginn wird über die Übergangszeit langsam auf die Nacht-Helligkeit abgedimmt, ab Ende genauso wieder hochgedimmt.</div>");
  html += F("</fieldset>");

  html += F("<fieldset><legend>Hausgeräte-Animationen</legend>");
  html += F("<div style=\"font-size:0.85em;color:#999;margin-bottom:8px;\">Zeigt beim Auslösen (Testknopf oder MQTT) für die eingestellte Dauer eine Fertig-Animation, danach schaltet die Uhr automatisch zurück.</div>");
  html += F("<label>Waschmaschine – Anzeigedauer (Sekunden)<br><input type=\"number\" min=\"1\" max=\"300\" name=\"washerSec\" value=\"");
  html += String(washerDoneSec);
  html += F("\"></label><button type=\"button\" onclick=\"fetch('/api/event?type=washer',{method:'POST'})\">Waschmaschine testen</button>");
  html += F("<label>Trockner – Anzeigedauer (Sekunden)<br><input type=\"number\" min=\"1\" max=\"300\" name=\"dryerSec\" value=\"");
  html += String(dryerDoneSec);
  html += F("\"></label><button type=\"button\" onclick=\"fetch('/api/event?type=dryer',{method:'POST'})\">Trockner testen</button>");
  html += F("<label>Spülmaschine – Anzeigedauer (Sekunden)<br><input type=\"number\" min=\"1\" max=\"300\" name=\"dishSec\" value=\"");
  html += String(dishwasherDoneSec);
  html += F("\"></label><button type=\"button\" onclick=\"fetch('/api/event?type=dishwasher',{method:'POST'})\">Spülmaschine testen</button>");
  html += F("<label>Klingel – Anzeigedauer (Sekunden)<br><input type=\"number\" min=\"1\" max=\"120\" name=\"bellSec\" value=\"");
  html += String(doorbellDoneSec);
  html += F("\"></label><button type=\"button\" onclick=\"fetch('/api/event?type=doorbell',{method:'POST'})\">Klingel testen (mehrfach = mehrere Glocken)</button>");
  html += F("</fieldset>");

  html += F("<fieldset><legend>Smart Home / MQTT</legend>");
  html += F("<label class=\"switch\"><input type=\"checkbox\" name=\"mqttEnabled\"");
  if (mqttEnabled) html += F(" checked");
  html += F("> MQTT aktivieren</label>");
  html += F("<label><input type=\"checkbox\" name=\"mqttDiscovery\"");
  if (mqttDiscovery) html += F(" checked");
  html += F("> Home-Assistant-Discovery</label>");
  html += F("<label>Broker/IP<br><input type=\"text\" name=\"mqttHost\" value=\"");
  html += htmlEscape(String(mqttHost));
  html += F("\" placeholder=\"192.0.2.10\"></label>");
  html += F("<label>Port<br><input type=\"number\" min=\"1\" max=\"65535\" name=\"mqttPort\" value=\"");
  html += String(mqttPort);
  html += F("\"></label>");
  html += F("<label>Benutzer<br><input type=\"text\" name=\"mqttUser\" value=\"");
  html += htmlEscape(String(mqttUser));
  html += F("\"></label>");
  html += F("<label>Passwort<br><input type=\"password\" name=\"mqttPass\" placeholder=\"unverändert lassen\"></label>");
  html += F("<label>Basistopic<br><input type=\"text\" name=\"mqttBase\" value=\"");
  html += htmlEscape(String(mqttBase));
  html += F("\" placeholder=\"ihmSelbst/tetrisuhr/GERAETE-ID\"></label>");
  html += F("<div style=\"font-size:0.85em;color:#999;\">Nach dem Speichern verbindet sich die Uhr neu mit dem Broker und meldet alle Einstellungen und Auslöser als Home-Assistant-Entitäten. Erscheint in HA trotz „verbunden“ kein Gerät, hilft meist ein erneutes Senden der Discovery.</div>");
  html += F("<button type=\"button\" onclick=\"fetch('/api/mqtt-discovery',{method:'POST'}).then(()=>alert('Discovery erneut gesendet.'))\">Discovery erneut senden</button>");
  html += F("</fieldset>");

  html += F("<button type=\"submit\">Speichern</button>");
  html += F("</form>");

  html += F("<div style=\"margin:18px 0;text-align:center;\"><a style=\"color:#9cf;\" href=\"/update\">Firmware-Update</a></div>");

  html += F("<fieldset><legend>HUB75-Display</legend><form method='post' action='/panel' "
            "onsubmit=\"return confirm('Panelprofil speichern und Uhr neu starten?')\">"
            "<label>Auflösung und Scan<select name='panel'>");
  for(int i=0;i<panelCount;i++){
    html+="<option value='"+String(i)+"'";
    if(i==panelId) html+=F(" selected");
    html+=">"+String(panels[i].width)+" × "+String(panels[i].height)+" · 1/"+String(panels[i].scan())+"</option>";
  }
  html+=F("</select></label><small>128 LEDs Breite = zwei Module nebeneinander. Für 1/32 ist E erforderlich.</small>"
          "<button type='submit'>Panel übernehmen und neu starten</button></form></fieldset>");

  html += F("<fieldset><legend>WLAN</legend>");
  html += F("<form method=\"POST\" action=\"/wifireset\" onsubmit=\"return confirm('WLAN-Zugangsdaten wirklich löschen? Die Uhr startet danach das Setup-Portal (TetrisClock-Setup).');\">");
  html += F("<button class=\"danger\" type=\"submit\">WLAN-Zugangsdaten zurücksetzen</button>");
  html += F("</form></fieldset>");

  html += F("<footer>Powered by ihmSelbst · FW " FW_SEMVER "</footer>");
  html += F("</body></html>");

  server.send(200, "text/html", html);
}

void handleSave() {
  // HTTP-Werte ausserhalb der Display-Sperre einlesen, dann alles als eine
  // Transaktion uebernehmen.
  bool newH12 = server.hasArg("h12");
  bool newForce = server.hasArg("forceRefresh");
  String newTz = timezoneString;
  if (server.hasArg("tz")) {
    String candidate = server.arg("tz");
    candidate.trim();
    if (candidate.length() > 0) newTz = candidate;
  }
  int newMode = displayMode;
  if (server.hasArg("mode")) {
    int m = server.arg("mode").toInt();
    if (m >= MODE_TETRIS && m <= MODE_RETRO) newMode = m;
  }
  uint8_t newBrightness = displayBrightness;
  if (server.hasArg("brightness"))
    newBrightness = (uint8_t)constrain(server.arg("brightness").toInt(), 10, 255);
  int newFall = minFallPct;
  if (server.hasArg("minFall")) {
    int v = server.arg("minFall").toInt();
    if (v == 100 || v == 50 || v == 33) newFall = v;
  }
  bool newNight = server.hasArg("nightOn");
  int newNightStart = server.hasArg("nightStart") ? constrain(server.arg("nightStart").toInt(), 0, 23) : nightStart;
  int newNightEnd = server.hasArg("nightEnd") ? constrain(server.arg("nightEnd").toInt(), 0, 23) : nightEnd;
  uint8_t newNightBri = server.hasArg("nightBri") ? (uint8_t)constrain(server.arg("nightBri").toInt(), 3, 255) : nightBrightness;
  int newFade = server.hasArg("fadeMin") ? constrain(server.arg("fadeMin").toInt(), 0, 180) : fadeMinutes;

  bool newMqttEnabled = server.hasArg("mqttEnabled");
  bool newMqttDiscovery = server.hasArg("mqttDiscovery");
  String newMqttHost = server.hasArg("mqttHost") ? server.arg("mqttHost") : String(mqttHost);
  newMqttHost.trim();
  uint16_t newMqttPort = server.hasArg("mqttPort") ? (uint16_t)constrain(server.arg("mqttPort").toInt(), 1, 65535) : mqttPort;
  String newMqttUser = server.hasArg("mqttUser") ? server.arg("mqttUser") : String(mqttUser);
  String newMqttPass = String(mqttPass);
  if (server.hasArg("mqttPass") && server.arg("mqttPass").length()) newMqttPass = server.arg("mqttPass");
  String newMqttBase = String(mqttBase);
  if (server.hasArg("mqttBase")) {
    String candidate = server.arg("mqttBase");
    candidate.trim();
    while (candidate.endsWith("/")) candidate.remove(candidate.length() - 1);
    if (candidate.length()) newMqttBase = candidate;
  }
  uint16_t newWasherSec = server.hasArg("washerSec") ? (uint16_t)constrain(server.arg("washerSec").toInt(), 1, 300) : washerDoneSec;
  uint16_t newDryerSec = server.hasArg("dryerSec") ? (uint16_t)constrain(server.arg("dryerSec").toInt(), 1, 300) : dryerDoneSec;
  uint16_t newDishSec = server.hasArg("dishSec") ? (uint16_t)constrain(server.arg("dishSec").toInt(), 1, 300) : dishwasherDoneSec;
  uint16_t newBellSec = server.hasArg("bellSec") ? (uint16_t)constrain(server.arg("bellSec").toInt(), 1, 120) : doorbellDoneSec;

  // Zeitzone zuerst anwenden (loop()-Task, myTZ wird nur hier benutzt).
  // Ungueltige oder nicht ladbare Zone wird nicht uebernommen.
  if (newTz != timezoneString) {
    if (applyTimezone(newTz)) {
      tzLookupPending = false;
    } else {
      newTz = timezoneString;
    }
  }

  DISPLAY_LOCK();
  bool timeFormatChanged = (newH12 != twelveHourFormat);
  bool modeChanged = (newMode != displayMode);
  if(dynamicFall!=server.hasArg("dynFall")) {dynamicFall=!dynamicFall; modeChanged=true;}
  for(int d=0;d<4;d++){
    String key="tint"+String(d);
    if(server.hasArg(key)){
      int k=server.arg(key).toInt();
      if(k>=0 && k<tintCount(d)) faceTint[d]=k;
    }
  }
  bool timezoneChanged = (newTz != timezoneString);
  twelveHourFormat = newH12;
  forceRefresh = newForce;
  timezoneString = newTz;
  displayMode = newMode;
  displayBrightness = newBrightness;
  minFallPct = newFall;
  nightEnabled = newNight;
  nightStart = newNightStart;
  nightEnd = newNightEnd;
  nightBrightness = newNightBri;
  fadeMinutes = newFade;
  tetris.maxSlowFactor = (100 + minFallPct / 2) / minFallPct;
  if (modeChanged || timeFormatChanged || timezoneChanged) resetFaceState();
  if (!suppressAnimation) setMatrixTime();
  currentBrightness = calcBrightness();
  display.setBrightness(currentBrightness);
  DISPLAY_UNLOCK();

  bool mqttChanged = (newMqttEnabled != mqttEnabled) || (newMqttDiscovery != mqttDiscovery) ||
                      (newMqttHost != String(mqttHost)) || (newMqttPort != mqttPort) ||
                      (newMqttUser != String(mqttUser)) || (newMqttPass != String(mqttPass)) ||
                      (newMqttBase != String(mqttBase));
  if (mqttChanged && mqttClient.connected()) {
    // Sauber mit dem alten Basistopic abmelden, bevor sich etwas aendert.
    mqttPublish(mqttTopic("status"), "offline", true);
    mqttClient.disconnect();
  }
  mqttEnabled = newMqttEnabled;
  mqttDiscovery = newMqttDiscovery;
  strlcpy(mqttHost, newMqttHost.c_str(), sizeof(mqttHost));
  mqttPort = newMqttPort;
  strlcpy(mqttUser, newMqttUser.c_str(), sizeof(mqttUser));
  strlcpy(mqttPass, newMqttPass.c_str(), sizeof(mqttPass));
  if (newMqttBase.length()) strlcpy(mqttBase, newMqttBase.c_str(), sizeof(mqttBase));

  washerDoneSec = newWasherSec;
  dryerDoneSec = newDryerSec;
  dishwasherDoneSec = newDishSec;
  doorbellDoneSec = newBellSec;

  saveSettings();

  if (mqttChanged) {
    lastMqttAttemptMs = 0;
    lastMqttDiscoveryMs = 0;
    mqttRetryDelayMs = 5000;
    mqttSetup();
  } else if (mqttClient.connected()) {
    mqttPublishState();
  }

  server.sendHeader("Location", "/", true);
  server.send(303, "text/plain", "Einstellungen sofort uebernommen.");
}

// Wendet einfache Einstellungen (Modus, Helligkeit, 12h, Nachtabsenkung)
// sofort per AJAX an.
void handleQuickSet() {
  bool changed = false;
  DISPLAY_LOCK();
  if (server.hasArg("mode")) {
    int m = server.arg("mode").toInt();
    if (m >= MODE_TETRIS && m <= MODE_RETRO && m != displayMode) {
      displayMode = m;
      resetFaceState();
      changed = true;
    }
  }
  if (server.hasArg("brightness")) {
    uint8_t b = (uint8_t)constrain(server.arg("brightness").toInt(), 10, 255);
    if (b != displayBrightness) { displayBrightness = b; changed = true; }
  }
  for(int d=0;d<4;d++){
    String key="tint"+String(d);
    if(!server.hasArg(key)) continue;
    int k=server.arg(key).toInt();
    if(k>=0 && k<tintCount(d) && k!=faceTint[d]){
      faceTint[d]=k;
      changed=true;
    }
  }
  if(server.hasArg("forceRefresh")){
    bool v=server.arg("forceRefresh")=="1";
    if(v!=forceRefresh){forceRefresh=v;changed=true;}
  }
  if(server.hasArg("dynFall")){
    bool v=server.arg("dynFall")=="1";
    if(v!=dynamicFall){dynamicFall=v;resetFaceState();changed=true;}
  }
  if (server.hasArg("h12")) {
    bool v = server.arg("h12") == "1";
    if (v != twelveHourFormat) { twelveHourFormat = v; resetFaceState(); changed = true; }
  }
  if (server.hasArg("nightOn")) {
    bool v = server.arg("nightOn") == "1";
    if (v != nightEnabled) { nightEnabled = v; changed = true; }
  }
  if (!suppressAnimation) setMatrixTime();
  currentBrightness = calcBrightness();
  display.setBrightness(currentBrightness);
  DISPLAY_UNLOCK();
  if (changed) {
    saveSettings();
    if (mqttClient.connected()) mqttPublishState();
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleState() {
  String overlayText = "keine";
  if (overlayMode == OVERLAY_WASHER) overlayText = "Waschmaschine";
  else if (overlayMode == OVERLAY_DRYER) overlayText = "Trockner";
  else if (overlayMode == OVERLAY_DISHWASHER) overlayText = "Spülmaschine";
  else if (overlayMode == OVERLAY_DOORBELL) overlayText = "Klingel";
  String j = "{";
  j += "\"ip\":\"" + WiFi.localIP().toString() + "\"";
  j += ",\"rssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0);
  j += ",\"mqttStatus\":\"" + String(mqttStatusText()) + "\"";
  j += ",\"mode\":\"" + modeName(displayMode) + "\"";
  DISPLAY_LOCK();
  uint16_t top=display.topColor, bottom=display.bottomColor;
  uint32_t frame=display.frames;
  bool lit=showColon;
  DISPLAY_UNLOCK();
  j += ",\"panel\":\""+String(panels[panelId].width)+"x"+String(panels[panelId].height)+"\"";
  j += ",\"firmware\":\"" FW_SEMVER "\"";
  j += String(",\"colonOn\":")+(lit?"true":"false");
  j += ",\"dotTop\":"+String(top)+",\"dotBottom\":"+String(bottom)+",\"frame\":"+String(frame);
  j += String(",\"dynamicFall\":") + (dynamicFall?"true":"false");
  j += ",\"brightness\":" + String(displayBrightness);
  j += ",\"overlay\":\"" + overlayText + "\"";
  j += ",\"heap\":" + String(ESP.getFreeHeap());
  j += ",\"uptime\":" + String(millis() / 1000UL);
  j += ",\"timeSynced\":" + String(timeStatus() == timeSet ? "true" : "false");
  j += ",\"vpn\":\"" + String(wireGuardStatusText()) + String(wgRestartRequired ? " (Neustart nötig)" : "") + "\"";
  j += ",\"vpnRouting\":\"" + String(wireGuardRoutingModeText()) + "\"";
  j += ",\"vpnEffective\":\"" + String(wgEffectiveFullTunnel ? "Full" : "Split") + "\"";
  const char* resetName;
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: resetName = "Power-on"; break;
    case ESP_RST_SW: resetName = "Software"; break;
    case ESP_RST_PANIC: resetName = "Panic"; break;
    case ESP_RST_INT_WDT: resetName = "Interrupt-WDT"; break;
    case ESP_RST_TASK_WDT: resetName = "Task-WDT"; break;
    case ESP_RST_BROWNOUT: resetName = "Brownout"; break;
    default: resetName = "Sonstiger"; break;
  }
  j += ",\"resetReason\":\"" + String(resetName) + "\"";
  j += "}";
  server.send(200, "application/json", j);
}

void handleMqttDiscoveryResend() {
  if (mqttClient.connected()) mqttPublishDiscovery();
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleEvent() {
  String type = server.arg("type");
  type.toLowerCase();
  if (type == "washer") triggerAppliance(OVERLAY_WASHER, washerDoneSec);
  else if (type == "dryer") triggerAppliance(OVERLAY_DRYER, dryerDoneSec);
  else if (type == "dishwasher") triggerAppliance(OVERLAY_DISHWASHER, dishwasherDoneSec);
  else if (type == "doorbell") triggerAppliance(OVERLAY_DOORBELL, doorbellDoneSec);
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleVpnPage() {
  String html;
  html.reserve(7500);
  html += F("<!DOCTYPE html><html lang=\"de\"><head><meta charset=\"utf-8\">"
            "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
            "<title>Tetris-Uhr – VPN</title>"
            "<style>body{font-family:sans-serif;background:#111;color:#eee;max-width:720px;margin:0 auto;padding:20px;}"
            "fieldset{border:1px solid #444;border-radius:10px;margin:14px 0;padding:16px;}"
            "legend{padding:0 8px;}label{display:block;margin:12px 0;}"
            "input[type=text],input[type=password],input[type=number]{box-sizing:border-box;width:100%;padding:10px;border-radius:7px;border:1px solid #555;background:#1b1b1b;color:#fff;}"
            "button,.btn{display:inline-block;padding:10px 16px;border:0;border-radius:8px;background:#3578e5;color:#fff;text-decoration:none;cursor:pointer;}"
            ".back{background:#333;margin-left:8px;} .muted{color:#999;font-size:.88em;} .warn{background:#5a3b00;border:1px solid #a86d00;border-radius:8px;padding:12px;margin:14px 0;}"
            "</style></head><body>");
  html += F("<h1>WireGuard VPN</h1>");
  html += F("<p>Status: <b>");
  html += wireGuardStatusText();
  html += F("</b></p>");
  if (wgRestartRequired) {
    html += F("<div class=\"warn\">Die VPN-Einstellungen wurden geändert, während der Tunnel aktiv war. Sie werden erst nach einem Neustart wirksam."
              "<form method=\"POST\" action=\"/restart\" style=\"margin-top:10px\"><button type=\"submit\">Jetzt neu starten</button></form></div>");
  }
  html += F("<form method=\"POST\" action=\"/vpn/save\">");
  html += F("<fieldset><legend>VPN-Verbindung</legend>");
  html += F("<label><input type=\"checkbox\" name=\"wgEnabled\"");
  if (wgEnabled) html += F(" checked");
  html += F("> WireGuard aktivieren</label>");
  html += F("<label>Tunnel-IP der Uhr<br><input type=\"text\" name=\"wgLocalIp\" value=\"");
  html += htmlEscape(String(wgLocalIp));
  html += F("\" placeholder=\"10.8.0.2\"></label>");
  html += F("<label>Endpoint / DynDNS des Routers<br><input type=\"text\" name=\"wgEndpoint\" value=\"");
  html += htmlEscape(String(wgEndpoint));
  html += F("\" placeholder=\"meinname.example.net\"></label>");
  html += F("<label>Endpoint-Port<br><input type=\"number\" min=\"1\" max=\"65535\" name=\"wgPort\" value=\"");
  html += String(wgEndpointPort);
  html += F("\"></label>");
  html += F("<label>Private Key der Uhr<br><input type=\"password\" name=\"wgPrivateKey\" placeholder=\"leer lassen = unverändert\"></label>");
  html += F("<label>Public Key der Gegenstelle<br><input type=\"text\" name=\"wgPeerPublicKey\" value=\"");
  html += htmlEscape(String(wgPeerPublicKey));
  html += F("\" placeholder=\"Base64 Public Key\"></label>");
  html += F("</fieldset>");
  html += F("<fieldset><legend>Routing</legend>");
  html += F("<label>Routing-Modus<br><select name=\"wgRoute\" style=\"box-sizing:border-box;width:100%;padding:10px;border-radius:7px;border:1px solid #555;background:#1b1b1b;color:#fff;\">");
  html += F("<option value=\"0\"");
  if (wgRoutingMode == WG_ROUTE_AUTO) html += F(" selected");
  html += F(">Automatisch (empfohlen)</option>");
  html += F("<option value=\"1\"");
  if (wgRoutingMode == WG_ROUTE_SPLIT) html += F(" selected");
  html += F(">Nur VPN-Subnetz</option>");
  html += F("<option value=\"2\"");
  if (wgRoutingMode == WG_ROUTE_FULL) html += F(" selected");
  html += F(">Gesamter Verkehr über VPN</option></select></label>");
  html += F("<p class=\"muted\"><b>Automatisch:</b> Liegt MQTT/Home Assistant im aktuellen WLAN, bleibt normaler Internetverkehr direkt im WLAN. Ist HA/MQTT nur aus einem anderen Netz erreichbar, schaltet die Uhr selbst auf Full-Tunnel.<br>"
            "<b>Nur VPN-Subnetz:</b> erzwingt Split-Tunnel.<br>"
            "<b>Gesamter Verkehr:</b> erzwingt Full-Tunnel.</p>");
  if (wgStarted) {
    html += F("<p class=\"muted\">Aktuell wirksam: <b>");
    html += wgEffectiveFullTunnel ? F("Full-Tunnel") : F("Split-Tunnel");
    html += F("</b></p>");
  }
  html += F("<label>Tunnel-Netzmaske (für Split/Auto)<br><input type=\"text\" name=\"wgMask\" value=\"");
  html += htmlEscape(String(wgMask));
  html += F("\" placeholder=\"255.255.255.0\"></label>");
  html += F("</fieldset>");
  html += F("<button type=\"submit\">VPN speichern</button>");
  html += F("<a class=\"btn back\" href=\"/\">Zurück zur Uhr</a>");
  html += F("</form>");

  html += F("<p class=\"muted\">DynDNS wird alle 10 Minuten geprüft; der Tunnel wird nur bei geänderter IP oder nach WLAN-Reconnect neu aufgebaut. Im Auto-Modus wird die Routing-Entscheidung bei jedem Tunnelaufbau neu getroffen. Technische VPN-Diagnosen werden ausschließlich über den Serial-Monitor ausgegeben.</p>");
  html += F("<footer style=\"margin-top:24px;color:#666;\">Powered by ihmSelbst</footer></body></html>");
  server.send(200, "text/html", html);
}

void handleVpnSave() {
  bool newWgEnabled = server.hasArg("wgEnabled");
  uint8_t newWgRoute = wgRoutingMode;
  if (server.hasArg("wgRoute")) {
    int r = server.arg("wgRoute").toInt();
    if (r >= WG_ROUTE_AUTO && r <= WG_ROUTE_FULL) newWgRoute = (uint8_t)r;
  }
  String newWgLocalIp = server.hasArg("wgLocalIp") ? server.arg("wgLocalIp") : String(wgLocalIp);
  String newWgEndpoint = server.hasArg("wgEndpoint") ? server.arg("wgEndpoint") : String(wgEndpoint);
  uint16_t newWgPort = server.hasArg("wgPort") ? (uint16_t)constrain(server.arg("wgPort").toInt(), 1, 65535) : wgEndpointPort;
  String newWgPrivateKey = String(wgPrivateKey);
  if (server.hasArg("wgPrivateKey") && server.arg("wgPrivateKey").length()) newWgPrivateKey = server.arg("wgPrivateKey");
  String newWgPeerPublicKey = server.hasArg("wgPeerPublicKey") ? server.arg("wgPeerPublicKey") : String(wgPeerPublicKey);
  String newWgMask = server.hasArg("wgMask") ? server.arg("wgMask") : String(wgMask);
  newWgLocalIp.trim();
  newWgEndpoint.trim();
  newWgPeerPublicKey.trim();
  newWgPrivateKey.trim();
  newWgMask.trim();
  IPAddress maskCheck;
  if (!parseIPv4Text(newWgMask.c_str(), maskCheck)) newWgMask = "255.255.255.0";

  bool wgChanged = (newWgEnabled != wgEnabled) || (newWgLocalIp != String(wgLocalIp)) ||
                   (newWgEndpoint != String(wgEndpoint)) || (newWgPort != wgEndpointPort) ||
                   (newWgPrivateKey != String(wgPrivateKey)) || (newWgPeerPublicKey != String(wgPeerPublicKey)) ||
                   (newWgRoute != wgRoutingMode) || (newWgMask != String(wgMask));

  wgEnabled = newWgEnabled;
  wgRoutingMode = newWgRoute;
  strlcpy(wgLocalIp, newWgLocalIp.c_str(), sizeof(wgLocalIp));
  strlcpy(wgEndpoint, newWgEndpoint.c_str(), sizeof(wgEndpoint));
  wgEndpointPort = newWgPort;
  strlcpy(wgPrivateKey, newWgPrivateKey.c_str(), sizeof(wgPrivateKey));
  strlcpy(wgPeerPublicKey, newWgPeerPublicKey.c_str(), sizeof(wgPeerPublicKey));
  strlcpy(wgMask, newWgMask.c_str(), sizeof(wgMask));

#if TETRIS_HAS_WIREGUARD
  if (wgChanged && wg.is_initialized()) wgRestartRequired = true;
#endif
  if (wgChanged && !wgRestartRequired) {
    wgStarted = false;
    lastWgAttemptMs = 0;
    wgRetryDelayMs = 15000;
  }

  saveSettings();
  wgSerialStartupDiagShown = false;
  wgSerialConfigShown = false;
  Serial.println("WireGuard-Einstellungen ueber /vpn gespeichert.");
  if (wgRestartRequired) Serial.println("WireGuard: Aenderung wird nach Neustart vollstaendig aktiv.");

  server.sendHeader("Location", "/vpn", true);
  server.send(303, "text/plain", "VPN-Einstellungen gespeichert.");
}

void handleRestart() {
  server.send(200, "text/html",
              F("<!DOCTYPE html><html lang=\"de\"><head><meta charset=\"utf-8\"><meta http-equiv=\"refresh\" content=\"20;url=/\">"
                "<style>body{font-family:sans-serif;background:#111;color:#eee;text-align:center;margin-top:80px;}</style>"
                "</head><body><h1>Neustart …</h1><p>Die Seite lädt in 20 Sekunden neu.</p></body></html>"));
  if (mqttClient.connected()) {
    mqttPublish(mqttTopic("status"), "offline", true);
    mqttClient.disconnect();
  }
  delay(500);
  ESP.restart();
}

void handlePanel(){
  String value=server.arg("panel");
  int id=value.toInt();
  if(id<0 || id>=panelCount || value!=String(id)){
    server.send(400,"text/plain","Ungueltiges Panelprofil");return;
  }
  if(id==panelId){server.sendHeader("Location","/");server.send(303);return;}
  bool opened=preferences.begin("tetrisclock",false);
  bool ok=opened && preferences.putUChar("panel",id)==1;
  if(opened) preferences.end();
  if(!ok){server.send(500,"text/plain","Speichern fehlgeschlagen");return;}
  handleRestart();
}
void handleWifiReset() {
  String html = F("<!DOCTYPE html><html lang=\"de\"><head><meta charset=\"utf-8\">"
                   "<title>WLAN zurückgesetzt</title>"
                   "<style>body{font-family:sans-serif;background:#111;color:#eee;text-align:center;margin-top:80px;}</style>"
                   "</head><body><h1>WLAN zurückgesetzt</h1>"
                   "<p>Die Uhr startet neu und öffnet das Setup-Portal \"TetrisClock-Setup\".</p>"
                   "</body></html>");
  server.send(200, "text/html", html);

  delay(500);
  wifiManager.resetSettings();
  delay(500);
  ESP.restart();
}

void setupWebServer() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/vpn", HTTP_GET, handleVpnPage);
  server.on("/vpn/save", HTTP_POST, handleVpnSave);
  server.on("/panel", HTTP_POST, handlePanel);
  server.on("/restart", HTTP_POST, handleRestart);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/wifireset", HTTP_POST, handleWifiReset);
  server.on("/api/event", HTTP_POST, handleEvent);
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/mqtt-discovery", HTTP_POST, handleMqttDiscoveryResend);
  server.on("/api/quick-set", HTTP_POST, handleQuickSet);
  server.on("/update", HTTP_GET, handleUpdatePage);
  server.on("/update/config", HTTP_POST, handleUpdateConfig);
  server.on("/update/install", HTTP_POST, handleUpdateInstall);
  server.on("/update", HTTP_POST, handleWebUpdateDone, handleWebUpdateUpload);
  server.begin();
  Serial.println("Webserver gestartet");
}

void setupMDNS() {
  if (MDNS.begin(MDNS_HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    Serial.print("mDNS gestartet: http://");
    Serial.print(MDNS_HOSTNAME);
    Serial.println(".local");
  } else {
    Serial.println("mDNS konnte nicht gestartet werden");
  }
}


void setup() {
  // Brownout-Detektor aus (siehe Kommentar oben bei rtc_cntl_reg.h).
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("=== TetrisClock FW " FW_VERSION " ===");

  loadSettings();
  ensureUniqueMqttBase();

  // ---- Display ----
  Serial.println("Vor display.begin()");
  display.begin();
  display.setBrightness(displayBrightness);
  currentBrightness = displayBrightness;
  display.clearDisplay();
  Serial.print("display.begin() ok, Helligkeit=");
  Serial.println(displayBrightness);

  displayMutex = xSemaphoreCreateMutex();
  // Refresh: Core 1, Prio 5 (ueber loop() mit Prio 1), 4 KB Stack.
  xTaskCreatePinnedToCore(displayTask, "displayTask", 4096, NULL, 5, &displayTaskHandle, 1);
  // Zeichnen auf Core 0 -> Core 1 gehoert fast nur dem Refresh.
  xTaskCreatePinnedToCore(animationTask, "animTask", 8192, NULL, 1, &animationTaskHandle, 0);
  Serial.println("Display-Task gestartet");

  Serial.printf("Pins: OE=%d LAT=%d A=%d B=%d C=%d D=%d MOSI=13\n", P_OE, P_LAT, P_A, P_B, P_C, P_D);

  // ---- WiFi via WiFiManager ----
  Serial.println("Starting WiFiManager");

  // STA-Modus erzwingen und dem Treiber kurz Zeit geben, bevor autoConnect()
  // startet (bekannter WiFiManager/ESP32-Core-Race, "xQueueSemaphoreTake").
  WiFi.mode(WIFI_STA);
  delay(100);

  wifiManager.setAPCallback(onWifiPortalStart);
  wifiManager.setConfigPortalTimeout(180); // nach 3 min im AP-Modus neu starten
  bool wifiOk = wifiManager.autoConnect(WIFI_MANAGER_AP_NAME);

  if (!wifiOk) {
    Serial.println("Failed to connect and hit timeout, restarting");
    showMessage("KEIN WLAN", "NEUSTART", tetris.tetrisRED);
    delay(4000);
    ESP.restart();
    delay(5000);
  }

  Serial.println("");
  Serial.println("WiFi connected");
  WiFi.setSleep(false);
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());

  setupMDNS();
  setupWebServer();
  mqttSetup();

  // ---- OTA updates (Arduino IDE) ----
  ArduinoOTA.setHostname(MDNS_HOSTNAME);
  ArduinoOTA.begin();
  Serial.println("OTA bereit");
  DISPLAY_LOCK();
#ifdef double_buffer
  display.fillScreen(tetris.tetrisBLACK);
#else
  display.clearDisplay();
#endif
  drawConnecting(5, 10);
#ifdef double_buffer
  display.showBuffer();
#endif
  DISPLAY_UNLOCK();

  // ---- Zeit: niemals unbegrenzt auf NTP warten ----
  setDebug(INFO);
  myTZ.setPosix(TZ_POSIX_DE); // sofort gueltige Regel, auch ohne Netz
  bool timeSynced = waitForSync(12);

  Serial.println();
  if (timeSynced) {
    Serial.println("UTC:             " + UTC.dateTime());
  } else {
    Serial.println("[TIME] NTP-Timeout nach 12 s; Uhr startet weiter, ezTime versucht es ueber events() erneut.");
  }
  tzLookupPending = !applyTimezone(timezoneString);
  if (tzLookupPending) {
    Serial.print("[TIME] ");
    Serial.print(timezoneString);
    Serial.println(" noch nicht geladen - CET/CEST aktiv, neuer Versuch aus loop().");
  }
  Serial.print(F("Time in your set timezone:         "));
  Serial.println(myTZ.dateTime());

  // Startet nur mit gueltiger Uhrzeit; sonst uebernimmt loop() den Start.
  wireGuardLoop(true);

  // Manifest erst jetzt pruefen: ein nicht erreichbarer HA-/VPN-Pfad erzeugt
  // nur eine serielle Meldung.
  if (otaManifestUrl[0]) {
    otaCheckManifest(true);
    lastOtaManifestCheckMs = millis();
  }


  DISPLAY_LOCK();
#ifdef double_buffer
  display.fillScreen(tetris.tetrisBLACK);
#else
  display.clearDisplay();
#endif
  // "Powered By"
  drawIntro(6, 12);
#ifdef double_buffer
  display.showBuffer();
#endif
  DISPLAY_UNLOCK();
  delay(2000);

  // Intro-Animation starten (laeuft im animationTask)
  DISPLAY_LOCK();
  // 100 % -> Faktor 1, 50 % -> 2, 33 % -> 3
  tetris.maxSlowFactor = (100 + minFallPct / 2) / minFallPct;
  tetris.setText("ihmSelbst");
  animationEnabled = true;
  DISPLAY_UNLOCK();

  while (!finishedAnimating)
  {
    delay(10); // waiting for intro to finish
  }
  delay(2000);
  DISPLAY_LOCK();
  finishedAnimating = false;
  displayIntro = false;
  tetris.scale = 2;
  DISPLAY_UNLOCK();
}

// Uebernimmt die aktuelle Uhrzeit in die Zifferblaetter.
// Nur aus dem loop()-Task und nur unter DISPLAY_LOCK aufrufen.
void setMatrixTime() {
  String timeString = "";
  String AmPmString = "";
  if (twelveHourFormat) {
    // "1:15" oder "11:15" (12h, ohne fuehrende 0), auf 5 Zeichen aufgefuellt.
    timeString = myTZ.dateTime("g:i");
    if (timeString.length() == 4) {
      timeString = " " + timeString;
    }

    AmPmString = myTZ.dateTime("A");
    if (lastDisplayedAmPm != AmPmString) {
      Serial.println(AmPmString);
      lastDisplayedAmPm = AmPmString;
      // Zweiter Buchstabe ist immer "M".
      tetris2.setText("M", forceRefresh);
      tetris3.setText(AmPmString.substring(0, 1), forceRefresh);
    }
  } else {
    // "01:15" oder "22:15" (24h mit fuehrender 0)
    timeString = myTZ.dateTime("H:i");
  }

  if (lastDisplayedTime != timeString) {
    Serial.println(timeString);
    lastDisplayedTime = timeString;
    tetris.setTime(timeString, forceRefresh);

    finishedAnimating = false;
    if (displayMode == MODE_MARIO) marioRequestTime(timeString);
    if (displayMode == MODE_INVADERS) arcadeRequestTime(timeString);
    if (displayMode == MODE_SPLITFLAP) flapRequestTime(timeString);
  }
}

// Liefert die aktuell gewuenschte Helligkeit inkl. weichem Uebergang.
uint8_t calcBrightness() {
  if (!nightEnabled || nightStart == nightEnd || timeStatus() != timeSet) {
    return displayBrightness;
  }
  float now = myTZ.hour() * 60 + myTZ.minute() + myTZ.second() / 60.0f;
  int startM = nightStart * 60;
  int nightLen = ((nightEnd - nightStart) + 24) % 24 * 60;
  float sinceStart = fmodf(now - startM + 1440.0f, 1440.0f);
  float factor = 0.0f; // 0 = Tag, 1 = Nacht
  float fade = (float)fadeMinutes;
  if (sinceStart < nightLen) {
    factor = (fade > 0) ? min(1.0f, sinceStart / fade) : 1.0f;
  } else {
    float sinceEnd = sinceStart - nightLen;
    float atEnd = (fade > 0) ? min(1.0f, nightLen / fade) : 1.0f;
    if (fade > 0 && sinceEnd < fade) factor = atEnd * (1.0f - sinceEnd / fade);
  }
  float b = displayBrightness + (nightBrightness - (float)displayBrightness) * factor;
  return (uint8_t)constrain((int)(b + 0.5f), 1, 255);
}

void loop() {
  events(); // ezTime: NTP-Nachsynchronisation und interne Events
  server.handleClient();
  ArduinoOTA.handle();

  // Remote geaenderte VPN-Daten ohne kompletten ESP-Neustart uebernehmen.
  if (wgRemoteReconfigureRequested) {
    wgRemoteReconfigureRequested = false;
#if TETRIS_HAS_WIREGUARD
    if (wg.is_initialized()) wg.end();
#endif
    wgStarted = false;
    wgRestartRequired = false;
    wgNeedsReinit = false;
    lastWgAttemptMs = 0;
    lastWgDnsCheckMs = 0;
    wgRetryDelayMs = 15000;
  }

  wireGuardLoop();

  if (WiFi.status() == WL_CONNECTED) mqttLoop();

  // Broker-/Login-/Basistopic-Aenderungen erst ausserhalb des MQTT-Callbacks
  // anwenden, damit die 256dpi-Library nicht waehrend onMessage umgebaut wird.
  if (mqttReconfigureRequested) {
    mqttReconfigureRequested = false;
    if (mqttClient.connected()) mqttClient.disconnect();
    mqttSetup();
    lastMqttAttemptMs = 0;
    mqttRetryDelayMs = 5000;
  }

  // MQTT ausschliesslich aus loop() benutzen; Audio-Task setzt nur Flags.

  if (otaInstallRequested && !otaBusy) {
    otaInstallRequested = false;
    // Vor Installation noch einmal Manifest holen, damit URL/Version/MD5 aktuell sind.
    if (otaManifestUrl[0]) otaCheckManifest(true);
    otaInstallFromUrl();
  }

  unsigned long now = millis();
  if (!otaBusy && otaManifestUrl[0] && WiFi.status() == WL_CONNECTED &&
      (now - lastOtaManifestCheckMs >= OTA_MANIFEST_INTERVAL_MS)) {
    lastOtaManifestCheckMs = now;
    otaCheckManifest(false);
  }

  // Andere Zone als Europe/Berlin konnte beim Start nicht geladen werden:
  // nach NTP-Sync sofort und danach alle 10 Minuten erneut versuchen.
  if (tzLookupPending && timeStatus() == timeSet && WiFi.status() == WL_CONNECTED &&
      (lastTzRetryMs == 0 || now - lastTzRetryMs >= TZ_RETRY_MS)) {
    lastTzRetryMs = now ? now : 1;
    if (applyTimezone(timezoneString)) {
      tzLookupPending = false;
      Serial.print("[TIME] Zeitzone geladen: ");
      Serial.println(timezoneString);
    }
  }

  if ((long)(now - oneSecondLoopDue) >= 0) {

    // Refresh-Rate alle 10s ausgeben (erwartet: mehrere hundert/s).
    static uint32_t lastCount = 0;
    static uint8_t reportCounter = 0;
    if (++reportCounter >= 10) {
      uint32_t countNow = displayRefreshCount;
      Serial.print("Refresh/s=");
      Serial.println((countNow - lastCount) / 10);
      lastCount = countNow;
      reportCounter = 0;
    }

    DISPLAY_LOCK();
    uint8_t wanted = calcBrightness();
    if (wanted != currentBrightness) {
      currentBrightness = wanted;
      display.setBrightness(currentBrightness);
    }
    DISPLAY_UNLOCK();

    // Zeigt "KEIN WLAN", wenn das WLAN spaeter wegfaellt.
    checkWifiStatus();

    // Hausgeraete-Ueberlagerung: nach Ablauf naechste aus der Warteschlange
    // anzeigen oder zurueck zur normalen Uhr.
    if (overlayMode != OVERLAY_NONE) {
      DISPLAY_LOCK();
      if ((long)(now - overlayUntilMs) >= 0) {
        if (overlayQueueCount) {
          OverlayRequest r = overlayQueue[0];
          for (uint8_t i = 1; i < overlayQueueCount; i++) overlayQueue[i - 1] = overlayQueue[i];
          overlayQueueCount--;
          if (r.mode == OVERLAY_SCROLL) {
            activateScrollOverlay(r.text, r.speedMs, r.repeats, r.colorIndex);
          } else {
            overlayMode = r.mode;
            overlayStartedMs = now;
            overlayUntilMs = now + r.durationMs;
            if (r.mode == OVERLAY_DOORBELL) doorbellCount = 1;
          }
        } else {
          overlayMode = OVERLAY_NONE;
          lastDisplayedTime = "";
          finishedAnimating = false;
        }
      }
      DISPLAY_UNLOCK();
    }

    if (!suppressAnimation) {
      DISPLAY_LOCK();
      setMatrixTime();      // aktualisiert nur bei geaenderter Uhrzeit
      DISPLAY_UNLOCK();
    }
    oneSecondLoopDue = now + 1000;
  }
}
