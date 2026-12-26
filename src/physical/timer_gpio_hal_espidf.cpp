// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "knx/physical/timer_gpio_hal.h"
#include "knx/physical/espidf_gpio_register.hpp"

#if defined(ESP_PLATFORM)

#if __has_include("sdkconfig.h")
#include "sdkconfig.h"
#endif

#include "knx/physical/espidf_timer_gpio_hal_context.hpp"

#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "esp_intr_alloc.h"
#include "soc/gpio_struct.h"
#if KNX_TP1_BITBANG_TIMER_DIRECT
#include "esp_private/gptimer.h"
#include "hal/timer_periph.h"
#endif

#include <new>

// This translation unit lives in the global namespace (it exposes a C ABI), so
// name the register helpers explicitly.
namespace espidf = knx::physical::espidf;

namespace {

using EspIdfTimerGpioHalContext = espidf::TimerGpioHalContext;

/// Interrupt priority of both driver interrupts (the TP1 timer alarm and the
/// GPIO edge), equal so neither preempts the other: the ISR core relies on
/// that (see CONFIG_KNX_TP1_BITBANG_ISR_SERVICE_FLAGS).
constexpr int kTimerInterruptLevel = 3;

#if KNX_TP1_BITBANG_TIMER_DIRECT
// The alarm interrupt, allocated by this HAL rather than by the gptimer
// driver: the driver's handler latches the counter, takes a spinlock and goes
// through a callback before reaching the ISR core. Clearing the status before
// the callback matters: the callback rearms, and an alarm that is already due
// must raise the interrupt again rather than be cleared with the old one.
void IRAM_ATTR onTimerInterrupt(void* userContext)
{
    auto* ctx = static_cast<EspIdfTimerGpioHalContext*>(userContext);
    timer_ll_clear_intr_status(ctx->timerHw, TIMER_LL_EVENT_ALARM(espidf::kBitBangTimerIndex));
    ctx->timerAlarmCb(ctx->timerAlarmContext);
}
#else
// gptimer alarm callback — context and callback are valid while the timer runs.
bool IRAM_ATTR onTimerAlarm(gptimer_handle_t,
                            const gptimer_alarm_event_data_t*,
                            void* userContext)
{
    auto* ctx = static_cast<EspIdfTimerGpioHalContext*>(userContext);
    ctx->timerAlarmCb(ctx->timerAlarmContext);
    return false;
}
#endif

// Status (link-health) edge shim — context and handler are valid while installed.
void IRAM_ATTR onStatusEdge(void* userContext)
{
    auto* ctx = static_cast<EspIdfTimerGpioHalContext*>(userContext);
    if (ctx->statusEdgeIsr) {
        ctx->statusEdgeIsr(ctx->statusEdgeIsrContext);
    }
}

bool configurePins(void* opaque,
                   int tx_pin,
                   int rx_pin,
                   bool enable_pullup,
                   knx_timer_gpio_hal_rx_edge_t rx_edge)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
    if (!context || tx_pin < 0 || rx_pin < 0) {
        return false;
    }

    context->txPin     = tx_pin;
    context->rxPin     = rx_pin;
    context->txPinMask = (1u << static_cast<unsigned>(tx_pin));

    gpio_config_t tx{};
    tx.pin_bit_mask = (1ULL << static_cast<uint32_t>(tx_pin));
    tx.mode = GPIO_MODE_OUTPUT;
    tx.pull_up_en = GPIO_PULLUP_DISABLE;
    tx.pull_down_en = GPIO_PULLDOWN_DISABLE;
    tx.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&tx) != ESP_OK) {
        return false;
    }

    gpio_config_t rx{};
    rx.pin_bit_mask = (1ULL << static_cast<uint32_t>(rx_pin));
    rx.mode = GPIO_MODE_INPUT;
    rx.pull_up_en = enable_pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    rx.pull_down_en = GPIO_PULLDOWN_DISABLE;
    switch (rx_edge) {
        case KNX_TIMER_GPIO_HAL_RX_EDGE_RISING:
            rx.intr_type = GPIO_INTR_POSEDGE;
            break;
        case KNX_TIMER_GPIO_HAL_RX_EDGE_FALLING:
            rx.intr_type = GPIO_INTR_NEGEDGE;
            break;
        case KNX_TIMER_GPIO_HAL_RX_EDGE_ANY:
        default:
            rx.intr_type = GPIO_INTR_ANYEDGE;
            break;
    }
    if (gpio_config(&rx) != ESP_OK) {
        return false;
    }

    return gpio_set_level(static_cast<gpio_num_t>(tx_pin), 0) == ESP_OK;
}

bool ensureGpioIsrService()
{
    // Always ensure the global GPIO ISR service exists before attaching
    // handlers. When app firmware does not install it, KNStaX must do so.
    //
    // ESP_INTR_FLAG_IRAM is NOT optional for this driver and is therefore ORed
    // in rather than left to Kconfig: without it esp_intr_alloc leaves the GPIO
    // interrupt *disabled* for the whole time the flash cache is off, which is
    // exactly what an NVS commit during ETS commissioning does. A stalled RX
    // edge interrupt means missed TP1 start bits and a shortened dominant pulse
    // on the bit being driven — telegrams silently lost for the duration of the
    // erase/write. The first caller's flags win (later calls return
    // ESP_ERR_INVALID_STATE), so this must be right on the first install.
    //
    // The flag obliges EVERY handler attached to this shared service to be
    // IRAM-resident and to touch no flash-mapped data; onRxEdge/onStatusEdge
    // below satisfy that, and so must any application handler added later.
    //
    // Asked for once: ESP-IDF logs an error for every further attempt.
    static bool available = false;
    if (available) {
        return true;
    }
    const int installFlags = CONFIG_KNX_TP1_BITBANG_ISR_SERVICE_FLAGS | ESP_INTR_FLAG_IRAM;

    const auto installResult = gpio_install_isr_service(installFlags);
    available = installResult == ESP_OK || installResult == ESP_ERR_INVALID_STATE;
    return available;
}

bool installRxEdgeIsr(void* opaque, knx_timer_gpio_hal_gpio_edge_isr_t isr, void* isr_context)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
    if (!context || context->rxPin < 0) {
        return false;
    }

    context->rxEdgeIsr = isr;
    context->rxEdgeIsrContext = isr_context;

    if (!ensureGpioIsrService()) {
        return false;
    }

    // The ISR core's handler is registered directly: no shim between the GPIO
    // ISR service and onRxEdge(), which timestamps the edge.
    return gpio_isr_handler_add(static_cast<gpio_num_t>(context->rxPin), isr, isr_context) == ESP_OK;
}

void removeRxEdgeIsr(void* opaque)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
    if (!context || context->rxPin < 0) {
        return;
    }

    (void)gpio_isr_handler_remove(static_cast<gpio_num_t>(context->rxPin));
    context->rxEdgeIsr = nullptr;
    context->rxEdgeIsrContext = nullptr;
}

bool configureStatusPin(void* opaque, int status_pin, bool enable_pullup)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
    if (!context || status_pin < 0) {
        return false;
    }

    gpio_config_t status{};
    status.pin_bit_mask = (1ULL << static_cast<uint32_t>(status_pin));
    status.mode = GPIO_MODE_INPUT;
    status.pull_up_en = enable_pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    status.pull_down_en = GPIO_PULLDOWN_DISABLE;
    // Both edges: loss and return of the signal are equally interesting.
    status.intr_type = GPIO_INTR_ANYEDGE;
    if (gpio_config(&status) != ESP_OK) {
        return false;
    }

    context->statusPin = status_pin;
    return true;
}

bool installStatusEdgeIsr(void* opaque, knx_timer_gpio_hal_gpio_edge_isr_t isr, void* isr_context)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
    if (!context || context->statusPin < 0) {
        return false;
    }

    context->statusEdgeIsr = isr;
    context->statusEdgeIsrContext = isr_context;

    if (!ensureGpioIsrService()) {
        return false;
    }

    return gpio_isr_handler_add(static_cast<gpio_num_t>(context->statusPin), onStatusEdge, context) == ESP_OK;
}

void removeStatusEdgeIsr(void* opaque)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
    if (!context || context->statusPin < 0) {
        return;
    }

    (void)gpio_isr_handler_remove(static_cast<gpio_num_t>(context->statusPin));
    context->statusEdgeIsr = nullptr;
    context->statusEdgeIsrContext = nullptr;
}

bool startTimer(void* opaque,
                knx_timer_gpio_hal_timer_alarm_cb_t alarm_cb,
                void* alarm_context)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
    if (!context || !alarm_cb) {
        return false;
    }

    context->timerAlarmCb = alarm_cb;
    context->timerAlarmContext = alarm_context;

    if (!context->timer) {
        gptimer_config_t config{};
        config.clk_src       = GPTIMER_CLK_SRC_DEFAULT;
        config.direction     = GPTIMER_COUNT_UP;
        config.resolution_hz = 1000000;
#if !KNX_TP1_BITBANG_TIMER_DIRECT
        config.intr_priority = kTimerInterruptLevel;
#endif

        if (gptimer_new_timer(&config, &context->timer) != ESP_OK) {
            return false;
        }

#if KNX_TP1_BITBANG_TIMER_DIRECT
        int groupId = 0;
        if (gptimer_get_group_id(context->timer, &groupId) != ESP_OK) {
            return false;
        }
        context->timerHw = TIMER_LL_GET_HW(groupId);

        if (gptimer_enable(context->timer) != ESP_OK) {
            return false;
        }

        // IRAM: the alarm must keep firing while the flash cache is off (NVS
        // commits), like the GPIO edge interrupt.
        const int intrFlags = ESP_INTR_FLAG_IRAM | (1 << kTimerInterruptLevel);
        if (esp_intr_alloc(soc_timg_gptimer_signals[groupId][espidf::kBitBangTimerIndex].irq_id,
                           intrFlags, onTimerInterrupt, context, &context->timerIntr) != ESP_OK) {
            return false;
        }
        timer_ll_clear_intr_status(context->timerHw, TIMER_LL_EVENT_ALARM(espidf::kBitBangTimerIndex));
        timer_ll_enable_intr(context->timerHw, TIMER_LL_EVENT_ALARM(espidf::kBitBangTimerIndex), true);
#else
        gptimer_event_callbacks_t callbacks{};
        callbacks.on_alarm = onTimerAlarm;
        if (gptimer_register_event_callbacks(context->timer, &callbacks, context) != ESP_OK) {
            return false;
        }

        if (gptimer_enable(context->timer) != ESP_OK) {
            return false;
        }
#endif
    }

    return gptimer_start(context->timer) == ESP_OK;
}

bool stopTimer(void* opaque)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
    if (!context || !context->timer) {
        return false;
    }

    return gptimer_stop(context->timer) == ESP_OK;
}

// Vtable entries for callers outside the ISR core, which uses
// EspIdfIsrHalPolicy instead. In IRAM because they may be called from ISRs.
bool IRAM_ATTR rearmTimerAbsUs(void* opaque, uint64_t alarm_time_us)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
#if KNX_TP1_BITBANG_TIMER_DIRECT
    timer_ll_set_alarm_value(context->timerHw, espidf::kBitBangTimerIndex, alarm_time_us);
    timer_ll_enable_alarm(context->timerHw, espidf::kBitBangTimerIndex, true);
    return true;
#else
    gptimer_alarm_config_t alarm{};
    alarm.alarm_count = alarm_time_us;
    return gptimer_set_alarm_action(context->timer, &alarm) == ESP_OK;
#endif
}

uint64_t IRAM_ATTR timerNowUs(void* opaque)
{
    auto* context = static_cast<EspIdfTimerGpioHalContext*>(opaque);
#if KNX_TP1_BITBANG_TIMER_DIRECT
    timer_ll_trigger_soft_capture(context->timerHw, espidf::kBitBangTimerIndex);
    return timer_ll_get_counter_value(context->timerHw, espidf::kBitBangTimerIndex);
#else
    uint64_t now = 0;
    (void)gptimer_get_raw_count(context->timer, &now);
    return now;
#endif
}

// Direct GPIO register writes: atomic, no cache miss, no function-call overhead.
void IRAM_ATTR setTxHighFast(void* opaque)
{
    espidf::writeGpioRegister(GPIO.out_w1ts, static_cast<EspIdfTimerGpioHalContext*>(opaque)->txPinMask);
}

void IRAM_ATTR setTxLowFast(void* opaque)
{
    espidf::writeGpioRegister(GPIO.out_w1tc, static_cast<EspIdfTimerGpioHalContext*>(opaque)->txPinMask);
}

int IRAM_ATTR readRxLevelFast(void* opaque)
{
    const auto* ctx = static_cast<const EspIdfTimerGpioHalContext*>(opaque);
    return (static_cast<int>(espidf::readGpioRegister(GPIO.in)) >> ctx->rxPin) & 1;
}

// Reachable from the status edge ISR, so IRAM like the rest of the fast reads.
int IRAM_ATTR readStatusLevelFast(void* opaque)
{
    const auto* ctx = static_cast<const EspIdfTimerGpioHalContext*>(opaque);
    if (ctx->statusPin < 0) {
        return 0;
    }
    return (static_cast<int>(espidf::readGpioRegister(GPIO.in)) >> ctx->statusPin) & 1;
}

} // namespace

extern "C" bool knx_timer_gpio_hal_make_espidf(knx_timer_gpio_hal_t* outHal)
{
    if (!outHal) {
        return false;
    }

    auto* context = new (std::nothrow) EspIdfTimerGpioHalContext{};
    if (!context) {
        return false;
    }

    outHal->context = context;
    outHal->ops.configure_pins = configurePins;
    outHal->ops.install_rx_edge_isr = installRxEdgeIsr;
    outHal->ops.remove_rx_edge_isr = removeRxEdgeIsr;
    outHal->ops.start_timer = startTimer;
    outHal->ops.stop_timer = stopTimer;
    outHal->ops.rearm_timer_abs_us = rearmTimerAbsUs;
    outHal->ops.timer_now_us = timerNowUs;
    outHal->ops.set_tx_high_fast = setTxHighFast;
    outHal->ops.set_tx_low_fast = setTxLowFast;
    outHal->ops.read_rx_level_fast = readRxLevelFast;
    outHal->ops.configure_status_pin = configureStatusPin;
    outHal->ops.install_status_edge_isr = installStatusEdgeIsr;
    outHal->ops.remove_status_edge_isr = removeStatusEdgeIsr;
    outHal->ops.read_status_level_fast = readStatusLevelFast;
    return true;
}

extern "C" bool knx_timer_gpio_hal_destroy_espidf(knx_timer_gpio_hal_t* hal)
{
    if (!hal || !hal->context) {
        return false;
    }

    auto* context = static_cast<EspIdfTimerGpioHalContext*>(hal->context);
    if (context->timer) {
#if KNX_TP1_BITBANG_TIMER_DIRECT
        if (context->timerIntr) {
            timer_ll_enable_intr(context->timerHw, TIMER_LL_EVENT_ALARM(espidf::kBitBangTimerIndex), false);
            timer_ll_clear_intr_status(context->timerHw, TIMER_LL_EVENT_ALARM(espidf::kBitBangTimerIndex));
            (void)esp_intr_free(context->timerIntr);
            context->timerIntr = nullptr;
        }
#endif
        (void)gptimer_stop(context->timer);
        (void)gptimer_disable(context->timer);
        (void)gptimer_del_timer(context->timer);
        context->timer = nullptr;
    }

    if (context->rxPin >= 0) {
        (void)gpio_isr_handler_remove(static_cast<gpio_num_t>(context->rxPin));
    }

    if (context->statusPin >= 0) {
        (void)gpio_isr_handler_remove(static_cast<gpio_num_t>(context->statusPin));
    }

    delete context;

    hal->context = nullptr;
    hal->ops = knx_timer_gpio_hal_ops_t{};
    return true;
}

#else

extern "C" bool knx_timer_gpio_hal_make_espidf(knx_timer_gpio_hal_t*)
{
    return false;
}

extern "C" bool knx_timer_gpio_hal_destroy_espidf(knx_timer_gpio_hal_t*)
{
    return false;
}

#endif
