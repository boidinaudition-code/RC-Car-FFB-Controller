// ESP32-S3 only. One-shot after the sole USB client drains all transfers.
// No resume: physically disconnect G29 and reset the host between trials.
#include "hal/usb_dwc_ll.h"
void rc_led_suspend(void) {
    usb_dwc_ll_hprt_set_port_suspend(USB_DWC_LL_GET_HW(0));
}
bool rc_led_suspended(void) {
    return usb_dwc_ll_hprt_get_port_suspend(USB_DWC_LL_GET_HW(0));
}
