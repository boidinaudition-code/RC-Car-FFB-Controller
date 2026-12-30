#pragma once
#define ETS_GPIO_INTR_DISABLE() (sim::gpio_enabled=false)
#define ETS_GPIO_INTR_ENABLE() (sim::gpio_enabled=true)
#define ETS_GPIO_INTR_ATTACH(handler, arg) (sim::gpio=(handler))
