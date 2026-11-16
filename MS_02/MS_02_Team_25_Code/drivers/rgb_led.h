/**
 * @file rgb_led.h
 * @brief Driver for a 5 mm RGB LED on three PWM channels.
 *
 * Each colour channel takes 0..255. A global brightness (0..255) scales all
 * three channels, which lets the mic test map loudness to brightness.
 * Common-cathode vs common-anode is selected in config.h.
 */
#ifndef RGB_LED_H
#define RGB_LED_H

#include <cstdint>
#include "pins.h"

/// One colour, 0..255 per channel.
struct RgbColor {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

/// Named colours used by the system.
namespace rgb {
constexpr RgbColor OFF     {  0,   0,   0};
constexpr RgbColor RED     {255,   0,   0};  // optional: listening / error
constexpr RgbColor GREEN   {  0, 255,   0};  // spec: "Go Car" accepted
constexpr RgbColor BLUE    {  0,   0, 255};  // spec: win
constexpr RgbColor WHITE   {255, 255, 255};
constexpr RgbColor YELLOW  {255, 255,   0};
constexpr RgbColor CYAN    {  0, 255, 255};
constexpr RgbColor MAGENTA {255,   0, 255};
} // namespace rgb

class RgbLed {
public:
    RgbLed(unsigned pin_r = PIN_RGB_R,
           unsigned pin_g = PIN_RGB_G,
           unsigned pin_b = PIN_RGB_B);

    /// Configure the three pins as PWM outputs and turn the LED off.
    void init();

    /// Set the colour, 0..255 per channel (scaled by the global brightness).
    void set(uint8_t r, uint8_t g, uint8_t b);
    void set(RgbColor c);

    /// Turn all channels off (the stored brightness is kept).
    void off();

    /// Global brightness, 0 (dark) .. 255 (full). Applied immediately.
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

#endif // RGB_LED_H
