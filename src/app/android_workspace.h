#pragma once
#include "app/app.h"

// The layout changes on Android. Documents, stage, timeline, brushes, symbols,
// selection and history remain owned by the shared editor.
typedef enum { SHEET_NONE, SHEET_TOOLS, SHEET_COLOR, SHEET_BRUSHES, SHEET_LIBRARY, SHEET_OPTIONS } TouchSheet;
bool android_sheet_open(void);
void android_open_recent(void);
void android_workspace(Rect full);
void android_panel(Rect panel, TouchSheet sheet);
float android_timeline_height(void);
bool android_button(UiId id, Rect r, IconId icon, bool on);
bool android_scroll(Rect view, float height, float *offset, float wheel_step, bool allow_hold);
void android_scrollbar(Rect view, float height, float offset);
