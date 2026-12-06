/*
 * botones.c
 *
 *  Created on: Nov 30, 2026
 *      Author: lamir
 */
#include "botones.h"

// Reloj de TIM5 en Hz (16 MHz por defecto con HSI en STM32F401)
// Si subiste el reloj del sistema a 84 MHz con PLL, cambia este valor a 84000000UL
#define TIM5_CLK_HZ         16000000UL

// TIM5 corre a 10 kHz -> 10 ticks = 1 ms (resolución 0.1 ms, rango > 4.9 días)
#define TIM5_TICKS_POR_MS   10UL

typedef struct {
    uint8_t  pin;
    uint8_t  estado_estable;    // Estado confirmado tras debounce (1 = presionado)
    uint8_t  ultimo_raw;        // Última lectura cruda del pin
    uint8_t  largo_disparado;   // Evita múltiples disparos mientras sigue presionado
    uint32_t t_ultimo_cambio;   // Marca de tiempo para debounce (en ticks de TIM5)
    uint32_t t_inicio_presion;  // Marca de tiempo desde que se presionó
} Boton_Estado_t;

static Boton_Estado_t botones[BOTON_CANTIDAD] = {
    [BOTON_1] = { .pin = BOTON1_PIN },
    [BOTON_2] = { .pin = BOTON2_PIN }
};

static void Botones_TIM5_Init(void) {
    // Habilitar reloj de TIM5 en APB1
    RCC->APB1ENR |= RCC_APB1ENR_TIM5EN;

    // Configurar prescaler para 10 kHz (0.1 ms por tick)
    uint32_t psc = (TIM5_CLK_HZ / (1000UL * TIM5_TICKS_POR_MS)) - 1UL;

    TIM5->CR1 = 0;
    TIM5->PSC = (uint16_t)psc;
    TIM5->ARR = 0xFFFFFFFFUL;   // Conteo libre de 32 bits
    TIM5->CNT = 0;
    TIM5->EGR = TIM_EGR_UG;     // Carga el prescaler de inmediato
    TIM5->CR1 = TIM_CR1_CEN;    // Arranca TIM5
}

void Botones_ResetEstados(void) {
    uint32_t ahora = TIM5->CNT;
    for (uint8_t i = 0; i < BOTON_CANTIDAD; i++) {
        uint8_t raw = Botones_EstaPresionado((Boton_ID_t)i);
        botones[i].estado_estable   = raw;
        botones[i].ultimo_raw       = raw;
        botones[i].largo_disparado  = raw; // Si arranca presionado, esperar a que suelte
        botones[i].t_ultimo_cambio  = ahora;
        botones[i].t_inicio_presion = ahora;
    }
}

uint32_t Botones_GetMs(void) {
    return (TIM5->CNT / TIM5_TICKS_POR_MS);
}

void Botones_Init(void) {
    // 1. Habilitar reloj de GPIOA
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;

    // 2. Configurar PA1 y PA4 como entrada digital
    for (uint8_t i = 0; i < BOTON_CANTIDAD; i++) {
        uint8_t pin = botones[i].pin;

        // MODER = 00 (Entrada)
        GPIOA->MODER &= ~(3UL << (pin * 2U));

        // PUPDR = 01 (Pull-up) si es activo en bajo, o 10 (Pull-down) si es activo en alto
        GPIOA->PUPDR &= ~(3UL << (pin * 2U));
#if BOTON_ACTIVO_BAJO
        GPIOA->PUPDR |= (1UL << (pin * 2U));
#else
        GPIOA->PUPDR |= (2UL << (pin * 2U));
#endif
    }

    // 3. Iniciar base de tiempo hardware
    Botones_TIM5_Init();

    // 4. Sincronizar estado inicial para no disparar eventos falsos al encender
    Botones_ResetEstados();
}

uint8_t Botones_EstaPresionado(Boton_ID_t id) {
    if (id >= BOTON_CANTIDAD) {
        return 0U;
    }

    uint8_t nivel = (uint8_t)((GPIOA->IDR >> botones[id].pin) & 1U);
#if BOTON_ACTIVO_BAJO
    return (nivel == 0U) ? 1U : 0U;
#else
    return (nivel != 0U) ? 1U : 0U;
#endif
}

Boton_Evento_t Botones_Actualizar(Boton_ID_t id) {
    if (id >= BOTON_CANTIDAD) {
        return BTN_EVENTO_NINGUNO;
    }

    Boton_Estado_t *btn = &botones[id];
    uint32_t ahora = TIM5->CNT;
    uint8_t raw = Botones_EstaPresionado(id);

    // Si cambió la lectura cruda, reinicia el temporizador de anti-rebote
    if (raw != btn->ultimo_raw) {
        btn->ultimo_raw = raw;
        btn->t_ultimo_cambio = ahora;
    }

    // Confirmar transición cuando la señal se mantiene estable >= BOTON_DEBOUNCE_MS
    if ((uint32_t)(ahora - btn->t_ultimo_cambio) >= (BOTON_DEBOUNCE_MS * TIM5_TICKS_POR_MS)) {
        if (raw != btn->estado_estable) {
            btn->estado_estable = raw;

            if (btn->estado_estable == 1U) {
                // Flanco de presión confirmado
                btn->t_inicio_presion = btn->t_ultimo_cambio;
                btn->largo_disparado  = 0U;
            } else {
                // Flanco de liberación confirmado
                if (btn->largo_disparado == 0U) {
                    return BTN_EVENTO_CORTO;
                }
                btn->largo_disparado = 0U;
            }
        }
    }

    // Detección de pulsación larga (2 segundos) mientras sigue presionado
    if (btn->estado_estable == 1U && btn->largo_disparado == 0U) {
        if ((uint32_t)(ahora - btn->t_inicio_presion) >= (BOTON_LARGO_MS * TIM5_TICKS_POR_MS)) {
            btn->largo_disparado = 1U;
            return BTN_EVENTO_LARGO;
        }
    }

    return BTN_EVENTO_NINGUNO;
}
