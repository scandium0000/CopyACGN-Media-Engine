#include "cme/mp4_fragment.h"

int main(void) {
    cme_mp4_fragment_init* init = 0;
    cme_mp4_fragment* fragment = 0;
    cme_mp4_fragment_init_info init_info = {0};
    cme_mp4_fragment_info fragment_info = {0};
    uint32_t count = 0U;

    if (cme_mp4_fragment_init_open(0, 0, &init) != CME_STATUS_INVALID_ARGUMENT || init != 0)
        return 1;
    if (cme_mp4_fragment_open(0, 0, 0, &fragment) != CME_STATUS_INVALID_ARGUMENT || fragment != 0)
        return 2;
    if (cme_mp4_fragment_init_get_info(0, &init_info) != CME_STATUS_INVALID_ARGUMENT)
        return 3;
    if (cme_mp4_fragment_get_info(0, &fragment_info) != CME_STATUS_INVALID_ARGUMENT)
        return 4;
    if (cme_mp4_fragment_init_get_track_count(0, &count) != CME_STATUS_INVALID_ARGUMENT || count != 0U)
        return 5;
    if (cme_mp4_fragment_get_track_fragment_count(0, &count) != CME_STATUS_INVALID_ARGUMENT || count != 0U)
        return 6;
    return 0;
}
