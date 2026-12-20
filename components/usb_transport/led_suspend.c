// Read only. The host controller continues generating SOF.
#include "hal/usb_dwc_ll.h"
bool rc_led_suspended(void) {
    return usb_dwc_ll_hprt_get_port_suspend(USB_DWC_LL_GET_HW(0));
}
