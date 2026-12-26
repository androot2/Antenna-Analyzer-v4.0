//========================================================================================
//GPIO CONTROL for Version 0.4 ~ 1.0
//by KD8CEC
//04/15/2019
//
//PTT, CWTX, CW PADDLE
//----------------------------------------------------------------------------------------
//GPIO for PTT Control by KD8CEC
//B4

#include "gpio_control.h"

uint8_t ptt_status = 0;
void SET_PTT(uint8_t isPTTOn)
{
    ptt_status = isPTTOn;
    HAL_GPIO_WritePin(PTT_TX_GPIO, PTT_TX_PIN, ptt_status);
}

void GPIO_PTT_Setup(void)
{
    GPIO_InitTypeDef gpioInitStructure;

    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpioInitStructure.Pin = PTT_TX_PIN;
    gpioInitStructure.Mode = GPIO_MODE_OUTPUT_PP;
    gpioInitStructure.Pull = GPIO_NOPULL; //
    gpioInitStructure.Speed = GPIO_SPEED_MEDIUM;
    HAL_GPIO_Init(PTT_TX_GPIO, &gpioInitStructure);
}


//----------------------------------------------------------------------------------------
