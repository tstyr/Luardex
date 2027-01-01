#pragma once
// The milestones of one opening of the launcher that covers the screen, for the log of the
// development profile.
#include "core/common.h"

namespace dx {
void traceOpen(HWND hwnd);
void traceLayout(HWND hwnd,size_t items,size_t visible,size_t buttons,int dots,int sheets,bool indexReady,
    bool toolVisible,bool veiled,long long layoutMs);
void traceBackdropTimeout(HWND hwnd);
void traceBackdropResult(HWND hwnd,const wchar_t* state,long long workerMs,bool read,bool late,int code);
void traceFirstPaint(HWND hwnd,bool hasFind,bool indexReady,size_t visible,bool hasBackdrop,bool motionEnabled,bool veiled);
void traceStage(HWND hwnd,size_t rows,size_t visible,bool veiled,long long stageMs);
void traceSettled(HWND hwnd,size_t visible);
void traceClose(HWND hwnd);
void noteLauncherIcons(HWND hwnd,size_t total,size_t missing);
}
