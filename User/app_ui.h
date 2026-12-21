#ifndef __APP_UI_H
#define __APP_UI_H

#include "stm32f10x.h"

/* Three-page UI, drawn straight into the ILI9341 frame memory through
 * ILI9341_SetWindow().  Page switching is done ONLY by the capacitive key
 * TPAD1 (PA1):  PAGE 1 -> PAGE 2 -> PAGE 3 -> PAGE 1.  No auto paging. */
void vTaskUi(void *pvParameters);

#endif /* __APP_UI_H */
