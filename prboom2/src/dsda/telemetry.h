//
// ooferdww 2026
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//	DSDA demo telemetry
//
#ifndef __DSDA_TELEMETRY__
#define __DSDA_TELEMETRY__

#include "doomtype.h"

void dsda_TelemetryInit(void);
dboolean dsda_TelemetryActive(void);
dboolean dsda_TelemetryStartNextDemo(void);
void dsda_TelemetryBeforeTic(void);
void dsda_TelemetryRecordTic(int gametic, int leveltime);
void dsda_TelemetryFinishCurrentDemo(void);
void dsda_TelemetryShutdown(void);

#endif
