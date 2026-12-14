/*---------------------------------------------------------*\
| RGBController_KreoSwarm75.cpp                             |
|                                                           |
|   RGBController for Kreo Swarm 75 keyboard                |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "RGBController_KreoSwarm75.h"

#include <algorithm>

RGBController_KreoSwarm75::RGBController_KreoSwarm75(KreoSwarm75Controller* controller_ptr)
{
    controller  = controller_ptr;

    name        = controller->GetName();
    vendor      = "Kreo / BY Tech";
    type        = DEVICE_TYPE_KEYBOARD;
    description = "Kreo Swarm 75 2.4G Wireless Keyboard (3554:FA09)";
    version     = "1.0";
    serial      = controller->GetSerial();
    location    = controller->GetLocation();

    struct ModeDef
    {
        const char* label;
        int         val;
        bool        has_speed;
        bool        has_color;
    };

    const ModeDef defs[] =
    {
        {"Static",        1,  false, true },
        {"Breathing",     2,  true,  true },
        {"Rainbow",       3,  true,  false},
        {"Flash Away",    4,  true,  true },
        {"Raindrops",     5,  true,  true },
        {"Rainbow Wheel", 6,  true,  false},
        {"Ripples",       7,  true,  true },
        {"Stars Twinkle", 8,  true,  true },
        {"Shadow",        9,  true,  true },
        {"Retro Snake",   10, true,  true },
        {"Neon Stream",   11, true,  false},
        {"Reaction",      12, true,  true },
    };

    const uint8_t init_mode_val = controller->GetActiveModeValue();

    for(std::size_t i = 0; i < sizeof(defs) / sizeof(defs[0]); ++i)
    {
        const ModeDef& d = defs[i];

        mode m;
        m.name           = d.label;
        m.value          = d.val;
        m.flags          = MODE_FLAG_HAS_BRIGHTNESS | (d.has_speed ? MODE_FLAG_HAS_SPEED : 0);
        m.brightness_min = 0;
        m.brightness_max = 4;
        m.brightness     = controller->GetModeBrightnessValue(static_cast<uint8_t>(d.val));
        m.speed_min      = 0;
        m.speed_max      = 4;
        m.speed          = controller->GetModeSpeedValue(static_cast<uint8_t>(d.val));

        if(d.has_color)
        {
            m.flags     |= MODE_FLAG_HAS_MODE_SPECIFIC_COLOR;
            m.color_mode = MODE_COLORS_MODE_SPECIFIC;
            m.colors_min = 1;
            m.colors_max = 1;
            m.colors.push_back(controller->GetModeInitialColor(static_cast<uint8_t>(d.val)));
        }
        else
        {
            m.color_mode = MODE_COLORS_NONE;
        }

        if(d.val == init_mode_val)
        {
            active_mode = static_cast<int>(i);
        }

        modes.push_back(m);
    }

    SetupZones();

    if(!colors.empty() && active_mode >= 0 && active_mode < static_cast<int>(modes.size()) &&
       !modes[active_mode].colors.empty())
    {
        colors[0] = modes[active_mode].colors[0];
    }
}

RGBController_KreoSwarm75::~RGBController_KreoSwarm75()
{
    if(controller != nullptr)
    {
        controller->RequestStop();
    }
    Shutdown();
    delete controller;
    controller = nullptr;
}

void RGBController_KreoSwarm75::SetupZones()
{
    zone kb_zone;
    kb_zone.name       = "Keyboard";
    kb_zone.type       = ZONE_TYPE_SINGLE;
    kb_zone.leds_min   = 1;
    kb_zone.leds_max   = 1;
    kb_zone.leds_count = 1;
    kb_zone.matrix_map.Reset();
    zones.push_back(kb_zone);

    led all_keys;
    all_keys.name = "Keyboard All";
    leds.push_back(all_keys);

    SetupColors();
}

void RGBController_KreoSwarm75::ResizeZone(int /*zone*/, int /*new_size*/)
{
}

void RGBController_KreoSwarm75::DeviceUpdateLEDs()
{
    PushState(true);
}

void RGBController_KreoSwarm75::DeviceUpdateZoneLEDs(int /*zone*/)
{
    PushState(true);
}

void RGBController_KreoSwarm75::DeviceUpdateSingleLED(int /*led*/)
{
    PushState(true);
}

void RGBController_KreoSwarm75::DeviceUpdateMode()
{
    PushState(false);
}

void RGBController_KreoSwarm75::PushState(bool from_led_cb)
{
    if(controller == nullptr || modes.empty())
    {
        return;
    }

    int m_idx = (active_mode >= 0 && active_mode < static_cast<int>(modes.size())) ? active_mode : 0;
    const mode& m = modes[m_idx];

    uint8_t mode_val = static_cast<uint8_t>(m.value);
    uint8_t bright   = static_cast<uint8_t>(std::min<unsigned int>(m.brightness, 4));
    uint8_t speed    = (m.flags & MODE_FLAG_HAS_SPEED)
                           ? static_cast<uint8_t>(std::min<unsigned int>(m.speed, 4))
                           : static_cast<uint8_t>(controller->GetModeSpeedValue(mode_val));
    uint8_t slot     = (m.color_mode == MODE_COLORS_NONE) ? 7 : 0;

    bool has_color = false;
    uint8_t r = 0, g = 0, b = 0;

    if(m.color_mode == MODE_COLORS_MODE_SPECIFIC || m.color_mode == MODE_COLORS_PER_LED)
    {
        RGBColor c = 0;
        if(from_led_cb && !colors.empty())
        {
            c = colors[0];
            has_color = true;
        }
        else if(m.color_mode == MODE_COLORS_MODE_SPECIFIC && !m.colors.empty())
        {
            c = m.colors[0];
            has_color = true;
        }
        else if(!colors.empty())
        {
            c = colors[0];
            has_color = true;
        }

        if(has_color)
        {
            r = static_cast<uint8_t>(RGBGetRValue(c));
            g = static_cast<uint8_t>(RGBGetGValue(c));
            b = static_cast<uint8_t>(RGBGetBValue(c));
        }
    }

    controller->SendLighting(mode_val, bright, speed, slot, has_color, r, g, b);
}
