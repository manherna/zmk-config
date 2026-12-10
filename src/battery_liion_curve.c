/*
 * Battery state of charge from a Li-ion discharge curve.
 *
 * Wraps another battery sensor (here the Xiao's voltage divider, "vbatt") and
 * turns its voltage into a percentage with a lookup table instead of ZMK's
 * straight line. Each fetch takes a few quick samples and keeps the highest,
 * to skip dips caused by radio activity, then smooths the result with an
 * exponential moving average so the reported level doesn't jump around.
 */

#define DT_DRV_COMPAT zmk_battery_liion_curve

#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(battery_liion_curve, CONFIG_SENSOR_LOG_LEVEL);

struct curve_point {
    uint16_t mv;
    uint8_t pct;
};

/*
 * Generic Li-ion (LiCoO2) discharge curve at light load, highest voltage first.
 * Replace with measurements from your own cells for better accuracy.
 */
static const struct curve_point curve[] = {
    {4200, 100}, {4150, 95}, {4110, 90}, {4080, 85}, {4020, 80}, {3980, 75}, {3950, 70},
    {3910, 65},  {3870, 60}, {3850, 55}, {3840, 50}, {3820, 45}, {3800, 40}, {3790, 35},
    {3770, 30},  {3750, 25}, {3730, 20}, {3710, 15}, {3690, 10}, {3610, 5},  {3270, 0},
};

struct liion_curve_config {
    const struct device *source;
    uint8_t samples;
    uint8_t smoothing;
};

struct liion_curve_data {
    int32_t avg_mv_x16; /* moving average, in 1/16 mV for precision */
    bool have_avg;
    uint16_t millivolts;
    uint8_t state_of_charge;
};

static uint8_t mv_to_pct(int mv) {
    if (mv >= curve[0].mv) {
        return 100;
    }
    for (size_t i = 1; i < ARRAY_SIZE(curve); i++) {
        if (mv >= curve[i].mv) {
            const struct curve_point *hi = &curve[i - 1];
            const struct curve_point *lo = &curve[i];
            return lo->pct + (mv - lo->mv) * (hi->pct - lo->pct) / (hi->mv - lo->mv);
        }
    }
    return 0;
}

static int read_source_mv(const struct device *source, int *mv) {
    struct sensor_value val;
    int rc = sensor_sample_fetch_chan(source, SENSOR_CHAN_GAUGE_VOLTAGE);

    if (rc != 0) {
        return rc;
    }
    rc = sensor_channel_get(source, SENSOR_CHAN_GAUGE_VOLTAGE, &val);
    if (rc != 0) {
        return rc;
    }
    *mv = val.val1 * 1000 + val.val2 / 1000;
    return 0;
}

static int liion_curve_sample_fetch(const struct device *dev, enum sensor_channel chan) {
    const struct liion_curve_config *cfg = dev->config;
    struct liion_curve_data *data = dev->data;

    if (chan != SENSOR_CHAN_ALL && chan != SENSOR_CHAN_GAUGE_VOLTAGE &&
        chan != SENSOR_CHAN_GAUGE_STATE_OF_CHARGE) {
        return -ENOTSUP;
    }

    int best_mv = 0;
    for (int i = 0; i < cfg->samples; i++) {
        int mv;
        int rc = read_source_mv(cfg->source, &mv);

        if (rc != 0) {
            LOG_DBG("Failed to read source voltage: %d", rc);
            return rc;
        }
        best_mv = MAX(best_mv, mv);
        if (i + 1 < cfg->samples) {
            k_sleep(K_MSEC(5));
        }
    }

    if (!data->have_avg) {
        data->avg_mv_x16 = best_mv * 16;
        data->have_avg = true;
    } else {
        data->avg_mv_x16 += (best_mv * 16 - data->avg_mv_x16) / cfg->smoothing;
    }

    data->millivolts = data->avg_mv_x16 / 16;
    data->state_of_charge = mv_to_pct(data->millivolts);
    LOG_DBG("Sampled %d mV, smoothed %d mV => %d%%", best_mv, data->millivolts,
            data->state_of_charge);
    return 0;
}

static int liion_curve_channel_get(const struct device *dev, enum sensor_channel chan,
                                   struct sensor_value *val) {
    const struct liion_curve_data *data = dev->data;

    switch (chan) {
    case SENSOR_CHAN_GAUGE_VOLTAGE:
        val->val1 = data->millivolts / 1000;
        val->val2 = (data->millivolts % 1000) * 1000;
        return 0;
    case SENSOR_CHAN_GAUGE_STATE_OF_CHARGE:
        val->val1 = data->state_of_charge;
        val->val2 = 0;
        return 0;
    default:
        return -ENOTSUP;
    }
}

static const struct sensor_driver_api liion_curve_api = {
    .sample_fetch = liion_curve_sample_fetch,
    .channel_get = liion_curve_channel_get,
};

static int liion_curve_init(const struct device *dev) {
    const struct liion_curve_config *cfg = dev->config;

    if (!device_is_ready(cfg->source)) {
        LOG_ERR("Voltage source %s is not ready", cfg->source->name);
        return -ENODEV;
    }
    return 0;
}

#define LIION_CURVE_INST(n)                                                                        \
    BUILD_ASSERT(DT_INST_PROP(n, samples) >= 1, "samples must be at least 1");                     \
    BUILD_ASSERT(DT_INST_PROP(n, smoothing) >= 1, "smoothing must be at least 1");                 \
    static struct liion_curve_data liion_curve_data_##n;                                           \
    static const struct liion_curve_config liion_curve_config_##n = {                              \
        .source = DEVICE_DT_GET(DT_INST_PHANDLE(n, voltage_source)),                               \
        .samples = DT_INST_PROP(n, samples),                                                       \
        .smoothing = DT_INST_PROP(n, smoothing),                                                   \
    };                                                                                             \
    DEVICE_DT_INST_DEFINE(n, liion_curve_init, NULL, &liion_curve_data_##n,                        \
                          &liion_curve_config_##n, POST_KERNEL,                                    \
                          CONFIG_ZMK_BATTERY_LIION_CURVE_INIT_PRIORITY, &liion_curve_api);

DT_INST_FOREACH_STATUS_OKAY(LIION_CURVE_INST)
