#ifndef RGB_LED_H
#define RGB_LED_H

#include <cstdint>
#include "pins.h"

struct RgbColor {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

namespace rgb {
constexpr RgbColor OFF     {  0,   0,   0};
constexpr RgbColor RED     {255,   0,   0};
constexpr RgbColor GREEN   {  0, 255,   0};
constexpr RgbColor BLUE    {  0,   0, 255};
constexpr RgbColor WHITE   {255, 255, 255};
constexpr RgbColor YELLOW  {255,  90,   0};  // less green: green die is brighter
constexpr RgbColor CYAN    {  0, 255, 255};
constexpr RgbColor MAGENTA {255,   0, 255};
}

class RgbLed {
public:
    RgbLed(unsigned pin_r = PIN_RGB_R,
           unsigned pin_g = PIN_RGB_G,
           unsigned pin_b = PIN_RGB_B);

    void init();

    void set(uint8_t r, uint8_t g, uint8_t b);   // 0..255 each
    void set(RgbColor c);
    void off();

    // scales all channels, 0..255
    void set_brightness(uint8_t level);

    uint8_t  brightness() const { return brightness_; }
    RgbColor color() const { return color_; }

private:
    void apply();

    unsigned pins_[3];
    RgbColor color_ = rgb::OFF;
    uint8_t  brightness_ = 255;
    bool     initialised_ = false;
};

#endif
