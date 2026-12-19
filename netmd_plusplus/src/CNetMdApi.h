/*
 * CNetMdApi.h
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
#pragma once
#include "netmd_utils.h"
#include "CNetMdDev.hpp"
#include "CMDiscHeader.h"
#include "CNetMdSecure.h"
#include <cstdint>

namespace netmd {

//-----------------------------------------------------------------------------
//! @brief      NetMD homebrew features
//-----------------------------------------------------------------------------
enum HomebrewFeatures : uint32_t
{
    NOTHING     = 0x00, //!< no features
    SP_UPLOAD   = 0x01, //!< SP upload
    PCM_2_MONO  = 0x02, //!< PCM to mono
    PCM_SPEEDUP = 0x04, //!< PCM speedup
    USB_EXEC    = 0x08, //!< USB execution
};

/// the API class
class CNetMdApi;

/// usable as netmd_pp
using  netmd_pp = CNetMdApi;

//------------------------------------------------------------------------------
//! @brief      This class describes a C++ NetMD access library
//------------------------------------------------------------------------------
class CNetMdApi
{
public:
    //--------------------------------------------------------------------------
    //! @brief      Constructs a new instance.
    //--------------------------------------------------------------------------
    CNetMdApi();

    //--------------------------------------------------------------------------
    //! @brief      Destroys the object.
    //--------------------------------------------------------------------------
    ~CNetMdApi();

    //--------------------------------------------------------------------------
    //! @brief      init libusb hotplug (native or emulation)
    //
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int initHotPlug();

    //--------------------------------------------------------------------------
    //! @brief      Initializes the device.
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int initDevice();

    //--------------------------------------------------------------------------
    //! @brief      Initializes the disc header.
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int initDiscHeader();

    //--------------------------------------------------------------------------
    //! @brief      Gets the device name.
    //!
    //! @return     The device name.
    //--------------------------------------------------------------------------
    std::string getDeviceName() const;

    //--------------------------------------------------------------------------
    //! @brief      list all connected and supported NetMD devices
    //!
    //! @return     list of devices (may be empty)
    //--------------------------------------------------------------------------
    NetMdDevices listDevices();

    //--------------------------------------------------------------------------
    //! @brief      select the device to be used by initDevice()
    //!
    //! @param[in]  devId  device id as given in NetMdDeviceInfo::mId;
    //!                    empty string -> use first supported device found
    //--------------------------------------------------------------------------
    void selectDevice(const std::string& devId);

    //--------------------------------------------------------------------------
    //! @brief      get the id of the selected device
    //!
    //! @return     device id; empty if no special device was selected
    //--------------------------------------------------------------------------
    std::string selectedDevice() const;

    //--------------------------------------------------------------------------
    //! @brief      get the id of the device currently in use
    //!
    //! @return     device id; empty if no device is open
    //--------------------------------------------------------------------------
    std::string getDeviceId() const;

    //--------------------------------------------------------------------------
    //! @brief      release / close the device currently in use (disconnect).
    //!             It will not be re-opened automatically (hotplug) until
    //!             initDevice() is called again.
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int closeDevice();

    //--------------------------------------------------------------------------
    //! @brief      check if a device is open
    //!
    //! @return     true if a device is open
    //--------------------------------------------------------------------------
    bool deviceConnected() const;

    //--------------------------------------------------------------------------
    //! @brief      send 'stop' to the device. Like pressing STOP on the device,
    //!             this makes it write pending changes to disc ("TOC edit").
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int stop();

    //--------------------------------------------------------------------------
    //! @brief      ask the device if it supports disc eject (specific inquiry,
    //!             like netmd-js canEjectDisc). Decks do, portables don't.
    //!
    //! @return     true if eject is supported
    //--------------------------------------------------------------------------
    bool canEjectDisc();

    //--------------------------------------------------------------------------
    //! @brief      report everything known about device and disc (text)
    //--------------------------------------------------------------------------
    std::string deviceReport();

    //--------------------------------------------------------------------------
    //! @brief      device firmware is known to the homebrew exploits
    //!             (R1.x / S1.x portables: needed e.g. for track download)
    //--------------------------------------------------------------------------
    bool homebrewSupported();

    //--------------------------------------------------------------------------
    //! @brief      eject the disc. The device writes pending changes (TOC)
    //!             to disc before ejecting.
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int ejectDisc();

    //--------------------------------------------------------------------------
    //! @brief      start playback on the device (audio comes out of the device)
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int play();

    //--------------------------------------------------------------------------
    //! @brief      pause playback on the device
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int pause();

    //--------------------------------------------------------------------------
    //! @brief      go to the beginning of a track
    //!
    //! @param[in]  track  track number (0-based)
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int gotoTrack(uint16_t track);

    //--------------------------------------------------------------------------
    //! @brief      go to a time position inside a track
    //!
    //! @param[in]  track   track number (0-based)
    //! @param[in]  hour    hours
    //! @param[in]  minute  minutes
    //! @param[in]  second  seconds
    //! @param[in]  frame   frame
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int gotoTime(uint16_t track, uint8_t hour, uint8_t minute, uint8_t second, uint8_t frame = 0);

    //--------------------------------------------------------------------------
    //! @brief      get current playback position
    //!
    //! @param[out] track   track number (0-based)
    //! @param[out] hour    hours
    //! @param[out] minute  minutes
    //! @param[out] second  seconds
    //! @param[out] frame   frame
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int getPosition(uint16_t& track, uint8_t& hour, uint8_t& minute, uint8_t& second, uint8_t& frame);

    //--------------------------------------------------------------------------
    //! @brief      get the operating status of the device (like Web MiniDisc's
    //!             getDeviceStatus): 0xc5ff ready, 0xc375 playing, 0xc37d paused,
    //!             0xc33f fast forward, 0xc34f rewind, 0xff23 reading TOC,
    //!             0xff10 no disc, 0xffff blank disc, 0xff27 ready for transfer
    //!
    //! @param[out] opStatus     operating status code
    //! @param[out] discPresent  a disc is in the device
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int getOperatingStatus(uint16_t& opStatus, bool& discPresent);

    //--------------------------------------------------------------------------
    //! @brief      Sets the log level.
    //!
    //! @param[in]  severity  The severity
    //--------------------------------------------------------------------------
    static void setLogLevel(int severity);

    //--------------------------------------------------------------------------
    //! @brief      Sets the log stream.
    //!
    //! @param[in]  os The stream instance to log to
    //--------------------------------------------------------------------------
    static void setLogStream(std::ostream& os);

    /// log stream of the calling thread only (nullptr: common stream)
    static void setThreadLogStream(std::ostream* os);

    /// is the device (USB id) opened by any instance of this process?
    static bool deviceInUse(const std::string& id);

    //--------------------------------------------------------------------------
    //! @brief      cache table of contents
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int cacheTOC();

    //--------------------------------------------------------------------------
    //! @brief      sync table of contents
    //!
    //! @return     NetMdErr
    //--------------------------------------------------------------------------
    int syncTOC();

    //--------------------------------------------------------------------------
    //! @brief      request track count
    //!
    //! @return     < 0 -> @ref NetMdErr; else -> track count
    //--------------------------------------------------------------------------
    int trackCount();

    //--------------------------------------------------------------------------
    //! @brief      request disc flags
    //!
    //! @return     < 0 -> @ref NetMdErr; else -> flags
    //--------------------------------------------------------------------------
    int discFlags();

    //--------------------------------------------------------------------------
    //! @brief      erase MD
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int eraseDisc();

    //--------------------------------------------------------------------------
    //! @brief      get track time
    //!
    //! @param[in]  trackNo    The track no
    //! @param[out] trackTime  The track time
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int trackTime(int trackNo, TrackTime& trackTime);

    //--------------------------------------------------------------------------
    //! @brief      get raw disc header
    //!
    //! @param[out] header  The buffer for disc header
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int rawDiscHeader(std::string& header);

    //--------------------------------------------------------------------------
    //! @brief      get disc title
    //!
    //! @param[out] title  The title
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int discTitle(std::string& title);

    //--------------------------------------------------------------------------
    //! @brief      Sets the disc title.
    //!
    //! @param[in]  title  The title
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int setDiscTitle(const std::string& title);

    //--------------------------------------------------------------------------
    //! @brief      Writes a disc header.
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int writeRawDiscHeader();

    //--------------------------------------------------------------------------
    //! @brief      move a track (number)
    //!
    //! @param[in]  from  from position
    //! @param[in]  to    to position
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int moveTrack(uint16_t from, uint16_t to);

    //--------------------------------------------------------------------------
    //! @brief      Sets the group title.
    //!
    //! @param[in]  group  The group
    //! @param[in]  title  The title
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int setGroupTitle(uint16_t group, const std::string& title);

    //--------------------------------------------------------------------------
    //! @brief      Creates a group.
    //!
    //! @param[in]  title  The title
    //! @param[in]  first  The first track
    //! @param[in]  last   The last track
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int createGroup(const std::string& title, int first, int last);

    //--------------------------------------------------------------------------
    //! @brief      Adds a track to group.
    //!
    //! @param[in]  track  The track
    //! @param[in]  group  The group
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int addTrackToGroup(int track, int group);

    //--------------------------------------------------------------------------
    //! @brief      remove track from group
    //!
    //! @param[in]  track  The track
    //! @param[in]  group  The group
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int delTrackFromGroup(int track, int group);

    //--------------------------------------------------------------------------
    //! @brief      delete a group
    //!
    //! @param[in]  group  The group
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int deleteGroup(int group);

    //--------------------------------------------------------------------------
    //! @brief      delete track
    //!
    //! @param[in]  track  The track number
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int deleteTrack(uint16_t track);

    //--------------------------------------------------------------------------
    //! @brief      get track bitrate data
    //!
    //! @param[in]  track     The track number
    //! @param[out] encoding  The encoding flag
    //! @param[out] channel   The channel flag
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int trackBitRate(uint16_t track, AudioEncoding& encoding, uint8_t& channel);

    //--------------------------------------------------------------------------
    //! @brief      get track flags
    //!
    //! @param[in]  track  The track number
    //! @param[out] flags  The track flags
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int trackFlags(uint16_t track, TrackProtection& flags);

    //--------------------------------------------------------------------------
    //! @brief      get track title
    //!
    //! @param[in]  track  The track number
    //! @param[out] title  The track title
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int trackTitle(uint16_t track, std::string& title);

    //--------------------------------------------------------------------------
    //! @brief      is SP upload supported?
    //!
    //! @return     true if yes
    //--------------------------------------------------------------------------
    bool spUploadSupported();

    //--------------------------------------------------------------------------
    //! @brief      is on the fly encoding supported by device
    //!
    //! @return     true if so
    //--------------------------------------------------------------------------
    bool otfEncodeSupported();

    //--------------------------------------------------------------------------
    //! @brief      is TOC manipulation supported?
    //!
    //! @return     true if supported, false if not
    //--------------------------------------------------------------------------
    bool tocManipSupported();

    //--------------------------------------------------------------------------
    //! @brief      is PCM to mono supported?
    //!
    //! @return     true if supported, false if not
    //--------------------------------------------------------------------------
    bool pcm2MonoSupported();

    //--------------------------------------------------------------------------
    //! @brief      is native mono upload supported?
    //!
    //! @return     true if supported, false if not
    //--------------------------------------------------------------------------
    bool nativeMonoUploadSupported();

    //--------------------------------------------------------------------------
    //! @brief      is PCM speedup supportd
    //!
    //! @return     true if supported, false if not
    //--------------------------------------------------------------------------
    bool pcmSpeedupSupported();

    //--------------------------------------------------------------------------
    //! @brief      Sends an audio track
    //!
    //! The audio file must be either an WAVE file (44.1kHz / 16 bit), or an
    //! pre-encoded atrac3 file with a WAVE header. If your device supports
    //! on-the-fly encoding (not common), you can set the DiskFormat to
    //! @ref NETMD_DISKFORMAT_LP4 or @ref NETMD_DISKFORMAT_LP2. If you want best
    //! audio quality, use @ref NO_ONTHEFLY_CONVERSION.
    //!
    //! In case your device supports the SP download through Sony Firmware
    //! exploit, the input file might be a plain atrac 1 file.
    //!
    //!
    //! @param[in]  filename  The filename
    //! @param[in]  title     The title
    //! @param[in]  otf       The disk format
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int sendAudioFile(const std::string& filename, const std::string& title, DiskFormat otf);

    //--------------------------------------------------------------------------
    //! @brief      cancel a running sendAudioFile() (thread safe). The transfer
    //!             stops before the next USB data packet; sendAudioFile() then
    //!             returns NETMDERR_CANCELLED. The track isn't recorded.
    //--------------------------------------------------------------------------
    //! @param[in]  cancel  false clears the request (call before a new transfer)
    void cancelTransfer(bool cancel = true);

    //--------------------------------------------------------------------------
    //! @brief      Sets the track title.
    //!
    //! @param[in]  trackNo  The track no
    //! @param[in]  title    The title
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int setTrackTitle(uint16_t trackNo, const std::string& title);

    //--------------------------------------------------------------------------
    //! @brief      get disc capacity
    //!
    //! @param[out] dcap  The buffer for disc capacity
    //!
    //! @return     @ref NetMdErr
    //--------------------------------------------------------------------------
    int discCapacity(DiscCapacity& dcap);

    //--------------------------------------------------------------------------
    //! @brief      get MD track groups
    //!
    //! @return     vector of group structures
    //--------------------------------------------------------------------------
    Groups groups();

    //--------------------------------------------------------------------------
    //! @brief      Reads an utoc sector.
    //!
    //! @param[in]  s     sector number
    //!
    //! @return     TOC sector data. (error if empty)
    //--------------------------------------------------------------------------
    NetMDByteVector readUTOCSector(UTOCSector s);

    //--------------------------------------------------------------------------
    //! @brief      Writes an utoc sector.
    //!
    //! @param[in]  s     sector names
    //! @param[in]  data  The data to be written
    //!
    //! @return     NetMdErr
    //! @see        NetMdErr
    //--------------------------------------------------------------------------
    int writeUTOCSector(UTOCSector s, const NetMDByteVector& data);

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
    int finalizeTOC(bool reset = false, uint8_t resetWait = 20);

    //--------------------------------------------------------------------------
    //! @brief start homebrew 
    //
    //! @param features OR'd HomebrewFeatures
    //
    //! @return NetMdErr
    //! @see NetMdErr
    //--------------------------------------------------------------------------
    int startHBSession(uint32_t features);

    //--------------------------------------------------------------------------
    //! @brief  stop homebrew session
    //
    //! @param features OR'd HomebrewFeatures
    //
    //! @return NetMdErr
    //! @see NetMdErr
    //--------------------------------------------------------------------------
    void endHBSession(uint32_t features);

    //--------------------------------------------------------------------------
    //! @brief      register hotplug callback function
    //
    //! @param[in]  cb  callback function to e called on device add / removal
    //--------------------------------------------------------------------------
    void registerForHotplugEvents(EvtCallback cb);

protected:
    //--------------------------------------------------------------------------
    //! @brief      register device callback function
    //
    //! @param[in]  added  callback function to e called on device add / removal
    //--------------------------------------------------------------------------           
    void hotplugEvent(bool added);

private:
    /// disc header
    CMDiscHeader* mpDiscHeader;

    /// access device class
    CNetMdDev* mpNetMd;

    /// secure implmentation
    CNetMdSecure* mpSecure;

    /// hotplug callback function
    EvtCallback mHotplugCallback; 

    /// mutex for hotplug callback
    std::mutex mMutexHotplug;
};

} // ~namespace
