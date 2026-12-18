// camera_pins.h, which esp32 gpio each camera signal goes to on the new zotbins board (aurnob's board)
//
// the pins and the compile time pin checks used to sit in the middle of main.cpp, now theyre the only
// thing in this file, so if the board changes this is the one file to edit (same idea as the board
// headers in my zb-camera-module repo). the checks run on whatever pins are here, so a bad pin still
// stops the build

#pragma once

// ---------- pins ----------
// which esp32 gpio each camera signal is wired to on the new board, -1 means not connected to the esp32
// outputs from the esp32: XCLK and SIOC, inputs to the esp32: D0-D7, VSYNC, HREF, PCLK
// SIOD goes both ways (open drain like i2c sda)
// same static const int style as my teammate, in c++ these count as compile time numbers so the
// pin checks below still work on them
// big change from the old kicad: D0-D7 here are the camera's Y2-Y9 (DATA2-DATA9), DATA0/DATA1 arent
// connected, thats the right way for 8 bit mode
static const int CAM_PIN_PWDN = -1;   // pwdn is tied to gnd on the board so the camera is always on
static const int CAM_PIN_RESET = -1;  // reset is an rc circuit on the board (R13 + C14), not a gpio
static const int CAM_PIN_XCLK = 33;   // XCLK1, TP6 is on this net so i can scope the 8 MHz
static const int CAM_PIN_SIOD = 26;   // sccb data, TP4
static const int CAM_PIN_SIOC = 27;   // sccb clock, TP5
static const int CAM_PIN_D7 = 23;     // DATA9 (Y9), most significant bit of each byte
static const int CAM_PIN_D6 = 22;     // DATA8 (Y8)
static const int CAM_PIN_D5 = 21;     // DATA7 (Y7)
static const int CAM_PIN_D4 = 5;      // DATA6 (Y6)
static const int CAM_PIN_D3 = 19;     // DATA5 (Y5)
static const int CAM_PIN_D2 = 34;     // DATA4 (Y4), gpio34-39 are input only but thats fine for data
static const int CAM_PIN_D1 = 35;     // DATA3 (Y3)
static const int CAM_PIN_D0 = 18;     // DATA2 (Y2), least significant bit
static const int CAM_PIN_VSYNC = 25;  // pulses once per frame
static const int CAM_PIN_HREF = 39;   // SENSOR_VN, high while a row of pixels is being sent
static const int CAM_PIN_PCLK = 36;   // SENSOR_VP, one tick per byte, the esp32 reads D0-D7 on this
// heads up: esp32 errata says gpio36/39 get pulled low for ~80 ns when sar adc1, sar adc2 or amp gets powered on
// pclk and href are on those two pins on this board so dont turn the adc on while the camera is capturing

// ---------- pin checks ----------
// these run when the code compiles, not on the board, so the build stops if a pin number breaks an esp32 rule
// they dont prove the board is wired right (thats the schematic check), they just catch typos and bad pins
// constexpr means the compiler works these out while building, so static_assert can use them

// is this a real esp32 gpio that i'm allowed to use
static constexpr bool gpio_ok(int p)
{
    bool exists = p >= 0 && p <= 39 && p != 20 && p != 24 && !(p >= 28 && p <= 31);  // esp32 has no gpio 20, 24, 28-31
    bool reserved = (p >= 6 && p <= 11) || p == 16 || p == 17;  // 6-11 are the flash pins, 16/17 are psram on a wrover
    return exists && !reserved;
}

// can this pin drive an output (34-39 are input only)
static constexpr bool gpio_can_output(int p)
{
    return gpio_ok(p) && p < 34;
}

// checks that no two camera signals got put on the same gpio
static constexpr bool pins_all_different()
{
    const int pins[] = {CAM_PIN_XCLK, CAM_PIN_SIOD, CAM_PIN_SIOC,
                        CAM_PIN_D0, CAM_PIN_D1, CAM_PIN_D2, CAM_PIN_D3,
                        CAM_PIN_D4, CAM_PIN_D5, CAM_PIN_D6, CAM_PIN_D7,
                        CAM_PIN_VSYNC, CAM_PIN_HREF, CAM_PIN_PCLK};
    const int count = sizeof(pins) / sizeof(pins[0]);
    for (int i = 0; i < count; i++) {
        for (int j = i + 1; j < count; j++) {
            if (pins[i] == pins[j]) {
                return false;  // found two signals on the same pin
            }
        }
    }
    return true;
}

static_assert(gpio_can_output(CAM_PIN_XCLK), "xclk has to be a pin that can output");
static_assert(gpio_can_output(CAM_PIN_SIOD) && gpio_can_output(CAM_PIN_SIOC), "sccb pins have to be able to output");
static_assert(gpio_ok(CAM_PIN_D0) && gpio_ok(CAM_PIN_D1) && gpio_ok(CAM_PIN_D2) && gpio_ok(CAM_PIN_D3) &&
              gpio_ok(CAM_PIN_D4) && gpio_ok(CAM_PIN_D5) && gpio_ok(CAM_PIN_D6) && gpio_ok(CAM_PIN_D7),
              "a data pin is not a usable gpio");
static_assert(gpio_ok(CAM_PIN_VSYNC) && gpio_ok(CAM_PIN_HREF) && gpio_ok(CAM_PIN_PCLK),
              "vsync, href or pclk is not a usable gpio");
static_assert(pins_all_different(), "two camera signals are on the same gpio");
