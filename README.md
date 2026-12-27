# Smart Multipurpose Delivery Box

**KP44302 Internet of Things · Group Assignment**  
Faculty of Computing and Informatics · Universiti Malaysia Sabah  
Semester 1, Session 2026/2027

Our team built an ESP32 delivery box for households that receive both parcels and meals. Separate compartments keep heavy parcels away from food and help protect packages from spills. Through Telegram, the owner can release either lock, receive food delivery and collection alerts, and check how much space remains in the parcel compartment.

[View the Arduino sketch](Smart_Multipurpose_Delivery_Box/Smart_Multipurpose_Delivery_Box.ino)

## Group members

| Name | Matric number |
| --- | --- |
| Joyce Grace George | BI23110351 |
| Cody Ryan James | BI23110354 |
| Christherressa Eduward | BI23110336 |
| Mohammad Qalzeem Bin M.Kamal | BI23110157 |

## Project objectives

1. Design two compartments, one for food and drinks and the other for parcels of various sizes, including larger items.
2. Support parcel deposits with an electronically controlled door lock.
3. Restrict parcel retrieval by verifying the owner’s Telegram chat ID before releasing the parcel lock remotely.
4. Build and test a working prototype for residential deliveries.

## How the system works

### 1. Start-up and access control

At start-up, the ESP32 sets both relays to the locked state and zeroes the empty weighing platform if the HX711 is ready. It connects to Wi-Fi and sends the control menu to the configured Telegram chat. The ESP32 checks the chat ID of each incoming command. A mismatch triggers five beeps and a rejection message, and both locks remain unchanged.

### 2. Delivery and collection

Couriers place deliveries into the appropriate compartment through the anti-theft side deposit doors. The shape of each door is designed to restrict access to items already stored inside. This allows deliveries to be made without requiring the homeowner to be present or remotely unlock the box. For collection, the authorised homeowner sends /open_food or /open_parcel through Telegram. The ESP32 activates the corresponding relay for approximately 2.6 seconds, temporarily releasing the selected front retrieval door.

### 3. Automatic food alerts

While connected to Wi-Fi, the ESP32 schedules a weight check every two seconds. The HX711 converts the signal from the load cell beneath the circular platform into a digital reading.

| Event | Trigger | Response |
| --- | --- | --- |
| Food arrives | Weight increases by **more than 150 g** above the stored reading. | The LCD shows “Food Arrived!”, the buzzer sounds twice and Telegram reports the weight. |
| Food is collected | Weight falls **below 50 g** after a recorded delivery. | The LCD shows “Food Box Empty”, the buzzer sounds once and Telegram reports that the compartment is empty. |

### 4. Parcel clearance on request

When the owner sends `/status`, the side-mounted HC-SR04 measures the distance to the nearest surface in its path. The ESP32 uses that distance to estimate the space available.

| Measured clearance | Telegram response |
| --- | --- |
| 15 cm or less | Full |
| More than 15 cm and up to 35 cm | Space Available |
| More than 35 cm | Empty |
| No echo within 30 ms | Sensor Error |

For example, a reading of **24 cm** returns **Space Available**. The current sketch sends parcel information on request. It does not send automatic parcel arrival alerts or include food weight in the status reply.

## Telegram commands

| Command | Action |
| --- | --- |
| `/start` or `/menu` | Show the control menu. |
| `/open_food` | Release the food compartment latch. |
| `/open_parcel` | Release the parcel compartment latch. |
| `/status` | Request parcel clearance and its classification. |

## Components used

| Component | Purpose | Connection or setting |
| --- | --- | --- |
| ESP32 development board and expansion board | Read the sensors, control the locks and communicate with Telegram. | Wi-Fi |
| Load cell and HX711 amplifier | Measure changes in food weight. | DT on GPIO 32, SCK on GPIO 33 |
| HC-SR04 ultrasonic sensor | Measure parcel clearance. | TRIG on GPIO 25, ECHO on GPIO 27 |
| Two-channel relay module | Switch each lock independently. | Food on GPIO 14, parcel on GPIO 26 |
| Two solenoid locks | Release the selected compartment door. | One lock per relay channel |
| 20 × 4 I²C LCD | Display start-up, access and delivery messages. | I²C address `0x27` |
| Buzzer | Signal access, deliveries, collection and rejected commands. | GPIO 15 |
| Breadboard and jumper wires | Connect the controller and modules. | ESP32 expansion board |
| Cardboard enclosure, two hinged doors and circular platform | Separate deliveries and support food items during weighing. | Load cell beneath the platform |
| Plug-in power supply | Power the prototype from a wall socket. | Supply ratings and concealed connections are unverified. |

The GPIO assignments come from the sketch. Check the physical wiring, supply ratings and relay polarity before powering the hardware.

## Running the prototype

1. Install the **ESP32 board package by Espressif Systems** in Arduino IDE. Select the board and serial port that match your ESP32.
2. Install **UniversalTelegramBot**, **ArduinoJson**, **HX711 Arduino Library** and a **LiquidCrystal_I2C** library that supports `lcd.init()`.
3. Open [Smart_Multipurpose_Delivery_Box.ino](Smart_Multipurpose_Delivery_Box/Smart_Multipurpose_Delivery_Box.ino) in a private working copy. Keep the sketch in its matching folder.
4. Replace the placeholders for `ssid`, `password`, `BOT_TOKEN` and `CHAT_ID` locally. Keep the quotation marks. Never commit the configured copy or publish screenshots of these values.
5. Set `calibrationFactor` for your load cell. Upload the sketch and keep the platform empty while the scale resets to zero.
6. Send `/menu` from the authorised chat. Test each latch separately, then use a known weight and a measured distance to check the sensor responses.

## Prototype limitations

This cardboard prototype is intended for supervised indoor demonstrations. It does not provide weather protection or temperature control. The sketch also accepts local serial commands for lock testing and uses `client.setInsecure()` for Telegram.
