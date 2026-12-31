# TetrisClock 2.9.3

ESP32-Uhr für eine 64 × 32 LED-Matrix mit sechs Ansichten – Tetris, Mario, Matrix-Regen, Space Invaders, Nixie und Split-Flap.

Die Uhr synchronisiert die Zeit über das Internet. Über die Weboberfläche lassen sich unter anderem Helligkeit, Nachtabsenkung und Animationen einstellen. Optional unterstützt sie Home Assistant über MQTT Discovery, Lauftexte, Hausgeräte- und Klingelanimationen, WireGuard und Firmware-Updates über WLAN.

## Einrichtung

1. Über **Code → Download ZIP** das Projekt herunterladen, entpacken, den entpackten Ordner in **TetrisClock** umbenennen und TetrisClock.ino in der Arduino IDE öffnen. Die vier lokalen Bibliotheksdateien im selben Ordner belassen.
2. ESP32-Boardunterstützung (Arduino Core 2.0.17) sowie PxMatrix, Adafruit GFX, ezTime, WiFiManager, MQTT (256dpi) und WireGuard-ESP32-Arduino 0.1.5 (ciniml) installieren.
3. Vor dem Flashen die Pinbelegung im Sketch mit dem eigenen Aufbau vergleichen. Die Konfiguration verwendet 1/16-Scan, LAT 22, OE 21, A–E 19/23/18/5/15 und MOSI 13.
4. Beim ersten Start mit dem WLAN TetrisClock-Setup verbinden und das eigene WLAN konfigurieren. Anschließend die Uhr über ihre IP-Adresse oder http://tetrisuhr.local aufrufen.

Die Verwaltungsoberfläche nur in einem vertrauenswürdigen Netzwerk verwenden. Für Fernzugriffe ist ein VPN vorgesehen.

## Quellen und Lizenzhinweise

Der Sketch baut auf der Tetris-Uhr von Brian Lough auf. Die lokalen TetrisMatrixDraw-Dateien basieren auf [TetrisAnimation von Tobias Blum](https://github.com/toblum/TetrisAnimation) (LGPL 2.1 oder später, siehe COPYING.LESSER). Die Hinweise zu den Grafiken von Jonathas Barbosa und der MIT-Lizenz stehen im Sketch. Die ursprünglichen Autorenhinweise sind in den Dateien enthalten.

## Bedienungsanleitung

Die [Dokumentation](ANLEITUNG.md) beschreibt den Aufbau, die Ersteinrichtung, die Bedienung und die Fehlersuche. Sie enthält eine MQTT-Referenz und ein kopierbares Beispiel für Home Assistant.
