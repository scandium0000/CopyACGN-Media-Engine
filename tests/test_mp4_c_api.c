#include "cme/mp4.h"

int main(void) {
    cme_mp4_parser* parser = 0;
    cme_mp4_box box = {0};
    if (CME_MP4_FOURCC('f', 't', 'y', 'p') == 0U) return 1;
    if (cme_mp4_open(0, 0, &parser) != CME_STATUS_INVALID_ARGUMENT) return 2;
    if (parser != 0) return 3;
    if (cme_mp4_next_box(0, &box) != CME_STATUS_INVALID_ARGUMENT) return 4;
    cme_mp4_destroy(0);
    return 0;
}
