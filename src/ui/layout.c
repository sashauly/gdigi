#include "layout.h"
int gui_page_rows(const Device *device, int page)
{
    if (device->product_id == GNX3000 && page == 1) return 1;
    return device->product_id == RP355 ? 3 : 2;
}
