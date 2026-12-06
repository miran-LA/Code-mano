#include "ina3221.h"

#define INA3221_TIMEOUT         10000U

// Mapa de registros internos del INA3221
#define INA3221_REG_CONFIG      0x00U
#define INA3221_REG_SHUNT_CH1   0x01U
#define INA3221_REG_BUS_CH1     0x02U
#define INA3221_REG_SHUNT_CH2   0x03U
#define INA3221_REG_BUS_CH2     0x04U
#define INA3221_REG_SHUNT_CH3   0x05U
#define INA3221_REG_BUS_CH3     0x06U
#define INA3221_REG_MANUF_ID    0xFEU
#define INA3221_REG_DIE_ID      0xFFU

// Configuración: CH1/CH2/CH3 activos, promedio de 16 muestras (filtra ruido del motor),
// tiempo de conversión 1.1 ms, modo continuo Shunt + Bus -> 0x7527
#define INA3221_CONFIG_DEFAULT  0x7527U

// Inicializa I2C1 en PB6 (SCL) y PB7 (SDA) solo si OLED_Init() no lo habilitó antes
static void INA3221_I2C1_EnsureInit(void) {
    if (I2C1->CR1 & I2C_CR1_PE) {
        return; // I2C1 ya está encendido y configurado
    }

    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;

    // PB6 y PB7 en Función Alternativa (AF4)
    GPIOB->MODER &= ~((3U << (6 * 2)) | (3U << (7 * 2)));
    GPIOB->MODER |=  ((2U << (6 * 2)) | (2U << (7 * 2)));

    GPIOB->OTYPER  |= (1U << 6) | (1U << 7); // Open-Drain
    GPIOB->OSPEEDR |= ((3U << (6 * 2)) | (3U << (7 * 2)));

    GPIOB->PUPDR &= ~((3U << (6 * 2)) | (3U << (7 * 2)));
    GPIOB->PUPDR |=  ((1U << (6 * 2)) | (1U << (7 * 2))); // Pull-up interno

    GPIOB->AFR[0] &= ~((15U << (6 * 4)) | (15U << (7 * 4)));
    GPIOB->AFR[0] |=  ((4U  << (6 * 4)) | (4U  << (7 * 4)));

    I2C1->CR1 |= I2C_CR1_SWRST;
    I2C1->CR1 &= ~I2C_CR1_SWRST;

    // Standard Mode 100 kHz asumiendo PCLK1 = 16 MHz (igual que oled_ssd1306.c)
    I2C1->CR2   = 16;
    I2C1->CCR   = 80;
    I2C1->TRISE = 17;

    I2C1->CR1 |= I2C_CR1_PE;
}

// Limpia el bus I2C en caso de NACK o timeout para no afectar a la OLED
static void INA3221_I2C_Abort(void) {
    I2C1->SR1 &= ~I2C_SR1_AF;
    I2C1->CR1 &= ~I2C_CR1_POS;
    I2C1->CR1 |= I2C_CR1_STOP;
}

// Escribe un registro de 16 bits (MSB primero) en el INA3221
static uint8_t INA3221_WriteReg(uint8_t reg, uint16_t value) {
    uint32_t timeout;

    timeout = INA3221_TIMEOUT;
    while ((I2C1->SR2 & I2C_SR2_BUSY) && --timeout);
    if (!timeout) return 0;

    I2C1->CR1 |= I2C_CR1_START;
    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_SB) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }

    I2C1->DR = INA3221_ADDR;
    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & (I2C_SR1_ADDR | I2C_SR1_AF)) && --timeout);
    if (!timeout || (I2C1->SR1 & I2C_SR1_AF)) { INA3221_I2C_Abort(); return 0; }
    (void)I2C1->SR1;
    (void)I2C1->SR2;

    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_TXE) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }
    I2C1->DR = reg;

    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_TXE) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }
    I2C1->DR = (uint8_t)((value >> 8) & 0xFFU); // MSB

    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_TXE) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }
    I2C1->DR = (uint8_t)(value & 0xFFU);        // LSB

    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_BTF) && --timeout);
    I2C1->CR1 |= I2C_CR1_STOP;

    return (timeout > 0) ? 1U : 0U;
}

// Lee un registro de 16 bits del INA3221 usando la secuencia segura N=2 del STM32F4
static uint8_t INA3221_ReadReg(uint8_t reg, uint16_t *out_value) {
    uint32_t timeout;

    timeout = INA3221_TIMEOUT;
    while ((I2C1->SR2 & I2C_SR2_BUSY) && --timeout);
    if (!timeout) return 0;

    // 1. Fase de escritura: seleccionar el registro a leer
    I2C1->CR1 |= I2C_CR1_START;
    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_SB) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }

    I2C1->DR = INA3221_ADDR;
    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & (I2C_SR1_ADDR | I2C_SR1_AF)) && --timeout);
    if (!timeout || (I2C1->SR1 & I2C_SR1_AF)) { INA3221_I2C_Abort(); return 0; }
    (void)I2C1->SR1;
    (void)I2C1->SR2;

    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_TXE) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }
    I2C1->DR = reg;

    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_BTF) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }

    // 2. Fase de lectura: Repeated START para recibir exactamente 2 bytes
    I2C1->CR1 |= I2C_CR1_ACK | I2C_CR1_POS;
    I2C1->CR1 |= I2C_CR1_START;
    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_SB) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }

    I2C1->DR = (uint8_t)(INA3221_ADDR | 0x01U); // Dirección en modo lectura
    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & (I2C_SR1_ADDR | I2C_SR1_AF)) && --timeout);
    if (!timeout || (I2C1->SR1 & I2C_SR1_AF)) { INA3221_I2C_Abort(); return 0; }

    // Sección crítica breve (~10 ciclos) para evitar que EXTI/TIM10 alteren la secuencia N=2
    __disable_irq();
    (void)I2C1->SR1;
    (void)I2C1->SR2;            // Limpia ADDR
    I2C1->CR1 &= ~I2C_CR1_ACK;  // Con POS=1, enviará NACK al terminar el 2do byte
    __enable_irq();

    // Esperar a que ambos bytes (MSB en DR y LSB en registro de corrimiento) estén listos
    timeout = INA3221_TIMEOUT;
    while (!(I2C1->SR1 & I2C_SR1_BTF) && --timeout);
    if (!timeout) { INA3221_I2C_Abort(); return 0; }

    __disable_irq();
    I2C1->CR1 |= I2C_CR1_STOP;  // Programar STOP antes de leer el primer byte
    uint8_t msb = (uint8_t)I2C1->DR;
    __enable_irq();

    uint8_t lsb = (uint8_t)I2C1->DR;
    I2C1->CR1 &= ~I2C_CR1_POS;  // Dejar POS limpio para futuras operaciones

    *out_value = (uint16_t)(((uint16_t)msb << 8) | lsb);
    return 1U;
}

uint8_t INA3221_IsConnected(void) {
    uint16_t manuf_id = 0;
    if (!INA3221_ReadReg(INA3221_REG_MANUF_ID, &manuf_id)) {
        return 0U;
    }
    return (manuf_id == 0x5449U) ? 1U : 0U; // 0x5449 = "TI"
}

uint8_t INA3221_Init(void) {
    INA3221_I2C1_EnsureInit();

    if (!INA3221_IsConnected()) {
        return 0U;
    }

    return INA3221_WriteReg(INA3221_REG_CONFIG, INA3221_CONFIG_DEFAULT);
}

float INA3221_GetBusVoltage_V(uint8_t channel) {
    uint8_t reg;
    switch (channel) {
        case 1U: reg = INA3221_REG_BUS_CH1; break;
        case 2U: reg = INA3221_REG_BUS_CH2; break;
        case 3U: reg = INA3221_REG_BUS_CH3; break;
        default: return 0.0f;
    }

    uint16_t raw = 0;
    if (!INA3221_ReadReg(reg, &raw)) {
        return 0.0f;
    }

    // Los bits [15:3] contienen el voltaje con signo; LSB = 8 mV (0.008 V)
    int16_t signed_val = (int16_t)raw;
    signed_val >>= 3;
    return (float)signed_val * 0.008f;
}

float INA3221_GetCurrent_mA(uint8_t channel) {
    uint8_t reg;
    switch (channel) {
        case 1U: reg = INA3221_REG_SHUNT_CH1; break;
        case 2U: reg = INA3221_REG_SHUNT_CH2; break;
        case 3U: reg = INA3221_REG_SHUNT_CH3; break;
        default: return 0.0f;
    }

    uint16_t raw = 0;
    if (!INA3221_ReadReg(reg, &raw)) {
        return 0.0f;
    }

    // Los bits [15:3] contienen el voltaje shunt con signo; LSB = 40 uV (0.04 mV)
    int16_t signed_val = (int16_t)raw;
    signed_val >>= 3;
    float shunt_mV = (float)signed_val * 0.04f;

    // I (mA) = V_shunt (mV) / R_shunt (Ohms)
    return shunt_mV / INA3221_SHUNT_OHMS;
}

float INA3221_GetBatteryVoltage(void) {
    return INA3221_GetBusVoltage_V(INA3221_CH_BATERIA);
}

float INA3221_GetMotorCurrent_mA(void) {
    float corriente = INA3221_GetCurrent_mA(INA3221_CH_MOTOR);
    return (corriente < 0.0f) ? -corriente : corriente;
}

// Curva de descarga realista para batería LiPo / Li-ion 3S (12.6V llena, 9.9V vacía)
uint8_t INA3221_GetBatteryPercent(void) {
    float v = INA3221_GetBatteryVoltage();

    static const float volt_table[] = {
        9.90f, 10.50f, 10.90f, 11.10f, 11.25f,
        11.40f, 11.55f, 11.76f, 12.00f, 12.30f, 12.60f
    };
    static const uint8_t pct_table[] = {
        0, 10, 20, 30, 40,
        50, 60, 70, 80, 90, 100
    };

    if (v <= volt_table[0])  return 0U;
    if (v >= volt_table[10]) return 100U;

    // Interpolación lineal entre los dos puntos más cercanos
    for (uint8_t i = 0; i < 10U; i++) {
        if (v >= volt_table[i] && v <= volt_table[i + 1U]) {
            float frac = (v - volt_table[i]) / (volt_table[i + 1U] - volt_table[i]);
            return (uint8_t)(pct_table[i] + frac * (float)(pct_table[i + 1U] - pct_table[i]) + 0.5f);
        }
    }

    return 0U;
}
