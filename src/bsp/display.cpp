#include "bsp/display.h"
#include "storage/app_log.h"
#include <LGFX_ES3C35P.hpp>
#include <Arduino.h>

static LGFX lcd;
static LGFX_Sprite canvas(&lcd);
static lv_display_t* lv_display = nullptr;
static lv_indev_t* lv_touch = nullptr;
static lv_color_t* lv_buf = nullptr;
static bool canvas_ready = false;

static void pushPanel() {
    if (canvas_ready) {
        canvas.pushSprite(0, 0);
    }
}

static void lvgl_flush_cb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
    if (!canvas_ready) {
        lv_display_flush_ready(disp);
        return;
    }
    const int32_t w = area->x2 - area->x1 + 1;
    const int32_t h = area->y2 - area->y1 + 1;
    canvas.pushImage(area->x1, area->y1, w, h, reinterpret_cast<const lgfx::rgb565_t*>(px_map));

    if (lv_display_flush_is_last(disp)) {
        pushPanel();
    }
    lv_display_flush_ready(disp);
}

static int32_t touch_last_x = 0;
static int32_t touch_last_y = 0;

static void lvgl_touch_cb(lv_indev_t* indev, lv_indev_data_t* data) {
    (void)indev;
    int32_t x = 0;
    int32_t y = 0;
    if (lcd.getTouch(&x, &y)) {
        touch_last_x = x;
        touch_last_y = y;
        data->state = LV_INDEV_STATE_PRESSED;
        data->point.x = x;
        data->point.y = y;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
        data->point.x = touch_last_x;
        data->point.y = touch_last_y;
    }
}

static lv_display_t* create_lv_display() {
    const uint32_t w = lcd.width();
    const uint32_t h = lcd.height();
    lv_display = lv_display_create(w, h);
    lv_display_set_flush_cb(lv_display, lvgl_flush_cb);
    lv_display_set_color_format(lv_display, LV_COLOR_FORMAT_RGB565);

    const size_t buf_pixels = w * 40;
    lv_buf = static_cast<lv_color_t*>(
        heap_caps_malloc(buf_pixels * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!lv_buf) {
        lv_buf = static_cast<lv_color_t*>(malloc(buf_pixels * sizeof(lv_color_t)));
    }
    lv_display_set_buffers(lv_display, lv_buf, nullptr, buf_pixels * sizeof(lv_color_t),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    return lv_display;
}

bool displayInit() {
    APP_LOG_I("display", "PSRAM livre: %u", static_cast<unsigned>(ESP.getFreePsram()));

    lcd.init();
    lcd.setRotation(0);
    lcd.setBrightness(220);
    lcd.touchDriver().hold_ms = 80;

    canvas.setColorDepth(16);
    canvas.setPsram(true);
    if (!canvas.createSprite(lcd.width(), lcd.height())) {
        APP_LOG_W("display", "Sprite PSRAM falhou, tentando RAM interna");
        canvas.setPsram(false);
        if (!canvas.createSprite(lcd.width(), lcd.height())) {
            APP_LOG_E("display", "Sprite display falhou");
            return false;
        }
    }
    canvas_ready = true;
    canvas.fillScreen(TFT_BLACK);
    pushPanel();

    lv_init();
    create_lv_display();

    lv_touch = lv_indev_create();
    lv_indev_set_type(lv_touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(lv_touch, lv_display);
    lv_indev_set_read_cb(lv_touch, lvgl_touch_cb);

    APP_LOG_I("display", "LCD %dx%d pronto", lcd.width(), lcd.height());
    return true;
}

void displayRefreshNow() {
    if (!lv_display) {
        return;
    }
    lv_refr_now(lv_display);
}