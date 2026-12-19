/*
 * CNetMdApi.cpp
 *
 * This file is part of netmd++, a library for accessing NetMD devices.
 *
 * It makes use of knowledge / code collected by Marc Britten and
 * Alexander Sulfrian for the Linux Minidisc project.
 *
 * Asivery helped to make this possible!
 * Sir68k discovered the Sony FW exploit!
 *
 * Copyright (C) 2023 Jo2003 (olenka.joerg@gmail.com)
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 */

#include "log.h"
#include "CNetMdApi.h"
#include <cstring>
#include <sys/types.h>
#include <unistd.h>
#include <thread>
#include <chrono>

/// log configuration
structlog LOGCFG = {true, true, DEBUG, &std::cout, {}};
thread_local std::ostream* LOG_TLS_OUT = nullptr;

namespace netmd {

//--------------------------------------------------------------------------
//! @brief      Constructs a new instance.
//--------------------------------------------------------------------------
CNetMdApi::CNetMdApi()
    : mpDiscHeader(nullptr), mpNetMd(nullptr), 
      mpSecure(nullptr), mHotplugCallback(nullptr)
{
    mpDiscHeader = new CMDiscHeader;
    mpNetMd      = new CNetMdDev;

    if (mpNetMd != nullptr)
    {
        mpSecure = new CNetMdSecure(*mpNetMd);
        mpNetMd->registerDeviceCallback(std::bind(&CNetMdApi::hotplugEvent, this, std::placeholders::_1));
    }
}

//--------------------------------------------------------------------------
//! @brief      Destroys the object.
//--------------------------------------------------------------------------
CNetMdApi::~CNetMdApi()
{
    if (mpSecure != nullptr)
    {
        delete mpSecure;
        mpSecure = nullptr;
    }

    if (mpNetMd != nullptr)
    {
        delete mpNetMd;
        mpNetMd = nullptr;
    }

    if (mpDiscHeader != nullptr)
    {
        delete mpDiscHeader;
        mpDiscHeader = nullptr;
    }
}

//--------------------------------------------------------------------------
//! @brief      Sets the log level.
//!
//! @param[in]  severity  The severity
//--------------------------------------------------------------------------
void CNetMdApi::setLogLevel(int severity)
{
    std::unique_lock<std::mutex> lck(LOGCFG.mtxLog);
    LOGCFG.level = severity;
}

//--------------------------------------------------------------------------
//! @brief      Sets the log stream.
//!
//! @param      os    The stream instance to log to
//--------------------------------------------------------------------------
void CNetMdApi::setLogStream(std::ostream& os)
{
    std::unique_lock<std::mutex> lck(LOGCFG.mtxLog);
    LOGCFG.sout = &os;
}

//--------------------------------------------------------------------------
//! @brief      Sets the log stream for the calling thread only.
//!
//! @param      os    stream, nullptr -> back to the common log stream
//--------------------------------------------------------------------------
void CNetMdApi::setThreadLogStream(std::ostream* os)
{
    LOG_TLS_OUT = os;
}

bool CNetMdApi::deviceInUse(const std::string& id)
{
    return CNetMdDev::deviceInUse(id);
}

//--------------------------------------------------------------------------
//! @brief      init libusb hotplug (native or emulation)
//
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::initHotPlug()
{
    int ret;
    if ((ret = mpNetMd->initHotPlug()) == NETMDERR_NO_ERROR)
    {
        return initDiscHeader();
    }
    return ret;
}

//--------------------------------------------------------------------------
//! @brief      Initializes the device.
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::initDevice()
{
    int ret;
    if ((ret = mpNetMd->initDevice()) == NETMDERR_NO_ERROR)
    {
        return initDiscHeader();
    }
    return ret;
}

//--------------------------------------------------------------------------
//! @brief      Gets the device name.
//!
//! @return     The device name.
//--------------------------------------------------------------------------
std::string CNetMdApi::getDeviceName() const
{
    return mpNetMd->getDeviceName();
}

//--------------------------------------------------------------------------
//! @brief      list all connected and supported NetMD devices
//--------------------------------------------------------------------------
NetMdDevices CNetMdApi::listDevices()
{
    return mpNetMd->listDevices();
}

//--------------------------------------------------------------------------
//! @brief      select the device to be used by initDevice()
//--------------------------------------------------------------------------
void CNetMdApi::selectDevice(const std::string& devId)
{
    mpNetMd->selectDevice(devId);
}

//--------------------------------------------------------------------------
//! @brief      get the id of the selected device
//--------------------------------------------------------------------------
std::string CNetMdApi::selectedDevice() const
{
    return mpNetMd->selectedDevice();
}

//--------------------------------------------------------------------------
//! @brief      get the id of the device currently in use
//--------------------------------------------------------------------------
std::string CNetMdApi::getDeviceId() const
{
    return mpNetMd->getDeviceId();
}

//--------------------------------------------------------------------------
//! @brief      release / close the device currently in use
//--------------------------------------------------------------------------
int CNetMdApi::closeDevice()
{
    return mpNetMd->closeDevice();
}

//--------------------------------------------------------------------------
//! @brief      check if a device is open
//--------------------------------------------------------------------------
bool CNetMdApi::deviceConnected() const
{
    return mpNetMd->deviceConnected();
}

//--------------------------------------------------------------------------
//! @brief      send 'stop' to the device (same as libnetmd / netmd-js stop)
//--------------------------------------------------------------------------
int CNetMdApi::stop()
{
    mFLOW(INFO);
    unsigned char req[] = {0x00, 0x18, 0xc5, 0xff, 0x00, 0x00, 0x00, 0x00};
    int ret = mpNetMd->exchange(req, sizeof(req));
    return (ret < 0) ? ret : NETMDERR_NO_ERROR;
}

//--------------------------------------------------------------------------
//! @brief      ask the device if it supports disc eject
//--------------------------------------------------------------------------
bool CNetMdApi::canEjectDisc()
{
    mFLOW(INFO);
    // status byte 0x02 = specific inquiry: "would you accept this command?"
    unsigned char req[] = {0x02, 0x18, 0xc1, 0xff, 0x60, 0x00};
    NetMDResp resp;
    mpNetMd->exchange(req, sizeof(req), &resp);
    bool ok = (resp != nullptr) && ((resp[0] == 0x0c) || (resp[0] == 0x09)); // implemented / accepted
    mLOG(INFO) << "Disc eject supported: " << (ok ? "yes" : "no");
    return ok;
}

//--------------------------------------------------------------------------
//! @brief      eject the disc (device writes TOC first)
//--------------------------------------------------------------------------
int CNetMdApi::ejectDisc()
{
    mFLOW(INFO);
    unsigned char req[] = {0x00, 0x18, 0xc1, 0xff, 0x60, 0x00};
    int ret = mpNetMd->exchange(req, sizeof(req));
    return (ret < 0) ? ret : NETMDERR_NO_ERROR;
}

namespace
{
    uint8_t toBcd(uint8_t v)   { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }
    uint8_t fromBcd(uint8_t v) { return static_cast<uint8_t>((v >> 4) * 10 + (v & 0x0f)); }
}

// play / pause: 18 c3 ff <action> 00 00 00
int CNetMdApi::play()
{
    mFLOW(INFO);
    unsigned char req[] = {0x00, 0x18, 0xc3, 0xff, 0x75, 0x00, 0x00, 0x00};
    int ret = mpNetMd->exchange(req, sizeof(req));
    return (ret < 0) ? ret : NETMDERR_NO_ERROR;
}

int CNetMdApi::pause()
{
    mFLOW(INFO);
    unsigned char req[] = {0x00, 0x18, 0xc3, 0xff, 0x7d, 0x00, 0x00, 0x00};
    int ret = mpNetMd->exchange(req, sizeof(req));
    return (ret < 0) ? ret : NETMDERR_NO_ERROR;
}

int CNetMdApi::gotoTrack(uint16_t track)
{
    mFLOW(INFO);
    unsigned char req[] = {0x00, 0x18, 0x50, 0xff, 0x01, 0x00, 0x00, 0x00, 0x00,
                           static_cast<unsigned char>(track >> 8), static_cast<unsigned char>(track & 0xff)};
    int ret = mpNetMd->exchange(req, sizeof(req));
    return (ret < 0) ? ret : NETMDERR_NO_ERROR;
}

int CNetMdApi::gotoTime(uint16_t track, uint8_t hour, uint8_t minute, uint8_t second, uint8_t frame)
{
    mFLOW(INFO);
    unsigned char req[] = {0x00, 0x18, 0x50, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00,
                           static_cast<unsigned char>(track >> 8), static_cast<unsigned char>(track & 0xff),
                           toBcd(hour), toBcd(minute), toBcd(second), toBcd(frame)};
    int ret = mpNetMd->exchange(req, sizeof(req));
    return (ret < 0) ? ret : NETMDERR_NO_ERROR;
}

int CNetMdApi::getPosition(uint16_t& track, uint8_t& hour, uint8_t& minute, uint8_t& second, uint8_t& frame)
{
    mFLOW(DEBUG);
    unsigned char req[] = {0x00, 0x18, 0x09, 0x80, 0x01, 0x04, 0x30, 0x88, 0x02, 0x00, 0x30,
                           0x88, 0x05, 0x00, 0x30, 0x00, 0x03, 0x00, 0x30, 0x00, 0x02,
                           0x00, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00};
    NetMDResp resp;
    mpNetMd->changeDscrtState(CNetMdDev::Descriptor::operatingStatusBlock, CNetMdDev::DscrtAction::openread);
    int ret = mpNetMd->exchange(req, sizeof(req), &resp);
    mpNetMd->changeDscrtState(CNetMdDev::Descriptor::operatingStatusBlock, CNetMdDev::DscrtAction::close);

    // reply ends with: <track:16> <h> <m> <s> <frame> (BCD)
    if ((ret >= 6) && (resp != nullptr))
    {
        const uint8_t* e = resp.get() + ret;
        track  = static_cast<uint16_t>((e[-6] << 8) | e[-5]);
        hour   = fromBcd(e[-4]);
        minute = fromBcd(e[-3]);
        second = fromBcd(e[-2]);
        frame  = fromBcd(e[-1]);
        return NETMDERR_NO_ERROR;
    }
    return (ret < 0) ? ret : NETMDERR_CMD_FAILED;
}


//--------------------------------------------------------------------------
//! @brief      get the operating status (see header)
//--------------------------------------------------------------------------
int CNetMdApi::getOperatingStatus(uint16_t& opStatus, bool& discPresent)
{
    mFLOW(DEBUG);
    // 1809 8001 0230 8800 0030 8804 00 ff00 00000000
    unsigned char reqStat[] = {0x00, 0x18, 0x09, 0x80, 0x01, 0x02, 0x30, 0x88, 0x00, 0x00, 0x30,
                               0x88, 0x04, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00};
    // 1809 8001 0330 8802 0030 8805 0030 8806 00 ff00 00000000 (playback status 2)
    unsigned char reqPlay[] = {0x00, 0x18, 0x09, 0x80, 0x01, 0x03, 0x30, 0x88, 0x02, 0x00, 0x30,
                               0x88, 0x05, 0x00, 0x30, 0x88, 0x06, 0x00, 0xff, 0x00, 0x00, 0x00,
                               0x00, 0x00};
    NetMDResp respStat, respPlay;

    mpNetMd->changeDscrtState(CNetMdDev::Descriptor::operatingStatusBlock, CNetMdDev::DscrtAction::openread);
    int retStat = mpNetMd->exchange(reqStat, sizeof(reqStat), &respStat);
    int retPlay = mpNetMd->exchange(reqPlay, sizeof(reqPlay), &respPlay);
    mpNetMd->changeDscrtState(CNetMdDev::Descriptor::operatingStatusBlock, CNetMdDev::DscrtAction::close);

    {
        std::ostringstream os;
        os << "status reply (" << retStat << "):";
        for (int i = 0; (respStat != nullptr) && (i < retStat); i++) os << " " << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(respStat[i]);
        os << " / playback reply (" << std::dec << retPlay << "):";
        for (int i = 0; (respPlay != nullptr) && (i < retPlay); i++) os << " " << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(respPlay[i]);
        mLOG(DEBUG) << os.str();
    }
    // replies: <status> <header> <data length:16> <data...>, header 19 / 23 bytes
    // e.g. MZ-NE810, ready, disc in:
    //   status:   09 1809 8001 0230 8800 0030 8804 00 1000 00090000 | 0007 | 88 04 00 03 40 ff 40
    //   playback: 09 1809 8001 0330 8802 0030 8805 0030 8806 00 1000 00080000 | 0006 | 88 06 00 02 c5 ff
    auto data = [](const NetMDResp& r, int len, int lenPos, int need) -> const uint8_t* {
        if ((r == nullptr) || (len < (lenPos + 2))) return nullptr;
        const int dLen = (r[lenPos] << 8) | r[lenPos + 1];
        return ((dLen >= need) && (len >= (lenPos + 2 + need))) ? (r.get() + lenPos + 2) : nullptr;
    };

    const uint8_t* st = data(respStat, retStat, 20, 5);
    const uint8_t* pb = data(respPlay, retPlay, 24, 6);
    if ((st == nullptr) || (pb == nullptr))
    {
        if (retStat < 0) return retStat;
        if (retPlay < 0) return retPlay;
        return NETMDERR_CMD_FAILED;
    }

    // status data[4]: 0x40 disc present, 0x80 no disc
    discPresent = st[4] != 0x80;
    // playback status data[4..5]: operating status
    opStatus    = static_cast<uint16_t>((pb[4] << 8) | pb[5]);
    return NETMDERR_NO_ERROR;
}

//--------------------------------------------------------------------------
//! @brief      cache table of contents
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::cacheTOC()
{
    mFLOW(DEBUG);
    unsigned char request[] = {0x00, 0x18, 0x08, 0x10, 0x18, 0x02, 0x03, 0x00};
    int ret = mpNetMd->exchange(request, sizeof(request));

    if (ret > 0) ret = NETMDERR_NO_ERROR;

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      sync table of contents
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::syncTOC()
{
    mFLOW(DEBUG);
    unsigned char request[] = {0x00, 0x18, 0x08, 0x10, 0x18, 0x02, 0x00, 0x00};
    int ret = mpNetMd->exchange(request, sizeof(request));

    if (ret > 0) ret = NETMDERR_NO_ERROR;

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      request track count
//!
//! @return     < 0 -> NetMdErr; else -> track count
//--------------------------------------------------------------------------
int CNetMdApi::trackCount()
{
    unsigned char req[] = {0x00, 0x18, 0x06, 0x02, 0x10, 0x10,
                           0x01, 0x30, 0x00, 0x10, 0x00, 0xff,
                           0x00, 0x00, 0x00, 0x00, 0x00};

    NetMDResp response;

    int ret = mpNetMd->exchange(req, sizeof(req), &response);

    if ((ret > 0) && (response != nullptr))
    {
        // last byte contains the track count
        ret = response[ret - 1];
    }
    else
    {
        ret = NETMDERR_CMD_FAILED;
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      request disc flags
//!
//! @return     < 0 -> NetMdErr; else -> flags
//--------------------------------------------------------------------------
int CNetMdApi::discFlags()
{
    unsigned char req[] = {0x00, 0x18, 0x06, 0x01, 0x10, 0x10,
                           0x00, 0xff, 0x00, 0x00, 0x01, 0x00,
                           0x0b};

    NetMDResp response;

    int ret = mpNetMd->exchange(req, sizeof(req), &response);

    if ((ret > 0) && (response != nullptr))
    {
        // last byte contains the flags
        ret = response[ret - 1];
    }
    else
    {
        ret = NETMDERR_CMD_FAILED;
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      erase MD
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::eraseDisc()
{
    unsigned char request[] = {0x00, 0x18, 0x40, 0xff, 0x00, 0x00};
    int ret = mpNetMd->exchange(request, sizeof(request));

    if (ret > 0)
    {
        return initDiscHeader();
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      get track time
//!
//! @param[in]  trackNo    The track no
//! @param      trackTime  The track time
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::trackTime(int trackNo, TrackTime& trackTime)
{
    unsigned char hs[] = {0x00, 0x18, 0x08, 0x10, 0x10, 0x01, 0x01, 0x00};

    NetMDResp query, response;

    if ((formatQuery("00 1806 02 20 10 01 %>w 30 00 01 00 ff 00 00 00 00 00",
                    {{mWORD(trackNo)}}, query) == 19) && (query != nullptr))
    {
        mpNetMd->exchange(hs, sizeof(hs));
        if ((mpNetMd->exchange(query.get(), 19, &response) >= 31) && (response != nullptr))
        {
            // response[27] holds the hours (tracks longer than 59:59 exist, e.g. one long LP4 recording)
            trackTime.mMinutes   = (bcd_to_proper(&response[27], 1) & 0xff) * 60
                                 + (bcd_to_proper(&response[28], 1) & 0xff);
            trackTime.mSeconds   = bcd_to_proper(&response[29], 1) & 0xff;
            trackTime.mTenthSecs = bcd_to_proper(&response[30], 1) & 0xff;

            mLOG(DEBUG) << "Track " << (trackNo + 1) << " length: " << trackTime;
            return NETMDERR_NO_ERROR;
        }
    }

    mLOG(CRITICAL) << "Error receiving track times!";
    return NETMDERR_PARAM;
}

//--------------------------------------------------------------------------
//! @brief      get raw disc header
//!
//! @param[out] header  The buffer for disc header
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::rawDiscHeader(std::string& header)
{
    // the title area of the UTOC is much smaller, anything bigger is garbage
    static constexpr uint16_t MAX_DISC_HEADER_SZ = 8192;

    header.clear();

    int ret;
    uint16_t total = 1, remaining = 0, read = 0, chunkSz = 0;
    unsigned char hs1[] = {0x00, 0x18, 0x08, 0x10, 0x10, 0x01, 0x01, 0x00};

    NetMDResp request, response;
    const char* format = "00 1806 02 20 18 01 00 00 30 00 0a 00 ff 00 %>w %>w";

    mpNetMd->exchange(hs1, sizeof(hs1));

    while (read < total)
    {
        request  = nullptr;
        response = nullptr;

        if (formatQuery(format, {{remaining}, {read}}, request) == 19)
        {
            const int len = mpNetMd->exchange(request.get(), 19, &response);
            if ((len > 0) && (response != nullptr))
            {
                // check every reply: a recorder that is still reading the
                // disc (just inserted) may send short / odd answers
                if (remaining == 0)
                {
                    // first answer
                    if (len < 25)
                    {
                        mLOG(CRITICAL) << "Disc header reply too short: " << len;
                        return NETMDERR_PARAM;
                    }
                    total   = fromBigEndian(*reinterpret_cast<uint16_t*>(&response[23]));
                    chunkSz = fromBigEndian(*reinterpret_cast<uint16_t*>(&response[15])) - 6;

                    mLOG(DEBUG) << "Total size: " << total << ", chunk size: " << chunkSz;

                    if ((total > MAX_DISC_HEADER_SZ) || (chunkSz > total) || ((25 + chunkSz) > len))
                    {
                        mLOG(CRITICAL) << "Invalid disc header reply, total: " << total
                                       << ", chunk: " << chunkSz << ", length: " << len;
                        return NETMDERR_PARAM;
                    }

                    for(uint16_t i = 25; i < (25 + chunkSz); i++)
                    {
                        header.push_back(static_cast<char>(response[i]));
                    }
                }
                else
                {
                    if (len < 19)
                    {
                        mLOG(CRITICAL) << "Disc header reply too short: " << len;
                        return NETMDERR_PARAM;
                    }
                    chunkSz = fromBigEndian(*reinterpret_cast<uint16_t*>(&response[15]));

                    if ((chunkSz == 0) || (chunkSz > remaining) || ((19 + chunkSz) > len))
                    {
                        mLOG(CRITICAL) << "Invalid disc header chunk: " << chunkSz
                                       << ", remaining: " << remaining << ", length: " << len;
                        return NETMDERR_PARAM;
                    }

                    for(uint16_t i = 19; i < (19 + chunkSz); i++)
                    {
                        header.push_back(static_cast<char>(response[i]));
                    }
                }

                read += chunkSz;
                remaining = total - read;
            }
            else
            {
                mLOG(CRITICAL) << "Error in exchange()!";
                return NETMDERR_PARAM;
            }
        }
        else
        {
            mLOG(CRITICAL) << "Error formatting query!";
            return NETMDERR_PARAM;
        }
    }

    ret = NETMDERR_NO_ERROR;

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      Initializes the disc header.
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::initDiscHeader()
{
    std::string head;

    if (rawDiscHeader(head) == NETMDERR_NO_ERROR)
    {
        return mpDiscHeader->fromString(head);
    }

    return NETMDERR_CMD_FAILED;
}

//--------------------------------------------------------------------------
//! @brief      get disc title
//!
//! @param      title  The title
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::discTitle(std::string& title)
{
    title = mpDiscHeader->discTitle();
    return NETMDERR_NO_ERROR;
}

//--------------------------------------------------------------------------
//! @brief      Sets the disc title.
//!
//! @param[in]  title  The title
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::setDiscTitle(const std::string& title)
{
    if (mpDiscHeader->setDiscTitle(title) == 0)
    {
        return writeRawDiscHeader();
    }

    return NETMDERR_PARAM;
}

//--------------------------------------------------------------------------
//! @brief      Writes a disc header.
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::writeRawDiscHeader()
{
    const char* content;
    size_t contentSz = 0;
    std::string currHead;
    std::string tmpStr;

    int ret = rawDiscHeader(currHead);

    if (ret != NETMDERR_NO_ERROR)
    {
        return ret;
    }

    tmpStr    = mpDiscHeader->toString();
    contentSz = tmpStr.size();
    content   = tmpStr.c_str();

    size_t old_header_size = currHead.size();

    NetMDResp request;

    unsigned char hs[]  = {0x00, 0x18, 0x08, 0x10, 0x18, 0x01, 0x01, 0x00};
    unsigned char hs2[] = {0x00, 0x18, 0x08, 0x10, 0x18, 0x01, 0x00, 0x00};
    unsigned char hs3[] = {0x00, 0x18, 0x08, 0x10, 0x18, 0x01, 0x03, 0x00};

    const char* format = "00 1807 02 20 18 01 00 00 30 00 0a 00 50 00 %>w 00 00 %>w %*";
    NetMDByteVector ba;
    addArrayData(ba, reinterpret_cast<const uint8_t*>(content), contentSz);

    if (((ret = formatQuery(format, {{mWORD(contentSz)}, {mWORD(old_header_size)}, {ba}},
        request)) > 0) && (request != nullptr))
    {
        mpNetMd->exchange(hs , sizeof(hs) );
        mpNetMd->exchange(hs2, sizeof(hs2));
        mpNetMd->exchange(hs3, sizeof(hs3));

        if ((ret = mpNetMd->exchange(request.get(), ret)) > 0)
        {
            ret = NETMDERR_NO_ERROR;
        }

        mpNetMd->exchange(hs2, sizeof(hs2));
    }
    else
    {
        ret = NETMDERR_CMD_FAILED;
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      move a track (number)
//!
//! @param[in]  from  from position
//! @param[in]  to    to position
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::moveTrack(uint16_t from, uint16_t to)
{
    int ret = 0;
    unsigned char hs[] = {0x00, 0x18, 0x08, 0x10, 0x10, 0x01, 0x00, 0x00};

    const char* format = "00 1843 ff 00 00 20 10 01 %>w 20 10 01 %>w";

    NetMDResp query;

    if (((ret = formatQuery(format, {{from}, {to}}, query)) == 16) && (query != nullptr))
    {
        mpNetMd->exchange(hs, sizeof(hs));
        if ((ret = mpNetMd->exchange(query.get(), ret)) > 0)
        {
            ret = NETMDERR_NO_ERROR;
        }
    }
    else
    {
        ret = NETMDERR_PARAM;
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      Sets the group title.
//!
//! @param[in]  group  The group
//! @param[in]  title  The title
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::setGroupTitle(uint16_t group, const std::string& title)
{
    if (mpDiscHeader->renameGroup(group, title) == 0)
    {
        return writeRawDiscHeader();
    }

    return NETMDERR_PARAM;
}

//--------------------------------------------------------------------------
//! @brief      Creates a group.
//!
//! @param[in]  title  The title
//! @param[in]  first  The first track
//! @param[in]  last   The last track
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::createGroup(const std::string& title, int first, int last)
{
    if (mpDiscHeader->addGroup(title, first, last) >= 0)
    {
        return writeRawDiscHeader();
    }

    return NETMDERR_PARAM;
}

//--------------------------------------------------------------------------
//! @brief      Adds a track to group.
//!
//! @param[in]  track  The track
//! @param[in]  group  The group
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::addTrackToGroup(int track, int group)
{
    // this might fail
    mpDiscHeader->delTrackFromGroup(group, track);

    if (mpDiscHeader->addTrackToGroup(group, track) == 0)
    {
        return writeRawDiscHeader();
    }

    return NETMDERR_PARAM;
}

//--------------------------------------------------------------------------
//! @brief      remove track from group
//!
//! @param[in]  track  The track
//! @param[in]  group  The group
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::delTrackFromGroup(int track, int group)
{
    if (mpDiscHeader->delTrackFromGroup(group, track) == 0)
    {
        return writeRawDiscHeader();
    }

    return NETMDERR_PARAM;
}

//--------------------------------------------------------------------------
//! @brief      delete a group
//!
//! @param[in]  group  The group
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::deleteGroup(int group)
{
    if (mpDiscHeader->delGroup(group) == 0)
    {
        return writeRawDiscHeader();
    }

    return NETMDERR_PARAM;
}

//--------------------------------------------------------------------------
//! @brief      delete track
//!
//! @param[in]  track  The track number
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::deleteTrack(uint16_t track)
{
    int ret = 0;

    if (trackCount() > static_cast<int>(track))
    {
        const char* format = "00 1840 ff 01 00 20 10 01 %>w";
        NetMDResp query;
        if (((ret = formatQuery(format, {{track}}, query)) == 11) && (query != nullptr))
        {
            cacheTOC();
            if ((ret = mpNetMd->exchange(query.get(), ret)) > 0)
            {
                mpNetMd->waitForSync();
                ret = NETMDERR_NO_ERROR;
            }
            syncTOC();

            if (ret == NETMDERR_NO_ERROR)
            {
                initDiscHeader();
            }
        }
        else
        {
            ret = NETMDERR_PARAM;
        }
    }
    else
    {
        ret = NETMDERR_PARAM;
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      get track bitrate data
//!
//! @param[in]  track     The track number
//! @param[out] encoding  The encoding flag
//! @param[out] channel   The channel flag
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::trackBitRate(uint16_t track, AudioEncoding& encoding, uint8_t& channel)
{
    encoding = AudioEncoding::UNKNOWN;
    channel  = 0;

    int ret;
    const char* format = "00 1806 02 20 10 01 %>w 30 80 07 00 ff 00 00 00 00 00";
    NetMDResp query, response;

    if (((ret = formatQuery(format, {{track}}, query)) == 19) && (query != nullptr))
    {
        const int qLen = ret;
        ret = NETMDERR_PARAM;

        // the query reads the audio contents descriptor: open it for reading
        // like trackTime() does. Without it the CMT-M333NT/M373NT rejects the
        // query for the first track (nothing opened the descriptor yet)
        unsigned char hs[] = {0x00, 0x18, 0x08, 0x10, 0x10, 0x01, 0x01, 0x00};
        mpNetMd->exchange(hs, sizeof(hs));

        for (int attempt = 0; (attempt < 2) && (ret != NETMDERR_NO_ERROR); attempt++)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(attempt ? 100 : 5));
            response = nullptr;

            if ((mpNetMd->exchange(query.get(), qLen, &response) >= 29) && (response != nullptr))
            {
                encoding = static_cast<AudioEncoding>(response[27]);
                channel  = response[28];
                ret = NETMDERR_NO_ERROR;
            }
        }
    }
    else
    {
        ret = NETMDERR_PARAM;
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      get track flags
//!
//! @param[in]  track  The track number
//! @param[out] flags  The track flags
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::trackFlags(uint16_t track, TrackProtection& flags)
{
    flags = TrackProtection::UNKNOWN;
    int ret;

    NetMDResp query, response;
    const char* format = "00 1806 01 20 10 01 %>w ff 00 00 01 00 08";

    if (((ret = formatQuery(format, {{track}}, query)) == 15) && (query != nullptr))
    {
        if (((ret = mpNetMd->exchange(query.get(), ret, &response)) > 0) && (response != nullptr))
        {
            flags = static_cast<TrackProtection>(response[ret - 1]);
            ret = NETMDERR_NO_ERROR;
        }
        else
        {
            ret = NETMDERR_PARAM;
        }
    }
    else
    {
        ret = NETMDERR_PARAM;
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      get track title
//!
//! @param[in]  track  The track number
//! @param[out] title  The track title
//!
//! @return     NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::trackTitle(uint16_t track, std::string& title)
{
    title.clear();

    int ret;

    NetMDResp query, response;
    const char* format  = "00 1806 02 20 18 02 %>w 30 00 0a 00 ff 00 00 00 00 00";

    if (((ret = formatQuery(format, {{track}}, query)) == 19) && (query != nullptr))
    {
        if (((ret = mpNetMd->exchange(query.get(), ret, &response)) >= 25) && (response != nullptr))
        {
            for (int i = 25; i < ret; i++)
            {
                title.push_back(static_cast<char>(response[i]));
            }

            ret = NETMDERR_NO_ERROR;
        }
        else
        {
            ret = NETMDERR_PARAM;
        }
    }
    else
    {
        ret = NETMDERR_PARAM;
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief      is SP upload supported?
//!
//! @return     true if yes
//--------------------------------------------------------------------------
bool CNetMdApi::spUploadSupported()
{
    return mpSecure->spUploadSupported();
}

//--------------------------------------------------------------------------
//! @brief      Sets the track title.
//!
//! @param[in]  trackNo  The track no
//! @param[in]  title    The title
//!
//! @return     NetMdErr
//! @see        NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::setTrackTitle(uint16_t trackNo, const std::string& title)
{
    int ret;
    std::string currTitle;
    uint8_t oldSz = 0;

    if (trackTitle(trackNo, currTitle) == NETMDERR_NO_ERROR)
    {
        oldSz = currTitle.size();
    }

    NetMDByteVector ba;
    NetMDResp query;
    addArrayData(ba, reinterpret_cast<const uint8_t*>(title.c_str()), title.size());
    NetMDParams params = {
        {trackNo                },
        {mBYTE(title.size())    },
        {oldSz                  },
        {ba                     }
    };

    const char* format = "00 1807 02 20 18 02 %>w 30 00 0a 00 50 00 00 %b 00 00 00 %b %*";

    if (((ret = formatQuery(format, params, query)) > 0) && (query != nullptr))
    {
        cacheTOC();
        if (mpNetMd->exchange(query.get(), ret) > 0)
        {
            ret = NETMDERR_NO_ERROR;
        }
        else
        {
            ret = NETMDERR_PARAM;
            mLOG(CRITICAL) << "exchange() failed.";
        }
        syncTOC();
    }
    else
    {
        ret = NETMDERR_PARAM;
    }


    return ret;
}

//--------------------------------------------------------------------------
//! @brief      Sends an audio track
//!
//! @param[in]  filename  The filename
//! @param[in]  title     The title
//! @param[in]  otf       The disk format
//!
//! @return     NetMdErr
//! @see        NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::sendAudioFile(const std::string& filename, const std::string& title, DiskFormat otf)
{
    mFLOW(INFO);
    return mpSecure->sendAudioTrack(filename, title, otf);
}

//--------------------------------------------------------------------------
//! @brief      cancel a running sendAudioFile() (thread safe)
//--------------------------------------------------------------------------
void CNetMdApi::cancelTransfer(bool cancel)
{
    mpSecure->mCancel = cancel;
}

//--------------------------------------------------------------------------
//! @brief      is on the fly encoding supported by device
//!
//! @return     true if so
//--------------------------------------------------------------------------
bool CNetMdApi::otfEncodeSupported()
{
    return mpNetMd->mDevice.mKnownDev.mOtfEncode;
}

//--------------------------------------------------------------------------
//! @brief      get disc capacity
//!
//! @param      dcap  The buffer for disc capacity
//!
//! @return     NetMdErr
//! @see        NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::discCapacity(DiscCapacity& dcap)
{
    int ret;
    uint8_t hs[] = {0x00, 0x18, 0x08, 0x10, 0x10, 0x00, 0x01, 0x00};
    uint8_t request[] = {0x00, 0x18, 0x06, 0x02, 0x10, 0x10,
                         0x00, 0x30, 0x80, 0x03, 0x00, 0xff,
                         0x00, 0x00, 0x00, 0x00, 0x00};

    NetMDResp resp;
    mpNetMd->exchange(hs, sizeof(hs));

    if ((mpNetMd->exchange(request, sizeof(request), &resp) >= 46) && (resp != nullptr))
    {
        parse_time(resp.get() + 27, dcap.recorded);
        parse_time(resp.get() + 34, dcap.total);
        parse_time(resp.get() + 41, dcap.available);
        ret = NETMDERR_NO_ERROR;
    }
    else
    {
        ret = NETMDERR_CMD_FAILED;
    }
    return ret;
}

//--------------------------------------------------------------------------
//! @brief      get MD track groups
//!
//! @return     vector of group structures
//--------------------------------------------------------------------------
Groups CNetMdApi::groups()
{
    return mpDiscHeader->groups();
}

//--------------------------------------------------------------------------
//! @brief      Reads an utoc sector.
//!
//! @param[in]  s     sector number
//!
//! @return     TOC sector data. (error if empty)
//--------------------------------------------------------------------------
NetMDByteVector CNetMdApi::readUTOCSector(UTOCSector s)
{
    return mpSecure->readUTOCSector(s);
}

//--------------------------------------------------------------------------
//! @brief      Writes an utoc sector.
//!
//! @param[in]  s     sector names
//! @param[in]  data  The data to be written
//!
//! @return     NetMdErr
//! @see        NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::writeUTOCSector(UTOCSector s, const NetMDByteVector& data)
{
    return mpSecure->writeUTOCSector(s, data);
}

//--------------------------------------------------------------------------
//! @brief      finalize TOC through exploit
//!
//! @param[in]  reset      do reset if true (default: false)
//! @param[in]  resetWait  The optional reset wait time (20 seconds)
//!                        Only needed if reset is true
//!
//! @return     NetMdErr
//! @see        NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::finalizeTOC(bool reset, uint8_t resetWait)
{
    int ret = mpSecure->finalizeTOC(reset);

    if (reset && (ret == NETMDERR_NO_ERROR))
    {
        int wait = resetWait * 1'000 / 10;
        for(int i = 91; i < 100; i++)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(wait));
            mLOG(CAPTURE) << "Finalizing TOC: " << std::setw(2) << std::setfill('0') << i << "%";
        }
        if (!mpNetMd->mbHotPlug)
        {
            ret = initDevice();
        }
    }
    mLOG(CAPTURE) << "Finalizing TOC: 100%";
    return ret;
}

//------------------------------------------------------------------------------
//! @brief      is TOC manipulation supported
//!
//! @return     true if supported, false if not
//------------------------------------------------------------------------------
bool CNetMdApi::tocManipSupported()
{
    return mpSecure->pcm2MonoSupported();
}

//--------------------------------------------------------------------------
//! @brief      is PCM to mono supported?
//!
//! @return     true if supported, false if not
//--------------------------------------------------------------------------
bool CNetMdApi::pcm2MonoSupported()
{
    // same devices support PCM to mono
    return mpSecure->tocManipSupported();
}

//--------------------------------------------------------------------------
//! @brief      is native mono upload supported?
//!
//! @return     true if supported, false if not
//--------------------------------------------------------------------------
bool CNetMdApi::nativeMonoUploadSupported()
{
    return mpSecure->nativeMonoUploadSupported();
}

//--------------------------------------------------------------------------
//! @brief      is PCM speedup supportd
//!
//! @return     true if supported, false if not
//--------------------------------------------------------------------------
bool CNetMdApi::pcmSpeedupSupported()
{
    return mpSecure->pcmSpeedupSupported();
}

//--------------------------------------------------------------------------
//! @brief start homebrew 
//
//! @param features OR'd HomebrewFeatures
//
//! @return NetMdErr
//! @see NetMdErr
//--------------------------------------------------------------------------
int CNetMdApi::startHBSession(uint32_t features)
{
    mFLOW(INFO);
    int ret = NETMDERR_NO_ERROR;
    int e   = NETMDERR_NO_ERROR;

    if (features != NOTHING)
    {
        if ((features & USB_EXEC) && tocManipSupported())
        {
            mLOG(INFO) << "apply USB Exec patch ...";
            if ((e = mpSecure->applyUSBExecPatch()) != NETMDERR_NO_ERROR)
            {
                ret = e;
            }
        }

        if ((features & PCM_2_MONO) && pcm2MonoSupported())
        {
            mLOG(INFO) << "apply PCM to mono patch ...";
            if ((e = mpSecure->applyPCM2MonoPatch()) != NETMDERR_NO_ERROR)
            {
                ret = e;
            }
        }

        if ((features & PCM_SPEEDUP) && pcmSpeedupSupported())
        {
            mLOG(INFO) << "apply PCM speedup patch ...";
            if ((e = mpSecure->applyPCMSpeedupPatch()) != NETMDERR_NO_ERROR)
            {
                ret = e;
            }
        }

        if ((features & SP_UPLOAD) && spUploadSupported())
        {
            mLOG(INFO) << "apply SP upload patch ...";
            if ((e = mpSecure->applySPUploadPatch()) != NETMDERR_NO_ERROR)
            {
                ret = e;
            }
        }
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief  stop homebrew session
//
//! @param features OR'd HomebrewFeatures
//
//! @return NetMdErr
//! @see NetMdErr
//--------------------------------------------------------------------------
void CNetMdApi::endHBSession(uint32_t features)
{
    mFLOW(INFO);
    if (features & SP_UPLOAD)
    {
        mpSecure->undoSPUploadPatch();
    }    
    if (features & USB_EXEC)
    {
        mpSecure->undoUSBExecPatch();
    }

    if (features & PCM_2_MONO)
    {
        mpSecure->undoPCM2MonoPatch();
    }

    if (features & PCM_SPEEDUP)
    {
        mpSecure->undoPCMSpeedupPatch();
    }

    if (features & SP_UPLOAD)
    {
        mpSecure->undoSPUploadPatch();
    }
} 

//--------------------------------------------------------------------------
//! @brief      register device callback function
//
//! @param[in]  added  callback function to e called on device add / removal
//--------------------------------------------------------------------------           
void CNetMdApi::hotplugEvent(bool added)
{
    std::unique_lock<std::mutex> lck(mMutexHotplug);
    if (mHotplugCallback)
    {
        mHotplugCallback(added);
    }

    if (!added)
    {
        mLOG(INFO) << "Device removed";
        mpSecure->deviceRemoved();
    }
    else
    {
        mLOG(INFO) << "Device added";
    }
}

//--------------------------------------------------------------------------
//! @brief      register hotplug callback function
//
//! @param[in]  cb  callback function to e called on device add / removal
//--------------------------------------------------------------------------
void CNetMdApi::registerForHotplugEvents(EvtCallback cb)
{
    std::unique_lock<std::mutex> lck(mMutexHotplug);
    mHotplugCallback = cb;
}

//--------------------------------------------------------------------------
//! @brief      everything we can tell about the connected recorder / disc
//!
//! @return     human readable report (one "key: value" per line)
//--------------------------------------------------------------------------
std::string CNetMdApi::deviceReport()
{
    std::ostringstream o;
    auto yn = [](bool b) { return b ? "yes" : "no"; };
    auto tm = [](const NetMdTime& t) {
        std::ostringstream s;
        s << t.hour << ":" << std::setw(2) << std::setfill('0') << static_cast<int>(t.minute)
          << ":" << std::setw(2) << std::setfill('0') << static_cast<int>(t.second)
          << "." << std::setw(3) << std::setfill('0') << static_cast<int>(t.frame);
        return s.str();
    };

    if (!deviceConnected())
    {
        return "No NetMD device connected.\n";
    }

    const auto& d = mpNetMd->mDevice;

    o << "[Device]\n";
    o << "Model (known device list): " << (d.mKnownDev.mModel ? d.mKnownDev.mModel : "?") << "\n";
    o << "USB product name: " << d.mName << "\n";
    o << "USB id (bus-port path): " << d.mId << "\n";
    o << "USB vendor:product: " << std::hex << std::setw(4) << std::setfill('0') << d.mKnownDev.mVendorID
      << ":" << std::setw(4) << std::setfill('0') << d.mKnownDev.mDeviceID << std::dec << "\n";

    if (d.mDevPtr != nullptr)
    {
        libusb_device_descriptor desc;
        if (libusb_get_device_descriptor(d.mDevPtr, &desc) == 0)
        {
            o << "USB version (bcdUSB): " << std::hex << (desc.bcdUSB >> 8) << "." << std::setw(2)
              << std::setfill('0') << (desc.bcdUSB & 0xff) << std::dec << "\n";
            o << "Device release (bcdDevice): " << std::hex << (desc.bcdDevice >> 8) << "." << std::setw(2)
              << std::setfill('0') << (desc.bcdDevice & 0xff) << std::dec << "\n";
            o << "USB class / subclass / protocol: " << static_cast<int>(desc.bDeviceClass) << " / "
              << static_cast<int>(desc.bDeviceSubClass) << " / " << static_cast<int>(desc.bDeviceProtocol) << "\n";
            o << "Max packet size (EP0): " << static_cast<int>(desc.bMaxPacketSize0) << "\n";
            o << "Configurations: " << static_cast<int>(desc.bNumConfigurations) << "\n";

            if (d.mDevHdl != nullptr)
            {
                unsigned char buf[256];
                const struct { uint8_t idx; const char* name; } strs[] = {
                    {desc.iManufacturer, "Manufacturer string"},
                    {desc.iProduct, "Product string"},
                    {desc.iSerialNumber, "Serial number string"}};
                for (const auto& s : strs)
                {
                    if (s.idx == 0)
                    {
                        o << s.name << ": (none)\n";
                    }
                    else if (libusb_get_string_descriptor_ascii(d.mDevHdl, s.idx, buf, sizeof(buf)) > 0)
                    {
                        o << s.name << ": " << reinterpret_cast<char*>(buf) << "\n";
                    }
                }
            }
        }
        o << "USB bus / address / speed: " << static_cast<int>(libusb_get_bus_number(d.mDevPtr)) << " / "
          << static_cast<int>(libusb_get_device_address(d.mDevPtr)) << " / ";
        switch (libusb_get_device_speed(d.mDevPtr))
        {
        case LIBUSB_SPEED_LOW:   o << "low (1.5 Mbit/s)";   break;
        case LIBUSB_SPEED_FULL:  o << "full (12 Mbit/s)";   break;
        case LIBUSB_SPEED_HIGH:  o << "high (480 Mbit/s)";  break;
        case LIBUSB_SPEED_SUPER: o << "super (5 Gbit/s)";   break;
        default:                 o << "unknown";            break;
        }
        o << "\n";
    }

    o << "Firmware (Sony device code): " << d.mDevInfo << "\n";
    o << "Factory mode active: " << yn(d.mFactoryMode) << "\n";

    o << "\n[Capabilities]\n";
    o << "Maybe patchable (homebrew): " << yn(d.mKnownDev.mPatchAble) << "\n";
    o << "On-the-fly LP encoding (device list): " << yn(d.mKnownDev.mOtfEncode) << "\n";
    o << "SP upload (PC -> MD in SP): " << yn(spUploadSupported()) << "\n";
    o << "On-the-fly encoding: " << yn(otfEncodeSupported()) << "\n";
    o << "TOC manipulation: " << yn(tocManipSupported()) << "\n";
    o << "PCM to mono: " << yn(pcm2MonoSupported()) << "\n";
    o << "Native mono upload: " << yn(nativeMonoUploadSupported()) << "\n";
    o << "PCM speed-up: " << yn(pcmSpeedupSupported()) << "\n";
    o << "Eject over USB: " << yn(canEjectDisc()) << "\n";

    o << "\n[Disc]\n";
    const int flags = discFlags();
    if (flags < 0)
    {
        o << "Disc flags: error " << flags << " (no disc?)\n";
    }
    else
    {
        o << "Disc flags: 0x" << std::hex << std::setw(2) << std::setfill('0') << flags << std::dec
          << "  (writeable: " << yn(flags & (1 << 4)) << ", write protected: " << yn(flags & (1 << 6)) << ")\n";
    }

    DiscCapacity cap;
    if (discCapacity(cap) == NETMDERR_NO_ERROR)
    {
        o << "Recorded: " << tm(cap.recorded) << "\n";
        o << "Total (SP): " << tm(cap.total) << "\n";
        o << "Available (SP): " << tm(cap.available) << "\n";
    }

    std::string raw;
    if (rawDiscHeader(raw) == NETMDERR_NO_ERROR)
    {
        o << "Raw disc header (" << raw.size() << " bytes): " << raw << "\n";
    }
    std::string title;
    if (discTitle(title) == NETMDERR_NO_ERROR)
    {
        o << "Disc title: " << title << "\n";
    }

    const int tc = trackCount();
    o << "Track count: " << tc << "\n";

    uint16_t pTrack = 0;
    uint8_t ph = 0, pm = 0, ps = 0, pf = 0;
    if (getPosition(pTrack, ph, pm, ps, pf) == NETMDERR_NO_ERROR)
    {
        o << "Current position: track " << (pTrack + 1) << ", " << static_cast<int>(ph) << ":"
          << std::setw(2) << std::setfill('0') << static_cast<int>(pm) << ":"
          << std::setw(2) << std::setfill('0') << static_cast<int>(ps) << "." << static_cast<int>(pf) << "\n";
    }

    if (tc > 0)
    {
        o << "\n[Tracks]\n";
        for (int i = 0; i < tc; i++)
        {
            TrackTime t{0, 0, 0};
            AudioEncoding enc = AudioEncoding::UNKNOWN;
            uint8_t ch = 0;
            TrackProtection prot = TrackProtection::UNKNOWN;
            std::string name;

            trackTime(i, t);
            trackBitRate(i, enc, ch);
            trackFlags(i, prot);
            trackTitle(i, name);

            o << std::setw(3) << std::setfill(' ') << (i + 1) << ". " << t << "  " << enc
              << ((ch == 1) ? " mono" : " stereo") << "  " << prot << "  " << name << "\n";
        }
    }

    return o.str();
}

//--------------------------------------------------------------------------
//! @brief      device firmware is known to the homebrew exploits
//--------------------------------------------------------------------------
bool CNetMdApi::homebrewSupported()
{
    if (!deviceConnected())
    {
        return false;
    }
    const auto code = mpNetMd->sonyDevCode();
    return (code >= CNetMdDev::SDI_R_START) && (code <= CNetMdDev::SDI_S_END);
}

} // ~namespace
