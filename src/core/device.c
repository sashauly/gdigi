#include "effects.h"
extern const Device rp150, rp155, rp250, rp255, rp355, rp500, rp1000, gnx4, gnx3000;
static const Device *const supported_devices[] = {
    &rp150, &rp155, &rp250, &rp255, &rp355, &rp500, &rp1000, &gnx4, &gnx3000
};
size_t gdigi_n_supported_devices(void) { return sizeof(supported_devices) / sizeof(supported_devices[0]); }
const Device *gdigi_supported_device(size_t index) { return index < gdigi_n_supported_devices() ? supported_devices[index] : NULL; }
const Device *gdigi_find_device(unsigned char family_id, unsigned char product_id)
{
    size_t i;
    for (i = 0; i < gdigi_n_supported_devices(); ++i)
        if (supported_devices[i]->family_id == family_id && supported_devices[i]->product_id == product_id) return supported_devices[i];
    return NULL;
}
