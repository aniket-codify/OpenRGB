/*---------------------------------------------------------*\
| KreoSwarm75Controller.cpp                                 |
|                                                           |
|   Driver for Kreo Swarm 75 2.4G wireless keyboard         |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "KreoSwarm75Controller.h"
#include "LogManager.h"
#include "StringUtils.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <thread>

namespace
{
const uint8_t BASE_CFG_04[128] = {
    0x00, 0x03, 0x03, 0x00, 0x00, 0x00, 0x04, 0x04, 0x07, 0x00, 0x01, 0x20, 0x02, 0x00, 0x01, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x04, 0x02, 0x00, 0xff, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x04, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0x04, 0x30, 0x04, 0x37, 0x04, 0x37,
    0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37,
    0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37,
    0x04, 0x37, 0x07, 0x47, 0x07, 0x47, 0x07, 0x44, 0x07, 0x44, 0x07, 0x44, 0x07, 0x44, 0x07, 0x44,
    0x07, 0x44, 0x07, 0x44, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x5a, 0xa5
};

const uint8_t BASE_PALETTE_7[7][3] = {
    {0xff, 0x00, 0x00},
    {0x00, 0xff, 0x00},
    {0x00, 0x00, 0xff},
    {0xff, 0xff, 0x00},
    {0xff, 0x00, 0xff},
    {0x00, 0xff, 0xff},
    {0xff, 0xff, 0xff},
};

std::array<uint8_t, 20> MakeCommandReport(uint8_t cmd, uint8_t sub = 0x01)
{
    std::array<uint8_t, 20> pkt{};
    pkt[0] = 0x13;
    pkt[1] = cmd;
    pkt[2] = sub;
    uint32_t sum = 0;
    for(size_t i = 0; i < 19; ++i)
    {
        sum += pkt[i];
    }
    pkt[19] = static_cast<uint8_t>(sum & 0xFF);
    return pkt;
}

std::vector<std::array<uint8_t, 20>> ChunkBulkReports(uint8_t cmd, const uint8_t* data, size_t len)
{
    const size_t chunk_size = 14;
    size_t total = (len + chunk_size - 1) / chunk_size;
    std::vector<std::array<uint8_t, 20>> out;
    out.reserve(total);

    for(size_t idx = 0; idx < total; ++idx)
    {
        std::array<uint8_t, 20> pkt{};
        size_t offset = idx * chunk_size;
        size_t dlen   = std::min(chunk_size, len - offset);
        pkt[0] = 0x13;
        pkt[1] = cmd;
        pkt[2] = static_cast<uint8_t>(total & 0xFF);
        pkt[3] = static_cast<uint8_t>(idx & 0xFF);
        pkt[4] = static_cast<uint8_t>(dlen & 0xFF);
        std::memcpy(&pkt[5], data + offset, dlen);

        uint32_t sum = 0;
        for(size_t i = 0; i < 19; ++i)
        {
            sum += pkt[i];
        }
        pkt[19] = static_cast<uint8_t>(sum & 0xFF);
        out.push_back(pkt);
    }
    return out;
}

bool IsValidCfg04(const uint8_t* data, size_t len)
{
    return data != nullptr && len >= 128 &&
           data[0] == 0x00 && data[1] == 0x03 && data[2] == 0x03 &&
           data[126] == 0x5A && data[127] == 0xA5;
}

void SanitizeCfg04(std::array<uint8_t, 128>& cfg)
{
    cfg[0]   = 0x00;
    cfg[1]   = 0x03;
    cfg[2]   = 0x03;
    cfg[3]   = 0x00; // keep key-scan unlocked
    cfg[126] = 0x5A;
    cfg[127] = 0xA5;
}
} // namespace

KreoSwarm75Controller::KreoSwarm75Controller(hid_device* dev_handle, const char* path, std::string dev_name)
    : dev(dev_handle), location(path ? path : ""), name(std::move(dev_name))
{
    InitDefaults();
    SyncInitialState();
}

KreoSwarm75Controller::~KreoSwarm75Controller()
{
    RequestStop();
    std::lock_guard<std::mutex> lock(io_mutex);
    if(dev != nullptr)
    {
        hid_close(dev);
        dev = nullptr;
    }
}

void KreoSwarm75Controller::RequestStop()
{
    stop_requested.store(true);
}

std::string KreoSwarm75Controller::GetLocation()
{
    return("HID: " + location);
}

std::string KreoSwarm75Controller::GetName()
{
    return(name);
}

std::string KreoSwarm75Controller::GetSerial()
{
    wchar_t serial_string[128] = {0};
    if(dev != nullptr && hid_get_serial_number_string(dev, serial_string, 128) == 0)
    {
        std::string s = StringUtils::wstring_to_string(serial_string);
        if(!s.empty())
        {
            return(s);
        }
    }
    return("3554:FA09");
}

void KreoSwarm75Controller::InitDefaults()
{
    std::memcpy(cfg_04.data(), BASE_CFG_04, sizeof(BASE_CFG_04));
    colors_09.fill(0);
    for(size_t i = 0; i < 160; ++i)
    {
        const auto& c = BASE_PALETTE_7[i % 7];
        colors_09[i * 3 + 0] = c[0];
        colors_09[i * 3 + 1] = c[1];
        colors_09[i * 3 + 2] = c[2];
    }
    colors_09[506] = 0x5A;
    colors_09[507] = 0xA5;
}

bool KreoSwarm75Controller::WriteReport(const uint8_t* data, size_t len)
{
    if(dev == nullptr)
    {
        return(false);
    }
    return(hid_write(dev, data, len) >= 0);
}

bool KreoSwarm75Controller::ReadReport(std::array<uint8_t, REPORT_SIZE>& out, int timeout_ms)
{
    if(dev == nullptr)
    {
        return(false);
    }
    int n = hid_read_timeout(dev, out.data(), out.size(), timeout_ms);
    return(n >= 5);
}

void KreoSwarm75Controller::Drain(int idle_ms)
{
    std::array<uint8_t, REPORT_SIZE> tmp{};
    while(!stop_requested.load() && ReadReport(tmp, idle_ms)) {}
}

void KreoSwarm75Controller::WakePing()
{
    auto ping = MakeCommandReport(CMD_PING, 0x01);
    std::array<uint8_t, REPORT_SIZE> resp{};
    for(int i = 0; i < 3 && !stop_requested.load(); ++i)
    {
        WriteReport(ping.data(), ping.size());
        if(ReadReport(resp, 120))
        {
            Drain(15);
            return;
        }
    }
}

bool KreoSwarm75Controller::ReadBulk(uint8_t cmd, std::vector<uint8_t>& out, int attempts)
{
    auto query = MakeCommandReport(cmd, 0x01);
    for(int a = 0; a < attempts && !stop_requested.load(); ++a)
    {
        Drain(15);
        if(!WriteReport(query.data(), query.size()))
        {
            continue;
        }
        std::array<uint8_t, REPORT_SIZE> pkt{};
        if(!ReadReport(pkt, 300))
        {
            continue;
        }

        std::map<uint8_t, std::vector<uint8_t>> chunks;
        int total_expected = -1;
        auto ingest = [&](const std::array<uint8_t, REPORT_SIZE>& p) {
            if(p[0] == REPORT_ID && p[1] == cmd)
            {
                total_expected = p[2];
                uint8_t idx = p[3];
                size_t dlen = std::min<size_t>(p[4], CHUNK_DATA_SIZE);
                chunks[idx] = std::vector<uint8_t>(p.begin() + 5, p.begin() + 5 + dlen);
            }
        };
        ingest(pkt);

        auto start = std::chrono::steady_clock::now();
        while(!stop_requested.load() &&
              (total_expected < 0 || static_cast<int>(chunks.size()) < total_expected) &&
              (std::chrono::steady_clock::now() - start) < std::chrono::milliseconds(1000))
        {
            if(!ReadReport(pkt, 150))
            {
                break;
            }
            ingest(pkt);
        }

        if(total_expected > 0 && static_cast<int>(chunks.size()) >= total_expected)
        {
            out.clear();
            for(int i = 0; i < total_expected; ++i)
            {
                auto it = chunks.find(static_cast<uint8_t>(i));
                if(it != chunks.end())
                {
                    out.insert(out.end(), it->second.begin(), it->second.end());
                }
            }
            return(true);
        }
    }
    return(false);
}

bool KreoSwarm75Controller::WriteBulkAck(const std::vector<std::array<uint8_t, REPORT_SIZE>>& pkts, int ack_timeout_ms)
{
    Drain(20);
    std::array<uint8_t, REPORT_SIZE> resp{};
    for(const auto& pkt : pkts)
    {
        if(stop_requested.load())
        {
            return(false);
        }
        bool acked = false;
        for(int attempt = 0; attempt < 2 && !acked && !stop_requested.load(); ++attempt)
        {
            if(!WriteReport(pkt.data(), pkt.size()))
            {
                return(false);
            }
            auto start = std::chrono::steady_clock::now();
            while(!stop_requested.load() &&
                  (std::chrono::steady_clock::now() - start) < std::chrono::milliseconds(ack_timeout_ms))
            {
                if(ReadReport(resp, 50))
                {
                    if(resp[0] == REPORT_ID && resp[1] == pkt[1] && resp[3] == pkt[3])
                    {
                        acked = true;
                        break;
                    }
                }
            }
        }
        if(!acked)
        {
            Drain(20);
            return(false);
        }
    }
    return(true);
}

void KreoSwarm75Controller::SyncInitialState()
{
    std::lock_guard<std::mutex> lock(io_mutex);
    if(dev == nullptr)
    {
        return;
    }

    WakePing();

    std::vector<uint8_t> live_cfg;
    if(ReadBulk(CMD_READ_CFG, live_cfg, 3) && IsValidCfg04(live_cfg.data(), live_cfg.size()))
    {
        std::memcpy(cfg_04.data(), live_cfg.data(), 128);
        SanitizeCfg04(cfg_04);
        cfg_synced = true;
        LOG_INFO("[KreoSwarm75] Synced 0x44 config: mode=%u cfg[3]=0x%02x", cfg_04[10], cfg_04[3]);

        std::vector<uint8_t> live_colors;
        if(ReadBulk(CMD_READ_COLORS, live_colors, 1) && !live_colors.empty())
        {
            size_t copy_n = std::min<size_t>(live_colors.size(), 480);
            std::memcpy(colors_09.data(), live_colors.data(), copy_n);
            LOG_INFO("[KreoSwarm75] Synced 0x49 color table (%zu bytes).", copy_n);
        }
    }
    else if(!live_cfg.empty())
    {
        LOG_WARNING("[KreoSwarm75] Ignoring invalid 0x44 readback (%zu bytes); using clean defaults.", live_cfg.size());
    }
    else
    {
        LOG_WARNING("[KreoSwarm75] Initial 0x44 read timed out (keyboard asleep?); using defaults.");
    }
}

uint8_t KreoSwarm75Controller::GetActiveModeValue() const
{
    return(cfg_04[10] > 0 ? cfg_04[10] : 1);
}

unsigned int KreoSwarm75Controller::GetModeBrightnessValue(uint8_t mode_val) const
{
    size_t pair_off = 0x3A + 2 * static_cast<size_t>(std::max<int>(0, static_cast<int>(mode_val) - 1));
    if(pair_off < cfg_04.size())
    {
        return(std::min<unsigned int>(cfg_04[pair_off], 4));
    }
    return(4);
}

unsigned int KreoSwarm75Controller::GetModeSpeedValue(uint8_t mode_val) const
{
    size_t pair_off = 0x3A + 2 * static_cast<size_t>(std::max<int>(0, static_cast<int>(mode_val) - 1));
    if(pair_off + 1 < cfg_04.size())
    {
        return(std::min<unsigned int>((cfg_04[pair_off + 1] >> 4) & 0x0F, 4));
    }
    return(3);
}

RGBColor KreoSwarm75Controller::GetModeInitialColor(uint8_t mode_val) const
{
    size_t off = static_cast<size_t>(std::max<int>(0, static_cast<int>(mode_val) - 1)) * 7 * 3;
    if(off + 3 <= 480)
    {
        return(ToRGBColor(colors_09[off + 0], colors_09[off + 1], colors_09[off + 2]));
    }
    return(ToRGBColor(colors_09[0], colors_09[1], colors_09[2]));
}

void KreoSwarm75Controller::SendLighting(uint8_t mode_val,
                                         uint8_t brightness,
                                         uint8_t speed,
                                         uint8_t slot,
                                         bool has_color,
                                         uint8_t r,
                                         uint8_t g,
                                         uint8_t b)
{
    if(stop_requested.load())
    {
        return;
    }
    std::lock_guard<std::mutex> lock(io_mutex);
    if(stop_requested.load() || dev == nullptr)
    {
        return;
    }

    if(!cfg_synced)
    {
        cfg_synced = true;
        std::vector<uint8_t> live_cfg;
        if(ReadBulk(CMD_READ_CFG, live_cfg, 1) && IsValidCfg04(live_cfg.data(), live_cfg.size()))
        {
            std::memcpy(cfg_04.data(), live_cfg.data(), 128);
        }
    }

    SanitizeCfg04(cfg_04);
    cfg_04[10] = mode_val;

    size_t pair_off = 0x3A + 2 * static_cast<size_t>(std::max<int>(0, static_cast<int>(mode_val) - 1));
    if(pair_off + 1 < cfg_04.size())
    {
        cfg_04[pair_off]     = static_cast<uint8_t>(brightness & 0x0F);
        cfg_04[pair_off + 1] = static_cast<uint8_t>(((speed & 0x0F) << 4) | (slot & 0x0F));
    }

    if(has_color)
    {
        size_t off = static_cast<size_t>(std::max<int>(0, static_cast<int>(mode_val) - 1)) * 7 * 3;
        if(off + 3 <= 480)
        {
            colors_09[off + 0] = r;
            colors_09[off + 1] = g;
            colors_09[off + 2] = b;
        }
        if(mode_val == 1 || mode_val == 2)
        {
            colors_09[0]  = r;
            colors_09[1]  = g;
            colors_09[2]  = b;
            colors_09[21] = r;
            colors_09[22] = g;
            colors_09[23] = b;
        }
    }

    auto now = std::chrono::steady_clock::now();
    if(has_last_push && cfg_04 == last_cfg_04 && colors_09 == last_colors_09 &&
       (now - last_push_time) < std::chrono::milliseconds(1500))
    {
        return;
    }

    const bool write_colors = !has_last_push || (has_color && colors_09 != last_colors_09);

    LOG_INFO("[KreoSwarm75] SendLighting mode=%u bright=%u speed=%u rgb=#%02x%02x%02x%s",
             mode_val, brightness, speed, r, g, b, write_colors ? "" : " (cfg-only)");

    auto write_with_wake = [&](const std::vector<std::array<uint8_t, REPORT_SIZE>>& pkts, const char* label) -> bool {
        if(WriteBulkAck(pkts))
        {
            return(true);
        }
        if(stop_requested.load())
        {
            return(false);
        }
        WakePing();
        if(WriteBulkAck(pkts))
        {
            return(true);
        }
        LOG_WARNING("[KreoSwarm75] Write %s missed ACK (keyboard asleep?).", label);
        return(false);
    };

    if(write_colors)
    {
        auto color_pkts = ChunkBulkReports(CMD_WRITE_COLORS, colors_09.data(), colors_09.size());
        if(!write_with_wake(color_pkts, "0x09"))
        {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        Drain(25);
    }

    auto cfg_pkts = ChunkBulkReports(CMD_WRITE_CFG, cfg_04.data(), cfg_04.size());
    if(!write_with_wake(cfg_pkts, "0x04"))
    {
        return;
    }

    last_cfg_04    = cfg_04;
    last_colors_09 = colors_09;
    last_push_time = std::chrono::steady_clock::now();
    has_last_push  = true;
}
