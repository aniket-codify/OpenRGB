/*---------------------------------------------------------*\
| KreoSwarm75Controller.cpp                                 |
|                                                           |
|   Driver for Kreo Swarm 75 2.4G wireless keyboard         |
|                                                           |
|   ANIKET                                      14 Dec 2026 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "KreoSwarm75Controller.h"
#include "LogManager.h"
#include "StringUtils.h"

#include <cstring>
#include <thread>

static const unsigned char base_cfg_04[KREO_SWARM_75_CFG_SIZE] =
{
    0x00, 0x03, 0x03, 0x00, 0x00, 0x00, 0x04, 0x04, 0x07, 0x00, 0x01, 0x20, 0x02, 0x00, 0x01, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x04, 0x02, 0x00, 0xFF, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x04, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x04, 0x30, 0x04, 0x37, 0x04, 0x37,
    0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37,
    0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37, 0x04, 0x37,
    0x04, 0x37, 0x07, 0x47, 0x07, 0x47, 0x07, 0x44, 0x07, 0x44, 0x07, 0x44, 0x07, 0x44, 0x07, 0x44,
    0x07, 0x44, 0x07, 0x44, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x5A, 0xA5
};

static const unsigned char base_palette_7[7][3] =
{
    { 0xFF, 0x00, 0x00 },
    { 0x00, 0xFF, 0x00 },
    { 0x00, 0x00, 0xFF },
    { 0xFF, 0xFF, 0x00 },
    { 0xFF, 0x00, 0xFF },
    { 0x00, 0xFF, 0xFF },
    { 0xFF, 0xFF, 0xFF }
};

static void MakeCommandReport(unsigned char cmd, unsigned char sub, unsigned char* pkt)
{
    unsigned int sum = 0;

    std::memset(pkt, 0, KREO_SWARM_75_REPORT_SIZE);
    pkt[0] = KREO_SWARM_75_REPORT_ID;
    pkt[1] = cmd;
    pkt[2] = sub;

    for(unsigned int i = 0; i < KREO_SWARM_75_REPORT_SIZE - 1; ++i)
    {
        sum += pkt[i];
    }

    pkt[KREO_SWARM_75_REPORT_SIZE - 1] = (unsigned char)(sum & 0xFF);
}

static void BuildChunkReport(unsigned char cmd,
                             unsigned char total,
                             unsigned char idx,
                             const unsigned char* chunk_data,
                             unsigned char dlen,
                             unsigned char* pkt)
{
    unsigned int sum = 0;

    std::memset(pkt, 0, KREO_SWARM_75_REPORT_SIZE);
    pkt[0] = KREO_SWARM_75_REPORT_ID;
    pkt[1] = cmd;
    pkt[2] = total;
    pkt[3] = idx;
    pkt[4] = dlen;
    std::memcpy(&pkt[5], chunk_data, dlen);

    for(unsigned int i = 0; i < KREO_SWARM_75_REPORT_SIZE - 1; ++i)
    {
        sum += pkt[i];
    }

    pkt[KREO_SWARM_75_REPORT_SIZE - 1] = (unsigned char)(sum & 0xFF);
}

static bool IsValidCfg04(const unsigned char* data, unsigned int len)
{
    return(data != NULL && len >= KREO_SWARM_75_CFG_SIZE &&
           data[0] == 0x00 && data[1] == 0x03 && data[2] == 0x03 &&
           data[126] == 0x5A && data[127] == 0xA5);
}

static void SanitizeCfg04(unsigned char* cfg)
{
    /*---------------------------------------------------------*\
    | Keep header bytes 0..2 enabled and byte 3 unlocked so     |
    | firmware does not freeze keyboard matrix scanning         |
    \*---------------------------------------------------------*/
    cfg[0]   = 0x00;
    cfg[1]   = 0x03;
    cfg[2]   = 0x03;
    cfg[3]   = 0x00;
    cfg[126] = 0x5A;
    cfg[127] = 0xA5;
}

KreoSwarm75Controller::KreoSwarm75Controller(hid_device* dev_handle, const char* path, std::string dev_name)
{
    dev             = dev_handle;
    location        = path ? path : "";
    name            = dev_name;
    has_last_push   = false;
    cfg_synced      = false;
    stop_requested.store(false);

    std::memset(last_cfg_04, 0, sizeof(last_cfg_04));
    std::memset(last_colors_09, 0, sizeof(last_colors_09));

    InitDefaults();
    SyncInitialState();
}

KreoSwarm75Controller::~KreoSwarm75Controller()
{
    RequestStop();
    std::lock_guard<std::mutex> lock(io_mutex);

    if(dev != NULL)
    {
        hid_close(dev);
        dev = NULL;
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
    wchar_t serial_string[128] = { 0 };

    if(dev != NULL && hid_get_serial_number_string(dev, serial_string, 128) == 0)
    {
        std::string serial_str = StringUtils::wstring_to_string(serial_string);
        if(!serial_str.empty())
        {
            return(serial_str);
        }
    }

    return("3554:FA09");
}

void KreoSwarm75Controller::InitDefaults()
{
    std::memcpy(cfg_04, base_cfg_04, KREO_SWARM_75_CFG_SIZE);
    std::memset(colors_09, 0, KREO_SWARM_75_COLORS_SIZE);

    for(unsigned int i = 0; i < 160; ++i)
    {
        unsigned int pal_idx = i % 7;
        colors_09[i * 3 + 0] = base_palette_7[pal_idx][0];
        colors_09[i * 3 + 1] = base_palette_7[pal_idx][1];
        colors_09[i * 3 + 2] = base_palette_7[pal_idx][2];
    }

    colors_09[506] = 0x5A;
    colors_09[507] = 0xA5;
}

bool KreoSwarm75Controller::WriteReport(const unsigned char* data, unsigned int len)
{
    if(dev == NULL)
    {
        return(false);
    }

    return(hid_write(dev, data, len) >= 0);
}

bool KreoSwarm75Controller::ReadReport(unsigned char* out_buf, int timeout_ms)
{
    if(dev == NULL)
    {
        return(false);
    }

    int bytes_read = hid_read_timeout(dev, out_buf, KREO_SWARM_75_REPORT_SIZE, timeout_ms);
    return(bytes_read >= 5);
}

void KreoSwarm75Controller::Drain(int idle_ms)
{
    unsigned char tmp[KREO_SWARM_75_REPORT_SIZE];

    while(!stop_requested.load() && ReadReport(tmp, idle_ms))
    {
    }
}

void KreoSwarm75Controller::WakePing()
{
    unsigned char ping[KREO_SWARM_75_REPORT_SIZE];
    unsigned char resp[KREO_SWARM_75_REPORT_SIZE];

    MakeCommandReport(KREO_SWARM_75_CMD_PING, 0x01, ping);

    for(int i = 0; i < 3 && !stop_requested.load(); ++i)
    {
        WriteReport(ping, KREO_SWARM_75_REPORT_SIZE);
        if(ReadReport(resp, 120))
        {
            Drain(15);
            return;
        }
    }
}

bool KreoSwarm75Controller::ReadBulk(unsigned char cmd, std::vector<unsigned char>& out, int attempts)
{
    unsigned char query[KREO_SWARM_75_REPORT_SIZE];
    unsigned char pkt[KREO_SWARM_75_REPORT_SIZE];

    MakeCommandReport(cmd, 0x01, query);

    for(int a = 0; a < attempts && !stop_requested.load(); ++a)
    {
        Drain(15);

        if(!WriteReport(query, KREO_SWARM_75_REPORT_SIZE))
        {
            continue;
        }

        if(!ReadReport(pkt, 300))
        {
            continue;
        }

        unsigned char chunks[KREO_SWARM_75_MAX_CHUNKS][KREO_SWARM_75_CHUNK_SIZE];
        unsigned char chunk_lens[KREO_SWARM_75_MAX_CHUNKS];
        bool          chunk_seen[KREO_SWARM_75_MAX_CHUNKS];
        int           total_expected = -1;
        int           unique_seen    = 0;

        std::memset(chunks, 0, sizeof(chunks));
        std::memset(chunk_lens, 0, sizeof(chunk_lens));
        std::memset(chunk_seen, 0, sizeof(chunk_seen));

        if(pkt[0] == KREO_SWARM_75_REPORT_ID && pkt[1] == cmd)
        {
            total_expected = pkt[2];
            unsigned char idx = pkt[3];
            unsigned char dlen = (pkt[4] <= KREO_SWARM_75_CHUNK_SIZE) ? pkt[4] : KREO_SWARM_75_CHUNK_SIZE;
            if(idx < KREO_SWARM_75_MAX_CHUNKS)
            {
                std::memcpy(chunks[idx], &pkt[5], dlen);
                chunk_lens[idx] = dlen;
                chunk_seen[idx] = true;
                unique_seen++;
            }
        }

        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        while(!stop_requested.load() &&
              (total_expected < 0 || unique_seen < total_expected) &&
              (std::chrono::steady_clock::now() - start) < std::chrono::milliseconds(1000))
        {
            if(!ReadReport(pkt, 150))
            {
                break;
            }

            if(pkt[0] == KREO_SWARM_75_REPORT_ID && pkt[1] == cmd)
            {
                total_expected = pkt[2];
                unsigned char idx = pkt[3];
                unsigned char dlen = (pkt[4] <= KREO_SWARM_75_CHUNK_SIZE) ? pkt[4] : KREO_SWARM_75_CHUNK_SIZE;
                if(idx < KREO_SWARM_75_MAX_CHUNKS)
                {
                    if(!chunk_seen[idx])
                    {
                        unique_seen++;
                    }
                    std::memcpy(chunks[idx], &pkt[5], dlen);
                    chunk_lens[idx] = dlen;
                    chunk_seen[idx] = true;
                }
            }
        }

        if(total_expected > 0 && total_expected <= KREO_SWARM_75_MAX_CHUNKS && unique_seen >= total_expected)
        {
            out.clear();
            for(int i = 0; i < total_expected; ++i)
            {
                if(chunk_seen[i])
                {
                    for(unsigned int b = 0; b < chunk_lens[i]; ++b)
                    {
                        out.push_back(chunks[i][b]);
                    }
                }
            }
            return(true);
        }
    }

    return(false);
}

bool KreoSwarm75Controller::WriteBulkAck(unsigned char cmd, const unsigned char* data, unsigned int len, int ack_timeout_ms)
{
    unsigned int total = (len + KREO_SWARM_75_CHUNK_SIZE - 1) / KREO_SWARM_75_CHUNK_SIZE;
    unsigned char pkt[KREO_SWARM_75_REPORT_SIZE];
    unsigned char resp[KREO_SWARM_75_REPORT_SIZE];

    Drain(20);

    for(unsigned int idx = 0; idx < total; ++idx)
    {
        if(stop_requested.load())
        {
            return(false);
        }

        unsigned int  offset = idx * KREO_SWARM_75_CHUNK_SIZE;
        unsigned int  rem    = len - offset;
        unsigned char dlen   = (rem < KREO_SWARM_75_CHUNK_SIZE) ? (unsigned char)rem : (unsigned char)KREO_SWARM_75_CHUNK_SIZE;

        BuildChunkReport(cmd, (unsigned char)(total & 0xFF), (unsigned char)(idx & 0xFF), data + offset, dlen, pkt);

        bool acked = false;
        for(int attempt = 0; attempt < 2 && !acked && !stop_requested.load(); ++attempt)
        {
            if(!WriteReport(pkt, KREO_SWARM_75_REPORT_SIZE))
            {
                return(false);
            }

            std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
            while(!stop_requested.load() &&
                  (std::chrono::steady_clock::now() - start) < std::chrono::milliseconds(ack_timeout_ms))
            {
                if(ReadReport(resp, 50))
                {
                    if(resp[0] == KREO_SWARM_75_REPORT_ID && resp[1] == pkt[1] && resp[3] == pkt[3])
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

bool KreoSwarm75Controller::WriteBulkWithWake(unsigned char cmd, const unsigned char* data, unsigned int len, const char* label)
{
    if(WriteBulkAck(cmd, data, len, 220))
    {
        return(true);
    }
    if(stop_requested.load())
    {
        return(false);
    }

    WakePing();

    if(WriteBulkAck(cmd, data, len, 220))
    {
        return(true);
    }

    LOG_WARNING("[KreoSwarm75] Write %s missed ACK (keyboard asleep?).", label);
    return(false);
}

void KreoSwarm75Controller::SyncInitialState()
{
    std::lock_guard<std::mutex> lock(io_mutex);
    if(dev == NULL)
    {
        return;
    }

    WakePing();

    std::vector<unsigned char> live_cfg;
    if(ReadBulk(KREO_SWARM_75_CMD_READ_CFG, live_cfg, 3) && IsValidCfg04(live_cfg.data(), (unsigned int)live_cfg.size()))
    {
        std::memcpy(cfg_04, live_cfg.data(), KREO_SWARM_75_CFG_SIZE);
        SanitizeCfg04(cfg_04);
        cfg_synced = true;
        LOG_INFO("[KreoSwarm75] Synced 0x44 config: mode=%u cfg[3]=0x%02x", cfg_04[10], cfg_04[3]);

        std::vector<unsigned char> live_colors;
        if(ReadBulk(KREO_SWARM_75_CMD_READ_COLORS, live_colors, 1) && !live_colors.empty())
        {
            unsigned int copy_n = (live_colors.size() < 480) ? (unsigned int)live_colors.size() : 480;
            std::memcpy(colors_09, live_colors.data(), copy_n);
            LOG_INFO("[KreoSwarm75] Synced 0x49 color table (%u bytes).", copy_n);
        }
    }
    else if(!live_cfg.empty())
    {
        LOG_WARNING("[KreoSwarm75] Ignoring invalid 0x44 readback (%u bytes); using clean defaults.", (unsigned int)live_cfg.size());
    }
    else
    {
        LOG_WARNING("[KreoSwarm75] Initial 0x44 read timed out (keyboard asleep?); using defaults.");
    }
}

unsigned char KreoSwarm75Controller::GetActiveModeValue() const
{
    return(cfg_04[10] > 0 ? cfg_04[10] : 1);
}

unsigned int KreoSwarm75Controller::GetModeBrightnessValue(unsigned char mode_val) const
{
    int idx = (mode_val > 0) ? (int)(mode_val - 1) : 0;
    unsigned int pair_off = 0x3A + 2 * (unsigned int)idx;
    if(pair_off < KREO_SWARM_75_CFG_SIZE)
    {
        unsigned int val = cfg_04[pair_off];
        return(val <= 4 ? val : 4);
    }
    return(4);
}

unsigned int KreoSwarm75Controller::GetModeSpeedValue(unsigned char mode_val) const
{
    int idx = (mode_val > 0) ? (int)(mode_val - 1) : 0;
    unsigned int pair_off = 0x3A + 2 * (unsigned int)idx;
    if(pair_off + 1 < KREO_SWARM_75_CFG_SIZE)
    {
        unsigned int val = (cfg_04[pair_off + 1] >> 4) & 0x0F;
        return(val <= 4 ? val : 4);
    }
    return(3);
}

RGBColor KreoSwarm75Controller::GetModeInitialColor(unsigned char mode_val) const
{
    int idx = (mode_val > 0) ? (int)(mode_val - 1) : 0;
    unsigned int off = (unsigned int)idx * 7 * 3;
    if(off + 3 <= 480)
    {
        return(ToRGBColor(colors_09[off + 0], colors_09[off + 1], colors_09[off + 2]));
    }
    return(ToRGBColor(colors_09[0], colors_09[1], colors_09[2]));
}

void KreoSwarm75Controller::SendLighting(unsigned char mode_val,
                                         unsigned char brightness,
                                         unsigned char speed,
                                         unsigned char slot,
                                         bool has_color,
                                         unsigned char r,
                                         unsigned char g,
                                         unsigned char b)
{
    if(stop_requested.load())
    {
        return;
    }

    std::lock_guard<std::mutex> lock(io_mutex);
    if(stop_requested.load() || dev == NULL)
    {
        return;
    }

    if(!cfg_synced)
    {
        cfg_synced = true;
        std::vector<unsigned char> live_cfg;
        if(ReadBulk(KREO_SWARM_75_CMD_READ_CFG, live_cfg, 1) && IsValidCfg04(live_cfg.data(), (unsigned int)live_cfg.size()))
        {
            std::memcpy(cfg_04, live_cfg.data(), KREO_SWARM_75_CFG_SIZE);
        }
    }

    SanitizeCfg04(cfg_04);
    cfg_04[10] = mode_val;

    int idx = (mode_val > 0) ? (int)(mode_val - 1) : 0;
    unsigned int pair_off = 0x3A + 2 * (unsigned int)idx;
    if(pair_off + 1 < KREO_SWARM_75_CFG_SIZE)
    {
        cfg_04[pair_off]     = (unsigned char)(brightness & 0x0F);
        cfg_04[pair_off + 1] = (unsigned char)(((speed & 0x0F) << 4) | (slot & 0x0F));
    }

    if(has_color)
    {
        unsigned int off = (unsigned int)idx * 7 * 3;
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

    std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    bool cfg_same    = (std::memcmp(cfg_04, last_cfg_04, KREO_SWARM_75_CFG_SIZE) == 0);
    bool colors_same = (std::memcmp(colors_09, last_colors_09, KREO_SWARM_75_COLORS_SIZE) == 0);

    if(has_last_push && cfg_same && colors_same &&
       (now - last_push_time) < std::chrono::milliseconds(1500))
    {
        return;
    }

    bool write_colors = !has_last_push || (has_color && !colors_same);

    LOG_INFO("[KreoSwarm75] SendLighting mode=%u bright=%u speed=%u rgb=#%02x%02x%02x%s",
             mode_val, brightness, speed, r, g, b, write_colors ? "" : " (cfg-only)");

    /*---------------------------------------------------------*\
    | Write 0x09 color LUT before 0x04 config so 0x04 commits   |
    | the updated color table immediately                       |
    \*---------------------------------------------------------*/
    if(write_colors)
    {
        if(!WriteBulkWithWake(KREO_SWARM_75_CMD_WRITE_COLORS, colors_09, KREO_SWARM_75_COLORS_SIZE, "0x09"))
        {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        Drain(25);
    }

    if(!WriteBulkWithWake(KREO_SWARM_75_CMD_WRITE_CFG, cfg_04, KREO_SWARM_75_CFG_SIZE, "0x04"))
    {
        return;
    }

    std::memcpy(last_cfg_04, cfg_04, KREO_SWARM_75_CFG_SIZE);
    std::memcpy(last_colors_09, colors_09, KREO_SWARM_75_COLORS_SIZE);
    last_push_time = std::chrono::steady_clock::now();
    has_last_push  = true;
}
