/*---------------------------------------------------------*\
| KreoSwarm75ControllerDetect.cpp                           |
|                                                           |
|   Detector for Kreo Swarm 75 keyboard (3554:FA09)         |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "DetectionManager.h"
#include "KreoSwarm75Controller.h"
#include "RGBController_KreoSwarm75.h"

#define KREO_SWARM_75_VID   0x3554
#define KREO_SWARM_75_PID   0xFA09

/******************************************************************************************\
*                                                                                          *
*   DetectKreoSwarm75Controllers                                                           *
*                                                                                          *
*       Tests the USB/HID address to see if a Kreo Swarm 75 2.4G receiver is there.        *
*                                                                                          *
\******************************************************************************************/

DetectedControllers DetectKreoSwarm75Controllers(hid_device_info* info, const std::string& name)
{
    DetectedControllers detected_controllers;
    hid_device*         dev = hid_open_path(info->path);

    if(dev)
    {
        KreoSwarm75Controller*     controller     = new KreoSwarm75Controller(dev, info->path, name);
        RGBController_KreoSwarm75* rgb_controller = new RGBController_KreoSwarm75(controller);

        detected_controllers.push_back(rgb_controller);
    }

    return(detected_controllers);
}

REGISTER_HID_DETECTOR_IPU("Kreo Swarm 75", DetectKreoSwarm75Controllers, KREO_SWARM_75_VID, KREO_SWARM_75_PID, 1, 0xFF02, 0x0002);
