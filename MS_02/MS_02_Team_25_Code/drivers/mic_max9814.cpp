#include "mic_max9814.h"

#include <cstring>

#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/sync.h"

MicMax9814 *MicMax9814::instance_ = nullptr;

MicMax9814::MicMax9814(unsigned gpio, unsigned adc_channel)
    : gpio_(gpio), adc_channel_(adc_channel) {}

bool MicMax9814::init() {
    adc_init();
    adc_gpio_init(gpio_);
    adc_select_input(adc_channel_);
    adc_fifo_setup(true, true, 1, false, false);
    // 48 MHz / (1 + 2999) = 16 kHz
    adc_set_clkdiv(static_cast<float>(clock_get_hz(clk_adc)) / MIC_SAMPLE_RATE_HZ - 1.0f);

    dma_ch_[0] = dma_claim_unused_channel(false);
    dma_ch_[1] = dma_claim_unused_channel(false);
    if (dma_ch_[0] < 0 || dma_ch_[1] < 0) {
        return false;
    }

    for (int i = 0; i < 2; ++i) {
        const unsigned ch = static_cast<unsigned>(dma_ch_[i]);
        dma_channel_config c = dma_channel_get_default_config(ch);
        channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
        channel_config_set_read_increment(&c, false);
        channel_config_set_write_increment(&c, true);
        channel_config_set_dreq(&c, DREQ_ADC);
        channel_config_set_chain_to(&c, static_cast<unsigned>(dma_ch_[1 - i]));
        dma_channel_configure(ch, &c, raw_[i], &adc_hw->fifo, BLOCK_SAMPLES, false);
        dma_channel_set_irq0_enabled(ch, true);
    }

    instance_ = this;
    irq_add_shared_handler(DMA_IRQ_0, &MicMax9814::dma_irq_handler,
                           PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    irq_set_enabled(DMA_IRQ_0, true);

    // waits for adc data until start()
    dma_channel_start(static_cast<unsigned>(dma_ch_[0]));
    return true;
}

void MicMax9814::start() {
    adc_run(true);
}

void MicMax9814::stop() {
    adc_run(false);
}

void MicMax9814::dma_irq_handler() {
    MicMax9814 *self = instance_;
    if (self == nullptr) {
        return;
    }
    for (int i = 0; i < 2; ++i) {
        const unsigned ch = static_cast<unsigned>(self->dma_ch_[i]);
        if (dma_channel_get_irq0_status(ch)) {
            dma_channel_acknowledge_irq0(ch);
            // other channel is already running. reset our write address for
            // next time (transfer count reloads on its own)
            dma_channel_set_write_addr(ch, self->raw_[i], false);
            self->on_block_complete(i);
        }
    }
}

void MicMax9814::on_block_complete(int idx) {
    const uint16_t *raw = raw_[idx];
    int16_t *pcm = pcm_[idx];

    // start the dc estimate at the first block's mean so it doesn't need to settle
    if (!dc_valid_) {
        uint32_t sum = 0;
        for (uint32_t n = 0; n < BLOCK_SAMPLES; ++n) {
            sum += raw[n] & 0x0FFFu;
        }
        dc_q8_ = static_cast<int32_t>((sum / BLOCK_SAMPLES) << 8);
        dc_valid_ = true;
    }

    int32_t dc = dc_q8_;
    uint64_t sum_sq = 0;
    uint32_t peak = 0;
    for (uint32_t n = 0; n < BLOCK_SAMPLES; ++n) {
        const int32_t x = static_cast<int32_t>(raw[n] & 0x0FFFu);
        dc += ((x << 8) - dc) >> MIC_DC_SHIFT;
        int32_t s = (x - (dc >> 8)) << MIC_GAIN_SHIFT;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        pcm[n] = static_cast<int16_t>(s);

        const uint32_t mag = static_cast<uint32_t>(s < 0 ? -s : s);
        sum_sq += static_cast<uint64_t>(mag) * mag;
        if (mag > peak) peak = mag;
    }
    dc_q8_ = dc;

    if (unread_) {
        blocks_dropped_ = blocks_dropped_ + 1;
    }
    latest_ = idx;
    last_sum_sq_ = sum_sq;
    last_peak_ = static_cast<uint16_t>(peak > 32767 ? 32767 : peak);
    unread_ = true;
    blocks_captured_ = blocks_captured_ + 1;
}

bool MicMax9814::read_block(int16_t *dst) {
    // irqs off during the copy so the block isn't overwritten halfway (dma keeps going)
    const uint32_t irq = save_and_disable_interrupts();
    if (!unread_) {
        restore_interrupts(irq);
        return false;
    }
    std::memcpy(dst, pcm_[latest_], sizeof(pcm_[0]));
    unread_ = false;
    restore_interrupts(irq);
    return true;
}

static uint32_t isqrt64(uint64_t v) {
    uint64_t res = 0;
    uint64_t bit = 1ull << 62;
    while (bit > v) bit >>= 2;
    while (bit != 0) {
        if (v >= res + bit) {
            v -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return static_cast<uint32_t>(res);
}

uint32_t MicMax9814::level_rms() const {
    const uint32_t irq = save_and_disable_interrupts();
    const uint64_t sum_sq = last_sum_sq_;
    restore_interrupts(irq);
    return isqrt64(sum_sq / BLOCK_SAMPLES);
}
