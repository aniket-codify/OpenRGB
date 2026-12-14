/*---------------------------------------------------------*\
| KreoSwarm75Controller.h                                   |
|                                                           |
|   Driver for Kreo Swarm 75 2.4G wireless keyboard         |
|                                                           |
|   ANIKET                                      14 Dec 2026 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <vector>
#include <hidapi.h>
#include "RGBController.h"

#define KREO_SWARM_75_REPORT_ID                         0x13
#define KREO_SWARM_75_REPORT_SIZE                       20
#define KREO_SWARM_75_CHUNK_SIZE                        14
#define KREO_SWARM_75_CFG_SIZE                          128
#define KREO_SWARM_75_COLORS_SIZE                       512
#define KREO_SWARM_75_MAX_CHUNKS                        64

#define KREO_SWARM_75_CMD_WRITE_CFG                     0x04
#define KREO_SWARM_75_CMD_WRITE_COLORS                  0x09
#define KREO_SWARM_75_CMD_READ_CFG                      0x44
#define KREO_SWARM_75_CMD_READ_COLORS                   0x49
#define KREO_SWARM_75_CMD_PING                          0x4A

class KreoSwarm75Controller
{
public:
    KreoSwarm75Controller(hid_device* dev_handle, const char* path, std::string dev_name);
    ~KreoSwarm75Controller();

    std::string     GetLocation();
    std::string     GetName();
    std::string     GetSerial();

    void            SyncInitialState();
    unsigned char   GetActiveModeValue() const;
    unsigned int    GetModeBrightnessValue(unsigned char mode_val) const;
    unsigned int    GetModeSpeedValue(unsigned char mode_val) const;
    RGBColor        GetModeInitialColor(unsigned char mode_val) const;

    void            SendLighting(unsigned char mode_val,
                                 unsigned char brightness,
                                 unsigned char speed,
                                 unsigned char slot,
                                 bool has_color,
                                 unsigned char r,
                                 unsigned char g,
                                 unsigned char b);

    void            RequestStop();

private:
    hid_device*                             dev;
    std::string                             location;
    std::string                             name;

    unsigned char                           cfg_04[KREO_SWARM_75_CFG_SIZE];
    unsigned char                           colors_09[KREO_SWARM_75_COLORS_SIZE];
    unsigned char                           last_cfg_04[KREO_SWARM_75_CFG_SIZE];
    unsigned char                           last_colors_09[KREO_SWARM_75_COLORS_SIZE];
    std::chrono::steady_clock::time_point   last_push_time;
    bool                                    has_last_push;
    bool                                    cfg_synced;
    std::atomic<bool>                       stop_requested;
    std::mutex                              io_mutex;

    void            InitDefaults();
    void            Drain(int idle_ms);
    bool            WriteReport(const unsigned char* data, unsigned int len);
    bool            ReadReport(unsigned char* out_buf, int timeout_ms);
    void            WakePing();
    bool            ReadBulk(unsigned char cmd, std::vector<unsigned char>& out, int attempts);
    bool            WriteBulkAck(unsigned char cmd, const unsigned char* data, unsigned int len, int ack_timeout_ms);
    bool            WriteBulkWithWake(unsigned char cmd, const unsigned char* data, unsigned int len, const char* label);
};
