# FPV Servo Rig & Robotic Eye

**Pan-Tilt for 2× SG90, ESP32-S3**

Schwenk-Neige-Rig ohne Stützen: Handy als Headtracker oder Roboterauge, das dich ansieht.
Support-free pan-tilt rig: use your phone as a head tracker, or turn it into a robotic eye that looks at you.

🖨️ **[MakerWorld: FPV Servo Rig & Robotic Eye](https://makerworld.com/de/models/3950522-fpv-servo-rig-robotic-eye#profileId-4601280)**

**[🇩🇪 Deutsch](#-deutsch)** · **[🇬🇧 English](#-english)**

---

## 🇩🇪 Deutsch

Ein kleines Schwenk-Neige-Rig für zwei SG90-Servos, das ganz ohne Stützen druckt. Es gibt zwei Programme dafür:

- **FPV Servo Rig:** Dein Handy ist der Headtracker. Drehst du es, schaut das Rig in dieselbe Richtung, zum Beispiel in einem RC-Auto.
- **Robotic Eye:** Ein Roboterauge mit Kamera. Kommst du nah heran und schaust es an, folgt es dir, bis du wegschaust.

Beide laufen auf einem einzigen ESP32-S3. Er macht ein eigenes WLAN auf und zeigt die App als Webseite, auf Deutsch oder Englisch. Du brauchst weder Internet noch eine App aus dem Store.

### Druckteile

| Teil | Wände | Füllung | Dateien |
| --- | --- | --- | --- |
| 01 Sockel | 3 | 20 % | [STL](stl/01_Base_Sockel.stl) · [STEP](step/01_Base_Sockel.step) |
| 02 Drehteller mit Gabel | 5 | 100 % | [STL](stl/02_Turntable_Drehteller.stl) · [STEP](step/02_Turntable_Drehteller.step) |
| 03 Adapterplatte | 4 | 40 % | [STL](stl/03_Adapter_Plate_Adapterplatte.stl) · [STEP](step/03_Adapter_Plate_Adapterplatte.step) |
| 04 ESP32-Halter (optional) | 4 | 40 % | [STL](stl/04_ESP32_Holder_Halter.stl) · [STEP](step/04_ESP32_Holder_Halter.step) |

PETG, 0,4-mm-Düse, Stützen bei allen Teilen **aus**. Alle Teile liegen schon richtig auf dem Druckbett.

**Zum ESP32-Halter:** Er passt nur für Boards mit etwa 63 × 28 mm und zwei 3-mm-Löchern im Abstand von 25 mm, zum Beispiel das GOOUUU ESP32-S3-CAM. Boards ohne Schraublöcher passen nicht hinein.

### Du brauchst

- 2 Servos SG90 mit Hörnern und den kleinen Schrauben aus dem Beutel
- 1 ESP32-S3-CAM mit OV5640 (OV2640 geht auch) und 8 MB PSRAM (N16R8). Für den reinen Headtracker geht auch ein ESP32-S3 ohne Kamera
- 5 V mit mindestens 2 A, zum Beispiel ein BEC oder Netzteil
- 1 Schraube M3 × 10 mit Stoppmutter für die Drehachse der Platte
- 2 Schrauben M2 × 8 mit Muttern für das Kreuzhorn (empfohlen)
- 4 Schrauben M3 mit Stoppmuttern, wenn du den Sockel festschraubst
- Für den ESP32-Halter: 2× M3 × 10 mit Stoppmuttern und 2× M2 × 8

**Miss deine Servos vor dem Druck.** Nachbauten sind verschieden groß. Das Rig passt für ein Gehäuse von etwa 23,0 × 12,0 mm und ein Kreuzhorn mit 36 und 19 mm langen Armen.

### Anschluss

| Kabel | Wohin |
| --- | --- |
| Servos rot | 5 V |
| Servos braun | GND |
| Unteres Servo orange (Schwenken) | GPIO 21 |
| Oberes Servo orange (Neigen) | GPIO 47 |
| ESP32 5V und GND | dieselben 5 V und GND |

> [!WARNING]
> Nur 5 V verwenden und vorher nachmessen. USB und die externe Stromversorgung nie gleichzeitig anschließen. Die Servos direkt mit 5 V versorgen, nicht über einen Pin am ESP32.

### Software aufspielen

1. In der Arduino IDE im Boardverwalter „esp32“ von Espressif installieren, Version 3.3.x.
2. Dieses Repo über **Code → Download ZIP** herunterladen und entpacken. Dann [`FPV_Servo_Rig/FPV_Servo_Rig.ino`](FPV_Servo_Rig/FPV_Servo_Rig.ino) oder [`Robotic_Eye/Robotic_Eye.ino`](Robotic_Eye/Robotic_Eye.ino) öffnen. Bei Robotic Eye müssen alle Dateien im Ordner zusammenbleiben.
3. Oben im Sketch ein eigenes WLAN-Passwort eintragen, mindestens 8 Zeichen.
4. Unter „Werkzeuge“ einstellen: Board **ESP32S3 Dev Module**, USB CDC On Boot **Disabled**, Partition Scheme **Huge APP**, PSRAM **OPI PSRAM** (für Robotic Eye nötig).
5. Hochladen. Bei „Wrong boot mode“: BOOT gedrückt halten, kurz RST drücken, hochladen und BOOT erst loslassen, wenn das Schreiben beginnt. Danach einmal RST drücken.

### Zusammenbauen

1. **Servos auf 90° stellen:** Beide Servos ohne Hörner anschließen und einschalten. Beim ersten Start fahren sie in die Mitte und bleiben dort. Strom aus und die Wellen nicht mehr drehen.
2. **Unteres Servo:** Den Stecker durch den Kabeltunnel im Sockel führen, das Servo einschieben und festschrauben.
3. **Kreuzhorn:** In jedem langen Arm das 4. Loch von der Mitte auf 2 mm aufbohren. Das Horn in den Drehteller legen und mit M2 × 8 verschrauben.
4. **Drehteller:** So auf die Welle stecken, dass die Gabel gerade nach vorne schaut. Die kleine Hornschraube von oben eindrehen.
5. **Adapterplatte:** Das einarmige Horn und die M3-Mutter einlegen, die Platte in die Gabel hängen. Das obere Servo von außen einstecken und anschrauben, auf der anderen Seite die M3 × 10 eindrehen.
6. **Von Hand prüfen:** Alles langsam durchdrehen. Kein Kabel darf spannen.

### App öffnen

1. Das Handy mit dem WLAN **FPV-Servo-Rig** oder **Robotic-Eye** verbinden. Mobile Daten bei Bedarf kurz ausschalten.
2. `https://192.168.4.1` öffnen, mit dem **s** in https.
3. Die Zertifikatswarnung bestätigen. Sie ist hier normal, denn jeder ESP32 erstellt sein eigenes Zertifikat.
4. Oben die Sprache wählen und auf **Starten** tippen.

Bewegt sich etwas falsch herum, kehrst du die Achse in der App um. Bei Robotic Eye drehst du dort auch das Kamerabild und stellst die Mitte fein ein.

### Gut zu wissen

- Getestet mit einem iPhone und Safari. Android ist nicht getestet.
- Robotic Eye braucht halbwegs gutes Licht. Es speichert keine Bilder und erkennt nicht, wer jemand ist.
- In Robotic Eye steckt der Headtracker mit drin: „Mit Handy steuern“.
- Die Gesichtserkennung nutzt [„pico“ von Nenad Markuš](https://github.com/nenadmarkus/pico) (MIT-Lizenz). Der Lizenztext liegt in [`gesicht_daten.h`](Robotic_Eye/gesicht_daten.h).
- Konstruktion und Software sind mit Hilfe von KI (Claude) entstanden, gedruckt und getestet habe ich sie selbst.

---

## 🇬🇧 English

A small pan-tilt rig for two SG90 servos that prints without any supports. There are two programs for it:

- **FPV Servo Rig:** Your phone is the head tracker. Turn it and the rig looks the same way, for example in an RC car.
- **Robotic Eye:** A robot eye with a camera. Come close and look at it, and it follows you until you look away.

Both run on a single ESP32-S3. It opens its own Wi-Fi and serves the app as a web page, in German or English. You need neither internet access nor an app from a store.

### Printed parts

| Part | Walls | Infill | Files |
| --- | --- | --- | --- |
| 01 Base | 3 | 20% | [STL](stl/01_Base_Sockel.stl) · [STEP](step/01_Base_Sockel.step) |
| 02 Turntable with fork | 5 | 100% | [STL](stl/02_Turntable_Drehteller.stl) · [STEP](step/02_Turntable_Drehteller.step) |
| 03 Adapter plate | 4 | 40% | [STL](stl/03_Adapter_Plate_Adapterplatte.stl) · [STEP](step/03_Adapter_Plate_Adapterplatte.step) |
| 04 ESP32 holder (optional) | 4 | 40% | [STL](stl/04_ESP32_Holder_Halter.stl) · [STEP](step/04_ESP32_Holder_Halter.step) |

PETG, 0.4 mm nozzle, supports **off** for every part. All parts are already oriented for printing.

**About the ESP32 holder:** It only fits boards of about 63 × 28 mm with two 3 mm holes spaced 25 mm apart, such as the GOOUUU ESP32-S3-CAM. Boards without mounting holes do not fit.

### What you need

- 2 SG90 servos with their horns and the small screws from the bag
- 1 ESP32-S3-CAM with OV5640 (OV2640 works too) and 8 MB PSRAM (N16R8). For the head tracker alone, an ESP32-S3 without a camera is enough
- 5 V, at least 2 A, for example from a BEC or a power supply
- 1 M3 × 10 screw with lock nut for the plate's pivot
- 2 M2 × 8 screws with nuts for the cross horn (recommended)
- 4 M3 screws with lock nuts if you bolt the base down
- For the ESP32 holder: 2× M3 × 10 with lock nuts and 2× M2 × 8

**Measure your servos before printing.** Clones vary in size. The rig fits a servo body of about 23.0 × 12.0 mm and a cross horn with 36 and 19 mm arms, measured tip to tip.

### Wiring

| Wire | Connect to |
| --- | --- |
| Servos red | 5 V |
| Servos brown | GND |
| Bottom servo orange (pan) | GPIO 21 |
| Top servo orange (tilt) | GPIO 47 |
| ESP32 5V and GND | the same 5 V and GND |

> [!WARNING]
> Use 5 V only and measure it first. Never connect USB and the external supply at the same time. Power the servos directly from the 5 V supply, not through a pin on the ESP32.

### Uploading the software

1. In the Arduino IDE, install "esp32" by Espressif in the Boards Manager, version 3.3.x.
2. Download this repo via **Code → Download ZIP** and unzip it. Then open [`FPV_Servo_Rig/FPV_Servo_Rig.ino`](FPV_Servo_Rig/FPV_Servo_Rig.ino) or [`Robotic_Eye/Robotic_Eye.ino`](Robotic_Eye/Robotic_Eye.ino). For Robotic Eye, keep all files in the folder together.
3. Set your own Wi-Fi password at the top of the sketch, at least 8 characters.
4. Under "Tools", select: Board **ESP32S3 Dev Module**, USB CDC On Boot **Disabled**, Partition Scheme **Huge APP**, PSRAM **OPI PSRAM** (required for Robotic Eye).
5. Upload. If you see "Wrong boot mode": hold BOOT, briefly press RST, start the upload and release BOOT once writing begins. Then press RST once.

### Assembly

1. **Center the servos at 90°:** Connect both servos without horns and switch on. On first start they move to the center and stay there. Switch off and do not turn the shafts anymore.
2. **Bottom servo:** Feed the plug through the cable tunnel in the base, slide the servo in and screw it down.
3. **Cross horn:** Drill out the 4th hole from the center to 2 mm in each long arm. Place the horn in the turntable and fasten it with M2 × 8 screws.
4. **Turntable:** Push it onto the shaft so the fork faces straight ahead. Drive in the small horn screw from above.
5. **Adapter plate:** Insert the single-arm horn and the M3 nut, then hang the plate in the fork. Insert the top servo from outside and screw it on, then drive in the M3 × 10 on the other side.
6. **Check by hand:** Slowly move everything through its range. No cable may pull tight.

### Opening the app

1. Connect your phone to the Wi-Fi **FPV-Servo-Rig** or **Robotic-Eye**. Turn off mobile data for a moment if needed.
2. Open `https://192.168.4.1`, with the **s** in https.
3. Accept the certificate warning. It is expected here, because every ESP32 creates its own certificate.
4. Choose the language at the top and tap **Start**.

If something moves the wrong way, reverse that axis in the app. In Robotic Eye you can also rotate the camera image and fine-tune the center there.

### Good to know

- Tested with an iPhone and Safari. Android has not been tested.
- Robotic Eye needs reasonably good light. It stores no images and does not recognize who someone is.
- Robotic Eye includes the head tracker as well: "Steer with phone".
- Face detection uses ["pico" by Nenad Markuš](https://github.com/nenadmarkus/pico) (MIT License). The license text is in [`gesicht_daten.h`](Robotic_Eye/gesicht_daten.h).
- The design and software were created with the help of AI (Claude). I printed and tested them myself.
