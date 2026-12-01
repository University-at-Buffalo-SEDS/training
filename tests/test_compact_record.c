#include "compact_record.h"
#include "launch_detector.h"
#include "usb_protocol.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    uint8_t page[256];
    const uint32_t session = 0x12345678;
    const sensor_raw values = {
        .flags = 0x3f,
        .accel = {-32768, 0, 32767},
        .gyro = {1, -2, 3},
        .pressure_adc = 0xffffff,
        .temperature_adc = 0x010203,
        .baro_age_us = 30000,
    };

    compact_page_init(page, session);
    logger_record first, second, decoded;
    record_raw(&first, 4200, UINT64_C(42000000), &values);
    record_raw(&second, 4203, UINT64_C(42030000), &values);
    assert(compact_page_add(page, &first, 0));
    assert(compact_page_add(page, &second, LAUNCH_DESCENT));
    assert(!memcmp(page, "DRP2", 4) && page[4] == 2 && page[5] == 2);
    assert(page[6] == LAUNCH_DESCENT && page[7] == 1);
    assert(page[20] == 0x78 && page[23] == 0x12);
    assert(page[76] == 30 && page[77] == 0 && page[78] == 3 && page[79] == 0);

    compact_page_seal(page);
    assert(!compact_page_valid(page, session)); /* CRC alone does not commit. */
    memset(page + 252, 0, 4);
    assert(compact_page_valid(page, session));
    assert(!compact_page_valid(page, session + 1));
    assert(compact_page_raw(page, 0, &decoded) && !memcmp(&decoded, &first, sizeof decoded));
    assert(compact_page_raw(page, 1, &decoded) && !memcmp(&decoded, &second, sizeof decoded));
    assert(!compact_page_raw(page, 2, &decoded));
    page[100] ^= 1;
    assert(!compact_page_valid(page, session));
}
