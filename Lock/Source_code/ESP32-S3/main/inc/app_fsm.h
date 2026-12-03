#pragma once
#include "app_event.h"

void FSM_Init(void);
void FSM_HandleEvent(const app_event_t *event);
void FSM_Tick(void);

