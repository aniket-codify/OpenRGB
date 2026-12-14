/*---------------------------------------------------------*\
| RGBController_KreoSwarm75.cpp                             |
|                                                           |
|   RGBController for Kreo Swarm 75 keyboard                |
|                                                           |
|   ANIKET                                      14 Dec 2026 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "RGBController_KreoSwarm75.h"

struct KreoSwarm75ModeDef
{
    const char*     label;
    int             val;
    bool            has_speed;
    bool            has_color;
};

static const KreoSwarm75ModeDef kreo_swarm_75_modes[] =
{
    { "Static",        1,  false, true  },
    { "Breathing",     2,  true,  true  },
    { "Rainbow",       3,  true,  false },
    { "Flash Away",    4,  true,  true  },
    { "Raindrops",     5,  true,  true  },
    { "Rainbow Wheel", 6,  true,  false },
    { "Ripples",       7,  true,  true  },
    { "Stars Twinkle", 8,  true,  true  },
    { "Shadow",        9,  true,  true  },
    { "Retro Snake",   10, true,  true  },
    { "Neon Stream",   11, true,  false },
    { "Reaction",      12, true,  true  }
};

/**------------------------------------------------------------------*\
    @name Kreo Swarm 75
    @category Keyboard
    @type USB
    @save :x:
    @direct :x:
    @effects :white_check_mark:
    @detectors DetectKreoSwarm75Controllers
    @comment Kreo Swarm 75 75% wireless mechanical keyboard (2.4G receiver 3554:FA09)
\*------------------------------------------------------------------*/

RGBController_KreoSwarm75::RGBController_KreoSwarm75(KreoSwarm75Controller* controller_ptr)
{
    controller              = controller_ptr;

    name                    = controller->GetName();
    vendor                  = "Kreo / BY Tech";
    type                    = DEVICE_TYPE_KEYBOARD;
    description             = "Kreo Swarm 75 2.4G Wireless Keyboard (3554:FA09)";
    version                 = "1.0";
    serial                  = controller->GetSerial();
    location                = controller->GetLocation();

    unsigned char   init_mode_val   = controller->GetActiveModeValue();
    unsigned int    mode_count      = (unsigned int)(sizeof(kreo_swarm_75_modes) / sizeof(kreo_swarm_75_modes[0]));

    for(unsigned int i = 0; i < mode_count; ++i)
    {
        mode m;
        m.name              = kreo_swarm_75_modes[i].label;
        m.value             = kreo_swarm_75_modes[i].val;
        m.flags             = MODE_FLAG_HAS_BRIGHTNESS | (kreo_swarm_75_modes[i].has_speed ? MODE_FLAG_HAS_SPEED : 0);
        m.brightness_min    = 0;
        m.brightness_max    = 4;
        m.brightness        = controller->GetModeBrightnessValue((unsigned char)m.value);
        m.speed_min         = 0;
        m.speed_max         = 4;
        m.speed             = controller->GetModeSpeedValue((unsigned char)m.value);

        if(kreo_swarm_75_modes[i].has_color)
        {
            m.flags        |= MODE_FLAG_HAS_MODE_SPECIFIC_COLOR;
            m.color_mode    = MODE_COLORS_MODE_SPECIFIC;
            m.colors_min    = 1;
            m.colors_max    = 1;
            m.colors.push_back(controller->GetModeInitialColor((unsigned char)m.value));
        }
        else
        {
            m.color_mode    = MODE_COLORS_NONE;
        }

        if(m.value == (int)init_mode_val)
        {
            active_mode = (int)i;
        }

        modes.push_back(m);
    }

    SetupZones();

    if(!colors.empty() && active_mode >= 0 && active_mode < (int)modes.size() &&
       !modes[active_mode].colors.empty())
    {
        colors[0] = modes[active_mode].colors[0];
    }
}

RGBController_KreoSwarm75::~RGBController_KreoSwarm75()
{
    if(controller != NULL)
    {
        controller->RequestStop();
    }
    Shutdown();
    delete controller;
    controller = NULL;
}

void RGBController_KreoSwarm75::SetupZones()
{
    zone kb_zone;
    kb_zone.name            = "Keyboard";
    kb_zone.type            = ZONE_TYPE_SINGLE;
    kb_zone.leds_min        = 1;
    kb_zone.leds_max        = 1;
    kb_zone.leds_count      = 1;
    kb_zone.matrix_map.Reset();
    zones.push_back(kb_zone);

    led all_keys;
    all_keys.name           = "Keyboard All";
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
    if(controller == NULL || modes.empty())
    {
        return;
    }

    int m_idx               = (active_mode >= 0 && active_mode < (int)modes.size()) ? active_mode : 0;
    const mode& m           = modes[m_idx];

    unsigned char mode_val  = (unsigned char)m.value;
    unsigned char bright    = (unsigned char)(m.brightness <= 4 ? m.brightness : 4);
    unsigned char speed     = (m.flags & MODE_FLAG_HAS_SPEED)
                                  ? (unsigned char)(m.speed <= 4 ? m.speed : 4)
                                  : (unsigned char)controller->GetModeSpeedValue(mode_val);
    unsigned char slot      = (m.color_mode == MODE_COLORS_NONE) ? 7 : 0;

    bool has_color          = false;
    unsigned char r         = 0;
    unsigned char g         = 0;
    unsigned char b         = 0;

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
            r = (unsigned char)RGBGetRValue(c);
            g = (unsigned char)RGBGetGValue(c);
            b = (unsigned char)RGBGetBValue(c);
        }
    }

    controller->SendLighting(mode_val, bright, speed, slot, has_color, r, g, b);
}
