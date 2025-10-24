#include "stm32f1xx.h"

#define DMX_ADDRESS 2        // Адрес DMX канала (1-512)
#define BREAK_THRESHOLD 100  // Порог для определения break (в тиках таймера)

void SystemClock_Config(void) {
    // Включение HSE и ожидание его готовности
    // Внешнее тактирование
    RCC->CR |= RCC_CR_HSEON;
    while (!(RCC->CR & RCC_CR_HSERDY));
    
    // Сброс регистра конфигурации тактирования
    RCC->CFGR = 0;
    
    // Настройка предделителей шин
    RCC->CFGR |= RCC_CFGR_HPRE_0;       // AHB  предделитель /1 = 72 MГц
    RCC->CFGR |= RCC_CFGR_PPRE1_DIV2;   // APB1 предделитель /2 = 36 МГц
    RCC->CFGR |= RCC_CFGR_PPRE2_DIV1;   // APB2 предделитель /1 = 72 МГц

    // PLL
    RCC->CFGR &= ~RCC_CFGR_PLLMULL;     // сброс регистра PLLMULL
    RCC->CFGR |= RCC_CFGR_PLLMULL9;     // PLLMULL = 9
    RCC->CFGR |= RCC_CFGR_PLLSRC;       // PLLXTPRE на PLL
    RCC->CFGR |= RCC_CFGR_PLLXTPRE_HSE; // HSE на PLLXTPRE

    // Настройка Flash памяти
    FLASH->ACR |= FLASH_ACR_LATENCY_2;  // Задержка доступа к памяти 2 такта 
    FLASH->ACR |= FLASH_ACR_PRFTBE;     // Подгрузка инструкций пачками (prefetch четыре инструкции за раз)

    // Включение PLL и ожидание готовности
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY));
    
    // Переключение системной частоты на PLL
    RCC->CFGR |= RCC_CFGR_SW_PLL; // SW на PLL
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL);
}

void GPIO_config(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN; // Тактирование порта A
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN; // Тактирование порта C

    // Порт PA8 AF output push-pull 50MHz 0011
    // Для PWM led
    GPIOA->CRH |= GPIO_CRH_CNF8_1;      // CNF1 = 0     Alternate function
    GPIOA->CRH &= ~GPIO_CRH_CNF8_0;     // CNF0 = 0     push-pull
    GPIOA->CRH |= GPIO_CRH_MODE8_1;     // MODE1 = 1    max speed 50MHz
    GPIOA->CRH |= GPIO_CRH_MODE8_0;     // MODE0 = 1    max speed 50MHz

    // Порт PC13 GP output push-pull 50MHz 0011
    // Для onBoard led
    GPIOC->CRH &= ~GPIO_CRH_CNF13_1;    // CNF1 = 0     General purpose
    GPIOC->CRH &= ~GPIO_CRH_CNF13_0;    // CNF0 = 0     push-pull
    GPIOC->CRH |= GPIO_CRH_MODE13_1;    // MODE1 = 1    max speed 50MHz
    GPIOC->CRH |= GPIO_CRH_MODE13_0;    // MODE0 = 1    max speed 50MHz

    // Порт PA10 input pull-up 1000 ODR=1
    // Для usart1_rx
    GPIOA->CRH |= GPIO_CRH_CNF10_1;      // CNF1 = 1     подтяжка
    GPIOA->CRH &= ~GPIO_CRH_CNF10_0;     // CNF0 = 0     pull-up/pull-down
    GPIOA->CRH &= ~GPIO_CRH_MODE10_1;    // MODE1 = 0    input
    GPIOA->CRH &= ~GPIO_CRH_MODE10_0;    // MODE0 = 0    input
    GPIOA->ODR |= GPIO_ODR_ODR10;        //              push-up

    // Порт PA9 AF output push-pull 50MHz 1011
    // Для usart1_tx
    GPIOA->CRH |= GPIO_CRH_CNF9_1;     // CNF1 = 1     Alternate fucntion
    GPIOA->CRH &= ~GPIO_CRH_CNF9_0;    // CNF0 = 0     push-pull
    GPIOA->CRH |= GPIO_CRH_MODE9_1;    // MODE1 = 1    max speed 50MHz
    GPIOA->CRH |= GPIO_CRH_MODE9_0;    // MODE0 = 1    max speed 50MHz
}

void USART1_config(void) {
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;   // Тактирование USART1 APB2 72MHz

    USART1->CR1 &= ~USART_CR1_UE;           // Отключение USART1

    USART1->BRR = 288;                      // BaudRate 72 000 000 / 250000 = 288
    
    // Два стоп-бита
    USART1->CR2 &= ~USART_CR2_STOP;
    USART1->CR2 |= USART_CR2_STOP_1;

    // 8 бит данных, без контроля четности
    USART1->CR1 &= ~USART_CR1_M;     // 8 бит
    USART1->CR1 &= ~USART_CR1_PCE;   // Без контроля четности

    USART1->CR1 |= USART_CR1_TE;            // Включение передатчика
    USART1->CR1 |= USART_CR1_RE;            // Включеник приемника
    USART1->CR1 |= USART_CR1_RXNEIE;        // Включить прерывание по приему
    
    USART1->CR1 |= USART_CR1_UE;            // Включение USART


    // Настройка NVIC для USART1
    NVIC_EnableIRQ(USART1_IRQn);
    NVIC_SetPriority(USART1_IRQn, 0);
}

// Функция настройки PWM на PA8 (TIM1_CH1)
void PWM_Init(void) {
    // 1. Включение тактирования TIM1
    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    
    // 3. Настройка таймера TIM1 для PWM
    // Частота PWM = 72 МГц / (PSC + 1) / (ARR + 1)
    // Для 1 кГц: 72,000,000 / (720 - 1) / (100 - 1) ≈ 1000 Гц
    TIM1->PSC = 720 - 1;      // Предделитель
    TIM1->ARR = 256 - 1;      // Период (определяет частоту PWM)
    TIM1->CCR1 = 127;          // Коэффициент заполнения 50% (начальное значение)
    
    // 4. Настройка канала 1 в режиме PWM
    TIM1->CCMR1 |= TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1M_2;  // PWM mode 1
    TIM1->CCMR1 |= TIM_CCMR1_OC1PE;                      // Preload enable
    TIM1->CCER |= TIM_CCER_CC1E;                         // Enable channel 1
    
    // 5. Включение основного выхода и таймера
    TIM1->BDTR |= TIM_BDTR_MOE;           // Main output enable
    TIM1->CR1 |= TIM_CR1_ARPE;            // Auto-reload preload enable
    TIM1->CR1 |= TIM_CR1_CEN;             // Enable timer
}

uint8_t last_duty = 0;

// Функция для установки коэффициента заполнения PWM (0-100)
void Set_PWM_Duty(uint8_t duty) {
    if (last_duty != duty) {
        TIM1->CCR1 = duty;  // ARR = 255
    }
    last_duty = duty;
}

void TIM2_Init(void) {
    // Включить тактирование таймера TIM2
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;

    // Настройка предделителя и периода
    TIM2->PSC = 7200 - 1;     // 72 МГц / 7200 = 10 кГц (0.1 мс)
    TIM2->ARR = 10*500 - 1;   // 500 мс
    
    // Разрешить прерывание по переполнению
    TIM2->DIER |= TIM_DIER_UIE;

    // Обнулить счетчик и запустить таймер
    TIM2->CNT = 0;
    TIM2->CR1 |= TIM_CR1_CEN;

    // Настройка прерывания в NVIC
    NVIC_EnableIRQ(TIM2_IRQn);
    NVIC_SetPriority(TIM2_IRQn, 0);
}

void TIM3_Init(void) {
    // Включить тактирование TIM3
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;
    
    // Настройка таймера на 1 мкс (72 МГц / 72 = 1 МГц)
    TIM3->PSC = 72 - 1;          // Предделитель
    TIM3->ARR = 0xFFFF;          // Максимальный период
    TIM3->CNT = 0;
    TIM3->CR1 |= TIM_CR1_CEN;    // Запустить таймер
}

// Обработчик прерывания таймера TIM2
void TIM2_IRQHandler(void) {
    if (TIM2->SR & TIM_SR_UIF) {
        TIM2->SR &= ~TIM_SR_UIF;
        GPIOC->ODR ^= GPIO_ODR_ODR13;  // Мигаем встроенным светодиодом
    }
}

volatile uint16_t dmx_frame_count = 0;
volatile uint8_t dmx_data[513]; // Буфер для DMX данных (0-512)
volatile uint8_t dmx_receive_flag = 0;
volatile uint32_t last_frame_time = 0;
volatile uint32_t current_time = 0;

// Обработчик прерывания USART1
void USART1_IRQHandler(void) {
    // Проверить флаг приема
    if(USART1->SR & USART_SR_RXNE) {
        GPIOC->BSRR = GPIO_BSRR_BR13;
        uint8_t data = (uint8_t)(USART1->DR & 0xFF); // Принять данные
        
        current_time = TIM3->CNT;
        
        // Безопасное вычисление разности времен с учетом переполнения
        uint32_t time_diff;
        if (current_time >= last_frame_time) {
            time_diff = current_time - last_frame_time;
        } else {
            time_diff = (0xFFFF - last_frame_time) + current_time;
        }
        
        if(time_diff > 100) { // Увеличил порог до 100 мкс
            dmx_frame_count = 0;
            dmx_receive_flag = 1;
            // УБРАТЬ отправку 'N' из прерывания!
        }
        last_frame_time = current_time;
        
        // Если принимаем пакет данных
        if(dmx_receive_flag) {
            if(dmx_frame_count == 0) {
                if(data == 0x00) {
                    dmx_frame_count++;
                } else {
                    dmx_receive_flag = 0;
                }
            } else {
                if(dmx_frame_count <= 512) {
                    // Если это наш канал - обновляем PWM
                    if(dmx_frame_count == DMX_ADDRESS) {
                        Set_PWM_Duty(data);
                        USART1_SendChar(data);
                    }
                }
                dmx_frame_count++;
                if(dmx_frame_count > 512) {
                    dmx_receive_flag = 0;
                    // УБРАТЬ отправку 'c' из прерывания!
                }
            }
        }
    }
}

// Отправка одного символа
void USART1_SendChar(uint8_t data) {
    while(!(USART1->SR & USART_SR_TXE)); // Ждать пока буфер передачи не освободится
    USART1->DR = data; // Записать данные в регистр передачи
}

// Отправка строки
void USART1_SendString(char *str) {
    while(*str) {
        USART1_SendChar(*str++);
    }
}

void nop_delay(uint32_t delay) {
    for (volatile uint32_t i = 0; i < 72*100*delay; i++) {
        __asm__ volatile ("nop");
    }
}

int main(void) {
    SystemClock_Config();
    GPIO_config();
    PWM_Init();
    TIM2_Init();
    TIM3_Init();
    USART1_config();
    
    // Выключаем встроенный светодиод
    GPIOC->BSRR = GPIO_BSRR_BS13;
    Set_PWM_Duty(0);
       
    while (1) {
        // Основной цикл - PWM работает автоматически
        // Можно динамически менять яркость вызовом Set_PWM_Duty()
        // Set_PWM_Duty(100);
        // nop_delay(500);
        // Set_PWM_Duty(200);
        // nop_delay(500);
    }
}