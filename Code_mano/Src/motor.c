#include "motor.h"

// Variables para medición de posición (Encoder por Software EXTI)
volatile int32_t encoder_pulsos = 0;
static volatile uint8_t estado_anterior_enc = 0;
volatile float angulo_total = 0.0f;

// Bandera para habilitar/pausar el PID (0 = modo manual/calibración, 1 = PID activo)
static volatile uint8_t pid_habilitado = 1U;

// Tabla de decodificación 4x en cuadratura
static const int8_t tabla_cuadratura[16] = {
     0,  1, -1,  0,
    -1,  0,  0,  1,
     1,  0,  0, -1,
     0, -1,  1,  0
};

// Variables para el lazo de Control PID
volatile float referencia = 0.0f;
volatile float e = 0.0f;
volatile float e_1 = 0.0f;
volatile float int_e = 0.0f;
volatile float der_e = 0.0f;

// Parámetros PID
volatile float Kp = 20.0f;
volatile float Ti = 0.2f;       // Acción integral activa para vencer resistencia
volatile float Td = 0.01f;
volatile float T  = 0.005f;     // 5ms (200Hz) del TIM10
volatile int32_t u = 0;

void Motor_Init(void) {
    // 1. Habilitar relojes (GPIOA, GPIOB, SYSCFG, TIM1, TIM10)
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN;
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN | RCC_APB2ENR_TIM1EN | RCC_APB2ENR_TIM10EN;

    // 2. Configurar Encoder por Software: PA5 y PA7 (EXTI9_5)
    GPIOA->MODER &= ~((3U << (5 * 2)) | (3U << (7 * 2))); // Entradas digitales
    GPIOA->PUPDR &= ~((3U << (5 * 2)) | (3U << (7 * 2)));
    GPIOA->PUPDR |=  ((1U << (5 * 2)) | (1U << (7 * 2))); // Pull-Up interno

    // Leer estado inicial antes de habilitar interrupciones
    uint8_t a_ini = (GPIOA->IDR >> 5) & 1U;
    uint8_t b_ini = (GPIOA->IDR >> 7) & 1U;
    estado_anterior_enc = (a_ini << 1) | b_ini;
    encoder_pulsos = 0;

    // Mapear PA5 -> EXTI5 y PA7 -> EXTI7 (0x0 = Puerto A)
    SYSCFG->EXTICR[1] &= ~((0xFUL << 4) | (0xFUL << 12));

    // Interrupción en ambos flancos (subida y bajada = x4)
    EXTI->IMR  |= (1UL << 5) | (1UL << 7);
    EXTI->RTSR |= (1UL << 5) | (1UL << 7);
    EXTI->FTSR |= (1UL << 5) | (1UL << 7);

    // Limpiar banderas pendientes y activar en NVIC (prioridad máxima: 0)
    EXTI->PR = (1UL << 5) | (1UL << 7);
    NVIC_SetPriority(EXTI9_5_IRQn, 0);
    NVIC_EnableIRQ(EXTI9_5_IRQn);

    // 3. Configurar Motor PWM: PA8 (TIM1_CH1)
    GPIOA->MODER &= ~(3U << (8 * 2));
    GPIOA->MODER |=  (2U << (8 * 2));
    GPIOA->AFR[1] &= ~(15U << ((8 - 8) * 4));
    GPIOA->AFR[1] |=  (1U << ((8 - 8) * 4));

    // 4. Configurar Pines de Dirección (PB12, PB13) y STBY (PB5)
    GPIOB->MODER &= ~((3U << (12 * 2)) | (3U << (13 * 2)) | (3U << (5 * 2)));
    GPIOB->MODER |=  ((1U << (12 * 2)) | (1U << (13 * 2)) | (1U << (5 * 2)));

    GPIOB->BSRR = (1U << 5); // STBY HIGH
    GPIOB->BSRR = (1U << (12 + 16)) | (1U << (13 + 16)); // Detenido

    TIM1->PSC = 0;
    TIM1->ARR = 999;
    TIM1->CCR1 = 0;
    TIM1->CCMR1 &= ~TIM_CCMR1_OC1M;
    TIM1->CCMR1 |= (6U << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE;
    TIM1->CCER |= TIM_CCER_CC1E;
    TIM1->BDTR |= TIM_BDTR_MOE;
    TIM1->CR1 |= TIM_CR1_CEN;

    // 5. Lazo de Control (TIM10 a 200 Hz / 5ms)
    pid_habilitado = 1U;
    TIM10->PSC = 16000 - 1;
    TIM10->ARR = 5 - 1;
    TIM10->DIER |= TIM_DIER_UIE;
    TIM10->CR1 |= TIM_CR1_CEN;
    NVIC_SetPriority(TIM1_UP_TIM10_IRQn, 1); // Prioridad menor que el encoder
    NVIC_EnableIRQ(TIM1_UP_TIM10_IRQn);
}

float Motor_GetCurrentAngle(void) {
    int32_t conteo = encoder_pulsos; // Si el motor gira al revés sin frenar, cambia a: -encoder_pulsos
    return ((float)conteo / PULSOS_POR_VUELTA) * 360.0f;
}

void Motor_SetTargetAngle(float angle) {
    if (angle != referencia) {
        __disable_irq();
        referencia = angle;
        int_e      = 0.0f;
        e_1        = angle - Motor_GetCurrentAngle(); // Evita pico derivativo al cambiar de objetivo
        __enable_irq();
    }
}

void Motor_CongelarPosicion(void) {
    __disable_irq();
    referencia  = Motor_GetCurrentAngle();
    e           = 0.0f;
    e_1         = 0.0f;
    int_e       = 0.0f;
    der_e       = 0.0f;
    u           = 0;
    GPIOB->BSRR = (1U << 12) | (1U << 13); // Freno corto inmediato
    TIM1->CCR1  = 0;
    __enable_irq();
}

void Motor_SetManualPWM(int32_t pwm) {
    if (pwm > MOTOR_PWM_MAX)  pwm = MOTOR_PWM_MAX;
    if (pwm < -MOTOR_PWM_MAX) pwm = -MOTOR_PWM_MAX;

    __disable_irq();
    pid_habilitado = 0U;
    u = pwm;

    if (pwm > 0) {
        GPIOB->BSRR = (1U << 12) | (1U << (13 + 16)); // Sentido cierre (Horario)
        TIM1->CCR1  = (uint32_t)pwm;
    } else if (pwm < 0) {
        GPIOB->BSRR = (1U << (12 + 16)) | (1U << 13); // Sentido apertura (Antihorario)
        TIM1->CCR1  = (uint32_t)(-pwm);
    } else {
        GPIOB->BSRR = (1U << 12) | (1U << 13);        // Freno corto inmediato
        TIM1->CCR1  = 0;
    }
    __enable_irq();
}

void Motor_ResetZero(void) {
    __disable_irq();
    GPIOB->BSRR    = (1U << 12) | (1U << 13); // Freno corto inmediato
    TIM1->CCR1     = 0;
    encoder_pulsos = 0;
    angulo_total   = 0.0f;
    referencia     = 0.0f;
    e              = 0.0f;
    e_1            = 0.0f;
    int_e          = 0.0f;
    der_e          = 0.0f;
    u              = 0;
    pid_habilitado = 1U;
    __enable_irq();
}

// Interrupción del Encoder por Software (PA5 y PA7)
void EXTI9_5_IRQHandler(void) {
    if (EXTI->PR & ((1UL << 5) | (1UL << 7))) {
        // Limpiar banderas primero para no perder flancos simultáneos
        EXTI->PR = (1UL << 5) | (1UL << 7);

        uint8_t a = (GPIOA->IDR >> 5) & 1U;
        uint8_t b = (GPIOA->IDR >> 7) & 1U;
        uint8_t estado_actual = (a << 1) | b;

        uint8_t indice = (estado_anterior_enc << 2) | estado_actual;
        encoder_pulsos += tabla_cuadratura[indice];
        estado_anterior_enc = estado_actual;
    }
}

// Interrupción del Lazo de Control (TIM10) - Control PID
void TIM1_UP_TIM10_IRQHandler(void) {
    if (TIM10->SR & TIM_SR_UIF) {
        TIM10->SR &= ~TIM_SR_UIF;

        angulo_total = Motor_GetCurrentAngle();

        // En modo manual/calibración no sobrescribe el PWM ni la dirección
        if (pid_habilitado == 0U) {
            return;
        }

        e = referencia - angulo_total;

        // Zona muerta: al llegar al objetivo frena en seco y limpia el integral
        if (e > -2.0f && e < 2.0f) {
            e     = 0.0f;
            e_1   = 0.0f;
            int_e = 0.0f;
            der_e = 0.0f;
            u     = 0;
            GPIOB->BSRR = (1U << 12) | (1U << 13); // Freno corto
            TIM1->CCR1  = 0;
            return;
        }

        // Término Integral con Anti-Windup (25 * 40 = 1000 PWM)
        int_e = int_e + (T * e);
        if (int_e > 25.0f)  int_e = 25.0f;
        if (int_e < -25.0f) int_e = -25.0f;

        // Término Derivativo
        der_e = (e - e_1) / T;

        // Acción Integral
        float accion_I = 0.0f;
        if (Ti > 0.0001f) {
            accion_I = (Kp / Ti) * int_e;
        }

        // Ecuación PID
        u = (int32_t)((Kp * e) + accion_I + (Kp * Td * der_e));
        e_1 = e;

        // Saturación al rango configurado (0 a MOTOR_PWM_MAX)
        if (u > MOTOR_PWM_MAX)  u = MOTOR_PWM_MAX;
        if (u < -MOTOR_PWM_MAX) u = -MOTOR_PWM_MAX;

        // Aplicar al hardware (TB6612FNG)
        if (u > 0) {
            if (u < 150) u = 150; // Compensación de fricción
            GPIOB->BSRR = (1U << 12) | (1U << (13 + 16)); // Horario
            TIM1->CCR1 = (uint32_t)u;
        }
        else if (u < 0) {
            if (u > -150) u = -150; // Compensación de fricción
            GPIOB->BSRR = (1U << (12 + 16)) | (1U << 13); // Antihorario
            TIM1->CCR1 = (uint32_t)(-u);
        }
        else {
            GPIOB->BSRR = (1U << 12) | (1U << 13); // Freno corto
            TIM1->CCR1 = 0;
        }
    }
}
