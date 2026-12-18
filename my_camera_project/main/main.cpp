// main.cpp, camera test for the new zotbins board (aurnob's board)
//
// what this program does:
//   - turns on the OV2640, throws away the first few frames so the picture can settle
//   - then grabs a jpeg every 2 s, checks it really is a jpeg and logs its size
//   - every 5th frame it sends the jpeg over the usb cable as hex text
//   - capture_photos.py on my laptop catches that text and saves it as a .jpg
//
// how the camera pieces fit together:
//   1. the esp32 sends the camera a clock (XCLK), the camera cant do anything without it
//   2. the esp32 talks to the camera's settings registers over SCCB, which is basically i2c
//      (SIOD = data, SIOC = clock), the driver uses it to read the camera id and set it up for jpeg
//   3. the camera sends the picture back on 8 data lines (D0-D7), one byte per PCLK tick
//      VSYNC marks the start of a frame and HREF is high while a row of good data is coming out
//   4. the driver uses DMA to copy those bytes into a frame buffer in psram, then i read it from there
//
//   - stuff i kept from my version: pin checks when it compiles, sending every 5th photo to the laptop,
//     and the send loop that pauses so the watchdog doesnt go off
//
// where things are:
//   - camera_pins.h    the board's camera pins and the compile time pin checks
//   - camera_app.h/cpp camera setup, frame checks, sending photos, and the capture loop
//   - main.cpp         just app_main(), starts the camera and the capture task
//
// build notes for whoever runs this next:
//   - built with esp-idf 6.1 and esp32-camera 2.1.8 (pinned in dependencies.lock)
//   - the pins come from aurnob's schematic (U1 esp32 page + J5), my teammate got the same 16 numbers
//     on his own, but nothing here has run on the real board yet

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"       // xTaskCreate

#include "esp_err.h"

#include "camera_app.h"          // start_camera() and camera_task()

// app_main() is where esp-idf starts my code after boot, like main() on a pc
// extern "C" is needed because this is a c++ file and esp-idf looks for the plain c name
// it starts the camera, then hands off to camera_task for the loop
extern "C" void app_main(void)
{
    if (start_camera() != ESP_OK) {
        // if the camera didnt start theres no point running the loop, so it just stops here
        return;
    }

    // camera_task gets its own freertos task: 4096 byte stack (printf needs a decent amount), priority 5
    xTaskCreate(camera_task, "camera_task", 4096, nullptr, 5, nullptr);
}
