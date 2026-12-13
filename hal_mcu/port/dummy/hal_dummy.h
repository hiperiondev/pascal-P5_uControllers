/**
 * @file    hal_dummy.h
 * @brief   Simulation controls of the dummy port (Linux / POSIX host).
 *
 * @details
 * The HAL contract in hal_mcu.h describes what an application can do with a microcontroller.
 * It cannot describe how to feed a simulated microcontroller: to drive a pin from "outside",
 * to attach a virtual I2C sensor, to inject a CAN frame from another node or to make a
 * simulated central device connect over Bluetooth. This header declares those controls.
 *
 * Everything declared here belongs to the dummy port only. Portable application code must not
 * include this header; test programs, simulators and demos may.
 *
 * Environment variables read by the dummy port:
 *
 * | Variable                 | Meaning                                                                    |
 * |--------------------------|----------------------------------------------------------------------------|
 * | HAL_DUMMY_DIR            | Data directory for NVM and flash files (default `$HOME/.hal_dummy`).       |
 * | HAL_DUMMY_TRACE          | `all` or a comma separated list of groups (`gpio,pwm`) to trace on stderr. |
 * | HAL_DUMMY_RESET          | `restart` (default) re-executes the image on a reset; `exit` ends it.       |
 * | HAL_DUMMY_UART0..3       | Backend of a UART: `stdio`, `pty`, `loop` or a device path.                 |
 * | HAL_DUMMY_USB_CDC        | Backend of the USB CDC device: `pty` (default), `stdio`, `loop` or a path.  |
 * | HAL_DUMMY_WIFI_IFACE     | Host network interface that provides the WiFi addresses.                    |
 * | HAL_DUMMY_WIFI_SSID      | SSID of one extra simulated network added to the scan results.              |
 * | HAL_DUMMY_BT_SPP         | `echo` (default) simulates a paired host that echoes; `none` disables it.   |
 * | HAL_DUMMY_I2S_OUT        | File that receives the raw samples written to the I2S transmitter.          |
 */

#ifndef HAL_DUMMY_H
#define HAL_DUMMY_H

#include "hal_mcu.h"

#ifdef __cplusplus
extern "C" {
#endif

#if HAL_ENABLE_GPIO
/** @defgroup hal_dummy_gpio Dummy GPIO controls
 *  @{
 */

/** @brief How an external circuit drives a pin. */
typedef enum {
    HAL_DUMMY_PIN_FLOAT, /**< Nothing drives the pin: the internal pull resistor decides the level. */
    HAL_DUMMY_PIN_LOW,   /**< The pin is driven to logic low. */
    HAL_DUMMY_PIN_HIGH   /**< The pin is driven to logic high. */
} hal_dummy_pin_drive_t;

/**
 * @brief Drives a pin from the outside, as a button, a sensor output or another chip would.
 * @details Edge and level interrupts attached to the pin fire when the resulting level changes.
 *          Pins armed with hal_sleep_wakeup_pin wake the system.
 * @param[in] pin   Pin number (0 .. HAL_DUMMY_PIN_COUNT - 1).
 * @param[in] drive External drive.
 * @return HAL_OK or HAL_ERR_INVALID_ARG for a pin that does not exist.
 */
hal_status_t hal_dummy_gpio_set_external(hal_pin_t pin, hal_dummy_pin_drive_t drive);

/**
 * @brief Reads the level that an output pin presents to the outside world.
 * @param[in]  pin   Pin number.
 * @param[out] level Level on the pad (the held level while hal_gpio_hold is active).
 * @return HAL_OK, HAL_ERR_INVALID_ARG for a bad pin or NULL, HAL_ERR_INVALID_STATE if the pin is
 *         not an output.
 */
hal_status_t hal_dummy_gpio_get_output(hal_pin_t pin, bool *level);

/** @} */
#endif /* HAL_ENABLE_GPIO */

#if HAL_ENABLE_UART
/** @defgroup hal_dummy_uart Dummy UART controls
 *  @{
 */

/**
 * @brief Delivers bytes to the receiver of a UART as if they had arrived on the RX line.
 * @param[in]  port   UART port (0 .. HAL_UART_COUNT - 1), initialized.
 * @param[in]  data   Bytes to deliver.
 * @param[in]  len    Number of bytes.
 * @param[out] stored Number of bytes that fitted in the receive buffer; may be NULL.
 * @return HAL_OK, HAL_ERR_INVALID_ARG or HAL_ERR_INVALID_STATE (port not initialized).
 */
hal_status_t hal_dummy_uart_inject(uint8_t port, const void *data, size_t len, size_t *stored);

/**
 * @brief Raises line errors on a UART (combination of HAL_UART_ERR_*) and reports the error event.
 * @param[in] port  UART port, initialized.
 * @param[in] flags Error flags to set.
 * @return HAL_OK, HAL_ERR_INVALID_ARG or HAL_ERR_INVALID_STATE.
 */
hal_status_t hal_dummy_uart_raise_errors(uint8_t port, uint32_t flags);

/** @} */
#endif /* HAL_ENABLE_UART */

#if HAL_ENABLE_SPI
/** @defgroup hal_dummy_spi Dummy SPI controls
 *  @{
 */

/** @brief A virtual SPI slave device identified by its chip select pin. */
typedef struct {
    /** Called when the chip select becomes active (may be NULL). */
    void (*on_select)(void *ctx);
    /** Called for every transfer while selected; fill @p rx (never NULL) with the bytes the device answers. */
    void (*on_transfer)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);
    /** Called when the chip select becomes inactive (may be NULL). */
    void (*on_deselect)(void *ctx);
    /** Context passed to the three functions. */
    void *ctx;
} hal_dummy_spi_device_t;

/**
 * @brief Attaches a virtual device to a bus. A bus without a device on a given chip select
 *        wires MOSI to MISO (loopback).
 * @param[in] bus    SPI bus (0 .. HAL_SPI_COUNT - 1).
 * @param[in] cs_pin Chip select pin of the device; HAL_PIN_NONE for a device that is always selected.
 * @param[in] dev    Device description; copied.
 * @return HAL_OK, HAL_ERR_INVALID_ARG, HAL_ERR_BUSY if the chip select already has a device,
 *         HAL_ERR_NO_MEM if the table is full.
 */
hal_status_t hal_dummy_spi_attach(uint8_t bus, hal_pin_t cs_pin, const hal_dummy_spi_device_t *dev);

/**
 * @brief Detaches a virtual device.
 * @param[in] bus    SPI bus.
 * @param[in] cs_pin Chip select pin given to hal_dummy_spi_attach.
 * @return HAL_OK or HAL_ERR_NOT_FOUND.
 */
hal_status_t hal_dummy_spi_detach(uint8_t bus, hal_pin_t cs_pin);

/**
 * @brief Acts as the bus master towards a bus configured with hal_spi_slave_init.
 * @details Waits for the slave to be armed with hal_spi_slave_transfer and exchanges
 *          min(@p len, slave length) bytes with it.
 * @param[in]  bus         SPI bus configured as slave.
 * @param[in]  mosi        Bytes the master sends; NULL sends zeros.
 * @param[out] miso        Bytes the slave answers; may be NULL.
 * @param[in]  len         Number of bytes the master clocks.
 * @param[out] transferred Bytes actually exchanged; may be NULL.
 * @param[in]  timeout_ms  Maximum wait for the slave to be armed.
 * @return HAL_OK, HAL_ERR_INVALID_STATE (bus not a slave) or HAL_ERR_TIMEOUT.
 */
hal_status_t hal_dummy_spi_slave_exchange(uint8_t bus, const void *mosi, void *miso, size_t len, size_t *transferred,
                                          uint32_t timeout_ms);

/** @} */
#endif /* HAL_ENABLE_SPI */

#if HAL_ENABLE_I2C
/** @defgroup hal_dummy_i2c Dummy I2C controls
 *  @{
 */

/**
 * @brief A virtual device on the I2C bus. All I2C controllers of the dummy port are wired to the
 *        same virtual bus.
 */
typedef struct {
    /** Called when a master writes @p len bytes to the device; return false to NACK. */
    bool (*on_write)(void *ctx, const uint8_t *data, size_t len);
    /** Called when a master reads; fill up to @p max bytes in @p buf and return how many. Missing bytes read as 0xFF.
     */
    size_t (*on_read)(void *ctx, uint8_t *buf, size_t max);
    /** Context passed to both functions. */
    void *ctx;
} hal_dummy_i2c_device_t;

/**
 * @brief Attaches a virtual device at a 7-bit address.
 * @details Two devices exist at start: a temperature sensor at 0x48 and a 256-byte EEPROM at
 *          0x50. They can be replaced by detaching them first.
 * @param[in] addr 7-bit address (0x08 .. 0x77).
 * @param[in] dev  Device description; copied.
 * @return HAL_OK, HAL_ERR_INVALID_ARG or HAL_ERR_BUSY if the address is taken.
 */
hal_status_t hal_dummy_i2c_attach(uint8_t addr, const hal_dummy_i2c_device_t *dev);

/**
 * @brief Removes the device at an address.
 * @param[in] addr 7-bit address.
 * @return HAL_OK or HAL_ERR_NOT_FOUND.
 */
hal_status_t hal_dummy_i2c_detach(uint8_t addr);

/**
 * @brief Sets the temperature that the simulated sensor at 0x48 reports.
 * @param[in] millicelsius Temperature in thousandths of a degree Celsius.
 */
void hal_dummy_i2c_set_temperature(int32_t millicelsius);

/** @} */
#endif /* HAL_ENABLE_I2C */

#if HAL_ENABLE_ADC
/** @defgroup hal_dummy_adc Dummy ADC controls
 *  @{
 */

/**
 * @brief Fixes the voltage seen on an analog pin. Without it, each pin shows a slow sine wave
 *        around the middle of the range with a phase that depends on the pin.
 * @param[in] pin Analog pin (0 .. HAL_DUMMY_ADC_CHANNELS - 1).
 * @param[in] mv  Voltage in millivolts.
 * @return HAL_OK or HAL_ERR_INVALID_ARG.
 */
hal_status_t hal_dummy_adc_set_mv(hal_pin_t pin, uint32_t mv);

/**
 * @brief Returns an analog pin to the default sine wave.
 * @param[in] pin Analog pin.
 * @return HAL_OK or HAL_ERR_INVALID_ARG.
 */
hal_status_t hal_dummy_adc_clear(hal_pin_t pin);

/**
 * @brief Fixes the values of the internal channels (temperature sensor, supply and battery).
 * @param[in] temp_cdeg Chip temperature in hundredths of a degree Celsius.
 * @param[in] vdd_mv    Supply voltage in millivolts.
 * @param[in] vbat_mv   Battery voltage in millivolts.
 */
void hal_dummy_adc_set_internal(int32_t temp_cdeg, uint32_t vdd_mv, uint32_t vbat_mv);

/** @} */
#endif /* HAL_ENABLE_ADC */

#if HAL_ENABLE_DAC
/** @defgroup hal_dummy_dac Dummy DAC controls
 *  @{
 */

/**
 * @brief Reads what a DAC channel outputs.
 * @param[in]  channel DAC channel.
 * @param[out] raw     Raw value written (may be NULL).
 * @param[out] mv      Output voltage in millivolts (may be NULL).
 * @return HAL_OK, HAL_ERR_INVALID_ARG or HAL_ERR_INVALID_STATE (channel not enabled).
 */
hal_status_t hal_dummy_dac_get(uint8_t channel, uint32_t *raw, uint32_t *mv);

/** @} */
#endif /* HAL_ENABLE_DAC */

#if HAL_ENABLE_PWM
/** @defgroup hal_dummy_pwm Dummy PWM controls
 *  @{
 */

/** @brief State of a PWM output as seen on its pin. */
typedef struct {
    hal_pin_t pin;         /**< Output pin. */
    hal_pin_t pin_low;     /**< Complementary pin or HAL_PIN_NONE. */
    uint32_t freq_hz;      /**< Output frequency. */
    uint32_t duty;         /**< Raw duty value. */
    uint32_t max_duty;     /**< Maximum raw duty value. */
    uint32_t dead_time_ns; /**< Dead time of a complementary pair. */
    bool inverted;         /**< true if the polarity is inverted. */
    bool running;          /**< false while the output is stopped. */
} hal_dummy_pwm_state_t;

/**
 * @brief Reads the state of the PWM output that drives a pin.
 * @param[in]  pin   Output pin (the main pin of the channel).
 * @param[out] state State of the output.
 * @return HAL_OK, HAL_ERR_INVALID_ARG or HAL_ERR_NOT_FOUND if no PWM drives the pin.
 */
hal_status_t hal_dummy_pwm_get(hal_pin_t pin, hal_dummy_pwm_state_t *state);

/** @} */
#endif /* HAL_ENABLE_PWM */

#if HAL_ENABLE_COUNTER
/** @defgroup hal_dummy_counter Dummy counter controls
 *  @{
 */

/**
 * @brief Sets the speed of the simulated pulse source that feeds a counter.
 * @details By default every counter sees 1000 pulses per second (a sensor or an encoder turning at a
 *          constant speed). A counter in BOTH mode counts two edges per pulse. A counter in
 *          QUADRATURE mode counts four edges per pulse and a negative rate counts downwards.
 * @param[in] pin            Counter input pin.
 * @param[in] pulses_per_sec Pulses per second; negative values reverse a quadrature counter, 0 stops it.
 * @return HAL_OK or HAL_ERR_NOT_FOUND if no counter uses the pin.
 */
hal_status_t hal_dummy_counter_set_rate(hal_pin_t pin, int32_t pulses_per_sec);

/**
 * @brief Adds edges to a counter at once.
 * @param[in] pin   Counter input pin.
 * @param[in] edges Number of counted edges to add (negative values subtract).
 * @return HAL_OK or HAL_ERR_NOT_FOUND.
 */
hal_status_t hal_dummy_counter_add(hal_pin_t pin, int32_t edges);

/** @} */
#endif /* HAL_ENABLE_COUNTER */

#if HAL_ENABLE_IRQ
/** @defgroup hal_dummy_irq Dummy interrupt controls
 *  @{
 */

/**
 * @brief Raises an interrupt request, like writing to the software trigger register of an
 *        interrupt controller.
 * @details If the vector is enabled and has a handler it runs immediately in the emulated
 *          interrupt context; otherwise the request stays pending and runs when the vector is
 *          enabled and a handler is attached.
 * @param[in] irq Vector number (0 .. HAL_DUMMY_IRQ_COUNT - 1).
 * @return HAL_OK or HAL_ERR_INVALID_ARG.
 */
hal_status_t hal_dummy_irq_trigger(hal_irq_num_t irq);

/** @} */
#endif /* HAL_ENABLE_IRQ */

#if HAL_ENABLE_CAN
/** @defgroup hal_dummy_can Dummy CAN controls
 *  @{
 */

/** @brief Function that observes every frame that crosses the virtual CAN bus. */
typedef void (*hal_dummy_can_bus_hook_t)(const hal_can_frame_t *frame, void *arg);

/**
 * @brief Delivers a frame from an external node to every initialized controller.
 * @param[in] frame Frame to deliver.
 * @return HAL_OK or HAL_ERR_INVALID_ARG.
 */
hal_status_t hal_dummy_can_inject(const hal_can_frame_t *frame);

/**
 * @brief Registers a function that sees every frame sent by a controller of the port.
 * @param[in] hook Observer; NULL removes it.
 * @param[in] arg  Argument passed to @p hook.
 */
void hal_dummy_can_set_bus_hook(hal_dummy_can_bus_hook_t hook, void *arg);

/**
 * @brief Adds or removes an external node that acknowledges frames.
 * @details A frame needs an acknowledge from some other node. Another initialized controller or
 *          this virtual node provides it; without either, the transmission fails with
 *          HAL_ERR_IO and the transmit error counter rises, as on a real bus with one node.
 * @param[in] present true if the virtual node is connected.
 */
void hal_dummy_can_set_virtual_node(bool present);

/**
 * @brief Adds to the error counters of a controller (to provoke the error passive and bus-off states).
 * @param[in] port      CAN controller.
 * @param[in] tx_errors Transmit errors to add.
 * @param[in] rx_errors Receive errors to add.
 * @return HAL_OK, HAL_ERR_INVALID_ARG or HAL_ERR_INVALID_STATE.
 */
hal_status_t hal_dummy_can_add_errors(uint8_t port, uint32_t tx_errors, uint32_t rx_errors);

/** @} */
#endif /* HAL_ENABLE_CAN */

#if HAL_ENABLE_USB_CDC
/** @defgroup hal_dummy_usb Dummy USB CDC controls
 *  @{
 */

/**
 * @brief Delivers bytes to the USB CDC device as if the host had written them.
 * @param[in]  data   Bytes to deliver.
 * @param[in]  len    Number of bytes.
 * @param[out] stored Bytes that fitted in the receive buffer; may be NULL.
 * @return HAL_OK or HAL_ERR_INVALID_STATE if the device is not started.
 */
hal_status_t hal_dummy_usb_cdc_inject(const void *data, size_t len, size_t *stored);

/** @} */
#endif /* HAL_ENABLE_USB_CDC */

#if HAL_ENABLE_ONEWIRE
/** @defgroup hal_dummy_onewire Dummy 1-Wire controls
 *  @{
 */

/** Number of virtual DS18B20 temperature sensors present on every simulated 1-Wire bus. */
#define HAL_DUMMY_ONEWIRE_DEVICES 2

/**
 * @brief Sets the temperature that a virtual DS18B20 reports at its next conversion.
 * @param[in] index        Device index (0 .. HAL_DUMMY_ONEWIRE_DEVICES - 1).
 * @param[in] millicelsius Temperature in thousandths of a degree Celsius (-55000 .. 125000).
 * @return HAL_OK or HAL_ERR_INVALID_ARG.
 */
hal_status_t hal_dummy_onewire_set_temperature(uint8_t index, int32_t millicelsius);

/** @} */
#endif /* HAL_ENABLE_ONEWIRE */

#if HAL_ENABLE_WIFI
/** @defgroup hal_dummy_wifi Dummy WiFi controls
 *  @{
 */

/**
 * @brief Simulates a client joining or leaving the access point of the port.
 * @param[in] joined true for a join (HAL_WIFI_EVENT_AP_STA_CONNECTED), false for a leave.
 * @return HAL_OK, or HAL_ERR_INVALID_STATE if the access point is not running or if a client leaves
 *         while none is joined.
 */
hal_status_t hal_dummy_wifi_sim_ap_client(bool joined);

/** @} */
#endif /* HAL_ENABLE_WIFI */

#if HAL_ENABLE_BLE
/** @defgroup hal_dummy_ble Dummy BLE controls
 *  @{
 */

/** @brief Function that sees every notification the simulated central device receives. */
typedef void (*hal_dummy_ble_notify_hook_t)(uint16_t char_handle, const uint8_t *data, size_t len, void *arg);

/**
 * @brief Makes a simulated central device connect to the local peripheral.
 * @details Requires that the port is advertising as connectable.
 * @return HAL_OK, HAL_ERR_INVALID_STATE (not advertising) or HAL_ERR_BUSY (already connected).
 */
hal_status_t hal_dummy_ble_sim_central_connect(void);

/**
 * @brief Disconnects the simulated central device.
 * @return HAL_OK or HAL_ERR_INVALID_STATE if nobody is connected.
 */
hal_status_t hal_dummy_ble_sim_central_disconnect(void);

/**
 * @brief The simulated central device writes a characteristic of the local service.
 * @param[in] char_handle Handle given by hal_ble_add_service.
 * @param[in] data        Value written.
 * @param[in] len         Length of the value.
 * @return HAL_OK, HAL_ERR_INVALID_STATE (not connected), HAL_ERR_NOT_FOUND or HAL_ERR_NOT_SUPPORTED
 *         if the characteristic does not accept writes.
 */
hal_status_t hal_dummy_ble_sim_central_write(uint16_t char_handle, const void *data, size_t len);

/**
 * @brief The simulated central device enables or disables notifications of a characteristic.
 * @param[in] char_handle Handle given by hal_ble_add_service.
 * @param[in] enable      true to subscribe.
 * @return HAL_OK, HAL_ERR_INVALID_STATE, HAL_ERR_NOT_FOUND or HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_dummy_ble_sim_central_subscribe(uint16_t char_handle, bool enable);

/**
 * @brief Registers the function that receives the notifications sent with hal_ble_notify.
 * @param[in] hook Observer; NULL removes it.
 * @param[in] arg  Argument passed to @p hook.
 */
void hal_dummy_ble_sim_set_notify_hook(hal_dummy_ble_notify_hook_t hook, void *arg);

/** @} */
#endif /* HAL_ENABLE_BLE */

#if HAL_ENABLE_BT_CLASSIC
/** @defgroup hal_dummy_bt Dummy Bluetooth classic controls
 *  @{
 */

/**
 * @brief Connects or disconnects the simulated paired host.
 * @param[in] connected true to open the SPP connection.
 * @return HAL_OK or HAL_ERR_INVALID_STATE if the Bluetooth is not started.
 */
hal_status_t hal_dummy_bt_spp_sim_connect(bool connected);

/**
 * @brief Delivers bytes from the simulated host to the SPP receiver.
 * @param[in]  data   Bytes to deliver.
 * @param[in]  len    Number of bytes.
 * @param[out] stored Bytes that fitted in the receive buffer; may be NULL.
 * @return HAL_OK or HAL_ERR_INVALID_STATE if there is no connection.
 */
hal_status_t hal_dummy_bt_spp_sim_send(const void *data, size_t len, size_t *stored);

/**
 * @brief Takes the bytes that the application sent to the simulated host.
 * @param[out] buf      Destination.
 * @param[in]  len      Capacity of @p buf.
 * @param[out] read_len Bytes copied.
 * @return HAL_OK or HAL_ERR_INVALID_ARG.
 */
hal_status_t hal_dummy_bt_spp_sim_recv(void *buf, size_t len, size_t *read_len);

/** @} */
#endif /* HAL_ENABLE_BT_CLASSIC */

#ifdef __cplusplus
}
#endif

#endif /* HAL_DUMMY_H */
