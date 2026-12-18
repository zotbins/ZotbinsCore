// camera_app.h, the camera test's functions, split out of main.cpp
//
// main.cpp only has app_main() now. everything else lives in camera_app.cpp and is listed here, so other
// code (and the host tests) can call these functions directly instead of only through app_main()

#pragma once

#include <stdint.h>

#include "esp_camera.h"  // camera_config_t, camera_fb_t
#include "esp_err.h"

// running counts for the capture loop, kept in one struct so handle_frame() doesn't need hidden globals
struct frame_counts_t {
    uint32_t frames = 0;  // how many real frames ive grabbed (not counting warm up)
    uint32_t photos = 0;  // how many photos got sent, used to number the files
};

// fills in every camera setting for this board, doesnt touch the hardware
// have_psram picks 800x600 with 2 buffers in psram, or the 320x240 internal ram fallback
camera_config_t make_camera_config(bool have_psram);

// checks for psram, starts the camera driver with make_camera_config() and reads the sensor id
// returns ESP_OK if the camera answered, otherwise the error from the driver
esp_err_t start_camera(void);

// every jpeg starts with FF D8, if it doesnt the data lines are probably giving bad bytes
bool is_jpeg(const camera_fb_t *fb);

// prints one photo as hex text between JPEG_START and JPEG_END for capture_photos.py
void send_jpeg_over_serial(const camera_fb_t *fb, uint32_t photo_num);

// grabs and gives back `frames` frames so auto exposure / white balance can settle
void warm_up_camera(int frames);

// everything done with one good frame: count it, check it, log it, send every 5th one
// fb still belongs to the caller, give it back with esp_camera_fb_return() after this
void handle_frame(const camera_fb_t *fb, frame_counts_t *counts);

// the freertos task: warm up, then grab -> handle_frame -> give back -> wait 2 s, forever
void camera_task(void *pvParameters);
