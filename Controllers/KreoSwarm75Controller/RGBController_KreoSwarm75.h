/*---------------------------------------------------------*\
| RGBController_KreoSwarm75.h                               |
|                                                           |
|   RGBController for Kreo Swarm 75 keyboard                |
|                                                           |
|   ANIKET                                      14 Dec 2026 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include "RGBController.h"
#include "KreoSwarm75Controller.h"

class RGBController_KreoSwarm75 : public RGBController
{
public:
    RGBController_KreoSwarm75(KreoSwarm75Controller* controller_ptr);
    ~RGBController_KreoSwarm75();

    void    SetupZones();
    void    ResizeZone(int zone, int new_size);

    void    DeviceUpdateLEDs();
    void    DeviceUpdateZoneLEDs(int zone);
    void    DeviceUpdateSingleLED(int led);

    void    DeviceUpdateMode();

private:
    KreoSwarm75Controller*  controller;

    void    PushState(bool from_led_cb);
};
