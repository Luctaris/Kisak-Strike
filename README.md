# Kisak-Strike
Kisak-Strike: Gentoo Offensive(KSGO) is a CSGO port aimed towards Linux enthusiasts. It can be built 100% Open-Source with optional Closed-source components.

The goal of this project is not to compete with the official CSGO client. It is to preserve/learn/extend from it.

Want to learn more about the history of Kisak-Strike? See this accompanying blog post: https://lwss.github.io/Kisak-Strike/

## Fork Differences 

This is a fork of the main Kisak-Strike. There are some improvements/changes (listed below) that you should be made aware of.

* Compiling on modern GCC (16+)
* Various bug fixes/improvements (see commits)
* Removed Bullet physics, rarely used and much better options made available over the years.
* Implemented VPhysics-Box3d ( https://github.com/Asphaltian/VPhysics-Box3D ) as the default physics engine. Kisak/Valve physics options still available if preferred. 
* Implemented miniaudio ( https://github.com/mackron/miniaudio ) for audio playback (mp3, wav, etc...). The old Miles audio mixer was missing and closed-source.
* Replaced Speex voice codec with Opus. Opus is now the only voice codec available.
* NO_STEAM define fixed, turned on by default. Steam/external `libsteam_api.so` no longer a requirement. See below for details on how SteamIDs are now generated.
* Game coordinator/matchmaking removed as they were not fully implemented. Project now adopts a simple server <-> client model.

#### SteamIDs (-DNO_STEAM=1 build option)
Previously the official Steam (or an emulator) module `libsteam_api.so` had to be used to play.

By default, servers now generate the SteamID of a connecting player from their IP address and hash against it using a secret key in the server's cfg directory `./csgo/cfg/steamid_hash.key`. This key file is first created when a player joins the server. If an existing key file is present, the server will use it to respect previous bans/have reconnecting players get same SteamID.

If players are on the same connection (multiple devices from single home connection, using different client ports), currently the generated SteamID is just counted up by 1 for every new incoming connection. Individual bans on a connection coming from the same IP address affect all connections under this setup.

*Work TBD for improved hardware-based/HWID client detection*

## Current Building Steps
```
Attention!

Kisak-Strike will build into folder ../game/
Make sure you clone this repo inside an existing folder!
```

Kisak-Strike uses CMake, the following sections will provide more information.

## Packages
SDL2 SDL2_mixer tcmalloc_minimal rt openal curl ssl z crypto dl pthread fontconfig freetype GL

#### Ubuntu 
```
sudo apt install git build-essential cmake libsdl2-mixer-dev libsdl2-dev libgoogle-perftools-dev libopenal-dev libcurlpp-dev libssl-dev libfontconfig1-dev libcurl4-openssl-dev net-tools
```
#### Fedora
```
sudo dnf install git SDL2-devel SDL2_mixer-devel gperftools-devel openal-soft-devel libcurl-devel openssl-devel fontconfig-devel freetype-devel cmake gcc g++ mesa-libGL-devel mesa-libGLU-devel
```
#### Arch
```
sdl2 sdl2_mixer gperftools openal libcurl-compat openssl fontconfig freetype2 mesa cmake gcc base-devel
```

#### Gentoo
```
media-libs/libsdl2 media-libs/sdl2-mixer dev-util/google-perftools media-libs/openal net-misc/curl dev-libs/openssl media-libs/fontconfig media-libs/freetype media-libs/mesa dev-util/cmake sys-devel/gcc
```

## BUILD - cmake/make
See the wiki page for building options: https://github.com/SwagSoftware/Kisak-Strike/wiki/CMake

#### Basic Usage
```
cd ./cmake-build
cmake .. <VARIOUS OPTIONS HERE>
make -j<NUM_THREADS>
```

## POSTBUILD - Acquire Original Game Files
Use Depot Downloader ( https://github.com/SteamRE/DepotDownloader ) with your Steam account. The depotdownloader built-into Steam was broken quite some time ago.
```
CSGO SteamAppID: 730
CSGO Assets: DepotID: 731 ManifestID: 7043469183016184477
Windows Binaries: DepotID: 732 4047004309608881181
Linux Binaries: Depot ID: 734 4197642562793798650
```
External backups have also been taken and made available here if you dont want to deal with Steam: https://archive.org/details/kisak-strike-depots

* Copy over all files from the 731 assets depot (manifest: 7043469183016184477)
* Copy over *only needed* files from the 734 linux binary depot (manifest: 4197642562793798650)
    * ./bin/map_publish/* - (FOLDER which seems to contain some vgui assets)
    * ./csgo.sh
    * [OPTIONAL]./game/bin/linux64/libphonon3d.so -- If you want HRTF 3D sound.
    * [OPTIONAL]./game/bin/linux64/vphysics_client.so -- If you want Valve-Original physics engine. (It runs a bit better than the rebuild, but is closed-source).
    * [OPTIONAL]./game/bin/linux64/scaleformui_client.so -- If you want the ScaleformUI for some reason.

## POSTBUILD - Acquire Additional Kisak-Strike Files
Head over to the Files Repo: https://github.com/SwagSoftware/Kisak-Strike-Files
These belong inside of your `../game/` folder.

## Current Nonfree blobs
* ${LIBPUBLIC}/libsteam_api.so  - Not used by default anymore. Only needed when building with `-DNO_STEAM=0`.

## Launch
`./csgo_linux64`

## License(s)
##### Any contributions made to Kisak-Strike will be considered donations to the public domain.

##### The following Inherited License from Source SDK also applies.

SOURCE 1 SDK LICENSE

Source SDK Copyright(c) Valve Corp.  

THIS DOCUMENT DESCRIBES A CONTRACT BETWEEN YOU AND VALVE 
CORPORATION ("Valve").  PLEASE READ IT BEFORE DOWNLOADING OR USING 
THE SOURCE ENGINE SDK ("SDK"). BY DOWNLOADING AND/OR USING THE 
SOURCE ENGINE SDK YOU ACCEPT THIS LICENSE. IF YOU DO NOT AGREE TO 
THE TERMS OF THIS LICENSE PLEASE DON’T DOWNLOAD OR USE THE SDK.  

  You may, free of charge, download and use the SDK to develop a modified Valve game 
running on the Source engine.  You may distribute your modified Valve game in source and 
object code form, but only for free. Terms of use for Valve games are found in the Steam 
Subscriber Agreement located here: http://store.steampowered.com/subscriber_agreement/ 

  You may copy, modify, and distribute the SDK and any modifications you make to the 
SDK in source and object code form, but only for free.  Any distribution of this SDK must 
include this LICENSE file and thirdpartylegalnotices.txt.  
 
  Any distribution of the SDK or a substantial portion of the SDK must include the above 
copyright notice and the following: 

    DISCLAIMER OF WARRANTIES.  THE SOURCE SDK AND ANY 
    OTHER MATERIAL DOWNLOADED BY LICENSEE IS PROVIDED 
    "AS IS".  VALVE AND ITS SUPPLIERS DISCLAIM ALL 
    WARRANTIES WITH RESPECT TO THE SDK, EITHER EXPRESS 
    OR IMPLIED, INCLUDING, BUT NOT LIMITED TO, IMPLIED 
    WARRANTIES OF MERCHANTABILITY, NON-INFRINGEMENT, 
    TITLE AND FITNESS FOR A PARTICULAR PURPOSE.  

    LIMITATION OF LIABILITY.  IN NO EVENT SHALL VALVE OR 
    ITS SUPPLIERS BE LIABLE FOR ANY SPECIAL, INCIDENTAL, 
    INDIRECT, OR CONSEQUENTIAL DAMAGES WHATSOEVER 
    (INCLUDING, WITHOUT LIMITATION, DAMAGES FOR LOSS OF 
    BUSINESS PROFITS, BUSINESS INTERRUPTION, LOSS OF 
    BUSINESS INFORMATION, OR ANY OTHER PECUNIARY LOSS) 
    ARISING OUT OF THE USE OF OR INABILITY TO USE THE 
    ENGINE AND/OR THE SDK, EVEN IF VALVE HAS BEEN 
    ADVISED OF THE POSSIBILITY OF SUCH DAMAGES.  
 
       
If you would like to use the SDK for a commercial purpose, please contact Valve at 
sourceengine@valvesoftware.com.

