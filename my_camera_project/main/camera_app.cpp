// camera_app.cpp, everything the camera test does except app_main()
//
// same code as before the split, just broken into functions that each do one job:
//   make_camera_config()  decides the settings (no hardware)
//   start_camera()        does the hardware part (psram check, driver init, sensor id)
//   handle_frame()        what happens to one good frame
//   camera_task()         only the loop: grab, handle_frame, give back, wait
// so a test can call each piece by itself, and the loop has almost nothing left in it to go wrong

#include "camera_app.h"

#include <stdio.h>               // printf, i use it to send the photo as text

// freertos is the os esp-idf runs on, the camera driver uses its tasks and queues too
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"       // vTaskDelay

#include "esp_log.h"             // ESP_LOGI / ESP_LOGW / ESP_LOGE, prints with a tag and timestamp
#include "esp_psram.h"           // lets me check if the psram chip was found at boot

#include "camera_pins.h"         // the board's camera pins and the compile time pin checks

static const char *TAG = "cam";  // shows up in front of every log line from this file, like "I (1454) cam: ..."

// ---------- settings ----------
static const int XCLK_FREQ_HZ = 8000000;          // 8 MHz, what we tested with, the ov2640 datasheet allows 6-24 MHz
static const int WARMUP_FRAMES = 5;               // frames i throw away at the start so auto exposure / white balance can settle
static const int FRAME_DELAY_MS = 2000;           // wait between frames
static const uint32_t PHOTO_EVERY_N_FRAMES = 5;   // send every 5th frame to the laptop, so about one photo every 10 s
static const size_t HEX_BYTES_PER_LINE = 48;      // 48 bytes = 96 hex chars per line
static const uint32_t LINES_BETWEEN_PAUSES = 32;  // after this many lines the send loop pauses for 1 tick

// ---------- camera setup ----------
// make_camera_config() only fills in the settings, it doesnt touch the hardware
// split out of start_camera() so the settings can be checked without a camera attached
camera_config_t make_camera_config(bool have_psram)
{
    // camera_config_t holds everything the driver needs, "= {}" zeroes every field first
    // so anything i dont set below gets a safe default
    // i dont set up the sccb pull-ups myself anymore, the driver turns on the esp32's internal
    // pull-ups on SIOD/SIOC by itself (chad's old gpio_config did it twice and caused the
    // "GPIO 26/27 is not usable" warnings at boot)
    camera_config_t config = {};

    // control pins
    config.pin_pwdn = CAM_PIN_PWDN;     // power down, active high (high = camera off)
    config.pin_reset = CAM_PIN_RESET;   // reset, active low (low = camera held in reset)
    config.pin_xclk = CAM_PIN_XCLK;     // clock the esp32 makes for the camera

    // sccb (i2c like) bus for reading and writing the camera's registers
    config.pin_sccb_sda = CAM_PIN_SIOD;
    config.pin_sccb_scl = CAM_PIN_SIOC;

    // 8 bit data bus, D7 is the most significant bit of each byte
    config.pin_d7 = CAM_PIN_D7;
    config.pin_d6 = CAM_PIN_D6;
    config.pin_d5 = CAM_PIN_D5;
    config.pin_d4 = CAM_PIN_D4;
    config.pin_d3 = CAM_PIN_D3;
    config.pin_d2 = CAM_PIN_D2;
    config.pin_d1 = CAM_PIN_D1;
    config.pin_d0 = CAM_PIN_D0;

    // timing signals that tell the esp32 when the data bus has good pixels on it
    config.pin_vsync = CAM_PIN_VSYNC;
    config.pin_href = CAM_PIN_HREF;
    config.pin_pclk = CAM_PIN_PCLK;

    // xclk is made with the esp32's ledc (pwm) hardware so it needs a timer and a channel
    config.xclk_freq_hz = XCLK_FREQ_HZ;
    config.ledc_timer = LEDC_TIMER_0;
    config.ledc_channel = LEDC_CHANNEL_0;

    // picture settings
    config.pixel_format = PIXFORMAT_JPEG;          // the camera compresses the picture itself
    config.jpeg_quality = 12;                      // 0-63, lower is better quality but a bigger file
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;     // only grab a new frame once ive given the old one back

    // a frame buffer is too big for the esp32's internal ram at 800x600, so it goes in psram
    // the wrover on this board always has psram, if its missing start_camera() logs it as an error
    if (have_psram) {
        config.frame_size = FRAMESIZE_SVGA;        // 800x600
        config.fb_location = CAMERA_FB_IN_PSRAM;
        config.fb_count = 2;                       // 2 buffers since i grab frames in a loop, tested on the esp32-cam
    } else {
        config.frame_size = FRAMESIZE_QVGA;        // 320x240 fits in internal ram
        config.fb_location = CAMERA_FB_IN_DRAM;
        config.fb_count = 1;                       // only room for 1 buffer in internal ram
    }
    return config;
}

// start_camera() does the hardware part: checks for psram, starts the driver, reads the sensor id
// same steps as my teammate's start_camera(), i just set the frame buffer count for my loop
esp_err_t start_camera(void)
{
    // the wrover on this board always has psram, so if its missing thats a hardware problem
    // (same fallback as my teammate's so the program still runs, but i log it as an error so its hard to miss)
    const bool have_psram = esp_psram_is_initialized();
    if (!have_psram) {
        ESP_LOGE(TAG, "No PSRAM found, this board should have it, check the module (using 320x240 for now)");
    }
    camera_config_t config = make_camera_config(have_psram);

    // starts xclk, finds the camera over sccb (the ov2640's product id is 0x26),
    // writes its setup registers and sets up dma for the data bus
    esp_err_t status = esp_camera_init(&config);
    if (status != ESP_OK) {
        // ESP_ERR_NOT_SUPPORTED (0x106) here means no supported camera answered
        ESP_LOGE(TAG, "Camera init failed: %s (check SCCB wiring, XCLK, and camera power)", esp_err_to_name(status));
        return status;
    }

    // the sensor handle gives access to the camera's id and settings (brightness, flip, etc)
    // i check for nullptr just in case, my teammate's version reads it straight away
    sensor_t *sensor = esp_camera_sensor_get();
    if (sensor == nullptr) {
        ESP_LOGE(TAG, "Camera started but I couldn't get the sensor handle");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Camera on, sensor PID 0x%02x", sensor->id.PID);
    return ESP_OK;
}

// ---------- checking a frame ----------
// is_jpeg() checks the first 2 bytes, every jpeg starts with FF D8
// if it doesnt, the data lines are probably giving bad bytes (idea from my teammate's code)
bool is_jpeg(const camera_fb_t *fb)
{
    return fb->len >= 2 && fb->buf[0] == 0xFF && fb->buf[1] == 0xD8;
}

// ---------- sending photos over usb ----------
// send_jpeg_over_serial() prints one photo as hex text between a JPEG_START line and a JPEG_END line
// capture_photos.py on my laptop reads that and turns it back into a .jpg file
// why hex: the serial port is a text connection, raw bytes get messed up on the way
// (like idf turns any newline byte into 2 bytes), hex only uses 0-9 and a-f so it gets there in one piece
// it does make the data 2x bigger so a 25 KB photo takes around 4-5 s to send at 115200 baud
// fb is the frame from the camera, photo_num is the number that goes in the file name on my laptop
void send_jpeg_over_serial(const camera_fb_t *fb, uint32_t photo_num)
{
    static const char hex[] = "0123456789abcdef";   // lookup table, index 0-15 gives the hex digit
    char line[2 * HEX_BYTES_PER_LINE + 1];          // 96 hex chars + 1 for the '\0' at the end
    uint32_t lines_sent = 0;

    // start marker has the photo number and the size so the python script can check nothing got lost
    printf("\nJPEG_START %lu %u\n", (unsigned long)photo_num, (unsigned)fb->len);
    for (size_t i = 0; i < fb->len; i += HEX_BYTES_PER_LINE) {
        // last line can be shorter than 48 bytes
        size_t n = (fb->len - i < HEX_BYTES_PER_LINE) ? (fb->len - i) : HEX_BYTES_PER_LINE;
        for (size_t j = 0; j < n; j++) {
            line[2 * j]     = hex[fb->buf[i + j] >> 4];     // top 4 bits of the byte
            line[2 * j + 1] = hex[fb->buf[i + j] & 0x0F];   // bottom 4 bits of the byte
        }
        line[2 * n] = '\0';
        printf("%s\n", line);

        // watchdog fix: printing to the console without the uart driver is a busy wait, the cpu just spins
        // until there's room in the uart fifo and never lets other tasks run
        // a big photo takes 5+ s at 115200 baud and the task watchdog is 5 s, so the idle task would get
        // starved and print "task watchdog got triggered", pausing 1 tick every 32 lines lets it run
        // (1 tick is 10 ms here so it only adds like 0.2 s per photo)
        if (++lines_sent % LINES_BETWEEN_PAUSES == 0) {
            fflush(stdout);
            vTaskDelay(1);
        }
    }
    printf("JPEG_END\n");
    fflush(stdout);   // push everything out right away instead of leaving it sitting in the buffer
}

// ---------- warm up ----------
// the first frames after power up usually come out too dark or green, so i throw a few away
// (same as my teammate's warm up loop, the old zotbins code waited 30 frames for the same reason)
void warm_up_camera(int frames)
{
    for (int i = 0; i < frames; i++) {
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb != nullptr) {
            esp_camera_fb_return(fb);   // hand it straight back so the driver can fill it again
        }
    }
}

// ---------- one frame ----------
// handle_frame() is everything that used to be in the middle of the loop for a good frame
// it only reads fb, the loop gives it back to the driver after this returns
void handle_frame(const camera_fb_t *fb, frame_counts_t *counts)
{
    counts->frames++;

    // bad start bytes means the data lines are probably wired or soldered wrong
    // i still send it below if its a photo frame so i can look at what came through
    if (!is_jpeg(fb)) {
        ESP_LOGE(TAG, "Frame #%lu is not a valid JPEG (starts with %02x %02x), check data lines D0-D7",
                 (unsigned long)counts->frames, fb->len > 0 ? fb->buf[0] : 0, fb->len > 1 ? fb->buf[1] : 0);
    }

    ESP_LOGI(TAG, "Frame #%lu: %dx%d, %u bytes",
             (unsigned long)counts->frames, (int)fb->width, (int)fb->height, (unsigned)fb->len);

    // every 5th frame gets sent to the laptop
    // this happens inside handle_frame(), which the loop calls before esp_camera_fb_return(),
    // because after that the buffer belongs to the driver again and the photo is gone
    if (counts->frames % PHOTO_EVERY_N_FRAMES == 0) {
        counts->photos++;
        ESP_LOGI(TAG, "Sending photo %lu over serial...", (unsigned long)counts->photos);
        send_jpeg_over_serial(fb, counts->photos);
    }
}

// ---------- main loop ----------
// camera_task() runs forever: grab a frame, handle it, give it back, wait 2 s
// all the decisions are in handle_frame() now, so this loop is just the order things happen in
void camera_task(void *pvParameters)
{
    warm_up_camera(WARMUP_FRAMES);
    ESP_LOGI(TAG, "Warm up done, starting frame capture...");

    frame_counts_t counts;
    while (true) {
        camera_fb_t *fb = esp_camera_fb_get();   // borrow a filled frame buffer from the driver
        if (fb == nullptr) {
            // no frame came back (timeout or bad frame), wait and try again instead of crashing
            ESP_LOGE(TAG, "Failed to take a picture");
            vTaskDelay(pdMS_TO_TICKS(FRAME_DELAY_MS));
            continue;
        }

        handle_frame(fb, &counts);
        esp_camera_fb_return(fb);                      // always give the buffer back when im done with it
        vTaskDelay(pdMS_TO_TICKS(FRAME_DELAY_MS));     // wait before the next frame
    }
}
