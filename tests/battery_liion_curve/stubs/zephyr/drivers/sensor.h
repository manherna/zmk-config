#pragma once
#include <zephyr/device.h>
enum sensor_channel { SENSOR_CHAN_ALL, SENSOR_CHAN_GAUGE_VOLTAGE, SENSOR_CHAN_GAUGE_STATE_OF_CHARGE, SENSOR_CHAN_AMBIENT_TEMP };
struct sensor_value { int32_t val1; int32_t val2; };
struct sensor_driver_api {
    int (*sample_fetch)(const struct device *, enum sensor_channel);
    int (*channel_get)(const struct device *, enum sensor_channel, struct sensor_value *);
};
int sensor_sample_fetch_chan(const struct device *dev, enum sensor_channel chan);
int sensor_channel_get(const struct device *dev, enum sensor_channel chan, struct sensor_value *val);
