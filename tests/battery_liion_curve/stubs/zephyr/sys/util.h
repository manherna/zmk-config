#pragma once
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
/* No devicetree on the host: the test builds the device instance itself. */
#define DT_INST_FOREACH_STATUS_OKAY(x)
