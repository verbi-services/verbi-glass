// Shared by the files of this folder only.
#pragma once
#include <LilyGo_Wristband.h>
#include "../../display.h"

extern LilyGo_Class glass;    // LilyGO's board object (board.cpp)
Display &prismDisplay();      // display_prism.cpp
void prismWatchDriverLog();   // counts the display driver's failed transfers; before the board begins
