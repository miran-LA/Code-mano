/*
 * botones.h
 *
 *  Created on: Nov 30, 2026
 *      Author: lamir
 */

#ifndef BOTONES_H
#define BOTONES_H

#ifndef STM32F401xE
#define STM32F401xE
#endif

#include "stm32f4xx.h"
#include <stdint.h>

// Pines asignados en GPIOA (con Pull-up interno)
#define BOTON1_PIN          1U      // PA1: Botón 1 (Cambio de modo / Guardar 0°)
#define BOTON2_PIN          4U      // PA4: Botón 2 (Pantallas / Abrir manual en ajuste)

// 1 = Botón conectado entre pin y GND (Pull-up, activo en bajo)
// 0 = Botón conectado entre pin y 3.3V (Pull-down, activo en alto)
#define BOTON_ACTIVO_BAJO   1U

// Tiempos de detección (en milisegundos)
#define BOTON_DEBOUNCE_MS   40U     // Filtro anti-rebote
#define BOTON_LARGO_MS      2000U   // Pulsación larga de 2 segundos

typedef enum {
    BOTON_1 = 0,
    BOTON_2 = 1,
    BOTON_CANTIDAD
} Boton_ID_t;

typedef enum {
    BTN_EVENTO_NINGUNO = 0,
    BTN_EVENTO_CORTO,       // Se dispara al soltar antes de 2 segundos
    BTN_EVENTO_LARGO        // Se dispara justo al cumplir 2 segundos presionado
} Boton_Evento_t;

// Inicializa PA1 y PA4 como entradas con Pull-up y arranca TIM5 como reloj base
void Botones_Init(void);

// Sincroniza la máquina de estados actual (limpia eventos pendientes tras calibración)
void Botones_ResetEstados(void);

// Devuelve el tiempo transcurrido en milisegundos desde Botones_Init() usando TIM5
uint32_t Botones_GetMs(void);

// Lectura instantánea (1 = presionado, 0 = suelto)
uint8_t Botones_EstaPresionado(Boton_ID_t id);

// Máquina de estados no bloqueante: llamar periódicamente dentro del while(1)
Boton_Evento_t Botones_Actualizar(Boton_ID_t id);

#endif // BOTONES_H
