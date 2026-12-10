/* Host test for src/battery_liion_curve.c: compiles the real driver file
 * against stand-in Zephyr headers and a fake voltage source. */
#include <stdio.h>
#include <stdlib.h>

#define CONFIG_SENSOR_LOG_LEVEL 0
#define CONFIG_ZMK_BATTERY_LIION_CURVE_INIT_PRIORITY 91
#include "battery_liion_curve.c"

/* ---- fake voltage source ---- */
static int fake_mv[64];
static int fake_len, fake_pos, fake_err, sleeps, fetches;
static const struct device fake_source = {.name = "fake_vbatt"};

int sensor_sample_fetch_chan(const struct device *dev, enum sensor_channel chan) {
    if (dev != &fake_source || chan != SENSOR_CHAN_GAUGE_VOLTAGE) return -EINVAL;
    fetches++;
    return fake_err;
}
int sensor_channel_get(const struct device *dev, enum sensor_channel chan, struct sensor_value *v) {
    if (dev != &fake_source || chan != SENSOR_CHAN_GAUGE_VOLTAGE) return -EINVAL;
    int mv = fake_mv[fake_pos < fake_len ? fake_pos : fake_len - 1];
    fake_pos++;
    v->val1 = mv / 1000;
    v->val2 = (mv % 1000) * 1000;
    return 0;
}
void k_sleep(int ms) { (void)ms; sleeps++; }

static void feed(const int *mv, int n) {
    for (int i = 0; i < n; i++) fake_mv[i] = mv[i];
    fake_len = n; fake_pos = 0; fake_err = 0; sleeps = 0; fetches = 0;
}

/* ---- tiny test framework ---- */
static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static struct device make_dev(struct liion_curve_config *cfg, struct liion_curve_data *data) {
    struct device d = {.name = "vbatt_curve", .config = cfg, .data = data};
    return d;
}

int main(void) {
    /* 1. curve table is strictly descending in mV and pct */
    for (size_t i = 1; i < ARRAY_SIZE(curve); i++) {
        CHECK(curve[i].mv < curve[i - 1].mv, "curve mV not descending at %zu", i);
        CHECK(curve[i].pct < curve[i - 1].pct, "curve pct not descending at %zu", i);
    }

    /* 2. every table point maps to its own percentage */
    for (size_t i = 0; i < ARRAY_SIZE(curve); i++)
        CHECK(mv_to_pct(curve[i].mv) == curve[i].pct, "%d mV -> %d, want %d",
              curve[i].mv, mv_to_pct(curve[i].mv), curve[i].pct);

    /* 3. interpolation between points and clamping outside the table */
    CHECK(mv_to_pct(3845) == 52, "3845 -> %d, want 52", mv_to_pct(3845));
    CHECK(mv_to_pct(4175) == 97, "4175 -> %d, want 97", mv_to_pct(4175));
    CHECK(mv_to_pct(3440) == 2, "3440 -> %d, want 2", mv_to_pct(3440));
    CHECK(mv_to_pct(5000) == 100, "5000 -> %d", mv_to_pct(5000));
    CHECK(mv_to_pct(3269) == 0, "3269 -> %d", mv_to_pct(3269));
    CHECK(mv_to_pct(0) == 0, "0 -> %d", mv_to_pct(0));
    CHECK(mv_to_pct(-100) == 0, "-100 -> %d", mv_to_pct(-100));

    /* 4. monotonic and within 0..100 across the whole range */
    int prev = -1;
    for (int mv = 2500; mv <= 4500; mv++) {
        int p = mv_to_pct(mv);
        CHECK(p >= 0 && p <= 100, "%d mV out of range: %d", mv, p);
        CHECK(p >= prev, "not monotonic at %d mV (%d < %d)", mv, p, prev);
        prev = p;
    }

    /* 5. first fetch: highest of 3 samples wins (skips radio dips), sleeps between samples */
    struct liion_curve_config cfg = {.source = &fake_source, .samples = 3, .smoothing = 4};
    struct liion_curve_data data = {0};
    struct device dev = make_dev(&cfg, &data);
    CHECK(liion_curve_init(&dev) == 0, "init failed");
    feed((int[]){3700, 3850, 3800}, 3);
    CHECK(liion_curve_sample_fetch(&dev, SENSOR_CHAN_ALL) == 0, "fetch failed");
    CHECK(fetches == 3, "expected 3 source reads, got %d", fetches);
    CHECK(sleeps == 2, "expected 2 sleeps between samples, got %d", sleeps);
    CHECK(data.millivolts == 3850, "first reading %d mV, want 3850", data.millivolts);
    CHECK(data.state_of_charge == 55, "first SoC %d, want 55", data.state_of_charge);

    /* 6. channel_get reports what was fetched */
    struct sensor_value v;
    CHECK(liion_curve_channel_get(&dev, SENSOR_CHAN_GAUGE_STATE_OF_CHARGE, &v) == 0 && v.val1 == 55 && v.val2 == 0,
          "SoC channel %d.%d", v.val1, v.val2);
    CHECK(liion_curve_channel_get(&dev, SENSOR_CHAN_GAUGE_VOLTAGE, &v) == 0 && v.val1 == 3 && v.val2 == 850000,
          "voltage channel %d.%06d", v.val1, v.val2);
    CHECK(liion_curve_channel_get(&dev, SENSOR_CHAN_AMBIENT_TEMP, &v) == -ENOTSUP, "unsupported get");
    CHECK(liion_curve_sample_fetch(&dev, SENSOR_CHAN_AMBIENT_TEMP) == -ENOTSUP, "unsupported fetch");

    /* 7. smoothing: one low reading moves the average by 1/4 of the difference */
    feed((int[]){3650, 3650, 3650}, 3);
    liion_curve_sample_fetch(&dev, SENSOR_CHAN_GAUGE_STATE_OF_CHARGE);
    CHECK(data.millivolts == 3800, "smoothed %d mV, want 3800", data.millivolts);
    CHECK(data.state_of_charge == 40, "smoothed SoC %d, want 40", data.state_of_charge);

    /* 8. a steady input converges to (within 1 mV of) the true voltage */
    for (int i = 0; i < 60; i++) { feed((int[]){3700}, 1); liion_curve_sample_fetch(&dev, SENSOR_CHAN_ALL); }
    CHECK(abs(data.millivolts - 3700) <= 1, "converged to %d mV, want ~3700", data.millivolts);
    for (int i = 0; i < 60; i++) { feed((int[]){4000}, 1); liion_curve_sample_fetch(&dev, SENSOR_CHAN_ALL); }
    CHECK(abs(data.millivolts - 4000) <= 1, "converged up to %d mV, want ~4000", data.millivolts);

    /* 9. a source error is returned and leaves the last good value untouched */
    int before_mv = data.millivolts, before_pct = data.state_of_charge;
    feed((int[]){3300}, 1);
    fake_err = -EIO;
    CHECK(liion_curve_sample_fetch(&dev, SENSOR_CHAN_ALL) == -EIO, "error not propagated");
    CHECK(data.millivolts == before_mv && data.state_of_charge == before_pct, "state changed on error");

    /* 10. smoothing = 1 and samples = 1 follow the input exactly, without sleeping */
    struct liion_curve_config raw_cfg = {.source = &fake_source, .samples = 1, .smoothing = 1};
    struct liion_curve_data raw_data = {0};
    struct device raw = make_dev(&raw_cfg, &raw_data);
    feed((int[]){4100}, 1); liion_curve_sample_fetch(&raw, SENSOR_CHAN_ALL);
    feed((int[]){3690}, 1); liion_curve_sample_fetch(&raw, SENSOR_CHAN_ALL);
    CHECK(raw_data.millivolts == 3690 && raw_data.state_of_charge == 10, "raw mode %d mV %d%%",
          raw_data.millivolts, raw_data.state_of_charge);
    CHECK(sleeps == 0, "samples=1 should not sleep, slept %d", sleeps);

    /* 11. init fails if the voltage source is missing */
    struct liion_curve_config bad_cfg = {.source = NULL, .samples = 3, .smoothing = 4};
    struct device bad = {.name = "bad", .config = &bad_cfg, .data = &raw_data};
    /* The stub device_is_ready() treats NULL as "not ready". */
    CHECK(liion_curve_init(&bad) == -ENODEV, "init with missing source should fail with -ENODEV");

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
