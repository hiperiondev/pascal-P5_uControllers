#include "example_regs.h"

#ifdef EXAMPLE_HOST_BUILD

// Host build only: the peripherals and the flash region are ordinary variables. They keep the zero
// value of static storage, so nothing here behaves like hardware; the point is that the rest of the
// port compiles and links against the same names that the real register map provides.

ex_gpio_regs_t ex_host_gpio[2];
ex_uart_regs_t ex_host_uart[2];
ex_spi_regs_t ex_host_spi0;
ex_i2c_regs_t ex_host_i2c0;
ex_adc_regs_t ex_host_adc;
ex_pwm_regs_t ex_host_pwm;
ex_tim_regs_t ex_host_tim;
ex_nvic_regs_t ex_host_nvic;
ex_wdt_regs_t ex_host_wdt;
ex_flash_regs_t ex_host_flashc;
ex_rng_regs_t ex_host_rng;
ex_sys_regs_t ex_host_sys;
ex_dac_regs_t ex_host_dac;
ex_cnt_regs_t ex_host_cnt;
ex_rtc_regs_t ex_host_rtc;
ex_dma_regs_t ex_host_dma;
ex_can_regs_t ex_host_can;
ex_i2s_regs_t ex_host_i2s;
ex_usb_regs_t ex_host_usb;
uint8_t ex_host_flash_mem[EX_FLASH_BYTES + EX_NVM_BYTES];

#endif // EXAMPLE_HOST_BUILD
