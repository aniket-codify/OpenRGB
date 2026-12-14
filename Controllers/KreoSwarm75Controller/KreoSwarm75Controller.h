/*---------------------------------------------------------*\
| KreoSwarm75Controller.h                                   |
|                                                           |
|   Driver for Kreo Swarm 75 2.4G wireless keyboard         |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <hidapi.h>
#include "RGBController.h"

class KreoSwarm75Controller
{
public:
    KreoSwarm75Controller(hid_device* dev_handle, const char* path, std::string dev_name);
    ~KreoSwarm75Controller();

    std::string GetLocation();
    std::string GetName();
    std::string GetSerial();

    void        SyncInitialState();
    uint8_t     GetActiveModeValue() const;
    unsigned int GetModeBrightnessValue(uint8_t mode_val) const;
    unsigned int GetModeSpeedValue(uint8_t mode_val) const;
    RGBColor    GetModeInitialColor(uint8_t mode_val) const;

    void        SendLighting(uint8_t mode_val,
                             uint8_t brightness,
                             uint8_t speed,
                             uint8_t slot,
                             bool has_color,
                             uint8_t r,
                             uint8_t g,
                             uint8_t b);

    void        RequestStop();

private:
    static constexpr uint8_t  REPORT_ID       = 0x13;
    static constexpr size_t   REPORT_SIZE     = 20;
    static constexpr size_t   CHUNK_DATA_SIZE = 14;

    static constexpr uint8_t  CMD_WRITE_CFG   = 0x04;
    static constexpr uint8_t  CMD_WRITE_COLORS= 0x09;
    static constexpr uint8_t  CMD_READ_CFG    = 0x44;
    static constexpr uint8_t  CMD_READ_COLORS = 0x49;
    static constexpr uint8_t  CMD_PING        = 0x4A;

    hid_device*                 dev = nullptr;
    std::string                 location;
    std::string                 name;

    std::array<uint8_t, 128>    cfg_04{};
    std::array<uint8_t, 512>    colors_09{};
    std::array<uint8_t, 128>    last_cfg_04{};
    std::array<uint8_t, 512>    last_colors_09{};
    std::chrono::steady_clock::time_point last_push_time{};
    bool                        has_last_push = false;
    bool                        cfg_synced    = false;
    std::atomic<bool>           stop_requested{false};
    std::mutex                  io_mutex;

    void InitDefaults();
    void Drain(int idle_ms = 20);
    bool WriteReport(const uint8_t* data, size_t len);
    bool ReadReport(std::array<uint8_t, REPORT_SIZE>& out, int timeout_ms = 200);
    void WakePing();
    bool ReadBulk(uint8_t cmd, std::vector<uint8_t>& out, int attempts = 3);
    bool WriteBulkAck(const std::vector<std::array<uint8_t, REPORT_SIZE>>& pkts, int ack_timeout_ms = 220);
};
