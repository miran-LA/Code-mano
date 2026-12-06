#ifndef INA3221_H
#define INA3221_H

#ifndef STM32F401xE
#define STM32F401xE
#endif

#include "stm32f4xx.h"
#include <stdint.h>

// Dirección I2C del INA3221 en formato de 8 bits (7-bit << 1)
// Por defecto en módulos morados A0 va a GND -> 0x40 (0x80 en 8 bits)
#define INA3221_ADDR_GND    (0x40U << 1)
#define INA3221_ADDR_VS     (0x41U << 1)
#define INA3221_ADDR_SDA    (0x42U << 1)
#define INA3221_ADDR_SCL    (0x43U << 1)

#define INA3221_ADDR        INA3221_ADDR_GND

// Canales del INA3221
#define INA3221_CH_MOTOR    1U  // CH1: Medición de corriente del motor
#define INA3221_CH_BATERIA  2U  // CH2: Medición de batería
#define INA3221_CH_3        3U

// Resistencia shunt del módulo (etiquetadas R100 = 0.1 Ohms)
#define INA3221_SHUNT_OHMS  0.1f

// Inicializa (si hace falta I2C1) y configura el INA3221.
// Retorna 1 si detectó el chip correctamente (ID válido), 0 si no respondió.
uint8_t INA3221_Init(void);

// Verifica si el INA3221 responde con su Manufacturer ID (0x5449)
uint8_t INA3221_IsConnected(void);

// Lectura de voltaje de bus (en Volts) del canal 1, 2 o 3
float INA3221_GetBusVoltage_V(uint8_t channel);

// Lectura de corriente (en mA) del canal 1, 2 o 3
float INA3221_GetCurrent_mA(uint8_t channel);

// Funciones específicas para el nivel de batería 3S (canal 2)
float   INA3221_GetBatteryVoltage(void);
uint8_t INA3221_GetBatteryPercent(void);

// Lectura de corriente absoluta del motor (canal 1)
float   INA3221_GetMotorCurrent_mA(void);

#endif // INA3221_H
