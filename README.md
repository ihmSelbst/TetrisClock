# TetrisClock 3.0.1

ESP32-Uhr für eine 64 × 32 LED-Matrix mit zehn Ansichten – Tetris, Mario, Matrix-Regen, Space Invaders, Nixie, Split-Flap, Klassisch, LCD negativ, LCD positiv und Retro-Fallblock.

Unter **Anzeige** lässt sich für Tetris der dynamische Fall mit Reihenabbau einschalten. Die bisherige Animation bleibt voreingestellt. Für die vier neuen Ansichten lässt sich jeweils eine eigene Farbe speichern.

Die Uhr synchronisiert die Zeit über das Internet. Über die Weboberfläche lassen sich unter anderem Helligkeit, Nachtabsenkung und Animationen einstellen. Optional unterstützt sie Home Assistant über MQTT Discovery, Lauftexte, Hausgeräte- und Klingelanimationen, WireGuard und Firmware-Updates über WLAN.

## Benötigte Hardware

Der Sketch ist für einen **ESP32 und eine RGB-Matrix mit 64 × 32 LEDs und 1/16-Scan** eingerichtet. Die folgende Einkaufsliste ist ein Beispiel für den Nachbau. Die genauen Modellnummern des Originals sind nicht dokumentiert. Die Kombination wurde nicht zusammen getestet.

| Menge | Bauteil | Richtpreis |
| --- | --- | ---: |
| 1 | [ESP32 NodeMCU, NMCU-ESP32](https://www.berrybase.de/esp32-nodemcu-development-board) mit USB-Anschluss | 6,80 € |
| 1 | [Waveshare 20117, RGB-Matrix-P3-64x32](https://www.welectron.com/Waveshare-20117-RGB-Matrix-P3-64x32), HUB75, 3 mm Pixelabstand, 192 × 96 mm, 1/16-Scan | 26,90 € |
| 1 | [Mean Well GST40A05-P1J](https://www.berrybase.de/meanwell-schaltnetzteil-5v-dc-5-0a-mit-hohlstecker-5-5x2-1mm), 5 V DC / 5 A, Hohlstecker 5,5 × 2,1 mm | 15,90 € |
| 1 Satz | Kurze Buchse-Buchse-Jumper für neun Signale, Masse und fünf Datenbrücken | ca. 3–5 € |
| 1 Satz | Passendes Netzkabel, VH4-Panelstromkabel, belastbarer DC-Adapter und USB-Datenkabel, soweit nicht vorhanden oder mitgeliefert | ca. 7–15 € |

**Gesamt rund 60–70 €** ohne Versand und Gehäuse. Die drei Hauptteile kosten zusammen 49,60 €. Vor der Bestellung Lieferumfang und Steckertypen prüfen. Je nach Eingangspegel des Panels kann zusätzlich ein 3,3-V-auf-5-V-Pegelwandler nötig sein.

### Stromversorgung

Das Beispielpanel ist mit 5 V / 2,5 A angegeben. Das 5-A-Netzteil bietet Reserve. Das Panel über den separaten VH4-Stromanschluss versorgen, den ESP32 über USB. Die Masse beider Geräte verbinden. Für den Panelstrom ausreichend belastbare Leitungen und Steckverbinder verwenden. Den Strom für das Panel weder über den ESP32 noch über dünne Signaljumper führen. Vor dem Einschalten Polung und Spannung prüfen.

### Verdrahtung für Firmware 3.0.1

Im ausgeschalteten Zustand verkabeln. Die folgenden Tabellen gelten für ein HUB75-Panel mit **R1 links oben am Eingang** und der üblichen ESP32-Konfiguration von [PxMatrix](https://github.com/2dom/PxMatrix#readme). Maßgeblich ist die Beschriftung der Platine.

| ESP32 | Panel-Eingang (IN) |
| --- | --- |
| GPIO 13 (MOSI) | R1 |
| GPIO 14 (CLK) | CLK |
| GPIO 22 | LAT / STB |
| GPIO 21 | OE |
| GPIO 19 | A |
| GPIO 23 | B |
| GPIO 18 | C |
| GPIO 5 | D |
| GND | GND |

**Wichtig für diesen Sketch** – OE liegt auf GPIO 21. Für CLK verwendet der Sketch `SPI_BUS_CLK` aus [PxMatrix.h](https://github.com/2dom/PxMatrix/blob/master/PxMatrix.h). Bei einer angepassten Bibliothek den Wert prüfen. GPIO 15 ist als E definiert und bleibt beim hier beschriebenen 1/16-Panel mit A bis D frei.

### Fünf Brücken am selben Panel

PxMatrix schickt die Farbdaten nacheinander über eine Leitung. Dafür jeweils einen Ausgang des Panels mit dem nächsten Eingang verbinden. Ein durchgehend aufgelegtes Flachbandkabel ersetzt diese Brücken nicht.

| Ausgang (OUT) | Eingang (IN) |
| --- | --- |
| R1 | R2 |
| R2 | G1 |
| G1 | G2 |
| G2 | B1 |
| B1 | B2 |

Falls die Anschlüsse mit R0 statt R1 beginnen, die [alternative Belegung von PxMatrix](https://github.com/2dom/PxMatrix#readme) verwenden. Bei abweichenden Treiberchips vor dem Kauf die Unterstützung durch PxMatrix prüfen.

## Einrichtung

1. Über **Code → Download ZIP** das Projekt herunterladen, entpacken, den entpackten Ordner in **TetrisClock** umbenennen und TetrisClock.ino in der Arduino IDE öffnen. Die fünf lokalen Quelldateien einschließlich ClockDrop.h im selben Ordner belassen.
2. ESP32-Boardunterstützung (Arduino Core 2.0.17) sowie PxMatrix, Adafruit GFX, ezTime, WiFiManager, MQTT (256dpi) und WireGuard-ESP32-Arduino 0.1.5 (ciniml) installieren.
3. Vor dem Flashen die Pinbelegung im Sketch mit dem eigenen Aufbau vergleichen. Die Konfiguration verwendet 1/16-Scan, LAT 22, OE 21, A–E 19/23/18/5/15 und MOSI 13.
4. Beim ersten Start mit dem WLAN TetrisClock-Setup verbinden und das eigene WLAN konfigurieren. Anschließend die Uhr über ihre IP-Adresse oder http://tetrisuhr.local aufrufen.

Die Verwaltungsoberfläche nur in einem vertrauenswürdigen Netzwerk verwenden. Für Fernzugriffe ist ein VPN vorgesehen.

## Quellen und Lizenzhinweise

Der Sketch baut auf der Tetris-Uhr von Brian Lough auf. Die lokalen TetrisMatrixDraw-Dateien basieren auf [TetrisAnimation von Tobias Blum](https://github.com/toblum/TetrisAnimation) (LGPL 2.1 oder später, siehe COPYING.LESSER). Die Hinweise zu den Grafiken von Jonathas Barbosa und der MIT-Lizenz stehen im Sketch. Die ursprünglichen Autorenhinweise sind in den Dateien enthalten.

## Bedienungsanleitung

Die [Dokumentation](ANLEITUNG.md) beschreibt den Aufbau, die Ersteinrichtung, die Bedienung und die Fehlersuche. Sie enthält eine MQTT-Referenz und ein kopierbares Beispiel für Home Assistant.

### Retro-Fallblock (3.0.1)

Die Vorlage ist die von Kai Tholen im Home-Assistant-Forum vorgestellte Wanduhr (bereitgestellte YAML `wanduhr-alle-designs8.yaml`). Die Optik entspricht der auf 64 × 32 Pixel halbierten Vorlagengeometrie: 3 × 5 Blockziffern (12 × 20 LEDs), zusammenhängende helle Flächen, ein ruhiger 4 × 4 Pixel großer Doppelpunkt und seitliche, kollisionsgeprüfte Fallwege. Sieben Tetromino-Typen und kleinere Füllformen werden über die einzelnen Bahnen gesteuert. Die 4 × 4 Pixel großen Zellen der 128 × 64-Vorlage werden auf 2 × 2 reduziert; dadurch entfällt die dunklere Innenfläche. Große Minutenwechsel werden beschleunigt.
