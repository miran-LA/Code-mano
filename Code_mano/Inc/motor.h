#ifndef MOTOR_H
#define MOTOR_H

#ifndef STM32F401xE
#define STM32F401xE
#endif

#include "stm32f4xx.h"
#include <stdint.h>

// Valor temporal hasta calibrar el motor físicamente
#define PULSOS_POR_VUELTA 1980.0f

// Tope máximo de PWM (0 a 999). Puedes bajarlo (ej. 700) si quieres limitar velocidad/torque
#define MOTOR_PWM_MAX     999

void Motor_Init(void);
void Motor_SetTargetAngle(float angle);
float Motor_GetCurrentAngle(void); // Útil para ver la posición real en Live Expressions
void Motor_CongelarPosicion(void); // Detiene el empuje y fija la referencia donde quedó la mano

// Control manual (desactiva PID) y puesta a cero del encoder (reactiva PID en 0°)
void Motor_SetManualPWM(int32_t pwm);
void Motor_ResetZero(void);

void Motor_Stop(void);
void Motor_Brake(void);
void Motor_Standby(void);

#endif
