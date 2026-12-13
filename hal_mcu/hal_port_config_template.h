/**
 * @file    hal_port_config_template.h
 * @brief   Plantilla de capacidades para un nuevo port de la HAL (v3.2.0).
 *
 * Copiar este archivo como hal_port_config.h dentro de la carpeta del port y rellenar los valores.
 * Este archivo lo incluye hal_mcu.h. Todas las macros tienen valor por defecto en hal_mcu.h,
 * así que solo hace falta definir las que difieren. Lo que no esté definido se considera "no".
 *
 * Regla: este archivo NO debe incluir SDK, cabeceras de fabricante ni depender de un chip concreto.
 *        Toda la lógica específica del chip va en los .c del port, no aquí.
 *
 * Cómo se usa una capacidad: con HAL_HAS_xxx = 0 la función sigue declarada y el port debe
 * implementarla devolviendo HAL_ERR_NOT_SUPPORTED. Así el código de aplicación compila en todos
 * los ports y puede preguntar en tiempo de compilación (#if HAL_HAS_xxx) o en ejecución
 * (comprobando el código devuelto).
 */

#ifndef HAL_PORT_CONFIG_H
#define HAL_PORT_CONFIG_H

/* ---- Identificación ----------------------------------------------------- */

/** Nombre legible del port, p. ej. "STM32F411 (HAL propia)", "RP2040 (pico-sdk)", "ATmega328P". */
#define HAL_PORT_NAME "NOMBRE_DEL_PORT"

/* ---- Periféricos presentes (1 = sí, 0 = no) ----------------------------- */

/** Hay convertidor digital-analógico. Indicar también HAL_DAC_CHANNELS. */
#define HAL_HAS_DAC 0

/** Hay reloj de tiempo real (interno o externo) que conserva la hora. */
#define HAL_HAS_RTC 0

/** Hay controlador CAN. Indicar también HAL_CAN_COUNT. */
#define HAL_HAS_CAN 0

/** El controlador CAN admite CAN FD. Con 1, HAL_CAN_MAX_DATA pasa a 64 (ver más abajo). */
#define HAL_HAS_CAN_FD 0

/** Hay generador aleatorio hardware (TRNG). Con 0, hal_rng_get devuelve NOT_SUPPORTED. */
#define HAL_HAS_RNG 0

/** Hay comparador analógico por hardware. Indicar también HAL_COMPARATOR_COUNT. */
#define HAL_HAS_COMPARATOR 0

/** Hay sensado táctil capacitivo por hardware. Indicar también HAL_TOUCH_CHANNELS. */
#define HAL_HAS_TOUCH 0

/** Hay unidad de cálculo de CRC por hardware (además de las utilidades CRC8/CRC16 software). */
#define HAL_HAS_CRC_HW 0

/** Hay controlador I2S. Indicar también HAL_I2S_COUNT. */
#define HAL_HAS_I2S 0

/** El MCU puede ser dispositivo USB CDC (puerto serie virtual). */
#define HAL_HAS_USB_CDC 0

/** Hay DMA utilizable para copias de memoria (hal_dma_memcpy). */
#define HAL_HAS_DMA 0

/** Hay contador de pulsos por hardware (hal_counter_*). */
#define HAL_HAS_COUNTER 0

/** El contador admite decodificar encoders en cuadratura. */
#define HAL_HAS_QUADRATURE 0

/** El port expone memoria no volátil cruda (hal_flash_*). Indicar también HAL_FLASH_REGIONS. */
#define HAL_HAS_FLASH 0

/**
 * Hay interfaz WiFi: puede ser radio integrada en el propio MCU (ESP32, CYW43439 de la
 * Pico W...) o un módulo externo controlado por el port vía UART/SPI (p. ej. firmware AT).
 */
#define HAL_HAS_WIFI 0

/** El WiFi admite modo access point (crear una red propia), además de estación. */
#define HAL_HAS_WIFI_AP 0

/** El WiFi admite estación y access point a la vez (HAL_WIFI_MODE_STA_AP). */
#define HAL_HAS_WIFI_STA_AP 0

/** El port expone sockets TCP/UDP (hal_net_*) sobre la interfaz de red activa. */
#define HAL_HAS_NET_SOCKETS 0

/**
 * Hay radio Bluetooth Low Energy: integrada (nRF52, ESP32, STM32WB...) o un módulo externo
 * por UART (p. ej. HM-10/AT-09). Indicar también HAL_HAS_BLE_PERIPHERAL/HAL_HAS_BLE_CENTRAL.
 */
#define HAL_HAS_BLE 0

/** La pila BLE puede anunciarse y aceptar conexiones (rol periférico / servidor GATT). */
#define HAL_HAS_BLE_PERIPHERAL 0

/** La pila BLE puede escanear y conectarse a otros dispositivos (rol central). */
#define HAL_HAS_BLE_CENTRAL 0

/** Hay Bluetooth clásico con perfil SPP (puerto serie virtual), p. ej. ESP32 o un HC-05/HC-06. */
#define HAL_HAS_BT_CLASSIC 0

/** Hay detector de caída de tensión (brown-out) que puede resetear el chip con alimentación baja. */
#define HAL_HAS_BROWNOUT 0

/** Hay acelerador criptográfico por hardware (AES y/o SHA), más rápido o más seguro que software. */
#define HAL_HAS_CRYPTO_HW 0

/** El controlador USB puede actuar como host, además de (o en vez de) dispositivo CDC. */
#define HAL_HAS_USB_HOST 0

/**
 * Hay controlador Ethernet MAC (con PHY interno o externo vía MII/RMII). Frecuente en MCU de
 * gama alta orientados a industrial/red (STM32F4/F7/H7, muchos SoC con MAC integrado).
 */
#define HAL_HAS_ETH 0

/** Hay controlador de tarjeta SD/MMC nativo (SDIO/SDMMC), distinto de acceder a una SD por SPI. */
#define HAL_HAS_SDIO 0

/**
 * Hay interfaz QSPI/OSPI (SPI de varias líneas) para memoria externa mapeada en direcciones
 * (flash NOR o PSRAM externas). Indicar también HAL_QSPI_COUNT.
 */
#define HAL_HAS_QSPI 0

/**
 * Hay bus de memoria externa paralelo (FMC/FSMC o equivalente) para SRAM, NOR o paneles LCD
 * en modo paralelo. Distinto de QSPI: aquí el bus expone un espacio de direcciones completo.
 */
#define HAL_HAS_EXT_MEM_BUS 0

/** Hay más de un núcleo de CPU utilizable por la aplicación (p. ej. RP2040, ESP32 dual-core). */
#define HAL_HAS_MULTICORE 0

/** Hay amplificador operacional analógico integrado, usable como etapa previa al ADC. */
#define HAL_HAS_OPAMP 0

/** Hay controlador de LCD de segmentos/matriz pasiva (relojes, medidores, paneles de texto fijo). */
#define HAL_HAS_SEGMENT_LCD 0

/* ---- Funciones opcionales dentro de un periférico ----------------------- */

/** El watchdog puede detenerse. Poner 0 si es irreversible (p. ej. IWDG de STM32). */
#define HAL_HAS_WDT_STOP 0

/** El watchdog admite modo ventana. */
#define HAL_HAS_WDT_WINDOW 0

/** El watchdog puede generar una interrupción antes de reiniciar. */
#define HAL_HAS_WDT_EARLY_WARNING 0

/** El hardware registra la causa del último reset. */
#define HAL_HAS_RESET_CAUSE 0

/** Se pueden configurar fuentes de despertar (pin o temporizador) para el sueño. */
#define HAL_HAS_SLEEP_WAKEUP 0

/** Hay memoria que sobrevive a resets o al sueño profundo. Indicar HAL_RETAINED_WORDS. */
#define HAL_HAS_RETAINED 0

/** Hay sensor de temperatura o referencia interna medibles por ADC. */
#define HAL_HAS_ADC_INTERNAL 0

/** El ADC tiene calibración de fábrica aprovechable (hal_adc_read_mv_cal). */
#define HAL_HAS_ADC_CAL 0

/** El controlador de interrupciones admite prioridades (p. ej. NVIC en Cortex-M). */
#define HAL_HAS_IRQ_PRIORITY 0

/** Se pueden leer/escribir varios pines de un puerto a la vez. Indicar HAL_GPIO_PORT_COUNT. */
#define HAL_HAS_GPIO_PORT 0

/** Un pin puede conservar su nivel durante el sueño profundo (hal_gpio_hold). */
#define HAL_HAS_GPIO_HOLD 0

/** El UART gestiona el pin DE de RS-485 (por hardware o por código del port). */
#define HAL_HAS_UART_RS485 0

/** El SPI puede funcionar como esclavo. */
#define HAL_HAS_SPI_SLAVE 0

/** Hay transferencias SPI no bloqueantes (normalmente con DMA o interrupciones). */
#define HAL_HAS_SPI_ASYNC 0

/** El I2C puede funcionar como esclavo. */
#define HAL_HAS_I2C_SLAVE 0

/** Hay salidas PWM complementarias con tiempo muerto. */
#define HAL_HAS_PWM_COMPLEMENTARY 0

/** El RTC genera alarmas que además pueden despertar el sistema. */
#define HAL_HAS_RTC_ALARM 0

/** El timer puede capturar flancos de una señal externa (medir frecuencia, periodo o duty cycle). */
#define HAL_HAS_TIMER_CAPTURE 0

/** El UART admite control de flujo por hardware (pines CTS/RTS). */
#define HAL_HAS_UART_FLOW_CONTROL 0

/** El UART admite modo de 9 bits / direccionamiento multiprocesador (frecuente en redes LIN o bus de varios esclavos).
 */
#define HAL_HAS_UART_9BIT 0

/** El UART puede despertar al MCU del sueño al recibir datos (p. ej. detectando el flanco de start bit). */
#define HAL_HAS_UART_WAKEUP 0

/** El UART detecta y genera condiciones de break de bus LIN (frecuente en automoción). */
#define HAL_HAS_UART_LIN 0

/** El UART admite modo síncrono (reloj de bit compartido, similar a un SPI maestro simple). */
#define HAL_HAS_UART_SYNC 0

/** El I2C esclavo puede alargar el reloj (clock stretching) cuando necesita más tiempo para responder. */
#define HAL_HAS_I2C_CLOCK_STRETCH 0

/** El ADC admite pares de entrada diferencial, además de entrada single-ended. */
#define HAL_HAS_ADC_DIFFERENTIAL 0

/** El ADC genera una interrupción cuando la lectura sale de una ventana de valores (analog watchdog). */
#define HAL_HAS_ADC_WATCHDOG 0

/** El PWM admite conteo centrado (up-down), habitual en control de motores para evitar armónicos. */
#define HAL_HAS_PWM_CENTER_ALIGNED 0

/** El RTC admite calibrar la desviación del cristal (compensación de frecuencia). */
#define HAL_HAS_RTC_CALIBRATION 0

/** El sistema puede sacar su reloj (o una derivada) por un pin, para depurar o sincronizar otro chip. */
#define HAL_HAS_CLOCK_OUTPUT 0

/* ---- Número de instancias ----------------------------------------------- */
/* Sirven para validar índices y dimensionar tablas estáticas. Poner el número real. */

#define HAL_UART_COUNT       1
#define HAL_SPI_COUNT        1
#define HAL_I2C_COUNT        1
#define HAL_CAN_COUNT        0
#define HAL_I2S_COUNT        0
#define HAL_DAC_CHANNELS     0
#define HAL_GPIO_PORT_COUNT  0 /* puertos accesibles con hal_gpio_read_port/write_port */
#define HAL_COMPARATOR_COUNT 0
#define HAL_TOUCH_CHANNELS   0
#define HAL_DMA_CHANNELS     0 /* canales de DMA disponibles, si HAL_HAS_DMA = 1 */
#define HAL_ETH_COUNT        0 /* controladores Ethernet, si HAL_HAS_ETH = 1 */
#define HAL_SDIO_COUNT       0 /* controladores SD/MMC, si HAL_HAS_SDIO = 1 */
#define HAL_QSPI_COUNT       0 /* interfaces QSPI/OSPI, si HAL_HAS_QSPI = 1 */
#define HAL_OPAMP_COUNT      0 /* amplificadores operacionales, si HAL_HAS_OPAMP = 1 */
#define HAL_CORE_COUNT       1 /* núcleos de CPU utilizables (1 si HAL_HAS_MULTICORE = 0) */

/* ---- Comportamiento y límites ------------------------------------------- */

/** 1 si los callbacks de temporizador se ejecutan en ISR; 0 si en contexto de tarea. */
#define HAL_TIMER_CB_IN_ISR 0

/** Longitud máxima de una clave NVM, en caracteres. */
#define HAL_NVM_KEY_MAX 15

/**
 * Buffer RX de UART por defecto (cuando la configuración indica 0) y su mínimo.
 * Los valores por defecto de hal_mcu.h (128 y 16) sirven para MCU de 2 KB de RAM;
 * subirlos en MCU con más memoria.
 */
#define HAL_UART_RX_BUF_DEFAULT 128
#define HAL_UART_RX_BUF_MIN     16

/** Bytes de datos de una trama CAN en la estructura: 8 (clásico) o 64 (con CAN FD). */
/* #define HAL_CAN_MAX_DATA         8 */

/** Palabras de 32 bits de memoria retenida (hal_system_retained_get/set). */
#define HAL_RETAINED_WORDS 0

/** Regiones de flash que expone el port. La región 0 es la zona de datos libre. */
#define HAL_FLASH_REGIONS 1

/** Niveles de prioridad de interrupción distintos (0 si no hay prioridades). */
#define HAL_IRQ_PRIORITY_LEVELS 0

/** Longitud máxima de un SSID, en caracteres (el estándar 802.11 permite hasta 32). */
#define HAL_WIFI_SSID_MAX 32

/** Longitud máxima de una contraseña WPA/WPA2 (el estándar admite hasta 63). */
#define HAL_WIFI_PASS_MAX 63

/** Conexiones BLE simultáneas que admite el port como periférico. */
#define HAL_BLE_MAX_CONN 1

/** Bytes máximos de datos de advertising BLE (31 en BLE 4.x legacy). */
#define HAL_BLE_ADV_DATA_MAX 31

/* ---- Atributos de compilador (solo si el predeterminado no sirve) ------- */
/*
 * HAL_WEAK, HAL_NORETURN y HAL_RAMFUNC tienen valores por defecto para GCC, Clang, IAR y Keil.
 * HAL_RAMFUNC está vacío por defecto: los ports que escriben su propia flash deben definirlo.
 * Ejemplo (GCC, Cortex-M):
 *   #define HAL_RAMFUNC  __attribute__((section(".data.ramfunc"), noinline))
 */

/* ---- Secciones que este port NO compila --------------------------------- */
/* Descomentar para ahorrar memoria en MCU pequeños. Sus funciones quedan sin declarar. */

/* #define HAL_ENABLE_GPIO      0 */
/* #define HAL_ENABLE_UART      0 */
/* #define HAL_ENABLE_SPI       0 */
/* #define HAL_ENABLE_I2C       0 */
/* #define HAL_ENABLE_ADC       0 */
/* #define HAL_ENABLE_DAC       0 */
/* #define HAL_ENABLE_PWM       0 */
/* #define HAL_ENABLE_TIMER     0 */
/* #define HAL_ENABLE_COUNTER   0 */
/* #define HAL_ENABLE_IRQ       0 */
/* #define HAL_ENABLE_WDT       0 */
/* #define HAL_ENABLE_NVM       0 */
/* #define HAL_ENABLE_FLASH     0 */
/* #define HAL_ENABLE_RTC       0 */
/* #define HAL_ENABLE_CAN       0 */
/* #define HAL_ENABLE_RNG       0 */
/* #define HAL_ENABLE_I2S       0 */
/* #define HAL_ENABLE_USB_CDC   0 */
/* #define HAL_ENABLE_DMA       0 */
/* #define HAL_ENABLE_ONEWIRE   0 */
/* #define HAL_ENABLE_WIFI      0 */
/* #define HAL_ENABLE_NET       0 */
/* #define HAL_ENABLE_BLE       0 */
/* #define HAL_ENABLE_BT_CLASSIC 0 */
/* #define HAL_ENABLE_SYS       0 */
/* #define HAL_ENABLE_ETH       0 */
/* #define HAL_ENABLE_SDIO      0 */
/* #define HAL_ENABLE_QSPI      0 */
/* #define HAL_ENABLE_OPAMP     0 */
/* #define HAL_ENABLE_SEGMENT_LCD 0 */

/*
 * ---- Guía para definir el mapa de pines (hal_pin_t) ------------------------
 * hal_pin_t es un entero de 32 bits. Cada port elige una codificación y la documenta aquí.
 * Ejemplos habituales:
 *   AVR:     pin = puerto * 8 + bit          (PB3 -> 1 * 8 + 3 = 11)
 *   MSP430:  pin = puerto * 8 + bit          (P2.4 -> 2 * 8 + 4 = 20)
 *   PIC:     pin = puerto * 8 + bit          (RB5 -> 1 * 8 + 5 = 13)
 *   STM32:   pin = (letra - 'A') * 16 + n    (PA5 -> 5; PC13 -> 2 * 16 + 13 = 45)
 *   nRF52:   pin = puerto * 32 + n           (P1.05 -> 37)
 *   SAMD:    pin = puerto * 32 + n           (PB03 -> 1 * 32 + 3 = 35)
 *   NXP/Kinetis, Renesas RA: puerto * 32 + n (o el esquema del SDK, si lo documenta)
 *   RP2040, ESP32: número de GPIO directo    (GP25 -> 25)
 *
 * Valores reservados (los define hal_mcu.h, no usarlos como pines reales):
 *   HAL_PIN_NONE    (0xFFFFFFFF)  "no usado".
 *   HAL_PIN_DEFAULT (0xFFFFFFFE)  "usar el pin por defecto del periférico".
 *
 * MCU de pines fijos (AVR, MSP430, PIC, muchos de 8 bits): los periféricos solo salen por
 * unos pines concretos. El port debe aceptar HAL_PIN_DEFAULT o el pin exacto del periférico
 * y devolver HAL_ERR_INVALID_ARG para cualquier otro. MCU con matriz de pines (ESP32,
 * RP2040, STM32 con remapeo, nRF52): el port acepta cualquier pin válido para esa función.
 *
 * Documentar también la numeración de los vectores de interrupción (hal_irq_num_t), de los
 * puertos GPIO (hal_gpio_read_port) y de las regiones de flash (hal_flash_*).
 */

#endif /* HAL_PORT_CONFIG_H */
