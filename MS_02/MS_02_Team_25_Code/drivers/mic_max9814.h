#ifndef MIC_MAX9814_H
#define MIC_MAX9814_H

#include <cstdint>
#include "config.h"
#include "pins.h"

// MAX9814 on ADC0. The ADC free-runs at 16 kHz and two chained DMA channels
// fill two buffers (ping-pong). When a block is done the DMA irq removes the
// dc bias and turns it into int16 samples.
// Call init() and read_block() from the same core. Only one instance.
class MicMax9814 {
public:
    static constexpr uint32_t BLOCK_SAMPLES = MIC_BLOCK_SAMPLES;

    explicit MicMax9814(unsigned gpio = PIN_MIC_ADC, unsigned adc_channel = MIC_ADC_CHANNEL);

    bool init();    // false if no free dma channels
    void start();
    void stop();

    // copies the newest block into dst, false if nothing new since last call
    bool read_block(int16_t *dst);

    uint32_t level_rms() const;
    uint16_t level_peak() const { return last_peak_; }
    uint16_t dc_offset() const { return static_cast<uint16_t>(dc_q8_ >> 8); }   // raw adc counts

    uint32_t blocks_captured() const { return blocks_captured_; }
    uint32_t blocks_dropped() const { return blocks_dropped_; }

private:
    static void dma_irq_handler();
    void on_block_complete(int idx);
    static MicMax9814 *instance_;

    unsigned gpio_;
    unsigned adc_channel_;
    int      dma_ch_[2] = {-1, -1};

    uint16_t raw_[2][BLOCK_SAMPLES];
    int16_t  pcm_[2][BLOCK_SAMPLES];

    volatile int      latest_ = 0;
    volatile bool     unread_ = false;
    volatile uint64_t last_sum_sq_ = 0;
    volatile uint16_t last_peak_ = 0;
    volatile uint32_t blocks_captured_ = 0;
    volatile uint32_t blocks_dropped_ = 0;
    volatile int32_t  dc_q8_ = 0;     // fixed point, 8 fractional bits
    bool              dc_valid_ = false;
};

#endif
