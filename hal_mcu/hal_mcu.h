/**
 * @file    hal_mcu.h
 * @brief   Interfaz portable de la capa de abstracción de hardware (HAL) para microcontroladores.
 * @version 3.2.0
 *
 * @details
 * Este archivo es el **contrato** de la HAL. No contiene código de ningún fabricante ni
 * depende de ningún SDK. Cada plataforma (port) implementa en su propio .c las funciones
 * *primitivas* declaradas aquí y define sus capacidades en `hal_port_config.h`
 * (ver `hal_port_config_template.h` para la lista completa de macros).
 *
 * - **Primitivas** (declaradas sin cuerpo): las implementa el port (p. ej. hal_port_avr.c,
 *   hal_port_stm32.c, hal_port_rp2040.c, hal_port_esp32.c, hal_port_nrf52.c, hal_port_samd.c,
 *   hal_port_msp430.c, hal_port_pic.c). Si el hardware no tiene la función, devuelven
 *   @ref HAL_ERR_NOT_SUPPORTED.
 * - **Auxiliares** (`static inline`): se construyen sobre las primitivas. No se portan.
 *
 * | Macro               | Sección                                                         |
 * |---------------------|-----------------------------------------------------------------|
 * | HAL_ENABLE_GPIO     | Entradas/salidas digitales, interrupciones de pin, puertos      |
 * | HAL_ENABLE_UART     | Comunicación serie asíncrona (callbacks, RS-485, errores)       |
 * | HAL_ENABLE_SPI      | Bus SPI maestro y esclavo, transacciones, modo asíncrono        |
 * | HAL_ENABLE_I2C      | Bus I2C maestro y esclavo                                       |
 * | HAL_ENABLE_ADC      | Conversión analógico-digital, ráfagas y sensores internos       |
 * | HAL_ENABLE_DAC      | Conversión digital-analógica                                    |
 * | HAL_ENABLE_PWM      | PWM, frecuencia variable y salidas complementarias              |
 * | HAL_ENABLE_TIMER    | Tiempo, retardos, temporizadores y utilidades de pin por tiempo |
 * | HAL_ENABLE_COUNTER  | Contador de pulsos y encoder en cuadratura por hardware         |
 * | HAL_ENABLE_IRQ      | Secciones críticas, contexto ISR, vectores y prioridades        |
 * | HAL_ENABLE_WDT      | Watchdog (con ventana y aviso previo opcionales)                |
 * | HAL_ENABLE_NVM      | Almacenamiento clave-valor no volátil                           |
 * | HAL_ENABLE_FLASH    | Flash/EEPROM cruda por regiones (bootloader, OTA, registros)    |
 * | HAL_ENABLE_RTC      | Reloj de tiempo real, alarmas y conversión a tiempo Unix        |
 * | HAL_ENABLE_CAN      | Bus CAN 2.0A/2.0B y CAN FD, filtros y estado del bus            |
 * | HAL_ENABLE_RNG      | Generador de números aleatorios (TRNG)                          |
 * | HAL_ENABLE_I2S      | Audio digital I2S                                               |
 * | HAL_ENABLE_USB_CDC  | Puerto serie virtual USB (dispositivo CDC)                      |
 * | HAL_ENABLE_DMA      | Copias de memoria por DMA                                       |
 * | HAL_ENABLE_ONEWIRE  | Bus 1-Wire (sensores Dallas/Maxim)                              |
 * | HAL_ENABLE_WIFI     | WiFi 802.11: estación, access point, escaneo, estado            |
 * | HAL_ENABLE_NET      | Sockets TCP/UDP sobre la interfaz de red activa                 |
 * | HAL_ENABLE_BLE      | Bluetooth Low Energy: periférico (GATT) y central               |
 * | HAL_ENABLE_BT_CLASSIC | Bluetooth clásico, perfil SPP (puerto serie virtual)          |
 * | HAL_ENABLE_SYS      | Sistema: inicio, reset, UID, frecuencia, sueño, memoria retenida|
 *
 * @par Reglas del contrato
 * - Requiere C99 o superior (o C++ con `extern "C"`). Sin malloc obligatorio: el estado de cada
 *   periférico vive en estructuras del llamador (campo `priv`, reservado al port) o en memoria
 *   que el port documente.
 * - Ningún tipo ni código de error de la plataforma sale del port: todo es @ref hal_status_t.
 * - Un pin es un @ref hal_pin_t lógico; el port lo traduce al pin físico (ver su documentación).
 *   @ref HAL_PIN_NONE significa "no se usa"; @ref HAL_PIN_DEFAULT significa "usa el pin por
 *   defecto del periférico" (MCU con pines fijos o con asignación por defecto).
 * - En toda estructura de configuración, **0 es el valor por defecto**. Conviene inicializarlas
 *   con `= {0}` y rellenar solo lo necesario. Los campos de pin opcionales solo se leen cuando
 *   otro campo los activa, o se indica que deben valer HAL_PIN_NONE.
 * - Lo que una plataforma no puede hacer devuelve @ref HAL_ERR_NOT_SUPPORTED. Nunca falla en silencio.
 * - Los argumentos NULL o fuera de rango devuelven @ref HAL_ERR_INVALID_ARG.
 * - Todo callback indica en qué contexto se ejecuta (ver cada sección).
 * - Las funciones marcadas "ISR-safe" pueden llamarse desde una interrupción. El resto, no.
 * - WIFI, NET, BLE y BT_CLASSIC son conectividad, no periféricos de un chip concreto: un port
 *   puede implementarlas con una radio integrada en el propio MCU (ESP32, nRF52, CYW43439 de la
 *   Pico W, STM32WB) o controlando un módulo externo por UART/SPI (p. ej. un módulo WiFi con
 *   firmware AT, un HC-05/HC-06 de Bluetooth clásico o un HM-10/AT-09 de BLE). La aplicación no
 *   distingue un caso del otro: siempre ve la misma hal_wifi_t / hal_ble_t.
 *
 * @warning Las funciones de la HAL no son reentrantes sobre un mismo periférico salvo que el
 *          port lo indique. Para acceso desde ISR y tarea, usar las secciones críticas.
 *
 * @par Historial
 * - 3.2.0: bit operations on 32-bit words (hal_bit_and, hal_bit_or, hal_bit_xor, hal_bit_not,
 *          hal_bit_shl, hal_bit_shr, hal_bit_sar, hal_bit_rol, hal_bit_ror, hal_bit_test,
 *          hal_bit_set, hal_bit_clear, hal_bit_toggle, hal_bit_field_mask, hal_bit_extract,
 *          hal_bit_insert, hal_bit_count). They are `static inline` helpers with a defined
 *          result for every argument, so no port has to implement them. Additive change.
 * - 3.1.0: nuevas secciones WIFI, NET, BLE y BT_CLASSIC (conectividad: estación/access point,
 *          sockets TCP/UDP, GATT periférico/central, SPP). Capacidades nuevas: HAL_HAS_WIFI,
 *          HAL_HAS_WIFI_AP, HAL_HAS_WIFI_STA_AP, HAL_HAS_NET_SOCKETS, HAL_HAS_BLE,
 *          HAL_HAS_BLE_PERIPHERAL, HAL_HAS_BLE_CENTRAL, HAL_HAS_BT_CLASSIC. Tipo hal_ipv4_t.
 *          Cambio aditivo, sin romper compatibilidad: todas las secciones nuevas se desactivan
 *          solas (HAL_ERR_NOT_SUPPORTED) en un port que no defina sus capacidades.
 * - 3.0.0: nuevas secciones COUNTER, FLASH, I2S, USB_CDC, DMA y ONEWIRE; UART con callbacks,
 *          RS-485 y errores; SPI esclavo, select/deselect y modo asíncrono; I2C esclavo;
 *          ADC con referencia, ráfagas y calibración; PWM complementario y frecuencia variable;
 *          WDT con ventana; RTC con alarmas y tiempo Unix; CAN FD y filtros; modos de sueño
 *          IDLE/HIBERNATE; memoria retenida; utilidades CRC8/CRC16; códigos de error nuevos.
 *          Cambios incompatibles: layout de hal_uart_config_t, hal_spi_dev_config_t,
 *          hal_adc_config_t, hal_gpio_config_t, hal_can_config_t y hal_can_frame_t;
 *          hal_wdt_start pasa a ser auxiliar (la primitiva es hal_wdt_init);
 *          valores por defecto del buffer UART reducidos para MCU de poca RAM.
 */

#ifndef HAL_MCU_H
#define HAL_MCU_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* Nombre de la plataforma y capacidades: las define el port (ver hal_port_config_template.h). */
#include "hal_port_config.h"

/* ========================================================================== */
/*  Secciones (definir en 0 antes de incluir para excluirlas)                  */
/*  Un MCU con poca memoria debe desactivar las secciones que no use.          */
/* ========================================================================== */

#ifndef HAL_ENABLE_GPIO
#define HAL_ENABLE_GPIO 1
#endif
#ifndef HAL_ENABLE_UART
#define HAL_ENABLE_UART 1
#endif
#ifndef HAL_ENABLE_SPI
#define HAL_ENABLE_SPI 1
#endif
#ifndef HAL_ENABLE_I2C
#define HAL_ENABLE_I2C 1
#endif
#ifndef HAL_ENABLE_ADC
#define HAL_ENABLE_ADC 1
#endif
#ifndef HAL_ENABLE_DAC
#define HAL_ENABLE_DAC 1
#endif
#ifndef HAL_ENABLE_PWM
#define HAL_ENABLE_PWM 1
#endif
#ifndef HAL_ENABLE_TIMER
#define HAL_ENABLE_TIMER 1
#endif
#ifndef HAL_ENABLE_COUNTER
#define HAL_ENABLE_COUNTER 1
#endif
#ifndef HAL_ENABLE_IRQ
#define HAL_ENABLE_IRQ 1
#endif
#ifndef HAL_ENABLE_WDT
#define HAL_ENABLE_WDT 1
#endif
#ifndef HAL_ENABLE_NVM
#define HAL_ENABLE_NVM 1
#endif
#ifndef HAL_ENABLE_FLASH
#define HAL_ENABLE_FLASH 1
#endif
#ifndef HAL_ENABLE_RTC
#define HAL_ENABLE_RTC 1
#endif
#ifndef HAL_ENABLE_CAN
#define HAL_ENABLE_CAN 1
#endif
#ifndef HAL_ENABLE_RNG
#define HAL_ENABLE_RNG 1
#endif
#ifndef HAL_ENABLE_I2S
#define HAL_ENABLE_I2S 1
#endif
#ifndef HAL_ENABLE_USB_CDC
#define HAL_ENABLE_USB_CDC 1
#endif
#ifndef HAL_ENABLE_DMA
#define HAL_ENABLE_DMA 1
#endif
#ifndef HAL_ENABLE_ONEWIRE
#define HAL_ENABLE_ONEWIRE 1
#endif
#ifndef HAL_ENABLE_WIFI
#define HAL_ENABLE_WIFI 1
#endif
#ifndef HAL_ENABLE_NET
#define HAL_ENABLE_NET 1
#endif
#ifndef HAL_ENABLE_BLE
#define HAL_ENABLE_BLE 1
#endif
#ifndef HAL_ENABLE_BT_CLASSIC
#define HAL_ENABLE_BT_CLASSIC 1
#endif
#ifndef HAL_ENABLE_SYS
#define HAL_ENABLE_SYS 1
#endif

/* ========================================================================== */
/*  Capacidades por defecto (el port las redefine en hal_port_config.h)         */
/*  Lo que no se define se considera "no".                                      */
/* ========================================================================== */

#ifndef HAL_PORT_NAME
#define HAL_PORT_NAME "desconocido"
#endif

/* ---- Periféricos presentes (1 = sí, 0 = no) ---- */
#ifndef HAL_HAS_DAC
#define HAL_HAS_DAC 0 /**< 1 si la plataforma tiene DAC. */
#endif
#ifndef HAL_HAS_RTC
#define HAL_HAS_RTC 0 /**< 1 si hay RTC (interno o externo) que conserve la hora. */
#endif
#ifndef HAL_HAS_CAN
#define HAL_HAS_CAN 0 /**< 1 si el port implementa CAN. */
#endif
#ifndef HAL_HAS_CAN_FD
#define HAL_HAS_CAN_FD 0 /**< 1 si el controlador CAN soporta CAN FD. */
#endif
#ifndef HAL_HAS_RNG
#define HAL_HAS_RNG 0 /**< 1 si hay TRNG (generador hardware). 0 = hal_rng_get devuelve HAL_ERR_NOT_SUPPORTED. */
#endif
#ifndef HAL_HAS_I2S
#define HAL_HAS_I2S 0 /**< 1 si hay controlador I2S. */
#endif
#ifndef HAL_HAS_USB_CDC
#define HAL_HAS_USB_CDC 0 /**< 1 si el MCU puede ser dispositivo USB CDC (puerto serie virtual). */
#endif
#ifndef HAL_HAS_DMA
#define HAL_HAS_DMA 0 /**< 1 si hay DMA utilizable para copias de memoria. */
#endif
#ifndef HAL_HAS_COUNTER
#define HAL_HAS_COUNTER 0 /**< 1 si hay contador de pulsos por hardware. */
#endif
#ifndef HAL_HAS_QUADRATURE
#define HAL_HAS_QUADRATURE 0 /**< 1 si el contador admite decodificación de encoder en cuadratura. */
#endif
#ifndef HAL_HAS_FLASH
#define HAL_HAS_FLASH 0 /**< 1 si el port expone memoria no volátil cruda (flash o EEPROM). */
#endif
#ifndef HAL_HAS_WIFI
#define HAL_HAS_WIFI 0 /**< 1 si hay interfaz WiFi, propia del MCU o por módulo externo controlado por el port. */
#endif
#ifndef HAL_HAS_WIFI_AP
#define HAL_HAS_WIFI_AP 0 /**< 1 si el WiFi admite modo access point (crear red propia), además de estación. */
#endif
#ifndef HAL_HAS_WIFI_STA_AP
#define HAL_HAS_WIFI_STA_AP 0 /**< 1 si el WiFi admite estación y access point a la vez (HAL_WIFI_MODE_STA_AP). */
#endif
#ifndef HAL_HAS_NET_SOCKETS
#define HAL_HAS_NET_SOCKETS 0 /**< 1 si el port expone sockets TCP/UDP (hal_net_*) sobre la interfaz de red activa. */
#endif
#ifndef HAL_HAS_BLE
#define HAL_HAS_BLE 0 /**< 1 si hay radio Bluetooth Low Energy, propia del MCU o por módulo externo. */
#endif
#ifndef HAL_HAS_BLE_PERIPHERAL
#define HAL_HAS_BLE_PERIPHERAL                                                                                         \
    0 /**< 1 si la pila BLE puede anunciarse y aceptar conexiones (rol periférico/GATT server). */
#endif
#ifndef HAL_HAS_BLE_CENTRAL
#define HAL_HAS_BLE_CENTRAL 0 /**< 1 si la pila BLE puede escanear y conectarse a otros dispositivos (rol central). */
#endif
#ifndef HAL_HAS_BT_CLASSIC
#define HAL_HAS_BT_CLASSIC 0 /**< 1 si hay Bluetooth clásico con perfil SPP (puerto serie virtual). */
#endif

/* ---- Funciones opcionales dentro de un periférico ---- */
#ifndef HAL_HAS_WDT_STOP
#define HAL_HAS_WDT_STOP 0 /**< 1 si el watchdog puede detenerse; 0 si es irreversible (p. ej. IWDG de STM32). */
#endif
#ifndef HAL_HAS_WDT_WINDOW
#define HAL_HAS_WDT_WINDOW 0 /**< 1 si el watchdog admite modo ventana (alimentar demasiado pronto reinicia). */
#endif
#ifndef HAL_HAS_WDT_EARLY_WARNING
#define HAL_HAS_WDT_EARLY_WARNING 0 /**< 1 si el watchdog puede generar una interrupción antes de reiniciar. */
#endif
#ifndef HAL_HAS_RESET_CAUSE
#define HAL_HAS_RESET_CAUSE 0 /**< 1 si el hardware registra la causa del último reset. */
#endif
#ifndef HAL_HAS_SLEEP_WAKEUP
#define HAL_HAS_SLEEP_WAKEUP 0 /**< 1 si se pueden configurar fuentes de despertar (pin, temporizador). */
#endif
#ifndef HAL_HAS_RETAINED
#define HAL_HAS_RETAINED 0 /**< 1 si hay memoria que sobrevive al reset o al sueño profundo. */
#endif
#ifndef HAL_HAS_ADC_INTERNAL
#define HAL_HAS_ADC_INTERNAL 0 /**< 1 si hay sensor de temperatura o referencia interna medibles por ADC. */
#endif
#ifndef HAL_HAS_ADC_CAL
#define HAL_HAS_ADC_CAL 0 /**< 1 si el ADC tiene calibración de fábrica aprovechable (hal_adc_read_mv_cal). */
#endif
#ifndef HAL_HAS_IRQ_PRIORITY
#define HAL_HAS_IRQ_PRIORITY 0 /**< 1 si el controlador de interrupciones admite prioridades. */
#endif
#ifndef HAL_HAS_GPIO_PORT
#define HAL_HAS_GPIO_PORT 0 /**< 1 si se pueden leer/escribir varios pines de un puerto a la vez. */
#endif
#ifndef HAL_HAS_GPIO_HOLD
#define HAL_HAS_GPIO_HOLD 0 /**< 1 si un pin puede conservar su nivel durante el sueño profundo. */
#endif
#ifndef HAL_HAS_UART_RS485
#define HAL_HAS_UART_RS485 0 /**< 1 si el UART gestiona el pin DE de RS-485 (por hardware o por el port). */
#endif
#ifndef HAL_HAS_SPI_SLAVE
#define HAL_HAS_SPI_SLAVE 0 /**< 1 si el SPI puede funcionar como esclavo. */
#endif
#ifndef HAL_HAS_SPI_ASYNC
#define HAL_HAS_SPI_ASYNC 0 /**< 1 si hay transferencias SPI no bloqueantes (típicamente con DMA). */
#endif
#ifndef HAL_HAS_I2C_SLAVE
#define HAL_HAS_I2C_SLAVE 0 /**< 1 si el I2C puede funcionar como esclavo. */
#endif
#ifndef HAL_HAS_PWM_COMPLEMENTARY
#define HAL_HAS_PWM_COMPLEMENTARY 0 /**< 1 si hay salidas PWM complementarias con tiempo muerto. */
#endif
#ifndef HAL_HAS_RTC_ALARM
#define HAL_HAS_RTC_ALARM 0 /**< 1 si el RTC genera alarmas (y puede despertar el sistema). */
#endif

/* ---- Comportamiento ---- */
#ifndef HAL_TIMER_CB_IN_ISR
#define HAL_TIMER_CB_IN_ISR 0 /**< 1 si los callbacks de temporizador se ejecutan en ISR; 0 si en tarea. */
#endif
#ifndef HAL_NVM_KEY_MAX
#define HAL_NVM_KEY_MAX 15 /**< Longitud máxima de clave NVM. */
#endif
#ifndef HAL_UART_RX_BUF_DEFAULT
#define HAL_UART_RX_BUF_DEFAULT 128 /**< Buffer RX por defecto cuando la configuración indica 0. */
#endif
#ifndef HAL_UART_RX_BUF_MIN
#define HAL_UART_RX_BUF_MIN 16 /**< Mínimo admitido para el buffer RX. */
#endif
#ifndef HAL_CAN_MAX_DATA
#if HAL_HAS_CAN_FD
#define HAL_CAN_MAX_DATA 64 /**< Bytes de datos máximos de una trama CAN (8 clásico, 64 FD). */
#else
#define HAL_CAN_MAX_DATA 8
#endif
#endif
#ifndef HAL_RETAINED_WORDS
#define HAL_RETAINED_WORDS 0 /**< Número de palabras de 32 bits de memoria retenida (0 si no hay). */
#endif
#ifndef HAL_FLASH_REGIONS
#define HAL_FLASH_REGIONS 1 /**< Número de regiones de flash que expone el port. */
#endif
#ifndef HAL_IRQ_PRIORITY_LEVELS
#define HAL_IRQ_PRIORITY_LEVELS 0 /**< Niveles de prioridad distintos (0 si no hay prioridades). */
#endif
#ifndef HAL_WIFI_SSID_MAX
#define HAL_WIFI_SSID_MAX 32 /**< Longitud máxima de un SSID, en caracteres (límite del estándar 802.11). */
#endif
#ifndef HAL_WIFI_PASS_MAX
#define HAL_WIFI_PASS_MAX 63 /**< Longitud máxima de una contraseña WPA/WPA2 (el estándar admite hasta 63). */
#endif
#ifndef HAL_BLE_MAX_CONN
#define HAL_BLE_MAX_CONN 1 /**< Conexiones BLE simultáneas que admite el port como periférico. */
#endif
#ifndef HAL_BLE_ADV_DATA_MAX
#define HAL_BLE_ADV_DATA_MAX 31 /**< Bytes máximos de datos de advertising (31 en BLE 4.x legacy). */
#endif

/* ---- Número de instancias (para validar índices y dimensionar tablas) ---- */
#ifndef HAL_UART_COUNT
#define HAL_UART_COUNT 1 /**< Puertos UART disponibles. */
#endif
#ifndef HAL_SPI_COUNT
#define HAL_SPI_COUNT 1 /**< Buses SPI disponibles. */
#endif
#ifndef HAL_I2C_COUNT
#define HAL_I2C_COUNT 1 /**< Buses I2C disponibles. */
#endif
#ifndef HAL_CAN_COUNT
#define HAL_CAN_COUNT 0 /**< Controladores CAN disponibles. */
#endif
#ifndef HAL_I2S_COUNT
#define HAL_I2S_COUNT 0 /**< Controladores I2S disponibles. */
#endif
#ifndef HAL_DAC_CHANNELS
#define HAL_DAC_CHANNELS 0 /**< Canales DAC disponibles. */
#endif
#ifndef HAL_GPIO_PORT_COUNT
#define HAL_GPIO_PORT_COUNT 0 /**< Puertos GPIO accesibles con hal_gpio_read_port / write_port. */
#endif

#if HAL_UART_RX_BUF_MIN > HAL_UART_RX_BUF_DEFAULT
#error "HAL_UART_RX_BUF_MIN no puede ser mayor que HAL_UART_RX_BUF_DEFAULT"
#endif
#if HAL_NVM_KEY_MAX < 1
#error "HAL_NVM_KEY_MAX debe ser al menos 1"
#endif
#if HAL_CAN_MAX_DATA < 8
#error "HAL_CAN_MAX_DATA debe ser al menos 8"
#endif
#if HAL_WIFI_SSID_MAX < 1
#error "HAL_WIFI_SSID_MAX debe ser al menos 1"
#endif

/* ========================================================================== */
/*  Compiladores: atributos portables (el port puede redefinirlos)             */
/* ========================================================================== */

/** @brief Marca una función como débil para que el proyecto pueda sustituirla. */
#ifndef HAL_WEAK
#if defined(__IAR_SYSTEMS_ICC__) || defined(__CC_ARM)
#define HAL_WEAK __weak
#elif defined(__GNUC__) || defined(__clang__)
#define HAL_WEAK __attribute__((weak))
#else
#define HAL_WEAK
#endif
#endif

/** @brief Marca una función que no retorna. */
#ifndef HAL_NORETURN
#if defined(__GNUC__) || defined(__clang__)
#define HAL_NORETURN __attribute__((noreturn))
#elif defined(__IAR_SYSTEMS_ICC__)
#define HAL_NORETURN __noreturn
#elif defined(__CC_ARM)
#define HAL_NORETURN __declspec(noreturn)
#else
#define HAL_NORETURN
#endif
#endif

/**
 * @brief Coloca una función en RAM (necesario para escribir flash que contiene el propio código).
 * @details Vacío por defecto. El port lo define según su compilador, p. ej. en GCC para
 *          Cortex-M: `__attribute__((section(".data.ramfunc"), noinline))`.
 */
#ifndef HAL_RAMFUNC
#define HAL_RAMFUNC
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================== */
/** @defgroup hal_common Común (siempre activa)
 *  @{
 */

#define HAL_VERSION_MAJOR 3
#define HAL_VERSION_MINOR 2
#define HAL_VERSION_PATCH 0

/** @brief Versión como un solo entero comparable: mayor*10000 + menor*100 + parche. */
#define HAL_VERSION_NUMBER ((HAL_VERSION_MAJOR * 10000) + (HAL_VERSION_MINOR * 100) + HAL_VERSION_PATCH)

/** @brief Código de estado devuelto por las funciones de la HAL. 0 = éxito, negativo = error. */
typedef int32_t hal_status_t;

#define HAL_OK                0     /**< Operación correcta. */
#define HAL_FAIL              (-1)  /**< Fallo genérico. */
#define HAL_ERR_INVALID_ARG   (-2)  /**< Argumento inválido, NULL o fuera de rango. */
#define HAL_ERR_INVALID_STATE (-3)  /**< Periférico en estado incorrecto (p. ej. no inicializado). */
#define HAL_ERR_TIMEOUT       (-4)  /**< Se agotó el tiempo de espera. */
#define HAL_ERR_NOT_SUPPORTED (-5)  /**< La plataforma no implementa esta función. */
#define HAL_ERR_BUSY          (-6)  /**< Recurso ocupado o sin canales libres. */
#define HAL_ERR_NO_MEM        (-7)  /**< Sin memoria. */
#define HAL_ERR_NOT_FOUND     (-8)  /**< Clave, dispositivo o dato inexistente. */
#define HAL_ERR_IO            (-9)  /**< Error de bus o de comunicación (NACK, paridad, colisión). */
#define HAL_ERR_OVERFLOW      (-10) /**< Desbordamiento de buffer o de hardware (p. ej. UART RX sin leer). */
#define HAL_ERR_ALIGN         (-11) /**< Dirección o longitud no alineada a lo que exige el hardware (flash, DMA). */
#define HAL_ERR_PROTECTED     (-12) /**< Región protegida contra escritura o borrado. */
#define HAL_ERR_CRC           (-13) /**< Fallo de suma de comprobación. */
#define HAL_ERR_ABORTED       (-14) /**< Operación cancelada antes de terminar. */

/** @brief Texto corto de un código de estado, para trazas. Si no se usa, el compilador lo elimina. */
static inline const char *hal_status_str(hal_status_t s) {
    switch (s) {
        case HAL_OK:
            return "OK";
        case HAL_FAIL:
            return "FAIL";
        case HAL_ERR_INVALID_ARG:
            return "INVALID_ARG";
        case HAL_ERR_INVALID_STATE:
            return "INVALID_STATE";
        case HAL_ERR_TIMEOUT:
            return "TIMEOUT";
        case HAL_ERR_NOT_SUPPORTED:
            return "NOT_SUPPORTED";
        case HAL_ERR_BUSY:
            return "BUSY";
        case HAL_ERR_NO_MEM:
            return "NO_MEM";
        case HAL_ERR_NOT_FOUND:
            return "NOT_FOUND";
        case HAL_ERR_IO:
            return "IO";
        case HAL_ERR_OVERFLOW:
            return "OVERFLOW";
        case HAL_ERR_ALIGN:
            return "ALIGN";
        case HAL_ERR_PROTECTED:
            return "PROTECTED";
        case HAL_ERR_CRC:
            return "CRC";
        case HAL_ERR_ABORTED:
            return "ABORTED";
        default:
            return "UNKNOWN";
    }
}

/** @brief Identificador lógico de un pin. Cada port documenta su mapa. */
typedef uint32_t hal_pin_t;

/** @brief Valor que indica "pin no usado" (p. ej. MISO en un SPI solo de escritura). */
#define HAL_PIN_NONE ((hal_pin_t)0xFFFFFFFFu)

/**
 * @brief Valor que indica "usar el pin por defecto del periférico".
 * @details Para MCU cuyos periféricos tienen pines fijos (AVR, MSP430, PIC...) o una asignación
 *          por defecto. Un port de pines fijos acepta este valor o el pin exacto, y devuelve
 *          HAL_ERR_INVALID_ARG para cualquier otro.
 */
#define HAL_PIN_DEFAULT ((hal_pin_t)0xFFFFFFFEu)

/** @brief true si @p p vale HAL_PIN_NONE. */
#define HAL_PIN_IS_NONE(p) ((p) == HAL_PIN_NONE)

/** @brief true si @p p vale HAL_PIN_DEFAULT. */
#define HAL_PIN_IS_DEFAULT(p) ((p) == HAL_PIN_DEFAULT)

/** @brief Marca un parámetro como no utilizado. */
#define HAL_UNUSED(x) ((void)(x))

/** @brief Número de elementos de un array (no usar con punteros). */
#define HAL_ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/** @brief Máscara con el bit @p n activado (0 a 31). */
#define HAL_BIT(n) ((uint32_t)1u << (n))

/** @brief Mínimo, máximo y limitación. Evalúan sus argumentos más de una vez: sin efectos secundarios. */
#define HAL_MIN(a, b)        (((a) < (b)) ? (a) : (b))
#define HAL_MAX(a, b)        (((a) > (b)) ? (a) : (b))
#define HAL_CLAMP(x, lo, hi) (((x) < (lo)) ? (lo) : (((x) > (hi)) ? (hi) : (x)))

/**
 * @brief Callback genérico de fin de una operación asíncrona.
 * @param status HAL_OK si terminó bien o el error ocurrido.
 * @note  Contexto: ISR, salvo que el port indique otra cosa. Los buffers de la operación
 *        deben permanecer válidos hasta que se llame.
 */
typedef void (*hal_xfer_cb_t)(hal_status_t status, void *arg);

/**
 * @brief Suma de comprobación CRC-32 (IEEE 802.3, polinomio 0xEDB88320 reflejado).
 * @details Implementación portable en software, sin dependencia de hardware.
 *          Para calcular en fragmentos, pasar el resultado anterior en @p crc (empezar con 0).
 *          Es ISR-safe. Si @p len es 0 devuelve @p crc sin cambios.
 * @param[in] crc  CRC acumulado (0 para empezar).
 * @param[in] data Datos; no puede ser NULL si @p len es mayor que 0.
 * @param[in] len  Número de bytes.
 */
static inline uint32_t hal_crc32_update(uint32_t crc, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (uint8_t k = 0; k < 8u; k++) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return ~crc;
}

/**
 * @brief CRC-16/CCITT-FALSE (polinomio 0x1021, MSB primero). Empezar con 0xFFFF. ISR-safe.
 * @details Comprobación: sobre "123456789" con valor inicial 0xFFFF da 0x29B1.
 */
static inline uint16_t hal_crc16_ccitt_update(uint16_t crc, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        crc = (uint16_t)(crc ^ ((uint16_t)p[i] << 8));
        for (uint8_t k = 0; k < 8u; k++) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

/**
 * @brief CRC-16/MODBUS (polinomio 0xA001 reflejado). Empezar con 0xFFFF. ISR-safe.
 * @details Comprobación: sobre "123456789" con valor inicial 0xFFFF da 0x4B37.
 */
static inline uint16_t hal_crc16_modbus_update(uint16_t crc, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        crc = (uint16_t)(crc ^ p[i]);
        for (uint8_t k = 0; k < 8u; k++) {
            crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0xA001u) : (uint16_t)(crc >> 1);
        }
    }
    return crc;
}

/**
 * @brief CRC-8 genérico, MSB primero, con polinomio @p poly (p. ej. 0x07 para CRC-8/SMBus). ISR-safe.
 * @details Comprobación: sobre "123456789" con valor inicial 0 y poly 0x07 da 0xF4.
 */
static inline uint8_t hal_crc8_update(uint8_t crc, const void *data, size_t len, uint8_t poly) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        crc = (uint8_t)(crc ^ p[i]);
        for (uint8_t k = 0; k < 8u; k++) {
            crc = (crc & 0x80u) ? (uint8_t)((crc << 1) ^ poly) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

/**
 * @brief CRC-8/MAXIM (Dallas, polinomio 0x31 reflejado = 0x8C). Empezar con 0. ISR-safe.
 * @details Es el CRC de los sensores 1-Wire (DS18B20, ROM de 64 bits). Si se calcula sobre
 *          datos con su CRC al final, el resultado es 0. Sobre "123456789" da 0xA1.
 */
static inline uint8_t hal_crc8_maxim_update(uint8_t crc, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        crc = (uint8_t)(crc ^ p[i]);
        for (uint8_t k = 0; k < 8u; k++) {
            crc = (crc & 1u) ? (uint8_t)((crc >> 1) ^ 0x8Cu) : (uint8_t)(crc >> 1);
        }
    }
    return crc;
}

/**
 * @name Bit operations
 * @brief Portable operations on 32-bit words with a defined result for every argument.
 * @details Every function is `static inline`, ISR-safe and independent of the hardware. A bit index or a shift count
 *          of 32 or more is a valid argument: it never causes undefined behaviour in C, unlike the shift operators
 *          (see each function for its result). The Pascal module `hal_sys` exposes them to programs compiled
 *          with p5c, where the 32-bit operand is an `integer` and a value of 2^31 or more is a negative number.
 * @{
 */

/** @brief Bitwise AND of @p a and @p b. */
static inline uint32_t hal_bit_and(uint32_t a, uint32_t b) {
    return a & b;
}

/** @brief Bitwise OR of @p a and @p b. */
static inline uint32_t hal_bit_or(uint32_t a, uint32_t b) {
    return a | b;
}

/** @brief Bitwise exclusive OR of @p a and @p b. */
static inline uint32_t hal_bit_xor(uint32_t a, uint32_t b) {
    return a ^ b;
}

/** @brief Bitwise complement of @p v (every bit inverted). */
static inline uint32_t hal_bit_not(uint32_t v) {
    return ~v;
}

/**
 * @brief Logical shift left.
 * @param[in] v Value to shift.
 * @param[in] n Number of positions; the vacated low bits are zero.
 * @return @p v shifted left by @p n, or 0 when @p n is 32 or more.
 */
static inline uint32_t hal_bit_shl(uint32_t v, uint32_t n) {
    return (n >= 32u) ? 0u : (v << n);
}

/**
 * @brief Logical shift right.
 * @param[in] v Value to shift.
 * @param[in] n Number of positions; the vacated high bits are zero.
 * @return @p v shifted right by @p n, or 0 when @p n is 32 or more.
 */
static inline uint32_t hal_bit_shr(uint32_t v, uint32_t n) {
    return (n >= 32u) ? 0u : (v >> n);
}

/**
 * @brief Arithmetic shift right: the vacated high bits copy the sign bit (bit 31) of @p v.
 * @param[in] v Value to shift, taken as a two's complement signed number.
 * @param[in] n Number of positions.
 * @return @p v shifted right by @p n; when @p n is 32 or more, 0 for a non-negative @p v and 0xFFFFFFFF otherwise.
 */
static inline uint32_t hal_bit_sar(uint32_t v, uint32_t n) {
    if (n >= 32u) {
        return (v & 0x80000000u) ? 0xFFFFFFFFu : 0u;
    }
    uint32_t r = v >> n;
    if ((v & 0x80000000u) && n > 0u) {
        r |= ~(0xFFFFFFFFu >> n);
    }
    return r;
}

/**
 * @brief Rotate left: the bits that leave at the top re-enter at the bottom.
 * @param[in] v Value to rotate.
 * @param[in] n Number of positions, taken modulo 32 (so a rotation by -n is a rotation by 32 - n).
 */
static inline uint32_t hal_bit_rol(uint32_t v, uint32_t n) {
    n &= 31u;
    return (n == 0u) ? v : ((v << n) | (v >> (32u - n)));
}

/**
 * @brief Rotate right: the bits that leave at the bottom re-enter at the top.
 * @param[in] v Value to rotate.
 * @param[in] n Number of positions, taken modulo 32.
 */
static inline uint32_t hal_bit_ror(uint32_t v, uint32_t n) {
    n &= 31u;
    return (n == 0u) ? v : ((v >> n) | (v << (32u - n)));
}

/**
 * @brief Tests one bit.
 * @param[in] v   Value to test.
 * @param[in] bit Bit index, 0 (least significant) to 31.
 * @return true when the bit is set; false when it is clear or @p bit is 32 or more.
 */
static inline bool hal_bit_test(uint32_t v, uint32_t bit) {
    return (bit < 32u) && (((v >> bit) & 1u) != 0u);
}

/**
 * @brief Sets one bit.
 * @param[in] v   Value to change.
 * @param[in] bit Bit index, 0 to 31.
 * @return @p v with the bit set, or @p v unchanged when @p bit is 32 or more.
 */
static inline uint32_t hal_bit_set(uint32_t v, uint32_t bit) {
    return (bit < 32u) ? (v | (1u << bit)) : v;
}

/**
 * @brief Clears one bit.
 * @param[in] v   Value to change.
 * @param[in] bit Bit index, 0 to 31.
 * @return @p v with the bit cleared, or @p v unchanged when @p bit is 32 or more.
 */
static inline uint32_t hal_bit_clear(uint32_t v, uint32_t bit) {
    return (bit < 32u) ? (v & ~(1u << bit)) : v;
}

/**
 * @brief Inverts one bit.
 * @param[in] v   Value to change.
 * @param[in] bit Bit index, 0 to 31.
 * @return @p v with the bit inverted, or @p v unchanged when @p bit is 32 or more.
 */
static inline uint32_t hal_bit_toggle(uint32_t v, uint32_t bit) {
    return (bit < 32u) ? (v ^ (1u << bit)) : v;
}

/**
 * @brief Mask of the bit field that starts at @p pos and is @p width bits wide, moved down to bit 0.
 * @details The field is cut at bit 31: the width that fits is `32 - pos`. The result is 0 for an empty field
 *          (@p width is 0 or @p pos is 32 or more).
 */
static inline uint32_t hal_bit_field_mask(uint32_t pos, uint32_t width) {
    if (pos >= 32u || width == 0u) {
        return 0u;
    }
    if (width > 32u - pos) {
        width = 32u - pos;
    }
    return (width >= 32u) ? 0xFFFFFFFFu : ((1u << width) - 1u);
}

/**
 * @brief Extracts a bit field.
 * @param[in] v     Value that holds the field.
 * @param[in] pos   Index of the lowest bit of the field.
 * @param[in] width Number of bits of the field (cut at bit 31, see hal_bit_field_mask()).
 * @return The field, right-aligned; 0 for an empty field.
 */
static inline uint32_t hal_bit_extract(uint32_t v, uint32_t pos, uint32_t width) {
    return (pos >= 32u) ? 0u : ((v >> pos) & hal_bit_field_mask(pos, width));
}

/**
 * @brief Replaces a bit field.
 * @param[in] v     Value that holds the field.
 * @param[in] field New content of the field; only its low @p width bits are used.
 * @param[in] pos   Index of the lowest bit of the field.
 * @param[in] width Number of bits of the field (cut at bit 31, see hal_bit_field_mask()).
 * @return @p v with the field replaced; @p v unchanged for an empty field.
 */
static inline uint32_t hal_bit_insert(uint32_t v, uint32_t field, uint32_t pos, uint32_t width) {
    uint32_t mask = hal_bit_field_mask(pos, width);
    return (pos >= 32u) ? v : ((v & ~(mask << pos)) | ((field & mask) << pos));
}

/**
 * @brief Counts the bits that are set (population count).
 * @param[in] v Value to count.
 * @return A number from 0 to 32.
 */
static inline uint32_t hal_bit_count(uint32_t v) {
    v = v - ((v >> 1) & 0x55555555u);
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    v = (v + (v >> 4)) & 0x0F0F0F0Fu;
    return (v * 0x01010101u) >> 24;
}

/** @} */ /* hal_bit */

/** @} */ /* hal_common */

/* ========================================================================== */
#if HAL_ENABLE_GPIO
/** @defgroup hal_gpio GPIO
 *  @brief Entradas y salidas digitales, resistencias de pull, interrupciones y acceso por puerto.
 *  @{
 */

/** @brief Modo de un pin. */
typedef enum {
    HAL_GPIO_INPUT,     /**< Entrada digital. */
    HAL_GPIO_OUTPUT,    /**< Salida push-pull. */
    HAL_GPIO_OUTPUT_OD, /**< Salida open-drain. */
    HAL_GPIO_ANALOG     /**< Pin desconectado de lógica digital (para ADC/DAC). */
} hal_gpio_mode_t;

/** @brief Resistencia interna de pull. */
typedef enum { HAL_GPIO_PULL_NONE, HAL_GPIO_PULL_UP, HAL_GPIO_PULL_DOWN } hal_gpio_pull_t;

/** @brief Velocidad de flancos de salida. Sugerencia: el port puede ignorarla. */
typedef enum {
    HAL_GPIO_SPEED_DEFAULT,
    HAL_GPIO_SPEED_LOW,
    HAL_GPIO_SPEED_HIGH,
    HAL_GPIO_SPEED_VERY_HIGH
} hal_gpio_speed_t;

/** @brief Capacidad de corriente de salida. Sugerencia: el port puede ignorarla. */
typedef enum {
    HAL_GPIO_DRIVE_DEFAULT,
    HAL_GPIO_DRIVE_LOW,
    HAL_GPIO_DRIVE_MEDIUM,
    HAL_GPIO_DRIVE_HIGH
} hal_gpio_drive_t;

/**
 * @brief Condición que genera una interrupción.
 * @note  Los valores LOW_LEVEL y HIGH_LEVEL dependen del hardware; si el port no los admite,
 *        hal_gpio_attach_irq devuelve HAL_ERR_NOT_SUPPORTED.
 */
typedef enum {
    HAL_GPIO_IRQ_NONE,
    HAL_GPIO_IRQ_RISING,
    HAL_GPIO_IRQ_FALLING,
    HAL_GPIO_IRQ_ANY,
    HAL_GPIO_IRQ_LOW_LEVEL, /**< Mientras el pin esté en bajo. */
    HAL_GPIO_IRQ_HIGH_LEVEL /**< Mientras el pin esté en alto. */
} hal_gpio_irq_t;

/** @brief Configuración completa de un pin. */
typedef struct {
    hal_pin_t pin;          /**< Pin a configurar. */
    hal_gpio_mode_t mode;   /**< Modo. */
    hal_gpio_pull_t pull;   /**< Pull interno. */
    hal_gpio_speed_t speed; /**< Sugerencia de velocidad. */
    hal_gpio_drive_t drive; /**< Sugerencia de corriente de salida. */
    bool initial_level;     /**< Nivel inicial en salidas, fijado antes de activar la salida. */
} hal_gpio_config_t;

/**
 * @brief Callback de interrupción de pin.
 * @warning Se ejecuta en contexto de interrupción. No bloquear ni llamar a funciones no seguras para ISR.
 */
typedef void (*hal_gpio_isr_cb_t)(void *arg);

/** @brief Indica si un pin existe en la plataforma. ISR-safe. */
bool hal_gpio_is_valid(hal_pin_t pin);

/** @brief Configura un pin según @p cfg. */
hal_status_t hal_gpio_config(const hal_gpio_config_t *cfg);

/**
 * @brief Devuelve un pin a su estado por defecto: entrada, sin pull, sin interrupción.
 * @note  Útil antes de dormir o al liberar un pin para otro periférico.
 */
hal_status_t hal_gpio_deinit(hal_pin_t pin);

/** @brief Escribe el nivel de una salida. ISR-safe. */
hal_status_t hal_gpio_write(hal_pin_t pin, bool level);

/**
 * @brief Lee el nivel de un pin. ISR-safe.
 * @param[in]  pin   Pin a leer.
 * @param[out] level Nivel leído.
 */
hal_status_t hal_gpio_read(hal_pin_t pin, bool *level);

/**
 * @brief Asocia un callback a las interrupciones de un pin. El pin debe ser entrada.
 * @param[in] cb  Callback; no puede ser NULL.
 * @param[in] arg Argumento pasado a @p cb.
 * @note  Contexto del callback: ISR.
 */
hal_status_t hal_gpio_attach_irq(hal_pin_t pin, hal_gpio_irq_t edge, hal_gpio_isr_cb_t cb, void *arg);

/** @brief Desasocia y deshabilita la interrupción de un pin. */
hal_status_t hal_gpio_detach_irq(hal_pin_t pin);

/**
 * @brief Enmascara o desenmascara la interrupción de un pin sin perder su configuración. ISR-safe.
 * @note  Útil para antirrebote: enmascarar en la ISR y rehabilitar tras un tiempo.
 */
hal_status_t hal_gpio_irq_set_enabled(hal_pin_t pin, bool enabled);

/**
 * @brief Congela el nivel de un pin durante el sueño profundo (y lo libera con false).
 * @note  Sin soporte (HAL_HAS_GPIO_HOLD = 0): HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_gpio_hold(hal_pin_t pin, bool hold);

/**
 * @brief Escribe varios pines de un puerto a la vez. ISR-safe.
 * @param[in] port  Índice de puerto (0 .. HAL_GPIO_PORT_COUNT - 1), según documente el port.
 * @param[in] mask  Bits a modificar (bit n = pin n del puerto).
 * @param[in] value Nuevos niveles; solo cuentan los bits de @p mask.
 * @note  Sin soporte (HAL_HAS_GPIO_PORT = 0): HAL_ERR_NOT_SUPPORTED. Útil para buses paralelos.
 */
hal_status_t hal_gpio_write_port(uint8_t port, uint32_t mask, uint32_t value);

/** @brief Lee todos los pines de un puerto (bit n = pin n). ISR-safe. */
hal_status_t hal_gpio_read_port(uint8_t port, uint32_t *value);

/**
 * @brief Invierte una salida: lee el nivel y escribe el contrario.
 * @warning No es atómico. Si una ISR también modifica el pin, usar una sección crítica.
 *          Para salidas open-drain, la lectura puede devolver el nivel real del pin, no el escrito.
 */
static inline hal_status_t hal_gpio_toggle(hal_pin_t pin) {
    bool level;
    hal_status_t s = hal_gpio_read(pin, &level);
    if (s != HAL_OK) {
        return s;
    }
    return hal_gpio_write(pin, !level);
}

/**
 * @brief Configuración abreviada.
 * @param[in] pin  Pin.
 * @param[in] mode Modo.
 * @param[in] pull Pull interno.
 */
static inline hal_status_t hal_gpio_init(hal_pin_t pin, hal_gpio_mode_t mode, hal_gpio_pull_t pull) {
    hal_gpio_config_t c;
    c.pin = pin;
    c.mode = mode;
    c.pull = pull;
    c.speed = HAL_GPIO_SPEED_DEFAULT;
    c.drive = HAL_GPIO_DRIVE_DEFAULT;
    c.initial_level = false;
    return hal_gpio_config(&c);
}

/** @} */ /* hal_gpio */
#endif    /* HAL_ENABLE_GPIO */

/* ========================================================================== */
#if HAL_ENABLE_UART
/** @defgroup hal_uart UART
 *  @brief Comunicación serie asíncrona con buffer de recepción, callbacks y RS-485.
 *  @{
 */

/** @brief Paridad. */
typedef enum { HAL_UART_PARITY_NONE, HAL_UART_PARITY_EVEN, HAL_UART_PARITY_ODD } hal_uart_parity_t;

/** @brief Bits de parada. */
typedef enum { HAL_UART_STOP_1, HAL_UART_STOP_2 } hal_uart_stop_t;

/** @brief Control de flujo. */
typedef enum { HAL_UART_FLOW_NONE, HAL_UART_FLOW_RTSCTS } hal_uart_flow_t;

/** @brief Configuración de un puerto UART. */
typedef struct {
    uint8_t port;      /**< Índice de puerto (0 .. HAL_UART_COUNT - 1). */
    hal_pin_t tx_pin;  /**< Pin TX, HAL_PIN_DEFAULT o HAL_PIN_NONE (solo recepción). */
    hal_pin_t rx_pin;  /**< Pin RX, HAL_PIN_DEFAULT o HAL_PIN_NONE (solo transmisión). */
    hal_pin_t rts_pin; /**< Pin RTS. Solo se lee con flow = RTSCTS. */
    hal_pin_t cts_pin; /**< Pin CTS. Solo se lee con flow = RTSCTS. */
    uint32_t baud;     /**< Velocidad en baudios. */
    uint8_t data_bits; /**< Bits de datos: 5 a 8 (0 = 8). */
    hal_uart_parity_t parity;
    hal_uart_stop_t stop;
    hal_uart_flow_t flow;
    size_t rx_buffer_size;    /**< Buffer RX en bytes. 0 = HAL_UART_RX_BUF_DEFAULT. Mínimo HAL_UART_RX_BUF_MIN. */
    size_t tx_buffer_size;    /**< Buffer TX en bytes. 0 = sin buffer (hal_uart_write bloquea hasta enviar todo). */
    bool rs485;               /**< true activa el control automático del pin DE (HAL_HAS_UART_RS485). */
    hal_pin_t rs485_de_pin;   /**< Pin DE/RE. Solo se lee con rs485 = true. */
    bool rs485_de_active_low; /**< true si DE es activo en bajo. */
} hal_uart_config_t;

/** @brief Eventos de un UART que pueden notificarse por callback. */
typedef enum {
    HAL_UART_EVENT_RX_READY, /**< Han llegado bytes al buffer RX. */
    HAL_UART_EVENT_RX_IDLE,  /**< La línea quedó en reposo tras recibir: probable fin de trama. */
    HAL_UART_EVENT_TX_DONE,  /**< Buffer TX vacío y último bit enviado. */
    HAL_UART_EVENT_ERROR,    /**< Error de línea; consultar hal_uart_get_errors. */
    HAL_UART_EVENT_BREAK     /**< Se recibió una condición de break. */
} hal_uart_event_t;

/** @name Indicadores de error de línea (combinables con OR) */
/** @{ */
#define HAL_UART_ERR_OVERRUN   (1u << 0) /**< El hardware perdió un byte (RX sin atender). */
#define HAL_UART_ERR_FRAMING   (1u << 1) /**< Bit de parada incorrecto. */
#define HAL_UART_ERR_PARITY    (1u << 2) /**< Error de paridad. */
#define HAL_UART_ERR_BREAK     (1u << 3) /**< Condición de break. */
#define HAL_UART_ERR_RX_BUFFER (1u << 4) /**< El buffer RX de la HAL se llenó y se descartaron bytes. */
/** @} */

/**
 * @brief Callback de evento de UART.
 * @warning Contexto: ISR. No bloquear ni llamar a funciones no seguras para ISR.
 */
typedef void (*hal_uart_event_cb_t)(uint8_t port, hal_uart_event_t event, void *arg);

/** @brief Inicializa un puerto UART. */
hal_status_t hal_uart_init(const hal_uart_config_t *cfg);

/** @brief Desinicializa un puerto UART. */
hal_status_t hal_uart_deinit(uint8_t port);

/** @brief Cambia la velocidad sin reinicializar el puerto (p. ej. detección automática de baudios). */
hal_status_t hal_uart_set_baud(uint8_t port, uint32_t baud);

/**
 * @brief Envía bytes y espera a que se transmitan.
 * @param[in] timeout_ms Tiempo máximo para completar la transmisión.
 * @return HAL_OK si se enviaron todos; HAL_ERR_TIMEOUT si expiró el tiempo.
 */
hal_status_t hal_uart_write(uint8_t port, const void *data, size_t len, uint32_t timeout_ms);

/**
 * @brief Encola bytes en el buffer TX sin esperar.
 * @param[out] written Bytes aceptados (puede ser menor que @p len si el buffer se llena).
 * @return HAL_ERR_NOT_SUPPORTED si el puerto se configuró sin buffer TX.
 */
hal_status_t hal_uart_write_nb(uint8_t port, const void *data, size_t len, size_t *written);

/**
 * @brief Lee hasta @p len bytes. Espera como máximo @p timeout_ms al primer byte.
 * @param[out] read_len Bytes realmente leídos (0 si expiró el tiempo). No es un error.
 */
hal_status_t hal_uart_read(uint8_t port, void *buf, size_t len, size_t *read_len, uint32_t timeout_ms);

/** @brief Bytes pendientes en el buffer de recepción. */
hal_status_t hal_uart_available(uint8_t port, size_t *count);

/** @brief Espera a que termine la transmisión y descarta la recepción pendiente. */
hal_status_t hal_uart_flush(uint8_t port);

/** @brief Espera a que se vacíe el buffer TX y salga el último bit, sin tocar la recepción. */
hal_status_t hal_uart_tx_wait(uint8_t port, uint32_t timeout_ms);

/** @brief Descarta los bytes pendientes del buffer de recepción. */
hal_status_t hal_uart_rx_clear(uint8_t port);

/**
 * @brief Lee y borra los indicadores de error acumulados (HAL_UART_ERR_*).
 * @param[out] flags Combinación de indicadores; 0 si no hubo errores.
 */
hal_status_t hal_uart_get_errors(uint8_t port, uint32_t *flags);

/**
 * @brief Registra un callback para los eventos del puerto. @p cb NULL lo desactiva.
 * @note  Contexto del callback: ISR.
 */
hal_status_t hal_uart_set_callback(uint8_t port, hal_uart_event_cb_t cb, void *arg);

/**
 * @brief Genera una condición de break de @p duration_us microsegundos (LIN, DMX512).
 * @note  Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_uart_send_break(uint8_t port, uint32_t duration_us);

/** @brief Envía un byte. */
static inline hal_status_t hal_uart_putc(uint8_t port, uint8_t c, uint32_t timeout_ms) {
    return hal_uart_write(port, &c, 1u, timeout_ms);
}

/** @brief Lee un byte. HAL_ERR_TIMEOUT si no llegó ninguno en @p timeout_ms. */
static inline hal_status_t hal_uart_getc(uint8_t port, uint8_t *c, uint32_t timeout_ms) {
    size_t n = 0;
    hal_status_t s;
    if (!c) {
        return HAL_ERR_INVALID_ARG;
    }
    s = hal_uart_read(port, c, 1u, &n, timeout_ms);
    if (s != HAL_OK) {
        return s;
    }
    return (n == 1u) ? HAL_OK : HAL_ERR_TIMEOUT;
}

/** @brief Envía una cadena terminada en cero (sin el terminador). */
static inline hal_status_t hal_uart_puts(uint8_t port, const char *str, uint32_t timeout_ms) {
    size_t n = 0;
    if (!str) {
        return HAL_ERR_INVALID_ARG;
    }
    while (str[n] != '\0') {
        n++;
    }
    return hal_uart_write(port, str, n, timeout_ms);
}

/** @} */ /* hal_uart */
#endif    /* HAL_ENABLE_UART */

/* ========================================================================== */
#if HAL_ENABLE_SPI
/** @defgroup hal_spi SPI
 *  @brief Bus SPI maestro y esclavo. Varios dispositivos pueden compartir un bus, cada uno con su CS.
 *  @{
 */

/** @brief Orden de bits. */
typedef enum { HAL_SPI_BIT_ORDER_MSB, HAL_SPI_BIT_ORDER_LSB } hal_spi_bit_order_t;

/** @brief Pines de un bus SPI. */
typedef struct {
    uint8_t bus;        /**< Índice de bus (0 .. HAL_SPI_COUNT - 1). */
    hal_pin_t sck_pin;  /**< Reloj o HAL_PIN_DEFAULT. */
    hal_pin_t mosi_pin; /**< Maestro a esclavo. HAL_PIN_NONE si no se usa. */
    hal_pin_t miso_pin; /**< Esclavo a maestro. HAL_PIN_NONE si no se usa. */
} hal_spi_bus_config_t;

/** @brief Configuración de un dispositivo en el bus. */
typedef struct {
    uint8_t bus;        /**< Bus al que se conecta. */
    hal_pin_t cs_pin;   /**< Pin de selección. HAL_PIN_NONE si lo gestiona el llamador. */
    uint32_t clock_hz;  /**< Frecuencia de reloj. El port elige la más cercana sin superarla. */
    uint8_t mode;       /**< Modo SPI 0 a 3 (CPOL/CPHA). */
    bool cs_active_low; /**< true para CS activo en bajo (habitual). */
    hal_spi_bit_order_t bit_order;
    uint8_t dummy_byte;  /**< Byte que se envía cuando @c tx es NULL (0xFF para tarjetas SD). */
    uint32_t timeout_ms; /**< Tiempo máximo por transferencia. 0 = el que defina el port. */
} hal_spi_dev_config_t;

/** @brief Dispositivo registrado. El port guarda su estado en @c priv. */
typedef struct {
    uint8_t bus;
    hal_pin_t cs_pin;
    void *priv;
} hal_spi_dev_t;

/** @brief Configuración de un bus SPI en modo esclavo. */
typedef struct {
    uint8_t bus;
    hal_pin_t sck_pin;
    hal_pin_t mosi_pin; /**< HAL_PIN_NONE si no se usa. */
    hal_pin_t miso_pin; /**< HAL_PIN_NONE si no se usa. */
    hal_pin_t cs_pin;   /**< Selección de chip, activo en bajo. */
    uint8_t mode;       /**< Modo SPI 0 a 3. */
    hal_spi_bit_order_t bit_order;
} hal_spi_slave_config_t;

/** @brief Inicializa un bus SPI como maestro. */
hal_status_t hal_spi_bus_init(const hal_spi_bus_config_t *cfg);

/** @brief Libera un bus SPI. Requiere que no queden dispositivos registrados. */
hal_status_t hal_spi_bus_deinit(uint8_t bus);

/** @brief Registra un dispositivo en un bus ya inicializado. */
hal_status_t hal_spi_dev_init(hal_spi_dev_t *dev, const hal_spi_dev_config_t *cfg);

/** @brief Quita un dispositivo del bus. */
hal_status_t hal_spi_dev_deinit(hal_spi_dev_t *dev);

/**
 * @brief Transferencia full-duplex bloqueante.
 * @details Si no hay una selección activa (hal_spi_select), el CS se activa y desactiva dentro
 *          de la transferencia. Con selección activa, el CS no se toca.
 * @param[in]  tx  Datos a enviar; NULL para solo recibir (se envía @c dummy_byte).
 * @param[out] rx  Datos recibidos; NULL para solo enviar.
 * @param[in]  len Número de bytes.
 * @return HAL_ERR_TIMEOUT si no terminó en el tiempo configurado.
 */
hal_status_t hal_spi_transfer(hal_spi_dev_t *dev, const void *tx, void *rx, size_t len);

/**
 * @brief Activa el CS y reserva el bus para encadenar varias transferencias (comando + dirección + datos).
 * @note  Mientras la selección esté activa, otros dispositivos del bus reciben HAL_ERR_BUSY.
 *        Siempre emparejar con hal_spi_deselect.
 */
hal_status_t hal_spi_select(hal_spi_dev_t *dev);

/** @brief Desactiva el CS y libera el bus. */
hal_status_t hal_spi_deselect(hal_spi_dev_t *dev);

/**
 * @brief Transferencia no bloqueante. Llama a @p cb al terminar.
 * @note  Sin soporte (HAL_HAS_SPI_ASYNC = 0): HAL_ERR_NOT_SUPPORTED. Los buffers deben seguir
 *        válidos hasta el callback. Contexto del callback: ISR. HAL_ERR_BUSY si el bus está ocupado.
 */
hal_status_t hal_spi_transfer_async(hal_spi_dev_t *dev, const void *tx, void *rx, size_t len, hal_xfer_cb_t cb,
                                    void *arg);

/** @brief Inicializa un bus SPI como esclavo. Sin soporte: HAL_ERR_NOT_SUPPORTED. */
hal_status_t hal_spi_slave_init(const hal_spi_slave_config_t *cfg);

/** @brief Libera un bus SPI esclavo. */
hal_status_t hal_spi_slave_deinit(uint8_t bus);

/**
 * @brief Prepara una transferencia como esclavo y espera a que el maestro la ejecute.
 * @details Termina cuando se han intercambiado @p len bytes o el maestro suelta el CS.
 * @param[in]  tx          Datos a ofrecer; NULL envía ceros.
 * @param[out] rx          Datos recibidos; NULL los descarta.
 * @param[out] transferred Bytes realmente intercambiados (puede ser NULL).
 */
hal_status_t hal_spi_slave_transfer(uint8_t bus, const void *tx, void *rx, size_t len, size_t *transferred,
                                    uint32_t timeout_ms);

/** @brief Solo envía @p len bytes. */
static inline hal_status_t hal_spi_write(hal_spi_dev_t *dev, const void *data, size_t len) {
    return hal_spi_transfer(dev, data, NULL, len);
}

/** @brief Solo recibe @p len bytes (se envía @c dummy_byte). */
static inline hal_status_t hal_spi_read(hal_spi_dev_t *dev, void *data, size_t len) {
    return hal_spi_transfer(dev, NULL, data, len);
}

/** @} */ /* hal_spi */
#endif    /* HAL_ENABLE_SPI */

/* ========================================================================== */
#if HAL_ENABLE_I2C
/** @defgroup hal_i2c I2C
 *  @brief Bus I2C maestro y esclavo, direcciones de 7 bits.
 *  @{
 */

/** @brief Configuración de un bus I2C. */
typedef struct {
    uint8_t port;         /**< Índice de bus (0 .. HAL_I2C_COUNT - 1). */
    hal_pin_t sda_pin;    /**< SDA o HAL_PIN_DEFAULT. */
    hal_pin_t scl_pin;    /**< SCL o HAL_PIN_DEFAULT. */
    uint32_t freq_hz;     /**< 100000 (estándar), 400000 (rápido), 1000000 (rápido plus). */
    bool internal_pullup; /**< true activa pull-up interno; para buses reales usar pull-ups externos. */
} hal_i2c_config_t;

/**
 * @brief Configuración de un bus I2C como esclavo.
 * @note  Los callbacks se ejecutan en ISR (o en el contexto que documente el port).
 */
typedef struct {
    uint8_t port;
    hal_pin_t sda_pin;
    hal_pin_t scl_pin;
    uint32_t freq_hz; /**< Frecuencia máxima admitida del bus. */
    bool internal_pullup;
    uint8_t address; /**< Dirección propia de 7 bits. */
    /** Se llama cuando el maestro escribe @p len bytes en este dispositivo. */
    void (*on_receive)(void *arg, const uint8_t *data, size_t len);
    /** Se llama cuando el maestro lee: rellenar @p buf (hasta @p max bytes) y devolver cuántos. */
    size_t (*on_request)(void *arg, uint8_t *buf, size_t max);
    void *arg; /**< Argumento pasado a ambos callbacks. */
} hal_i2c_slave_config_t;

/** @brief Inicializa un bus I2C maestro. */
hal_status_t hal_i2c_init(const hal_i2c_config_t *cfg);

/** @brief Libera un bus I2C. */
hal_status_t hal_i2c_deinit(uint8_t port);

/** @brief Escribe bytes en un dispositivo. HAL_ERR_IO si no hay ACK. */
hal_status_t hal_i2c_write(uint8_t port, uint8_t addr, const void *data, size_t len, uint32_t timeout_ms);

/** @brief Lee bytes de un dispositivo. */
hal_status_t hal_i2c_read(uint8_t port, uint8_t addr, void *data, size_t len, uint32_t timeout_ms);

/** @brief Escribe (p. ej. un registro) y lee con START repetido. */
hal_status_t hal_i2c_write_read(uint8_t port, uint8_t addr, const void *tx, size_t tx_len, void *rx, size_t rx_len,
                                uint32_t timeout_ms);

/** @brief Comprueba si un dispositivo responde (ACK). Útil para escanear el bus. */
hal_status_t hal_i2c_probe(uint8_t port, uint8_t addr, uint32_t timeout_ms);

/** @brief Recupera un bus bloqueado (SDA mantenida en bajo) generando pulsos en SCL. */
hal_status_t hal_i2c_recover(uint8_t port);

/** @brief Inicializa un bus I2C como esclavo. Sin soporte: HAL_ERR_NOT_SUPPORTED. */
hal_status_t hal_i2c_slave_init(const hal_i2c_slave_config_t *cfg);

/** @brief Libera un bus I2C esclavo. */
hal_status_t hal_i2c_slave_deinit(uint8_t port);

/** @brief Lee @p len bytes empezando en el registro @p reg de un dispositivo con registros de 8 bits. */
static inline hal_status_t hal_i2c_read_reg(uint8_t port, uint8_t addr, uint8_t reg, void *data, size_t len,
                                            uint32_t timeout_ms) {
    return hal_i2c_write_read(port, addr, &reg, 1u, data, len, timeout_ms);
}

/** @brief Escribe un byte en el registro @p reg de un dispositivo con registros de 8 bits. */
static inline hal_status_t hal_i2c_write_reg8(uint8_t port, uint8_t addr, uint8_t reg, uint8_t value,
                                              uint32_t timeout_ms) {
    uint8_t buf[2];
    buf[0] = reg;
    buf[1] = value;
    return hal_i2c_write(port, addr, buf, 2u, timeout_ms);
}

/**
 * @brief Escanea las direcciones 0x08 a 0x77 y devuelve las que responden.
 * @param[out] found Direcciones encontradas.
 * @param[in]  max   Capacidad de @p found.
 * @param[out] count Número de direcciones guardadas en @p found (hasta @p max).
 */
static inline hal_status_t hal_i2c_scan(uint8_t port, uint8_t *found, size_t max, size_t *count, uint32_t timeout_ms) {
    size_t n = 0;
    if (!found || !count) {
        return HAL_ERR_INVALID_ARG;
    }
    for (uint8_t a = 0x08u; a <= 0x77u; a++) {
        if (hal_i2c_probe(port, a, timeout_ms) == HAL_OK && n < max) {
            found[n++] = a;
        }
    }
    *count = n;
    return HAL_OK;
}

/** @} */ /* hal_i2c */
#endif    /* HAL_ENABLE_I2C */

/* ========================================================================== */
#if HAL_ENABLE_ADC
/** @defgroup hal_adc ADC
 *  @brief Conversión analógico-digital por muestreo puntual (oneshot), ráfagas y sensores internos.
 *  @{
 */

/** @brief Referencia de tensión del ADC. */
typedef enum {
    HAL_ADC_REF_DEFAULT,  /**< La que el port considere habitual. */
    HAL_ADC_REF_INTERNAL, /**< Referencia interna (bandgap). */
    HAL_ADC_REF_VDD,      /**< Tensión de alimentación analógica. */
    HAL_ADC_REF_EXTERNAL  /**< Pin de referencia externo (VREF+/AREF). */
} hal_adc_ref_t;

/** @brief Configuración de un canal ADC. */
typedef struct {
    hal_pin_t pin;           /**< Pin analógico. */
    uint8_t resolution_bits; /**< Resolución deseada, p. ej. 8, 10 o 12. 0 = la máxima. */
    uint32_t full_scale_mv;  /**< Rango de entrada deseado en mV. 0 = el mayor disponible. */
    hal_adc_ref_t reference; /**< Referencia de tensión. */
    uint32_t sample_time_ns; /**< Tiempo de muestreo mínimo (fuentes de alta impedancia). 0 = por defecto. */
} hal_adc_config_t;

/** @brief Canal ADC. El port guarda su estado en @c priv. */
typedef struct {
    hal_pin_t pin;
    uint8_t resolution_bits; /**< Resolución real que obtuvo el port. */
    uint32_t full_scale_mv;  /**< Rango real que obtuvo el port. */
    uint32_t max_raw;        /**< Valor máximo crudo: (2^bits)-1. */
    void *priv;
} hal_adc_t;

/** @brief Inicializa un canal ADC y rellena @p adc. */
hal_status_t hal_adc_init(const hal_adc_config_t *cfg, hal_adc_t *adc);

/** @brief Lee el valor crudo, entre 0 y @c max_raw. */
hal_status_t hal_adc_read_raw(const hal_adc_t *adc, uint32_t *raw);

/** @brief Libera el canal. */
hal_status_t hal_adc_deinit(hal_adc_t *adc);

/**
 * @brief Captura @p count muestras a frecuencia fija y las guarda en @p buf.
 * @details Bloquea hasta terminar. El port usa temporizador y DMA si los tiene. Solo para
 *          ADC de 16 bits o menos.
 * @note  Sin soporte: HAL_ERR_NOT_SUPPORTED. Si la frecuencia pedida es inalcanzable: HAL_ERR_INVALID_ARG.
 */
hal_status_t hal_adc_read_burst(const hal_adc_t *adc, uint16_t *buf, size_t count, uint32_t sample_rate_hz);

/**
 * @brief Tensión en mV usando la calibración de fábrica del chip.
 * @note  Sin calibración (HAL_HAS_ADC_CAL = 0): HAL_ERR_NOT_SUPPORTED; usar hal_adc_read_mv.
 */
hal_status_t hal_adc_read_mv_cal(const hal_adc_t *adc, uint32_t *mv);

/**
 * @brief Tensión aproximada en mV por interpolación lineal (sin calibración de fábrica).
 * @note  Para precisión, usar hal_adc_read_mv_cal si el port la ofrece.
 */
static inline hal_status_t hal_adc_read_mv(const hal_adc_t *adc, uint32_t *mv) {
    uint32_t raw;
    if (!adc || !mv || adc->max_raw == 0) {
        return HAL_ERR_INVALID_ARG;
    }
    hal_status_t s = hal_adc_read_raw(adc, &raw);
    if (s != HAL_OK) {
        return s;
    }
    *mv = (uint32_t)(((uint64_t)raw * adc->full_scale_mv) / adc->max_raw);
    return HAL_OK;
}

/**
 * @brief Promedio de @p samples lecturas crudas, para reducir ruido.
 * @note  @p samples multiplicado por @c max_raw debe caber en 32 bits.
 */
static inline hal_status_t hal_adc_read_avg(const hal_adc_t *adc, uint16_t samples, uint32_t *raw) {
    uint32_t acc = 0;
    if (!adc || !raw || samples == 0 || adc->max_raw == 0 || (uint32_t)samples > (0xFFFFFFFFu / adc->max_raw)) {
        return HAL_ERR_INVALID_ARG;
    }
    for (uint16_t i = 0; i < samples; i++) {
        uint32_t r;
        hal_status_t s = hal_adc_read_raw(adc, &r);
        if (s != HAL_OK) {
            return s;
        }
        acc += r;
    }
    *raw = acc / samples;
    return HAL_OK;
}

/**
 * @brief Temperatura del chip desde su sensor interno, en centésimas de grado Celsius.
 * @note  Presente en muchos MCU (STM32, RP2040, ESP32, SAMD, nRF52, MSP430...).
 *        Sin sensor: HAL_ERR_NOT_SUPPORTED. Es independiente de hal_adc_init: el port gestiona
 *        su propio canal.
 */
hal_status_t hal_adc_read_temp_cdeg(int32_t *cdeg);

/**
 * @brief Tensión de la referencia interna (bandgap) en mV.
 * @note  Sin referencia interna medible: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_adc_read_vref_mv(uint32_t *mv);

/**
 * @brief Tensión de alimentación del MCU (VDD/AVCC) en mV, medida contra la referencia interna.
 * @note  Permite saber el nivel real de una batería sin divisor externo (truco clásico en AVR y
 *        STM32 con VREFINT). Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_adc_read_vdd_mv(uint32_t *mv);

/**
 * @brief Tensión de una batería conectada al pin VBAT del chip (con su divisor interno), en mV.
 * @note  Sin pin VBAT: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_adc_read_vbat_mv(uint32_t *mv);

/** @} */ /* hal_adc */
#endif    /* HAL_ENABLE_ADC */

/* ========================================================================== */
#if HAL_ENABLE_DAC
/** @defgroup hal_dac DAC
 *  @brief Salida analógica. Devuelve HAL_ERR_NOT_SUPPORTED en plataformas sin DAC.
 *  @{
 */

/**
 * @brief Habilita un canal DAC.
 * @param[in] channel Índice de canal (0 .. HAL_DAC_CHANNELS - 1).
 * @param[in] resolution_bits Resolución en bits; el port puede aceptar solo algunas.
 */
hal_status_t hal_dac_init(uint8_t channel, uint8_t resolution_bits);

/** @brief Fija la salida. @p value se limita al máximo de la resolución. */
hal_status_t hal_dac_write(uint8_t channel, uint32_t value);

/** @brief Deshabilita un canal DAC. */
hal_status_t hal_dac_deinit(uint8_t channel);

/** @} */ /* hal_dac */
#endif    /* HAL_ENABLE_DAC */

/* ========================================================================== */
#if HAL_ENABLE_PWM
/** @defgroup hal_pwm PWM
 *  @brief Modulación por ancho de pulso. El port asigna el canal de hardware.
 *  @{
 */

/** @brief Salida PWM. El port guarda su estado en @c priv. */
typedef struct {
    hal_pin_t pin;
    hal_pin_t pin_low; /**< Pin complementario o HAL_PIN_NONE. */
    uint8_t channel;   /**< Canal asignado por el port. */
    uint32_t freq_hz;
    uint8_t resolution_bits;
    uint32_t max_duty;     /**< (2^bits)-1. */
    uint32_t dead_time_ns; /**< Tiempo muerto real aplicado (solo con pin complementario). */
    void *priv;
} hal_pwm_t;

/**
 * @brief Inicia una salida PWM en @p pin.
 * @param[in] freq_hz         Frecuencia en Hz.
 * @param[in] resolution_bits Resolución del ciclo de trabajo, según lo admita el port.
 * @note  En muchos MCU, los canales de un mismo temporizador comparten frecuencia y resolución.
 *        Si no hay combinación posible, devuelve HAL_ERR_BUSY.
 */
hal_status_t hal_pwm_init(hal_pwm_t *p, hal_pin_t pin, uint32_t freq_hz, uint8_t resolution_bits);

/**
 * @brief Inicia un par de salidas complementarias (puente en H, inversores) con tiempo muerto.
 * @details @p pin_high sigue el ciclo de trabajo; @p pin_low es su complemento menos
 *          @p dead_time_ns en cada flanco, para evitar cortocircuitos.
 * @note  Sin soporte (HAL_HAS_PWM_COMPLEMENTARY = 0): HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_pwm_complementary_init(hal_pwm_t *p, hal_pin_t pin_high, hal_pin_t pin_low, uint32_t freq_hz,
                                        uint8_t resolution_bits, uint32_t dead_time_ns);

/** @brief Fija el ciclo de trabajo en valor crudo. Se limita a @c max_duty. */
hal_status_t hal_pwm_set_duty(hal_pwm_t *p, uint32_t duty);

/**
 * @brief Cambia la frecuencia sin liberar el canal (zumbadores, motores).
 * @details El port puede reducir la resolución para alcanzar la frecuencia; actualiza
 *          @c freq_hz y @c max_duty. El ciclo de trabajo vuelve a 0: llamar después a hal_pwm_set_duty.
 */
hal_status_t hal_pwm_set_freq(hal_pwm_t *p, uint32_t freq_hz);

/** @brief Invierte la polaridad de la salida (activo en bajo). */
hal_status_t hal_pwm_set_invert(hal_pwm_t *p, bool invert);

/** @brief Reanuda la salida tras hal_pwm_stop. hal_pwm_init ya la deja activa. */
hal_status_t hal_pwm_start(hal_pwm_t *p);

/** @brief Pausa la salida (nivel en reposo) conservando el canal y su configuración. */
hal_status_t hal_pwm_stop(hal_pwm_t *p);

/** @brief Detiene la salida y libera el canal. */
hal_status_t hal_pwm_deinit(hal_pwm_t *p);

/** @brief Fija el ciclo de trabajo en porcentaje (0 a 100, con límite). */
static inline hal_status_t hal_pwm_set_percent(hal_pwm_t *p, uint8_t percent) {
    if (!p) {
        return HAL_ERR_INVALID_ARG;
    }
    if (percent > 100) {
        percent = 100;
    }
    return hal_pwm_set_duty(p, (uint32_t)(((uint64_t)p->max_duty * percent) / 100u));
}

/**
 * @brief Fija el ancho del pulso en microsegundos, útil para servos (p. ej. 1000 a 2000 µs).
 */
static inline hal_status_t hal_pwm_set_pulse_us(hal_pwm_t *p, uint32_t pulse_us) {
    if (!p || p->freq_hz == 0) {
        return HAL_ERR_INVALID_ARG;
    }
    uint64_t duty = ((uint64_t)pulse_us * p->freq_hz * p->max_duty) / 1000000u;
    if (duty > p->max_duty) {
        duty = p->max_duty;
    }
    return hal_pwm_set_duty(p, (uint32_t)duty);
}

/**
 * @brief Emite un tono cuadrado de @p freq_hz con 50 % de ciclo. @p freq_hz = 0 lo silencia.
 */
static inline hal_status_t hal_pwm_tone(hal_pwm_t *p, uint32_t freq_hz) {
    hal_status_t s;
    if (!p) {
        return HAL_ERR_INVALID_ARG;
    }
    if (freq_hz == 0) {
        return hal_pwm_set_duty(p, 0);
    }
    s = hal_pwm_set_freq(p, freq_hz);
    if (s != HAL_OK) {
        return s;
    }
    return hal_pwm_set_percent(p, 50);
}

/** @} */ /* hal_pwm */
#endif    /* HAL_ENABLE_PWM */

/* ========================================================================== */
#if HAL_ENABLE_TIMER
/** @defgroup hal_timer Tiempo y temporizadores
 *  @brief Tiempo desde el arranque, retardos y temporizadores por software.
 *  @{
 */

/** @brief Modo de un temporizador. */
typedef enum { HAL_TIMER_ONESHOT, HAL_TIMER_PERIODIC } hal_timer_mode_t;

/**
 * @brief Callback de temporizador.
 * @note  Contexto: ISR si HAL_TIMER_CB_IN_ISR es 1; tarea en otro caso.
 */
typedef void (*hal_timer_cb_t)(void *arg);

/** @brief Temporizador. El port guarda su estado en @c priv. */
typedef struct {
    void *priv;
} hal_timer_t;

/** @brief Tiempo desde el arranque, en microsegundos. Monótono. ISR-safe. */
uint64_t hal_time_us(void);

/**
 * @brief Espera activa de microsegundos. Solo para retardos muy cortos.
 * @note  La precisión depende de la frecuencia de CPU; llamar a hal_system_cpu_freq_hz para calibrar.
 */
void hal_delay_us(uint32_t us);

/** @brief Bloquea la tarea o el hilo actual durante @p ms milisegundos. */
void hal_delay_ms(uint32_t ms);

/**
 * @brief Tiempo desde el arranque, en milisegundos. ISR-safe.
 * @note  Usa aritmética de 64 bits; en MCU de 8 bits conviene hal_millis.
 */
static inline uint64_t hal_time_ms(void) {
    return hal_time_us() / 1000u;
}

/**
 * @brief Milisegundos desde el arranque en 32 bits (da la vuelta a los ~49,7 días). ISR-safe.
 * @details Para medir intervalos usar la resta sin signo, que es correcta aunque haya vuelta:
 *          `(uint32_t)(hal_millis() - inicio)`.
 */
static inline uint32_t hal_millis(void) {
    return (uint32_t)hal_time_ms();
}

/** @brief true si han pasado al menos @p timeout_ms desde @p start_ms (de hal_millis). Seguro ante la vuelta del
 * contador. */
static inline bool hal_timeout_expired_ms(uint32_t start_ms, uint32_t timeout_ms) {
    return (uint32_t)(hal_millis() - start_ms) >= timeout_ms;
}

/**
 * @brief Inicia un temporizador.
 * @param[in] period_us Periodo (periódico) o retardo (una vez), en microsegundos. Mayor que 0.
 */
hal_status_t hal_timer_start(hal_timer_t *t, hal_timer_mode_t mode, uint32_t period_us, hal_timer_cb_t cb, void *arg);

/** @brief Detiene y libera un temporizador. */
hal_status_t hal_timer_stop(hal_timer_t *t);

#if HAL_ENABLE_GPIO
/**
 * @brief Mide la duración de un pulso en @p pin (equivalente a pulseIn): sensores ultrasónicos, RC.
 * @details Espera a que termine un pulso en curso, espera el siguiente flanco de inicio y mide
 *          hasta que el nivel cambia.
 * @param[in]  level      Nivel del pulso a medir (true = pulso alto).
 * @param[in]  timeout_us Tiempo máximo total.
 * @param[out] width_us   Duración en microsegundos.
 * @return HAL_ERR_TIMEOUT si no hubo un pulso completo a tiempo.
 */
static inline hal_status_t hal_gpio_pulse_in_us(hal_pin_t pin, bool level, uint32_t timeout_us, uint32_t *width_us) {
    bool v;
    hal_status_t s;
    uint64_t t0;
    uint64_t start;
    if (!width_us) {
        return HAL_ERR_INVALID_ARG;
    }
    start = hal_time_us();
    for (;;) { /* termina un pulso previo */
        s = hal_gpio_read(pin, &v);
        if (s != HAL_OK) {
            return s;
        }
        if (v != level) {
            break;
        }
        if ((hal_time_us() - start) >= timeout_us) {
            return HAL_ERR_TIMEOUT;
        }
    }
    for (;;) { /* espera el flanco de inicio */
        s = hal_gpio_read(pin, &v);
        if (s != HAL_OK) {
            return s;
        }
        if (v == level) {
            break;
        }
        if ((hal_time_us() - start) >= timeout_us) {
            return HAL_ERR_TIMEOUT;
        }
    }
    t0 = hal_time_us();
    for (;;) { /* mide hasta el flanco de fin */
        s = hal_gpio_read(pin, &v);
        if (s != HAL_OK) {
            return s;
        }
        if (v != level) {
            break;
        }
        if ((hal_time_us() - start) >= timeout_us) {
            return HAL_ERR_TIMEOUT;
        }
    }
    *width_us = (uint32_t)(hal_time_us() - t0);
    return HAL_OK;
}

/**
 * @brief Envía un byte por dos pines con reloj por software (equivalente a shiftOut). Reloj en reposo bajo.
 * @param[in] msb_first      true = MSB primero.
 * @param[in] half_period_us Semiperiodo del reloj; 0 = lo más rápido posible.
 */
static inline hal_status_t hal_gpio_shift_out(hal_pin_t data_pin, hal_pin_t clock_pin, bool msb_first, uint8_t value,
                                              uint32_t half_period_us) {
    for (uint8_t i = 0; i < 8u; i++) {
        bool bit = msb_first ? (((value >> (7u - i)) & 1u) != 0u) : (((value >> i) & 1u) != 0u);
        hal_status_t s = hal_gpio_write(data_pin, bit);
        if (s != HAL_OK) {
            return s;
        }
        if (half_period_us) {
            hal_delay_us(half_period_us);
        }
        s = hal_gpio_write(clock_pin, true);
        if (s != HAL_OK) {
            return s;
        }
        if (half_period_us) {
            hal_delay_us(half_period_us);
        }
        s = hal_gpio_write(clock_pin, false);
        if (s != HAL_OK) {
            return s;
        }
    }
    return HAL_OK;
}

/**
 * @brief Recibe un byte por dos pines con reloj por software (equivalente a shiftIn). Lee tras el flanco de subida.
 * @param[out] value Byte recibido.
 */
static inline hal_status_t hal_gpio_shift_in(hal_pin_t data_pin, hal_pin_t clock_pin, bool msb_first, uint8_t *value,
                                             uint32_t half_period_us) {
    uint8_t out = 0;
    if (!value) {
        return HAL_ERR_INVALID_ARG;
    }
    for (uint8_t i = 0; i < 8u; i++) {
        bool bit;
        hal_status_t s = hal_gpio_write(clock_pin, true);
        if (s != HAL_OK) {
            return s;
        }
        if (half_period_us) {
            hal_delay_us(half_period_us);
        }
        s = hal_gpio_read(data_pin, &bit);
        if (s != HAL_OK) {
            return s;
        }
        if (bit) {
            out = (uint8_t)(out | (msb_first ? (1u << (7u - i)) : (1u << i)));
        }
        s = hal_gpio_write(clock_pin, false);
        if (s != HAL_OK) {
            return s;
        }
        if (half_period_us) {
            hal_delay_us(half_period_us);
        }
    }
    *value = out;
    return HAL_OK;
}
#endif /* HAL_ENABLE_GPIO */

/** @} */ /* hal_timer */
#endif    /* HAL_ENABLE_TIMER */

/* ========================================================================== */
#if HAL_ENABLE_COUNTER
/** @defgroup hal_counter Contador de pulsos y encoder
 *  @brief Cuenta flancos por hardware sin cargar la CPU: caudalímetros, tacómetros, encoders.
 *  @{
 */

/** @brief Qué cuenta el contador. */
typedef enum {
    HAL_COUNTER_RISING,    /**< Flancos de subida en @c pin. */
    HAL_COUNTER_FALLING,   /**< Flancos de bajada en @c pin. */
    HAL_COUNTER_BOTH,      /**< Ambos flancos en @c pin. */
    HAL_COUNTER_QUADRATURE /**< Encoder en cuadratura con @c pin y @c pin_b; cuenta con signo (HAL_HAS_QUADRATURE). */
} hal_counter_mode_t;

/** @brief Configuración de un contador. */
typedef struct {
    hal_pin_t pin;   /**< Entrada de pulsos (canal A en cuadratura). */
    hal_pin_t pin_b; /**< Canal B. Solo se lee en modo QUADRATURE. */
    hal_counter_mode_t mode;
    uint32_t glitch_filter_ns; /**< Ignora pulsos más cortos que esto. 0 = sin filtro. */
    bool pull_up;              /**< true activa el pull-up interno en las entradas. */
} hal_counter_config_t;

/** @brief Contador. El port guarda su estado en @c priv. */
typedef struct {
    hal_pin_t pin;
    void *priv;
} hal_counter_t;

/**
 * @brief Inicia un contador. Si el hardware es más estrecho de 32 bits, el port extiende el rango.
 * @note  Sin soporte (HAL_HAS_COUNTER = 0): HAL_ERR_NOT_SUPPORTED. Modo QUADRATURE sin
 *        HAL_HAS_QUADRATURE: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_counter_init(hal_counter_t *c, const hal_counter_config_t *cfg);

/** @brief Lee la cuenta acumulada (con signo en cuadratura). ISR-safe. */
hal_status_t hal_counter_read(const hal_counter_t *c, int32_t *count);

/** @brief Pone la cuenta a cero. ISR-safe. */
hal_status_t hal_counter_reset(hal_counter_t *c);

/** @brief Detiene el contador y libera sus recursos. */
hal_status_t hal_counter_deinit(hal_counter_t *c);

/** @} */ /* hal_counter */
#endif    /* HAL_ENABLE_COUNTER */

/* ========================================================================== */
#if HAL_ENABLE_IRQ
/** @defgroup hal_irq Interrupciones y secciones críticas
 *  @brief Enmascarado global, habilitación por número de vector y detección de contexto.
 *  @details Mantener las secciones críticas breves. Pueden anidarse con save/restore.
 *  @{
 */

/** @brief Estado de interrupciones guardado por hal_irq_save. ISR-safe. */
typedef uint32_t hal_irq_state_t;

/** @brief Número de vector de interrupción. Cada port documenta su tabla. */
typedef uint32_t hal_irq_num_t;

/** @brief Manejador de una interrupción registrada con hal_irq_attach. Contexto: ISR. */
typedef void (*hal_irq_handler_t)(void *arg);

/** @brief Enmascara las interrupciones y devuelve el estado anterior. ISR-safe. */
hal_irq_state_t hal_irq_save(void);

/** @brief Restaura el estado devuelto por hal_irq_save. ISR-safe. */
void hal_irq_restore(hal_irq_state_t state);

/** @brief true si el código se está ejecutando dentro de una ISR. ISR-safe. */
bool hal_in_isr(void);

/**
 * @brief Habilita una interrupción concreta del controlador (no el global).
 * @note  Para interrupciones de pin, usar hal_gpio_attach_irq en su lugar.
 */
hal_status_t hal_irq_enable(hal_irq_num_t irq);

/** @brief Deshabilita una interrupción concreta del controlador. */
hal_status_t hal_irq_disable(hal_irq_num_t irq);

/**
 * @brief Asocia un manejador a un vector de interrupción del controlador.
 * @details El port mantiene una tabla de despacho; no hace falta tocar la tabla de vectores.
 *          @p handler NULL desasocia.
 */
hal_status_t hal_irq_attach(hal_irq_num_t irq, hal_irq_handler_t handler, void *arg);

/** @brief Borra una interrupción pendiente sin atenderla. */
hal_status_t hal_irq_clear_pending(hal_irq_num_t irq);

/**
 * @brief Fija la prioridad de una interrupción.
 * @param[in] priority 0 = la más urgente. Rango 0 .. HAL_IRQ_PRIORITY_LEVELS - 1.
 * @note  Sin prioridades configurables: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_irq_set_priority(hal_irq_num_t irq, uint8_t priority);

/**
 * @brief Sección crítica con alcance de bloque.
 * @code
 * {
 *     HAL_CRITICAL_ENTER();
 *     contador++;
 *     HAL_CRITICAL_EXIT();
 * }
 * @endcode
 * @warning Declara una variable local: ENTER y EXIT deben estar en el mismo bloque, una sola
 *          vez por bloque, y no se debe salir del bloque (return, break) antes de EXIT.
 */
#define HAL_CRITICAL_ENTER() hal_irq_state_t hal_crit_state_ = hal_irq_save()
#define HAL_CRITICAL_EXIT()  hal_irq_restore(hal_crit_state_)

/** @} */ /* hal_irq */
#endif    /* HAL_ENABLE_IRQ */

/* ========================================================================== */
#if HAL_ENABLE_WDT
/** @defgroup hal_wdt Watchdog
 *  @brief Vigilancia del sistema. Si no se alimenta a tiempo, el MCU se reinicia.
 *  @{
 */

/** @brief Configuración del watchdog. */
typedef struct {
    uint32_t timeout_ms; /**< Tiempo límite sin alimentar. */
    uint32_t window_ms;  /**< Modo ventana: alimentar antes de este tiempo también reinicia. 0 = sin ventana. */
    bool pause_in_sleep; /**< true detiene la cuenta durante el sueño (si el hardware lo permite). */
    bool pause_in_debug; /**< true detiene la cuenta con el depurador parado en un punto de ruptura. */
} hal_wdt_config_t;

/**
 * @brief Callback de aviso previo del watchdog. Contexto: ISR.
 */
typedef void (*hal_wdt_cb_t)(void *arg);

/**
 * @brief Arranca el watchdog.
 * @details El port redondea @c timeout_ms al valor más cercano que soporte sin quedarse corto
 *          (usar hal_wdt_get_limits para conocer el rango). @c window_ms distinto de 0 sin
 *          HAL_HAS_WDT_WINDOW devuelve HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_wdt_init(const hal_wdt_config_t *cfg);

/** @brief Alimenta el watchdog. Debe llamarse antes del tiempo límite (y después de la ventana). */
hal_status_t hal_wdt_feed(void);

/** @brief Detiene el watchdog. HAL_ERR_NOT_SUPPORTED si HAL_HAS_WDT_STOP es 0. */
hal_status_t hal_wdt_stop(void);

/** @brief Rango de tiempos límite que admite el hardware, en ms. */
hal_status_t hal_wdt_get_limits(uint32_t *min_ms, uint32_t *max_ms);

/**
 * @brief Pide una interrupción @p lead_ms milisegundos antes del reinicio (para guardar estado).
 * @note  Debe llamarse antes de hal_wdt_init. Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_wdt_set_early_warning(uint32_t lead_ms, hal_wdt_cb_t cb, void *arg);

/** @brief Arranca el watchdog con un tiempo límite simple, sin ventana ni pausas. */
static inline hal_status_t hal_wdt_start(uint32_t timeout_ms) {
    hal_wdt_config_t c;
    c.timeout_ms = timeout_ms;
    c.window_ms = 0;
    c.pause_in_sleep = false;
    c.pause_in_debug = false;
    return hal_wdt_init(&c);
}

/** @} */ /* hal_wdt */
#endif    /* HAL_ENABLE_WDT */

/* ========================================================================== */
#if HAL_ENABLE_NVM
/** @defgroup hal_nvm Almacenamiento no volátil
 *  @brief Pares clave-valor persistentes. El port elige el medio: EEPROM, páginas de flash
 *         interna, FRAM, flash externa o partición de archivos.
 *  @details @p ns es un espacio de nombres; NULL o cadena vacía usan el valor por defecto.
 *           Las claves tienen como máximo HAL_NVM_KEY_MAX caracteres.
 *           Si el port no tiene espacios de nombres, los ignora.
 *           Las escrituras consumen vida útil del medio (EEPROM y flash tienen ciclos limitados).
 *  @{
 */

/** @brief Prepara el almacenamiento. Si está corrupto, lo reformatea (se pierden los datos). */
hal_status_t hal_nvm_init(void);

/** @brief Borra una clave. */
hal_status_t hal_nvm_erase(const char *ns, const char *key);

/** @brief Borra todas las claves de un espacio de nombres (NULL = el por defecto). */
hal_status_t hal_nvm_erase_all(const char *ns);

/** @brief Guarda un entero de 32 bits. */
hal_status_t hal_nvm_set_u32(const char *ns, const char *key, uint32_t value);

/** @brief Lee un entero de 32 bits. HAL_ERR_NOT_FOUND si la clave no existe. */
hal_status_t hal_nvm_get_u32(const char *ns, const char *key, uint32_t *value);

/** @brief Guarda un bloque binario. */
hal_status_t hal_nvm_set_blob(const char *ns, const char *key, const void *data, size_t len);

/**
 * @brief Lee un bloque binario.
 * @param[in]     data Buffer de destino. NULL para consultar solo el tamaño almacenado.
 * @param[in,out] len  Entrada: tamaño del buffer. Salida: bytes leídos (o tamaño almacenado
 *                     si @p data es NULL). HAL_ERR_OVERFLOW si el buffer es pequeño.
 */
hal_status_t hal_nvm_get_blob(const char *ns, const char *key, void *data, size_t *len);

/**
 * @brief Fuerza a escribir en el medio los cambios que el port tenga en caché.
 * @note  Los ports que escriben directamente devuelven HAL_OK sin hacer nada.
 */
hal_status_t hal_nvm_commit(void);

/** @brief Guarda un entero de 32 bits con signo. */
static inline hal_status_t hal_nvm_set_i32(const char *ns, const char *key, int32_t value) {
    return hal_nvm_set_u32(ns, key, (uint32_t)value);
}

/** @brief Lee un entero de 32 bits con signo. */
static inline hal_status_t hal_nvm_get_i32(const char *ns, const char *key, int32_t *value) {
    uint32_t u;
    hal_status_t s;
    if (!value) {
        return HAL_ERR_INVALID_ARG;
    }
    s = hal_nvm_get_u32(ns, key, &u);
    if (s == HAL_OK) {
        *value = (int32_t)u;
    }
    return s;
}

/** @brief Guarda una cadena terminada en cero (incluye el terminador). */
static inline hal_status_t hal_nvm_set_str(const char *ns, const char *key, const char *str) {
    size_t n = 0;
    if (!str) {
        return HAL_ERR_INVALID_ARG;
    }
    while (str[n] != '\0') {
        n++;
    }
    return hal_nvm_set_blob(ns, key, str, n + 1u);
}

/**
 * @brief Lee una cadena. Siempre queda terminada en cero si @p size es mayor que 0.
 * @param[in] size Tamaño de @p buf, incluido el terminador.
 */
static inline hal_status_t hal_nvm_get_str(const char *ns, const char *key, char *buf, size_t size) {
    size_t n = size;
    hal_status_t s;
    if (!buf || size == 0) {
        return HAL_ERR_INVALID_ARG;
    }
    s = hal_nvm_get_blob(ns, key, buf, &n);
    if (s == HAL_OK) {
        buf[(n < size) ? n : (size - 1u)] = '\0';
    }
    return s;
}

/** @} */ /* hal_nvm */
#endif    /* HAL_ENABLE_NVM */

/* ========================================================================== */
#if HAL_ENABLE_FLASH
/** @defgroup hal_flash Memoria no volátil cruda
 *  @brief Lectura, escritura y borrado por regiones de flash o EEPROM. Base para bootloaders,
 *         actualizaciones OTA, registros circulares y sistemas de archivos.
 *  @details Una *región* es una zona de memoria que el port expone a la aplicación (la
 *           definen el linker o la configuración del port). Todos los desplazamientos son
 *           relativos al inicio de la región. La región 0 es la zona de datos libre; las
 *           demás son específicas del port (p. ej. ranuras de aplicación para OTA).
 *           En flash hay que borrar antes de escribir y solo se puede pasar de 1 a 0; en
 *           EEPROM @c erase_size puede ser 1.
 *  @warning Escribir o borrar flash interna puede detener la CPU y bloquear la ejecución de
 *           código desde esa misma flash. El port debe ejecutar estas operaciones desde RAM
 *           (@ref HAL_RAMFUNC) y gestionar las interrupciones.
 *  @{
 */

/** @brief Características de una región. */
typedef struct {
    uint32_t size;        /**< Tamaño total en bytes. */
    uint32_t erase_size;  /**< Unidad mínima de borrado (sector o página). */
    uint32_t write_size;  /**< Unidad mínima y alineación de escritura (1, 2, 4, 8...). */
    uint8_t erased_value; /**< Valor de un byte borrado (0xFF en flash). */
    bool read_only;       /**< true si la región no admite escritura ni borrado. */
} hal_flash_info_t;

/** @brief Consulta las características de la región @p region (0 .. HAL_FLASH_REGIONS - 1). */
hal_status_t hal_flash_get_info(uint8_t region, hal_flash_info_t *info);

/** @brief Lee @p len bytes desde @p offset. */
hal_status_t hal_flash_read(uint8_t region, uint32_t offset, void *data, size_t len);

/**
 * @brief Escribe @p len bytes en @p offset. La zona debe estar borrada.
 * @return HAL_ERR_ALIGN si @p offset o @p len no son múltiplos de @c write_size;
 *         HAL_ERR_PROTECTED si la región es de solo lectura; HAL_ERR_IO si falla la verificación.
 */
hal_status_t hal_flash_write(uint8_t region, uint32_t offset, const void *data, size_t len);

/**
 * @brief Borra @p len bytes desde @p offset. Ambos deben ser múltiplos de @c erase_size.
 * @return HAL_ERR_ALIGN si no lo son; HAL_ERR_PROTECTED si la región es de solo lectura.
 */
hal_status_t hal_flash_erase(uint8_t region, uint32_t offset, size_t len);

/** @} */ /* hal_flash */
#endif    /* HAL_ENABLE_FLASH */

/* ========================================================================== */
#if HAL_ENABLE_RTC
/** @defgroup hal_rtc Reloj de tiempo real
 *  @brief Fecha y hora, alarmas y conversión a tiempo Unix. Puede ser un RTC externo, interno
 *         o el reloj del sistema, según el port.
 *  @{
 */

/** @brief Fecha y hora. La hora está en UTC salvo que el port indique otra cosa. */
typedef struct {
    uint16_t year;   /**< Año completo, p. ej. 2026. */
    uint8_t month;   /**< 1 a 12. */
    uint8_t day;     /**< 1 a 31. */
    uint8_t hour;    /**< 0 a 23. */
    uint8_t minute;  /**< 0 a 59. */
    uint8_t second;  /**< 0 a 59. */
    uint8_t weekday; /**< 0 = domingo a 6 = sábado. */
} hal_datetime_t;

/**
 * @brief Callback de alarma del RTC. Contexto: ISR.
 */
typedef void (*hal_rtc_alarm_cb_t)(void *arg);

/** @brief Inicializa el reloj. */
hal_status_t hal_rtc_init(void);

/** @brief Lee la fecha y hora. */
hal_status_t hal_rtc_get(hal_datetime_t *dt);

/** @brief Fija la fecha y hora. */
hal_status_t hal_rtc_set(const hal_datetime_t *dt);

/**
 * @brief Indica si la hora es fiable (false si el RTC perdió la alimentación y no se ha puesto en hora).
 */
hal_status_t hal_rtc_is_valid(bool *valid);

/**
 * @brief Programa una alarma única en la fecha y hora @p dt (resolución de segundos).
 * @param[in] cb Se llama al sonar; NULL si solo se quiere despertar del sueño.
 * @note  La alarma puede despertar al sistema de hal_system_sleep. Sin soporte
 *        (HAL_HAS_RTC_ALARM = 0): HAL_ERR_NOT_SUPPORTED. Una sola alarma activa.
 */
hal_status_t hal_rtc_set_alarm(const hal_datetime_t *dt, hal_rtc_alarm_cb_t cb, void *arg);

/** @brief Cancela la alarma programada. */
hal_status_t hal_rtc_cancel_alarm(void);

/**
 * @brief Ajusta la deriva del cristal en partes por millón (positivo = adelantar).
 * @note  Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_rtc_set_calibration(int32_t ppm);

/** @brief Días de un mes (1 a 12) de un año, con años bisiestos gregorianos. 0 si el mes es inválido. */
static inline uint8_t hal_days_in_month(uint16_t year, uint8_t month) {
    static const uint8_t days[12] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};
    bool leap = ((year % 4u) == 0u && (year % 100u) != 0u) || ((year % 400u) == 0u);
    if (month < 1u || month > 12u) {
        return 0u;
    }
    return (uint8_t)(days[month - 1u] + ((month == 2u && leap) ? 1u : 0u));
}

/**
 * @brief Convierte fecha y hora UTC a segundos desde 1970-01-01 (tiempo Unix).
 * @return HAL_ERR_INVALID_ARG si la fecha es inválida o anterior a 1970.
 */
static inline hal_status_t hal_datetime_to_unix(const hal_datetime_t *dt, uint64_t *unix_s) {
    int32_t y, m, d, era;
    uint32_t yoe, mp, doy, doe;
    int32_t days;
    if (!dt || !unix_s || dt->year < 1970u || dt->month < 1u || dt->month > 12u || dt->day < 1u ||
        dt->day > hal_days_in_month(dt->year, dt->month) || dt->hour > 23u || dt->minute > 59u || dt->second > 59u) {
        return HAL_ERR_INVALID_ARG;
    }
    y = (int32_t)dt->year;
    m = (int32_t)dt->month;
    d = (int32_t)dt->day;
    if (m <= 2) {
        y -= 1;
    }
    era = y / 400;
    yoe = (uint32_t)(y - era * 400);
    mp = (uint32_t)((m + 9) % 12);
    doy = (153u * mp + 2u) / 5u + (uint32_t)d - 1u;
    doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    days = era * 146097 + (int32_t)doe - 719468;
    *unix_s = (uint64_t)days * 86400u + (uint64_t)dt->hour * 3600u + (uint64_t)dt->minute * 60u + dt->second;
    return HAL_OK;
}

/**
 * @brief Convierte segundos Unix a fecha y hora UTC (con día de la semana).
 * @return HAL_ERR_INVALID_ARG si el año resultante no cabe en 16 bits.
 */
static inline hal_status_t hal_datetime_from_unix(uint64_t unix_s, hal_datetime_t *dt) {
    uint64_t days64 = unix_s / 86400u;
    uint32_t secs, z, era, doe, yoe, doy, mp, d, m, y;
    if (!dt || days64 > 20000000u) {
        return HAL_ERR_INVALID_ARG;
    }
    secs = (uint32_t)(unix_s % 86400u);
    z = (uint32_t)days64 + 719468u;
    era = z / 146097u;
    doe = z - era * 146097u;
    yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    y = yoe + era * 400u;
    doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    mp = (5u * doy + 2u) / 153u;
    d = doy - (153u * mp + 2u) / 5u + 1u;
    m = (mp < 10u) ? (mp + 3u) : (mp - 9u);
    if (m <= 2u) {
        y += 1u;
    }
    if (y > 65535u) {
        return HAL_ERR_INVALID_ARG;
    }
    dt->year = (uint16_t)y;
    dt->month = (uint8_t)m;
    dt->day = (uint8_t)d;
    dt->hour = (uint8_t)(secs / 3600u);
    dt->minute = (uint8_t)((secs % 3600u) / 60u);
    dt->second = (uint8_t)(secs % 60u);
    dt->weekday = (uint8_t)((days64 + 4u) % 7u);
    return HAL_OK;
}

/** @brief Hora actual como tiempo Unix. */
static inline hal_status_t hal_rtc_get_unix(uint64_t *unix_s) {
    hal_datetime_t dt;
    hal_status_t s = hal_rtc_get(&dt);
    if (s != HAL_OK) {
        return s;
    }
    return hal_datetime_to_unix(&dt, unix_s);
}

/** @brief Pone la hora desde tiempo Unix. */
static inline hal_status_t hal_rtc_set_unix(uint64_t unix_s) {
    hal_datetime_t dt;
    hal_status_t s = hal_datetime_from_unix(unix_s, &dt);
    if (s != HAL_OK) {
        return s;
    }
    return hal_rtc_set(&dt);
}

/** @brief Programa una alarma dentro de @p seconds segundos (para despertar periódicamente). */
static inline hal_status_t hal_rtc_set_alarm_in(uint32_t seconds, hal_rtc_alarm_cb_t cb, void *arg) {
    uint64_t now;
    hal_datetime_t dt;
    hal_status_t s = hal_rtc_get_unix(&now);
    if (s != HAL_OK) {
        return s;
    }
    s = hal_datetime_from_unix(now + seconds, &dt);
    if (s != HAL_OK) {
        return s;
    }
    return hal_rtc_set_alarm(&dt, cb, arg);
}

/** @} */ /* hal_rtc */
#endif    /* HAL_ENABLE_RTC */

/* ========================================================================== */
#if HAL_ENABLE_CAN
/** @defgroup hal_can CAN
 *  @brief Bus CAN 2.0A/2.0B y CAN FD. Los ports sin controlador CAN devuelven HAL_ERR_NOT_SUPPORTED.
 *  @{
 */

/** @brief Modo de funcionamiento del controlador. */
typedef enum {
    HAL_CAN_MODE_NORMAL,      /**< Envía y recibe. */
    HAL_CAN_MODE_LISTEN_ONLY, /**< Solo escucha, sin enviar ACK ni tramas (analizadores de bus). */
    HAL_CAN_MODE_LOOPBACK     /**< Lo enviado se recibe internamente, sin tocar el bus (pruebas). */
} hal_can_mode_t;

/** @brief Estado de errores del nodo. */
typedef enum {
    HAL_CAN_STATE_ACTIVE,        /**< Funcionamiento normal. */
    HAL_CAN_STATE_ERROR_PASSIVE, /**< Muchos errores: el nodo ya no puede señalar errores activamente. */
    HAL_CAN_STATE_BUS_OFF        /**< Desconectado del bus. Requiere hal_can_recover. */
} hal_can_state_t;

/** @brief Configuración de un controlador CAN. */
typedef struct {
    uint8_t port; /**< Índice (0 .. HAL_CAN_COUNT - 1). */
    hal_pin_t tx_pin;
    hal_pin_t rx_pin;
    uint32_t bitrate;    /**< Velocidad de arbitraje en bits/s, p. ej. 500000. */
    uint32_t fd_bitrate; /**< Velocidad de la fase de datos de CAN FD. 0 = sin FD. */
    hal_can_mode_t mode;
} hal_can_config_t;

/** @brief Trama CAN. */
typedef struct {
    uint32_t id;   /**< Identificador de 11 o 29 bits. */
    bool extended; /**< true = identificador de 29 bits. */
    bool remote;   /**< true = trama remota (RTR). Solo en CAN clásico. */
    bool fd;       /**< true = trama CAN FD. */
    bool brs;      /**< true = fase de datos a @c fd_bitrate (bit rate switch). Solo con @c fd. */
    uint8_t
        dlc; /**< Longitud de datos en bytes (no el código DLC): 0 a 8; con FD también 12, 16, 20, 24, 32, 48 o 64. */
    uint8_t data[HAL_CAN_MAX_DATA];
} hal_can_frame_t;

/** @brief Estado del controlador. */
typedef struct {
    hal_can_state_t state;
    uint32_t tx_errors;  /**< Contador de errores de transmisión. */
    uint32_t rx_errors;  /**< Contador de errores de recepción. */
    uint32_t rx_pending; /**< Tramas esperando en la cola de recepción. */
} hal_can_status_t;

/** @brief Callback de trama recibida. Contexto: ISR. Leer con hal_can_receive (timeout 0). */
typedef void (*hal_can_rx_cb_t)(uint8_t port, void *arg);

hal_status_t hal_can_init(const hal_can_config_t *cfg);
hal_status_t hal_can_deinit(uint8_t port);
hal_status_t hal_can_send(uint8_t port, const hal_can_frame_t *frame, uint32_t timeout_ms);
hal_status_t hal_can_receive(uint8_t port, hal_can_frame_t *frame, uint32_t timeout_ms);

/**
 * @brief Añade un filtro de aceptación: se recibe la trama si `(id_recibido & mask) == (id & mask)`.
 * @details Tras hal_can_init se aceptan todas las tramas. Al añadir el primer filtro, solo pasan
 *          las que cumplan algún filtro. Si el hardware se queda sin filtros: HAL_ERR_NO_MEM.
 */
hal_status_t hal_can_add_filter(uint8_t port, uint32_t id, uint32_t mask, bool extended);

/** @brief Quita todos los filtros: vuelve a aceptar todas las tramas. */
hal_status_t hal_can_clear_filters(uint8_t port);

/** @brief Consulta el estado y los contadores de error. */
hal_status_t hal_can_get_status(uint8_t port, hal_can_status_t *status);

/** @brief Reconecta el controlador tras un bus-off. */
hal_status_t hal_can_recover(uint8_t port);

/** @brief Registra un callback de recepción. @p cb NULL lo desactiva. */
hal_status_t hal_can_set_rx_callback(uint8_t port, hal_can_rx_cb_t cb, void *arg);

/** @} */ /* hal_can */
#endif    /* HAL_ENABLE_CAN */

/* ========================================================================== */
#if HAL_ENABLE_RNG
/** @defgroup hal_rng Generador de números aleatorios
 *  @brief Bytes aleatorios para claves, nonces e identificadores.
 *  @details Solo un TRNG (generador hardware) es válido para criptografía. Un PRNG por software
 *           sembrado con un valor fijo o con el tiempo NO debe usarse para claves. Si el port no
 *           tiene TRNG, devuelve HAL_ERR_NOT_SUPPORTED en lugar de dar aleatoriedad débil.
 *  @{
 */

/**
 * @brief Rellena @p buf con @p len bytes aleatorios.
 * @return HAL_ERR_NOT_SUPPORTED si el port no tiene TRNG; HAL_ERR_BUSY si el generador
 *         todavía no tiene entropía suficiente (reintentar).
 */
hal_status_t hal_rng_get(void *buf, size_t len);

/** @brief Un entero aleatorio de 32 bits. */
static inline hal_status_t hal_rng_u32(uint32_t *value) {
    if (!value) {
        return HAL_ERR_INVALID_ARG;
    }
    return hal_rng_get(value, sizeof *value);
}

/** @} */ /* hal_rng */
#endif    /* HAL_ENABLE_RNG */

/* ========================================================================== */
#if HAL_ENABLE_I2S
/** @defgroup hal_i2s I2S
 *  @brief Audio digital: micrófonos MEMS, códecs y amplificadores.
 *  @details Muestras de 16 bits: `int16_t` en el orden nativo. Muestras de 24 o 32 bits: ocupan
 *           32 bits (`int32_t`) con el valor alineado a la izquierda. En estéreo se intercalan
 *           izquierdo y derecho. Sin controlador I2S: HAL_ERR_NOT_SUPPORTED.
 *  @{
 */

/** @brief Dirección de los datos. */
typedef enum { HAL_I2S_DIR_TX, HAL_I2S_DIR_RX, HAL_I2S_DIR_DUPLEX } hal_i2s_dir_t;

/** @brief Formato de trama. */
typedef enum {
    HAL_I2S_FMT_PHILIPS,       /**< I2S estándar. */
    HAL_I2S_FMT_MSB_JUSTIFIED, /**< Justificado a la izquierda. */
    HAL_I2S_FMT_LSB_JUSTIFIED  /**< Justificado a la derecha. */
} hal_i2s_format_t;

/** @brief Configuración de un controlador I2S. */
typedef struct {
    uint8_t port; /**< Índice (0 .. HAL_I2S_COUNT - 1). */
    hal_i2s_dir_t direction;
    bool slave; /**< true: el reloj lo da el otro extremo. */
    hal_i2s_format_t format;
    uint32_t sample_rate_hz; /**< p. ej. 16000, 44100, 48000. */
    uint8_t bits;            /**< 16, 24 o 32. */
    uint8_t channels;        /**< 1 (mono) o 2 (estéreo). */
    hal_pin_t bclk_pin;      /**< Reloj de bit o HAL_PIN_DEFAULT. */
    hal_pin_t ws_pin;        /**< Selección de palabra (LRCLK) o HAL_PIN_DEFAULT. */
    hal_pin_t data_out_pin;  /**< Solo se lee con TX o DUPLEX. */
    hal_pin_t data_in_pin;   /**< Solo se lee con RX o DUPLEX. */
    bool use_mclk;           /**< true genera reloj maestro en @c mclk_pin. */
    hal_pin_t mclk_pin;      /**< Solo se lee con @c use_mclk. */
} hal_i2s_config_t;

hal_status_t hal_i2s_init(const hal_i2s_config_t *cfg);
hal_status_t hal_i2s_deinit(uint8_t port);

/** @brief Envía @p len bytes de muestras. @p written recibe los bytes aceptados (puede ser NULL). */
hal_status_t hal_i2s_write(uint8_t port, const void *data, size_t len, size_t *written, uint32_t timeout_ms);

/** @brief Recibe hasta @p len bytes de muestras. @p read_len recibe los bytes leídos. */
hal_status_t hal_i2s_read(uint8_t port, void *data, size_t len, size_t *read_len, uint32_t timeout_ms);

/** @} */ /* hal_i2s */
#endif    /* HAL_ENABLE_I2S */

/* ========================================================================== */
#if HAL_ENABLE_USB_CDC
/** @defgroup hal_usb_cdc USB CDC
 *  @brief Puerto serie virtual sobre USB (el MCU actúa como dispositivo). Útil como consola.
 *  @details Sin USB de dispositivo: HAL_ERR_NOT_SUPPORTED. El port se encarga de la pila USB,
 *           los descriptores y el servicio periódico que ésta necesite.
 *  @{
 */

/** @brief Inicia la pila USB y presenta el dispositivo CDC al equipo anfitrión. */
hal_status_t hal_usb_cdc_init(void);

/** @brief Detiene el dispositivo USB. */
hal_status_t hal_usb_cdc_deinit(void);

/** @brief Indica si hay un anfitrión con el puerto abierto (línea DTR activa). */
hal_status_t hal_usb_cdc_connected(bool *connected);

/** @brief Envía bytes. HAL_ERR_TIMEOUT si no se pudo en @p timeout_ms (anfitrión ausente o buffer lleno). */
hal_status_t hal_usb_cdc_write(const void *data, size_t len, uint32_t timeout_ms);

/** @brief Lee hasta @p len bytes. Espera como máximo @p timeout_ms al primero. @p read_len = 0 no es un error. */
hal_status_t hal_usb_cdc_read(void *buf, size_t len, size_t *read_len, uint32_t timeout_ms);

/** @brief Bytes pendientes de lectura. */
hal_status_t hal_usb_cdc_available(size_t *count);

/** @} */ /* hal_usb_cdc */
#endif    /* HAL_ENABLE_USB_CDC */

/* ========================================================================== */
#if HAL_ENABLE_DMA
/** @defgroup hal_dma DMA
 *  @brief Copias de memoria a memoria por DMA. El DMA de periféricos lo gestiona cada port internamente.
 *  @details Sin DMA (HAL_HAS_DMA = 0): HAL_ERR_NOT_SUPPORTED; usar memcpy.
 *  @{
 */

/** @brief Copia @p len bytes y espera a que termine. HAL_ERR_ALIGN si el hardware exige alineación. */
hal_status_t hal_dma_memcpy(void *dst, const void *src, size_t len, uint32_t timeout_ms);

/**
 * @brief Copia @p len bytes sin esperar; llama a @p cb al terminar (contexto ISR).
 * @note  Origen y destino deben permanecer válidos y sin solaparse hasta el callback.
 */
hal_status_t hal_dma_memcpy_async(void *dst, const void *src, size_t len, hal_xfer_cb_t cb, void *arg);

/** @} */ /* hal_dma */
#endif    /* HAL_ENABLE_DMA */

/* ========================================================================== */
#if HAL_ENABLE_ONEWIRE
/** @defgroup hal_onewire 1-Wire
 *  @brief Bus de un solo hilo (Dallas/Maxim: DS18B20, DS2401, iButton). Maestro único.
 *  @details Las tres primitivas de bit (@ref hal_onewire_reset, @ref hal_onewire_write_bit y
 *           @ref hal_onewire_read_bit) son críticas en tiempo: el port debe cumplir los tiempos
 *           del protocolo (en la práctica, deshabilitando interrupciones durante cada bit) y
 *           puede implementarlas con GPIO, con un UART o con un periférico dedicado.
 *           Se necesita una resistencia pull-up externa (4,7 kΩ típica).
 *  @{
 */

/** @brief Bus 1-Wire. El port guarda su estado en @c priv. */
typedef struct {
    hal_pin_t pin;
    void *priv;
} hal_onewire_t;

/** @brief Prepara el bus en @p pin. */
hal_status_t hal_onewire_init(hal_onewire_t *ow, hal_pin_t pin);

/** @brief Libera el bus. */
hal_status_t hal_onewire_deinit(hal_onewire_t *ow);

/** @brief Pulso de reset. @p presence = true si algún dispositivo respondió. */
hal_status_t hal_onewire_reset(hal_onewire_t *ow, bool *presence);

/** @brief Envía un bit. */
hal_status_t hal_onewire_write_bit(hal_onewire_t *ow, bool bit);

/** @brief Lee un bit. */
hal_status_t hal_onewire_read_bit(hal_onewire_t *ow, bool *bit);

/** @brief Envía un byte, bit menos significativo primero. */
static inline hal_status_t hal_onewire_write_byte(hal_onewire_t *ow, uint8_t value) {
    for (uint8_t i = 0; i < 8u; i++) {
        hal_status_t s = hal_onewire_write_bit(ow, ((value >> i) & 1u) != 0u);
        if (s != HAL_OK) {
            return s;
        }
    }
    return HAL_OK;
}

/** @brief Lee un byte, bit menos significativo primero. */
static inline hal_status_t hal_onewire_read_byte(hal_onewire_t *ow, uint8_t *value) {
    uint8_t out = 0;
    if (!value) {
        return HAL_ERR_INVALID_ARG;
    }
    for (uint8_t i = 0; i < 8u; i++) {
        bool bit;
        hal_status_t s = hal_onewire_read_bit(ow, &bit);
        if (s != HAL_OK) {
            return s;
        }
        if (bit) {
            out = (uint8_t)(out | (1u << i));
        }
    }
    *value = out;
    return HAL_OK;
}

/** @} */ /* hal_onewire */
#endif    /* HAL_ENABLE_ONEWIRE */

/* ========================================================================== */
#if HAL_ENABLE_WIFI
/** @defgroup hal_wifi WiFi
 *  @brief Conectividad WiFi 802.11 b/g/n (2,4 GHz): modo estación, access point y escaneo.
 *  @details Solo cubre el control de la radio y el estado de la conexión; la resolución de
 *           nombres y el transporte van en @ref hal_net. Un port puede implementar esta
 *           sección con una radio integrada en el propio MCU o controlando un módulo externo
 *           (p. ej. un módulo con firmware AT) por UART o SPI: la aplicación no distingue un
 *           caso del otro. Sin interfaz WiFi (HAL_HAS_WIFI = 0): HAL_ERR_NOT_SUPPORTED.
 *  @{
 */

#define HAL_WIFI_MAC_LEN 6

/** @brief Dirección IPv4 en orden natural (a.b.c.d). 0.0.0.0 ("sin asignar") se comprueba con hal_ipv4_is_unset. */
typedef struct {
    uint8_t a, b, c, d;
} hal_ipv4_t;

/** @brief Construye una hal_ipv4_t a partir de cuatro octetos, p. ej. HAL_IPV4(192, 168, 1, 10). */
#define HAL_IPV4(a_, b_, c_, d_) ((hal_ipv4_t){(uint8_t)(a_), (uint8_t)(b_), (uint8_t)(c_), (uint8_t)(d_)})

/** @brief true si la dirección vale 0.0.0.0 (sin asignar). */
static inline bool hal_ipv4_is_unset(hal_ipv4_t ip) {
    return ip.a == 0u && ip.b == 0u && ip.c == 0u && ip.d == 0u;
}

/** @brief Modo de funcionamiento de la interfaz WiFi. */
typedef enum {
    HAL_WIFI_MODE_STA,   /**< Solo estación: se conecta a una red existente. */
    HAL_WIFI_MODE_AP,    /**< Solo access point: crea una red propia. Requiere HAL_HAS_WIFI_AP. */
    HAL_WIFI_MODE_STA_AP /**< Ambos a la vez. Requiere HAL_HAS_WIFI_STA_AP. */
} hal_wifi_mode_t;

/** @brief Tipo de seguridad de una red. */
typedef enum {
    HAL_WIFI_SEC_OPEN,
    HAL_WIFI_SEC_WEP,
    HAL_WIFI_SEC_WPA_PSK,
    HAL_WIFI_SEC_WPA2_PSK,
    HAL_WIFI_SEC_WPA3_PSK,
    HAL_WIFI_SEC_WPA2_ENTERPRISE /**< Requiere credenciales adicionales que el port debe documentar. */
} hal_wifi_security_t;

/** @brief Estado de la interfaz WiFi. */
typedef enum {
    HAL_WIFI_STATE_DOWN,         /**< Radio apagada (antes de hal_wifi_init o tras hal_wifi_deinit). */
    HAL_WIFI_STATE_DISCONNECTED, /**< Radio encendida, sin conexión. */
    HAL_WIFI_STATE_CONNECTING,
    HAL_WIFI_STATE_CONNECTED, /**< Asociado y con IP asignada. */
    HAL_WIFI_STATE_AP_UP      /**< Access point propio activo. */
} hal_wifi_state_t;

/**
 * @brief Eventos asíncronos de la interfaz WiFi.
 * @note  Contexto: el que documente el port (normalmente la tarea de la pila de red, no ISR).
 */
typedef enum {
    HAL_WIFI_EVENT_CONNECTED,        /**< Asociado al punto de acceso (aún sin IP). */
    HAL_WIFI_EVENT_GOT_IP,           /**< IP asignada por DHCP o fija: ya se puede usar la red. */
    HAL_WIFI_EVENT_DISCONNECTED,     /**< Se perdió la conexión. El port documenta si reintenta solo. */
    HAL_WIFI_EVENT_AP_STA_CONNECTED, /**< Un cliente se unió al access point propio. */
    HAL_WIFI_EVENT_AP_STA_DISCONNECTED,
    HAL_WIFI_EVENT_SCAN_DONE
} hal_wifi_event_t;

/** @brief Datos de una red encontrada al escanear. */
typedef struct {
    char ssid[HAL_WIFI_SSID_MAX + 1];
    uint8_t bssid[HAL_WIFI_MAC_LEN];
    int8_t rssi_dbm;
    uint8_t channel;
    hal_wifi_security_t security;
} hal_wifi_scan_result_t;

/** @brief Configuración para conectarse como estación. */
typedef struct {
    char ssid[HAL_WIFI_SSID_MAX + 1];
    char password[HAL_WIFI_PASS_MAX + 1]; /**< Cadena vacía si la red es abierta. */
    uint8_t bssid[HAL_WIFI_MAC_LEN];      /**< Opcional: todo 0 = conectar por SSID a cualquier BSSID. */
    uint8_t channel;                      /**< 0 = automático. */
    bool use_static_ip;                   /**< false = DHCP. */
    hal_ipv4_t ip, gateway, netmask;      /**< Solo se leen si use_static_ip es true. */
} hal_wifi_sta_config_t;

/** @brief Configuración para crear un access point propio. */
typedef struct {
    char ssid[HAL_WIFI_SSID_MAX + 1];
    char password[HAL_WIFI_PASS_MAX + 1]; /**< Vacía para red abierta; mínimo 8 si es WPA2. */
    hal_wifi_security_t security;         /**< Normalmente HAL_WIFI_SEC_OPEN o HAL_WIFI_SEC_WPA2_PSK. */
    uint8_t channel;                      /**< 1 a 13 (según regulación local); 0 = el port elige. */
    uint8_t max_clients;                  /**< 0 = usar el máximo del port. */
    bool hidden;                          /**< true = no difundir el SSID. */
    hal_ipv4_t ip;                        /**< IP propia del AP; el port deriva la máscara si no se indica otra. */
} hal_wifi_ap_config_t;

/** @brief Estado actual de la interfaz WiFi. */
typedef struct {
    hal_wifi_state_t state;
    char ssid[HAL_WIFI_SSID_MAX + 1]; /**< Red asociada en modo estación; vacía si no aplica. */
    hal_ipv4_t ip, gateway, netmask;
    int8_t rssi_dbm; /**< Válido solo en HAL_WIFI_STATE_CONNECTED. */
    uint8_t mac[HAL_WIFI_MAC_LEN];
} hal_wifi_status_t;

/** @brief Callback de eventos de la interfaz WiFi. @p arg es el pasado a hal_wifi_set_event_callback. */
typedef void (*hal_wifi_event_cb_t)(hal_wifi_event_t event, void *arg);

/** @brief Enciende la radio WiFi en el modo indicado. Llamar antes de cualquier otra función de esta sección. */
hal_status_t hal_wifi_init(hal_wifi_mode_t mode);

/** @brief Apaga la radio WiFi. */
hal_status_t hal_wifi_deinit(void);

/**
 * @brief Busca redes visibles (modo estación).
 * @param[out] results     Buffer para hasta @p max_results redes.
 * @param[in]  max_results Capacidad de @p results.
 * @param[out] found       Redes realmente encontradas (puede ser menor que @p max_results).
 * @details Bloqueante hasta terminar el barrido de canales o hasta @p timeout_ms.
 */
hal_status_t hal_wifi_scan(hal_wifi_scan_result_t *results, size_t max_results, size_t *found, uint32_t timeout_ms);

/** @brief Se conecta a una red (modo estación). No bloquea: el resultado llega por el callback de eventos. */
hal_status_t hal_wifi_connect(const hal_wifi_sta_config_t *cfg);

/** @brief Se desconecta de la red actual (modo estación). */
hal_status_t hal_wifi_disconnect(void);

/** @brief Crea un access point propio. Sin HAL_HAS_WIFI_AP: HAL_ERR_NOT_SUPPORTED. */
hal_status_t hal_wifi_start_ap(const hal_wifi_ap_config_t *cfg);

/** @brief Apaga el access point propio. */
hal_status_t hal_wifi_stop_ap(void);

/** @brief Rellena @p status con el estado actual de la interfaz. */
hal_status_t hal_wifi_get_status(hal_wifi_status_t *status);

/** @brief Dirección MAC de la interfaz. */
hal_status_t hal_wifi_get_mac(uint8_t mac[HAL_WIFI_MAC_LEN]);

/** @brief Nombre que la interfaz anuncia por DHCP/mDNS. Sin soporte: HAL_ERR_NOT_SUPPORTED. */
hal_status_t hal_wifi_set_hostname(const char *hostname);

/** @brief Registra un callback de eventos. @p cb NULL lo desactiva. */
hal_status_t hal_wifi_set_event_callback(hal_wifi_event_cb_t cb, void *arg);

/** @} */ /* hal_wifi */
#endif    /* HAL_ENABLE_WIFI */

/* ========================================================================== */
#if HAL_ENABLE_NET
/** @defgroup hal_net Sockets TCP/UDP
 *  @brief Comunicación IP sobre la interfaz de red activa (normalmente WiFi).
 *  @details Pensado para una sola pila IP activa a la vez; qué interfaz usan estos sockets lo
 *           decide el port. Sin HAL_HAS_NET_SOCKETS, todas las funciones devuelven
 *           HAL_ERR_NOT_SUPPORTED: usar directamente el SDK de red del fabricante o una
 *           librería como lwIP.
 *  @{
 */

/** @brief Protocolo de un socket. */
typedef enum { HAL_NET_TCP, HAL_NET_UDP } hal_net_proto_t;

/** @brief Manejador de un socket. El port guarda su estado en @c priv. */
typedef struct {
    hal_net_proto_t proto;
    void *priv;
} hal_net_socket_t;

/** @brief Resuelve un nombre de dominio a IPv4 (DNS). Bloqueante. HAL_ERR_NOT_FOUND si no resuelve. */
hal_status_t hal_net_resolve(const char *hostname, hal_ipv4_t *addr, uint32_t timeout_ms);

/** @brief Reserva un socket del protocolo indicado. */
hal_status_t hal_net_socket_open(hal_net_proto_t proto, hal_net_socket_t *sock);

/** @brief Libera un socket (y cierra la conexión TCP si seguía abierta). */
hal_status_t hal_net_socket_close(hal_net_socket_t *sock);

/** @brief Conecta un socket TCP a @p addr:@p port. En UDP, fija el destino por defecto de hal_net_send. */
hal_status_t hal_net_connect(hal_net_socket_t *sock, hal_ipv4_t addr, uint16_t port, uint32_t timeout_ms);

/** @brief Asocia el socket a un puerto local: para servidores TCP o para recibir UDP dirigido a ese puerto. */
hal_status_t hal_net_bind(hal_net_socket_t *sock, uint16_t port);

/** @brief Pone un socket TCP ligado (hal_net_bind) a escuchar conexiones entrantes. */
hal_status_t hal_net_listen(hal_net_socket_t *sock, uint8_t backlog);

/** @brief Acepta una conexión entrante en un socket TCP en escucha. Bloqueante hasta @p timeout_ms. */
hal_status_t hal_net_accept(hal_net_socket_t *listen_sock, hal_net_socket_t *client_sock, hal_ipv4_t *client_addr,
                            uint32_t timeout_ms);

/** @brief Envía datos por un socket TCP conectado, o UDP hacia el destino fijado con hal_net_connect. */
hal_status_t hal_net_send(hal_net_socket_t *sock, const void *data, size_t len, size_t *sent, uint32_t timeout_ms);

/** @brief Envía un datagrama UDP a una dirección concreta, sin necesidad de hal_net_connect previo. */
hal_status_t hal_net_sendto(hal_net_socket_t *sock, const void *data, size_t len, hal_ipv4_t addr, uint16_t port,
                            size_t *sent);

/**
 * @brief Recibe datos de un socket TCP conectado o UDP ligado.
 * @note  @p read_len en 0 no es un error; en TCP puede indicar fin de conexión
 *        (comprobar con hal_net_is_connected).
 */
hal_status_t hal_net_recv(hal_net_socket_t *sock, void *buf, size_t len, size_t *read_len, uint32_t timeout_ms);

/** @brief Recibe un datagrama UDP e indica quién lo envió. */
hal_status_t hal_net_recvfrom(hal_net_socket_t *sock, void *buf, size_t len, size_t *read_len, hal_ipv4_t *src_addr,
                              uint16_t *src_port, uint32_t timeout_ms);

/** @brief Indica si un socket TCP sigue conectado. */
hal_status_t hal_net_is_connected(hal_net_socket_t *sock, bool *connected);

/** @} */ /* hal_net */
#endif    /* HAL_ENABLE_NET */

/* ========================================================================== */
#if HAL_ENABLE_BLE
/** @defgroup hal_ble Bluetooth Low Energy
 *  @brief Rol periférico (GATT server, anuncios) y central (escaneo, conexión), según capacidades.
 *  @details Un port puede implementar esta sección con una radio integrada en el propio MCU
 *           (nRF52, ESP32, STM32WB, CYW43439 de la Pico W) o controlando un módulo externo por
 *           UART (p. ej. un HM-10/AT-09). Sin radio BLE (HAL_HAS_BLE = 0): HAL_ERR_NOT_SUPPORTED.
 *           Un port puede tener solo rol periférico, solo central, o ambos
 *           (ver HAL_HAS_BLE_PERIPHERAL / HAL_HAS_BLE_CENTRAL).
 *  @{
 */

/** @brief Formato de un UUID de servicio o característica. */
typedef enum { HAL_BLE_UUID16, HAL_BLE_UUID128 } hal_ble_uuid_kind_t;

/** @brief UUID de 16 o 128 bits (128 bits en el orden que va en el aire, little-endian). */
typedef struct {
    hal_ble_uuid_kind_t kind;
    union {
        uint16_t u16;
        uint8_t u128[16];
    } value;
} hal_ble_uuid_t;

/** @brief Construye un hal_ble_uuid_t de 16 bits (UUID "corto" de la lista de la Bluetooth SIG). */
static inline hal_ble_uuid_t hal_ble_uuid16(uint16_t v) {
    hal_ble_uuid_t u;
    u.kind = HAL_BLE_UUID16;
    u.value.u16 = v;
    return u;
}

/** @brief Dirección de un dispositivo BLE. */
typedef struct {
    uint8_t addr[HAL_WIFI_MAC_LEN];
    bool is_public; /**< false = dirección aleatoria (random), lo habitual en periféricos modernos. */
} hal_ble_addr_t;

/** @brief Propiedades de una característica GATT (máscara de bits, combinar con |). */
typedef enum {
    HAL_BLE_PROP_READ = HAL_BIT(0),
    HAL_BLE_PROP_WRITE = HAL_BIT(1),        /**< Escritura con respuesta (ACK). */
    HAL_BLE_PROP_WRITE_NO_RSP = HAL_BIT(2), /**< Escritura sin respuesta. */
    HAL_BLE_PROP_NOTIFY = HAL_BIT(3),
    HAL_BLE_PROP_INDICATE = HAL_BIT(4)
} hal_ble_char_prop_t;

/**
 * @brief Eventos del rol periférico y del rol central.
 * @note  Contexto: el que documente el port (normalmente tarea, no ISR).
 */
typedef enum {
    HAL_BLE_EVENT_CONNECTED, /**< Un central se conectó (periférico) o la conexión se completó (central). */
    HAL_BLE_EVENT_DISCONNECTED,
    HAL_BLE_EVENT_WRITE,       /**< Un central remoto escribió una característica propia (ver hal_ble_write_cb_t). */
    HAL_BLE_EVENT_SUBSCRIBE,   /**< Un central activó o desactivó notificaciones de una característica propia. */
    HAL_BLE_EVENT_SCAN_RESULT, /**< Nuevo anuncio visto durante un escaneo (rol central). */
    HAL_BLE_EVENT_SCAN_DONE
} hal_ble_event_t;

/** @brief Una característica dentro de un servicio GATT propio (rol periférico). */
typedef struct {
    hal_ble_uuid_t uuid;
    hal_ble_char_prop_t props; /**< Combinación de HAL_BLE_PROP_*. */
    uint16_t handle;           /**< Lo rellena hal_ble_add_service; usarlo con hal_ble_notify. */
    size_t max_len;            /**< Tamaño máximo del valor, en bytes. */
} hal_ble_char_t;

/** @brief Servicio GATT propio: un UUID y sus características. */
typedef struct {
    hal_ble_uuid_t uuid;
    hal_ble_char_t *chars; /**< Array con @c char_count elementos; el port rellena cada @c handle. */
    size_t char_count;
} hal_ble_service_t;

/** @brief Parámetros de anuncio (advertising). */
typedef struct {
    const char *name;          /**< Nombre anunciado, o NULL para omitirlo. */
    uint32_t interval_ms;      /**< Intervalo entre paquetes de anuncio. */
    bool connectable;          /**< false = solo difusión tipo baliza, no admite conexiones. */
    const uint8_t *manuf_data; /**< Datos de fabricante opcionales (AD type 0xFF), o NULL. */
    uint8_t manuf_data_len;    /**< Junto al resto del paquete, hasta HAL_BLE_ADV_DATA_MAX en total. */
} hal_ble_adv_params_t;

/** @brief Dispositivo encontrado durante un escaneo (rol central). */
typedef struct {
    hal_ble_addr_t addr;
    int8_t rssi_dbm;
    uint8_t adv_data[HAL_BLE_ADV_DATA_MAX];
    uint8_t adv_data_len;
} hal_ble_scan_result_t;

/** @brief Callback general de eventos (conexión, desconexión, suscripción, fin de escaneo...). */
typedef void (*hal_ble_event_cb_t)(hal_ble_event_t event, void *arg);

/** @brief Callback de escritura entrante sobre una característica propia (rol periférico). */
typedef void (*hal_ble_write_cb_t)(uint16_t char_handle, const uint8_t *data, size_t len, void *arg);

/** @brief Callback de un resultado de escaneo (rol central). */
typedef void (*hal_ble_scan_cb_t)(const hal_ble_scan_result_t *result, void *arg);

/** @brief Enciende la radio BLE, con el nombre de dispositivo indicado (puede ser NULL). */
hal_status_t hal_ble_init(const char *device_name);

/** @brief Apaga la radio BLE. */
hal_status_t hal_ble_deinit(void);

/**
 * @brief Publica un servicio GATT propio. Requiere HAL_HAS_BLE_PERIPHERAL.
 * @details Llamar antes de hal_ble_start_advertising. El array @c chars de @p svc debe seguir
 *          vivo mientras el servicio esté publicado: el port puede quedarse con el puntero.
 */
hal_status_t hal_ble_add_service(hal_ble_service_t *svc);

/** @brief Empieza a anunciarse para que un central pueda encontrar el dispositivo y conectarse. */
hal_status_t hal_ble_start_advertising(const hal_ble_adv_params_t *params);

/** @brief Detiene el anuncio. */
hal_status_t hal_ble_stop_advertising(void);

/** @brief Envía una notificación o indicación con el valor actual de una característica propia. */
hal_status_t hal_ble_notify(uint16_t char_handle, const void *data, size_t len);

/** @brief Corta la conexión activa con el central (rol periférico). */
hal_status_t hal_ble_disconnect(void);

/** @brief Indica si hay un central conectado y, si se pide, su dirección. */
hal_status_t hal_ble_get_connected(bool *connected, hal_ble_addr_t *peer_addr);

/**
 * @brief Busca dispositivos anunciándose. Requiere HAL_HAS_BLE_CENTRAL.
 * @details No bloqueante: cada anuncio visto llega por @p cb hasta que pase @p duration_ms o
 *          se llame a hal_ble_scan_stop.
 */
hal_status_t hal_ble_scan_start(uint32_t duration_ms, hal_ble_scan_cb_t cb, void *arg);

/** @brief Detiene un escaneo en curso. */
hal_status_t hal_ble_scan_stop(void);

/** @brief Se conecta como central a un dispositivo encontrado al escanear. */
hal_status_t hal_ble_connect(const hal_ble_addr_t *addr, uint32_t timeout_ms);

/** @brief Registra el callback de eventos (conexión, desconexión, suscripción, fin de escaneo). @p cb NULL lo
 * desactiva. */
hal_status_t hal_ble_set_event_callback(hal_ble_event_cb_t cb, void *arg);

/** @brief Registra el callback de escrituras entrantes sobre características propias (rol periférico). @p cb NULL lo
 * desactiva. */
hal_status_t hal_ble_set_write_callback(hal_ble_write_cb_t cb, void *arg);

/** @} */ /* hal_ble */
#endif    /* HAL_ENABLE_BLE */

/* ========================================================================== */
#if HAL_ENABLE_BT_CLASSIC
/** @defgroup hal_bt_classic Bluetooth clásico (SPP)
 *  @brief Puerto serie virtual por Bluetooth clásico (perfil SPP).
 *  @details Poco frecuente fuera de MCU con radio dual (p. ej. ESP32) o módulos externos como
 *           el HC-05/HC-06. Sin soporte (HAL_HAS_BT_CLASSIC = 0): HAL_ERR_NOT_SUPPORTED.
 *  @{
 */

/** @brief Enciende el Bluetooth clásico y anuncia un dispositivo SPP con el nombre indicado. */
hal_status_t hal_bt_spp_init(const char *device_name);

/** @brief Apaga el Bluetooth clásico. */
hal_status_t hal_bt_spp_deinit(void);

/** @brief Indica si hay un dispositivo emparejado con la conexión SPP abierta. */
hal_status_t hal_bt_spp_connected(bool *connected);

/** @brief Envía bytes por la conexión SPP activa. */
hal_status_t hal_bt_spp_write(const void *data, size_t len, uint32_t timeout_ms);

/** @brief Lee hasta @p len bytes recibidos por SPP. @p read_len en 0 no es un error. */
hal_status_t hal_bt_spp_read(void *buf, size_t len, size_t *read_len, uint32_t timeout_ms);

/** @brief Bytes pendientes de lectura. */
hal_status_t hal_bt_spp_available(size_t *count);

/** @} */ /* hal_bt_classic */
#endif    /* HAL_ENABLE_BT_CLASSIC */

/* ========================================================================== */
#if HAL_ENABLE_SYS
/** @defgroup hal_sys Sistema
 *  @brief Inicio, reinicio, causa del último reset, identificación, bajo consumo y memoria retenida.
 *  @{
 */

/** @brief Modo de bajo consumo, de menor a mayor ahorro. */
typedef enum {
    HAL_SLEEP_IDLE,     /**< Solo la CPU se detiene; periféricos y RAM activos. Despierta con cualquier
                             interrupción habilitada. Se reanuda donde se quedó. */
    HAL_SLEEP_LIGHT,    /**< Suspensión conservando RAM y estado de periféricos. Se reanuda donde se quedó. */
    HAL_SLEEP_DEEP,     /**< Mínimo consumo con RTC o fuentes de despertar activas. Según el hardware, la RAM
                             puede perderse y el despertar equivale a un reinicio: consultar
                             hal_system_get_reset_cause. */
    HAL_SLEEP_HIBERNATE /**< Casi todo apagado (solo pines de despertar y, si existe, RTC). Siempre equivale
                             a un reinicio al despertar. */
} hal_sleep_mode_t;

/** @brief Causa del último reinicio del microcontrolador. */
typedef enum {
    HAL_RESET_UNKNOWN,  /**< Causa no determinada. */
    HAL_RESET_POWER_ON, /**< Encendido o caída total de alimentación. */
    HAL_RESET_EXTERNAL, /**< Pin de reset externo. */
    HAL_RESET_SOFTWARE, /**< Llamada a hal_system_reset o al reset del propio código. */
    HAL_RESET_WATCHDOG, /**< Watchdog. */
    HAL_RESET_BROWNOUT, /**< Caída de tensión (BOR/BOD). */
    HAL_RESET_WAKEUP,   /**< Despertar desde sueño profundo o hibernación. */
    HAL_RESET_LOCKUP,   /**< La CPU se bloqueó por un fallo irrecuperable (hard fault anidado). */
    HAL_RESET_DEBUG     /**< Reset pedido por el depurador. */
} hal_reset_cause_t;

/** @brief Flanco o nivel que despierta el sistema desde sueño. */
typedef enum { HAL_WAKE_RISING, HAL_WAKE_FALLING, HAL_WAKE_HIGH, HAL_WAKE_LOW } hal_wake_edge_t;

/** @brief Qué despertó al sistema. */
typedef enum {
    HAL_WAKE_SRC_NONE,  /**< No se despertó de un sueño, o se desconoce. */
    HAL_WAKE_SRC_PIN,   /**< Pin configurado con hal_sleep_wakeup_pin. */
    HAL_WAKE_SRC_TIMER, /**< Temporizador de hal_sleep_wakeup_timer. */
    HAL_WAKE_SRC_RTC,   /**< Alarma del RTC. */
    HAL_WAKE_SRC_OTHER  /**< Otra fuente (UART, USB, comparador...). */
} hal_wake_source_t;

/** @brief Datos generales del chip. Los campos que el port no conoce valen 0. */
typedef struct {
    uint32_t flash_bytes; /**< Tamaño total de la flash o memoria de programa. */
    uint32_t ram_bytes;   /**< Tamaño total de la RAM. */
    uint8_t cores;        /**< Número de núcleos de CPU. */
} hal_system_info_t;

/** @brief Inicialización de la plataforma. Llamar una vez antes de usar la HAL. */
hal_status_t hal_init(void);

/** @brief Reinicia el microcontrolador. No retorna. */
HAL_NORETURN void hal_system_reset(void);

/**
 * @brief Devuelve la causa del último reinicio.
 * @note  Algunos ports limpian el registro al leerlo; llamar una vez al arrancar y guardar el valor.
 *        Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_system_get_reset_cause(hal_reset_cause_t *cause);

/**
 * @brief Lee el identificador único del chip, si existe.
 * @param[in,out] len Entrada: tamaño del buffer. Salida: bytes escritos.
 * @return HAL_ERR_NOT_SUPPORTED si la plataforma no tiene UID.
 */
hal_status_t hal_system_get_uid(uint8_t *buf, size_t *len);

/** @brief Rellena @p info con los datos del chip. */
hal_status_t hal_system_get_info(hal_system_info_t *info);

/** @brief Frecuencia de CPU configurada, en Hz. */
uint32_t hal_system_cpu_freq_hz(void);

/**
 * @brief Cambia la frecuencia de CPU en marcha (ahorro de energía).
 * @details El port reconfigura relojes y temporizadores de la HAL. El valor real puede diferir;
 *          consultar hal_system_cpu_freq_hz. Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_system_set_cpu_freq_hz(uint32_t hz);

/** @brief Índice del núcleo que ejecuta el código (0 en MCU de un solo núcleo). ISR-safe. */
uint8_t hal_core_id(void);

/**
 * @brief Configura un pin como fuente de despertar para hal_system_sleep.
 * @note  Debe llamarse antes de dormir. El pin debe seguir activo en modo sueño.
 *        Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_sleep_wakeup_pin(hal_pin_t pin, hal_wake_edge_t edge);

/**
 * @brief Configura un despertar por temporizador dentro de @p ms milisegundos para hal_system_sleep.
 * @note  Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_sleep_wakeup_timer(uint32_t ms);

/**
 * @brief Entra en modo de bajo consumo. Retorna al despertar (salvo DEEP/HIBERNATE con reinicio).
 * @note  Sin fuentes de despertar configuradas, en modo HAL_SLEEP_DEEP o HAL_SLEEP_HIBERNATE
 *        el dispositivo no volverá a arrancar hasta un reset externo. Un modo no disponible
 *        devuelve HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_system_sleep(hal_sleep_mode_t mode);

/** @brief Qué despertó al sistema la última vez. Sin soporte: HAL_ERR_NOT_SUPPORTED. */
hal_status_t hal_system_get_wake_source(hal_wake_source_t *src);

/**
 * @brief Lee una palabra de la memoria retenida (sobrevive a resets y al sueño profundo).
 * @param[in] index 0 .. HAL_RETAINED_WORDS - 1.
 * @note  Útil para banderas de arranque (bootloader, actualización pendiente) y contadores.
 *        Sin memoria retenida (HAL_HAS_RETAINED = 0): HAL_ERR_NOT_SUPPORTED. El contenido es
 *        indeterminado tras un encendido en frío: validar con una marca o un CRC.
 */
hal_status_t hal_system_retained_get(uint8_t index, uint32_t *value);

/** @brief Escribe una palabra en la memoria retenida. */
hal_status_t hal_system_retained_set(uint8_t index, uint32_t value);

/**
 * @brief Salta a otra aplicación (bootloader): carga la pila y el punto de entrada de la tabla
 *        de vectores situada en @p vector_table_addr.
 * @details Retorna solo si falla. El port deshabilita interrupciones, libera los periféricos
 *          que haya iniciado y reubica los vectores. Sin soporte: HAL_ERR_NOT_SUPPORTED.
 */
hal_status_t hal_system_jump(uintptr_t vector_table_addr);

/** @} */ /* hal_sys */
#endif    /* HAL_ENABLE_SYS */

#ifdef __cplusplus
}
#endif

#endif /* HAL_MCU_H */
