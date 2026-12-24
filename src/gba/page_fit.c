#include <stdint.h>

extern uint32_t write_page(uint16_t page, const uint8_t *src);
extern uint32_t verify_page(uint16_t page, const uint8_t *src);

// 08022160. A check failure revives the page writing.
uint16_t program_page(uint32_t page, const uint8_t *src) {
    uint16_t status;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        status = write_page(page, src);
        if (!status) {
            status = verify_page(page, src);
            if (!status)
                break;
        }
    }
    return status;
}
