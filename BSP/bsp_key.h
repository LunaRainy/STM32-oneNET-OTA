#ifndef BSP_KEY_H
#define BSP_KEY_H

#include "stm32f10x.h"

#define KEY1_PORT_CLK  RCC_APB2Periph_GPIOA
#define KEY1_PORT	  	 GPIOA
#define KEY1_PORT_PIN  GPIO_Pin_6

#define KEY2_PORT_CLK  RCC_APB2Periph_GPIOB
#define KEY2_PORT	  	 GPIOB
#define KEY2_PORT_PIN  GPIO_Pin_1

#define KEY3_PORT_CLK  RCC_APB2Periph_GPIOB
#define KEY3_PORT	     GPIOB
#define KEY3_PORT_PIN  GPIO_Pin_11

#define KEY1    GPIO_ReadInputDataBit(GPIOA,GPIO_Pin_6) //读取按键1
#define KEY2    GPIO_ReadInputDataBit(GPIOB,GPIO_Pin_1) //读取按键1
#define KEY3    GPIO_ReadInputDataBit(GPIOB,GPIO_Pin_11) //读取按键1

void Key_Init(void);
uint8_t Key_Scan(uint8_t mode);
#endif