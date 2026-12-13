// hal_ffi.c
// Registration of the Pascal modules of hal_mcu_ffi.
#include "hal_ffi.h"
#include "hfi.h"

void hfi_register_gpio(void);
void hfi_register_uart(void);
void hfi_register_spi(void);
void hfi_register_i2c(void);
void hfi_register_adc(void);
void hfi_register_dac(void);
void hfi_register_pwm(void);
void hfi_register_timer(void);
void hfi_register_counter(void);
void hfi_register_irq(void);
void hfi_register_wdt(void);
void hfi_register_nvm(void);
void hfi_register_flash(void);
void hfi_register_rtc(void);
void hfi_register_can(void);
void hfi_register_rng(void);
void hfi_register_i2s(void);
void hfi_register_usb_cdc(void);
void hfi_register_dma(void);
void hfi_register_onewire(void);
void hfi_register_wifi(void);
void hfi_register_net(void);
void hfi_register_ble(void);
void hfi_register_bt_classic(void);
void hfi_register_sys(void);

void hal_ffi_register(void) {
#if HFI_WITH_GPIO
    hfi_register_gpio();
#endif
#if HFI_WITH_UART
    hfi_register_uart();
#endif
#if HFI_WITH_SPI
    hfi_register_spi();
#endif
#if HFI_WITH_I2C
    hfi_register_i2c();
#endif
#if HFI_WITH_ADC
    hfi_register_adc();
#endif
#if HFI_WITH_DAC
    hfi_register_dac();
#endif
#if HFI_WITH_PWM
    hfi_register_pwm();
#endif
#if HFI_WITH_TIMER
    hfi_register_timer();
#endif
#if HFI_WITH_COUNTER
    hfi_register_counter();
#endif
#if HFI_WITH_IRQ
    hfi_register_irq();
#endif
#if HFI_WITH_WDT
    hfi_register_wdt();
#endif
#if HFI_WITH_NVM
    hfi_register_nvm();
#endif
#if HFI_WITH_FLASH
    hfi_register_flash();
#endif
#if HFI_WITH_RTC
    hfi_register_rtc();
#endif
#if HFI_WITH_CAN
    hfi_register_can();
#endif
#if HFI_WITH_RNG
    hfi_register_rng();
#endif
#if HFI_WITH_I2S
    hfi_register_i2s();
#endif
#if HFI_WITH_USB_CDC
    hfi_register_usb_cdc();
#endif
#if HFI_WITH_DMA
    hfi_register_dma();
#endif
#if HFI_WITH_ONEWIRE
    hfi_register_onewire();
#endif
#if HFI_WITH_WIFI
    hfi_register_wifi();
#endif
#if HFI_WITH_NET
    hfi_register_net();
#endif
#if HFI_WITH_BLE
    hfi_register_ble();
#endif
#if HFI_WITH_BT_CLASSIC
    hfi_register_bt_classic();
#endif
#if HFI_WITH_SYS
    hfi_register_sys();
#endif
}
