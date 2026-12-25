# Project Z-13: Chemical Synthesis Machine

This project was built as a puzzle for a zombie themed escape room in a Halloween college event. I designed a 2 storey box with the opening and closing of each storey controlled by a servo motor. 

An ESP32-based puzzle box. Players have to place four RFID-tagged "vials" into four reader slots. Each slot accepts exactly one vial. Put every vial in its correct slot and a servo-driven lock opens the "cure box". Put a wrong vial in and the machine tells you which slot to check.

## How it works

|Situation|LCD|LEDs|
|-|-|-|
|Nothing or only correct vials placed|`Place the vials` / `Placed: n/4`|both off|
|A wrong vial is in a slot|`Try again` / `Check slot N`|red on|
|All four vials correct|`Cure is Ready` / `Box unlocked`|green on, servo unlocks|

* Each slot has its own MFRC522 (RC522) reader. The firmware compares the UID of the tag it reads against the UID expected for that slot (`vialUID\[]` in the sketch).
* A slot only counts as empty after 3 consecutive failed reads (`MISS\_LIMIT`), so a vial that is briefly missed doesn't flicker the display.
* Tags are detected with a WUPA wake-up command, so a tag that was halted after a successful read is still detected while it sits on the reader.
* Once solved, the box stays open until it is reset. Reset with the optional button on GPIO 14 (to GND) or by sending `r` over the serial monitor.
* `TRY\_AGAIN\_ONLY\_WHEN\_FULL` switches between showing "Try again" immediately on a wrong vial (default) and only once all four slots are filled.
* The puzzle starts open. No access card is needed on this ESP32.

## Hardware

* ESP32 dev board
* 4x MFRC522 RFID readers (one per vial slot) and 4 RFID tags
* 16x2 LCD with I2C backpack (address `0x27`; try `0x3F` if the screen stays blank)
* Servo motor for the lock
* 1x green LED, 1x red LED (with series resistors)
* Optional push button for staff reset

### Pin map

|Function|ESP32 GPIO|
|-|-|
|RC522 SCK (shared)|18|
|RC522 MISO (shared)|19|
|RC522 MOSI (shared)|23|
|RC522 RST (shared)|22|
|RC522 SDA/SS, slot 1|25|
|RC522 SDA/SS, slot 2|26|
|RC522 SDA/SS, slot 3|27|
|RC522 SDA/SS, slot 4|32|
|LCD SDA|16|
|LCD SCL|17|
|Green LED|4|
|Red LED|33|
|Servo signal|13|
|Reset button (to GND, internal pull-up)|14|

The four readers share one SPI bus and one reset line. Only the SS pin differs per reader. RC522 modules run at 3.3 V.

## Software setup

1. Install the ESP32 board package in the Arduino IDE.
2. Install these libraries from the Library Manager:

   * **MFRC522** (miguelbalboa)
   * **LiquidCrystal I2C** (Frank de Brabander)
   * **ESP32Servo** (Kevin Harrington / John K. Bennett)
3. Open `firmware/Z13\_Synthesis\_Machine/Z13\_Synthesis\_Machine.ino`, select your ESP32 board, and upload.
4. Open the serial monitor at **115200 baud**. It reports whether each reader initialised and prints a slot status every 3 seconds.

## Using your own vials

1. Upload the sketch and open the serial monitor.
2. Place each tag on a reader. A wrong tag prints `WRONG VIAL in slot N` followed by its UID.
3. Copy the UIDs into the `vialUID` table, in slot order, and re-upload.
4. Adjust `SERVO\_LOCKED\_ANGLE` and `SERVO\_UNLOCKED\_ANGLE` to suit your latch.

## Repository layout

```
firmware/Z13\_Synthesis\_Machine/   Arduino sketch
docs/                             photos

```

## Status

Working prototype. Wiring diagram and photos still to be added in `docs/`.

## License

MIT, see [LICENSE](LICENSE).

