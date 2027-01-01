# TetrisClock 3.0.1 – Aufbau und Bedienung

[Projektübersicht](README.md) · [Firmware](TetrisClock.ino)

## 1. Hardware vorbereiten

Der Sketch ist für einen ESP32 mit einer 64 × 32 RGB-Matrix im 1/16-Scan ausgelegt. Prüfe vor dem Anschluss den Paneltyp, die Anschlussrichtung und die Versorgungsspannung laut Datenblatt. Die Matrix braucht eine eigene, passend dimensionierte Versorgung. Verbinde die Masse von Matrix und ESP32. Schalte die Versorgung vor Änderungen an der Verdrahtung ab.

| Signal | GPIO im Sketch |
| --- | --- |
| LAT | 22 |
| OE | 21 |
| A / B / C / D | 19 / 23 / 18 / 5 |
| E | 15 im Sketch definiert, Anschluss abhängig vom Panel |
| MOSI | 13 |
| CLK | SPI_BUS_CLK aus der verwendeten PxMatrix-Konfiguration |

Die Tabelle zeigt die Softwarebelegung. Für die Verbindungen der RGB-Datenleitungen ist zusätzlich der [PxMatrix-Schaltplan](https://github.com/2dom/PxMatrix) für das verwendete Panel erforderlich. Prüfe insbesondere den effektiven CLK-Pin auf Doppelbelegung. Für abweichende Panels müssen gegebenenfalls die Konstruktorparameter und display.begin angepasst werden.

## 2. Firmware installieren

1. Auf GitHub **Code → Download ZIP** wählen. Das Archiv entpacken und den Ordner mit der INO-Datei in **TetrisClock** umbenennen.
2. In der Arduino IDE über die Boardverwaltung **esp32 von Espressif Systems 2.0.17** installieren. Diese Version nennt der Sketch als Entwicklungsbasis.
3. Über die Bibliotheksverwaltung PxMatrix, Adafruit GFX, ezTime, WiFiManager von tzapu, MQTT von 256dpi und WireGuard-ESP32-Arduino 0.1.5 von ciniml installieren. Auch bei deaktiviertem VPN wird die WireGuard-Bibliothek zum Kompilieren benötigt.
4. TetrisClock.ino öffnen. TetrisMatrixDraw.cpp, TetrisMatrixDraw.h, TetrisLetters.h, ClockDrop.h und TetrisNumbers.h müssen daneben liegen. Die mitgelieferte Variante ordnet benachbarten Steinen unterschiedliche Farben zu.
5. Board und USB-Port wählen. Für spätere Funkupdates eine Partitionierung mit zwei ausreichend großen App-Partitionen verwenden. Erst **Überprüfen**, danach **Hochladen**. Für Startmeldungen den seriellen Monitor auf 115200 Baud stellen.

## 3. WLAN und Zeit einrichten

Beim ersten Start das WLAN **TetrisClock-Setup** auswählen. Im Einrichtungsportal das eigene WLAN auswählen und das Passwort eingeben. Das Portal hat ein Zeitlimit von drei Minuten. Bei Bedarf die Uhr neu starten und erneut verbinden.

Nach der Einrichtung im Heimnetz [tetrisuhr.local](http://tetrisuhr.local/) öffnen. Falls der Name nicht aufgelöst wird, die zugewiesene IP im Router nachsehen. Bei mehreren Uhren die jeweilige IP verwenden. Für Deutschland die Zeitzone Europe/Berlin auswählen und speichern. Die Uhr benötigt für die Zeitsynchronisation Zugriff auf Zeitserver.

## 4. Anzeige anpassen

Im Webmenü einen Modus auswählen und speichern. Zur Auswahl stehen **Tetris**, **Mario**, **Matrix-Regen**, **Space Invaders**, **Nixie**, **Split-Flap**, **Klassisch**, **LCD negativ**, **LCD positiv** und **Retro-Fallblock**. Für Tetris lassen sich die Mindestfallgeschwindigkeit und der vollständige Neuaufbau aller Ziffern pro Minute einstellen.

Unter **Anzeige** schaltet **Tetris mit dynamischem Fall und Reihenabbau** zwischen der bisherigen Animation (Standard) und einem mehrfarbigen Blockraster um. Derselbe Schalter ist über MQTT Discovery verfügbar. Retro-Fallblock verwendet diese neue Bewegung immer und zeichnet einfarbige, fugenlos aneinanderliegende 2×2-Pixel-Blöcke in der originalen 3×5-Blockschrift (je Ziffer 12×20 LEDs). Die Steine füllen störende Reihen auf, löschen sie und bauen die neue Ziffer von unten her auf. Bei mehreren Änderungen beschleunigt die Uhr. Der vollständige Neuaufbau startet bei jedem Minutenwechsel mit leeren Feldern.

**Klassisch** zeigt helle Segmente auf Schwarz. **LCD negativ** zeigt zusätzlich schwache inaktive Segmente. **LCD positiv** stellt dunkle Ziffern auf farbigem Grund dar. Für jede der vier neuen Ansichten im Webmenü eine der zehn Farben wählen und speichern. Im 12-Stunden-Format steht A oder P über dem Doppelpunkt.

| Einstellung | Bereich |
| --- | --- |
| Zeitformat | 12 oder 24 Stunden |
| Helligkeit am Tag | 10–255 |
| Start und Ende der Nachtabsenkung | jeweils 0–23 Uhr |
| Nachthelligkeit | 3–255 |
| Übergangszeit | 0–180 Minuten |

Für einen ersten Test eignen sich 22 Uhr bis 7 Uhr, Nachthelligkeit 12 und 15 Minuten Übergang. Bei 0 Minuten wechselt die Helligkeit direkt.

## 5. Ereignisse testen

Die Testknöpfe im Webmenü starten die Animationen auch ohne Home Assistant. Eine externe Automation muss der Uhr später melden, dass ein Gerät fertig ist oder jemand klingelt.

| Ereignis | Dauer | Standard | Ereignisname |
| --- | --- | --- | --- |
| Waschmaschine | 1–300 s | 15 s | washer |
| Trockner | 1–300 s | 15 s | dryer |
| Spülmaschine | 1–300 s | 15 s | dishwasher |
| Klingel | 1–120 s | 8 s | doorbell |

Wiederholtes Klingeln während der Animation erhöht die Zahl der Glocken auf bis zu vier. Nach der Einblendung erscheint wieder die Uhrzeit.

Beispiel für einen lokalen Test über HTTP, bei Bedarf den Hostnamen durch die IP ersetzen.

```sh
curl -X POST -d 'type=doorbell' http://tetrisuhr.local/api/event
```

## 6. Home Assistant und MQTT

1. Einen MQTT-Broker einrichten und Home Assistant mit diesem Broker verbinden.
2. Im Webmenü der Uhr MQTT aktivieren, Broker-Adresse, Port und Zugangsdaten eintragen. Discovery aktivieren und speichern.
3. Das tatsächliche Basistopic der Uhr ablesen. Der Standard enthält eine Gerätekennung. Jede Uhr benötigt ein eigenes Basistopic.
4. In Home Assistant unter **Einstellungen → Geräte & Dienste → MQTT** nach der Uhr suchen. Bei Bedarf in der Weboberfläche der Uhr Discovery erneut senden.
5. Zuerst eine Geräteanimation testen. Danach in Home Assistant eine Automation mit dem gewünschten Auslöser erstellen, etwa dem Fertig-Signal der Waschmaschine.

### Beispiel für eine Laufschrift

In Home Assistant unter **Entwicklerwerkzeuge → Aktionen** in die YAML-Ansicht wechseln. BASIS durch das vollständige Basistopic ohne abschließenden Schrägstrich ersetzen.

```yaml
action: mqtt.publish
data:
  topic: "BASIS/scroll/text/set"
  payload: "Das Essen ist fertig!"
  retain: false
```

Eine neue Nachricht startet sofort. Deshalb Farbe, Geschwindigkeit und Wiederholungen zuerst setzen. Der Textpuffer fasst 160 Byte. Umlaute können mehrere Byte belegen. Die Uhr speichert den letzten Text und veröffentlicht ihn als MQTT-Zustand. Keine vertraulichen Nachrichten verwenden.

### MQTT-Referenz

Die folgenden Pfade jeweils an das Basistopic mit einem Schrägstrich anhängen. Ereignisse ohne Retain senden, damit sie nach einem Neustart nicht erneut ausgelöst werden.

| Pfad | Beispiel oder Werte |
| --- | --- |
| mode/set | Tetris, Mario, Matrix-Regen, Space Invaders, Nixie, Split-Flap, Klassisch, LCD negativ, LCD positiv, Retro-Fallblock |
| dyn_fall/set | ON oder OFF für dynamischen Fall im Modus Tetris |
| brightness/set | 10–255 |
| h12/set, force_refresh/set, night/set | ON oder OFF |
| night/start/set, night/end/set | 0–23 |
| night/brightness/set | 3–255 |
| night/fade/set | 0–180 Minuten |
| scroll/color/set | Weiss, Rot, Gruen, Blau, Gelb, Cyan, Magenta |
| scroll/speed/set | 20–250 ms pro Pixel, kleinere Werte sind schneller |
| scroll/repeats/set | 1–5 |
| scroll/text/set | Text setzen und direkt anzeigen |
| scroll/show, scroll/cancel | PRESS zum Wiederholen bzw. Abbrechen |
| washer/set, dryer/set, dishwasher/set, doorbell/set | PRESS zum Auslösen |

## 7. Fernzugriff und Updates

Die Weboberfläche und die Updatefunktionen sind für ein vertrauenswürdiges Netz vorgesehen. Keine Portfreigabe zur Uhr einrichten. MQTT-Zugriff über eigene Broker-Berechtigungen begrenzen.

**WireGuard** ist optional. Unter **/vpn** die eigene Tunnel-IP, den privaten Schlüssel der Uhr, den öffentlichen Schlüssel der Gegenstelle und deren Endpunkt samt Port eintragen. Die Gegenstelle muss für die Uhr eingerichtet sein. Split-Tunnel leitet das ausgewählte Netz über VPN, Full-Tunnel den gesamten Verkehr. Im Automatikmodus entscheidet die Firmware anhand der Zieladresse. Vor dem Test die Zeitsynchronisation abwarten. Schlüssel niemals in öffentliche Dateien eintragen.

**Firmware aktualisieren** über **/update**. Für das manuelle Update in der Arduino IDE die kompilierte Binärdatei exportieren und die passende Anwendungsdatei hochladen. Für ein Update vom eigenen Server die Manifest-URL eintragen, das Manifest prüfen und die Installation starten. Während des Schreibens die Stromversorgung aufrechterhalten. Anschließend die angezeigte Version prüfen.

## 8. Fehlersuche

| Symptom | Erste Prüfung |
| --- | --- |
| Uhr im Browser nicht erreichbar | IP-Adresse im Router prüfen, bei mehreren Uhren die IP direkt verwenden. |
| Uhrzeit falsch | WLAN, DNS, NTP und Zeitzone kontrollieren. |
| Panel dunkel oder verschobene Zeilen | Versorgung, gemeinsame Masse, Eingangsseite, Scanrate und Pinbelegung prüfen. |
| Kompilierung scheitert | Core-Version, WireGuard-Version, MQTT-Bibliothek von 256dpi und die fünf lokalen Dateien prüfen. |
| Keine MQTT-Entitäten | Broker, Berechtigungen und eindeutiges Basistopic prüfen, dann Discovery erneut senden. |
| Laufschrift erscheint doppelt | Nach scroll/text/set kein zusätzliches scroll/show senden. |
| WLAN gewechselt | Falls noch erreichbar, WLAN-Zugangsdaten über das Webmenü zurücksetzen und das Setup wiederholen. |

Diese Anleitung beschreibt die Konfiguration des veröffentlichten Quellcodes. Eine geprüfte Stückliste oder ein vollständiger Verdrahtungsplan für ein bestimmtes Panel liegt nicht bei.

### Retro-Fallblock (3.0.1)

Die Vorlage ist die von Kai Tholen im Home-Assistant-Forum vorgestellte Wanduhr (bereitgestellte YAML `wanduhr-alle-designs8.yaml`). Die Optik entspricht der auf 64 × 32 Pixel halbierten Vorlagengeometrie: 3 × 5 Blockziffern (12 × 20 LEDs), zusammenhängende helle Flächen, ein ruhiger 4 × 4 Pixel großer Doppelpunkt und seitliche, kollisionsgeprüfte Fallwege. Sieben Tetromino-Typen und kleinere Füllformen werden über die einzelnen Bahnen gesteuert. Die 4 × 4 Pixel großen Zellen der 128 × 64-Vorlage werden auf 2 × 2 reduziert; dadurch entfällt die dunklere Innenfläche. Große Minutenwechsel werden beschleunigt.
