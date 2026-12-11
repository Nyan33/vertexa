#pragma once
#include "platform/platform.h"
bool vx_android_input(const void *event);
void vx_android_cancel_input(void);
void vx_android_mouse(int action,float x,float y);
void vx_android_drop_pen(void);
float vx_android_ui_scale(void);
bool vx_android_stage_point(float x,float y);
void vx_android_navigate(float x,float y,float dx,float dy,float factor);
void vx_android_undo(void);
void vx_android_back(void);
void vx_android_poll_documents(void);
void vx_android_export_copy(void);
