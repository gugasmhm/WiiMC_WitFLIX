/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * fileop.h
 *
 * File operations: declarations for devices.cpp, filetypes.cpp,
 * playlistparse.cpp and fileop.cpp
 ****************************************************************************/

#ifndef _FILEOP_H_
#define _FILEOP_H_

#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include <ogcsys.h>
#include <unistd.h>
#include "filebrowser.h"


#define MAX_DEVICES 10

typedef struct
{
	char name[50];
	char mount[10];
	int type;
	DISC_INTERFACE* interface;
	sec_t sector;
} DEVICE_STRUCT;

// devices.cpp: SD, USB, DVD, partitions, paths
void ResumeDeviceThread();
void SuspendDeviceThread();
void StopDeviceThread();
bool FindDevice(char * filepath, int * device, int * devnum);
bool IsDeviceRoot(char * path);
bool IsOnlineMediaPath(char *path);
void CleanupPath(char * path);
char *GetPartitionLabel(char *path);
void GetFullPath(BROWSERENTRY *entry, char *path);
void FindAppPath();
void UnmountAllDevices();
bool CheckMount(int device, int devnum);
bool ChangeInterface(int device, int devnum, bool silent);
bool ChangeInterface(char * filepath, bool silent);
void CreateLoadPath(char * origpath);
bool Remount(int device, int silent); // mount a device again, after a removal
extern DEVICE_STRUCT part[2][MAX_DEVICES];
extern bool devicesChanged;
extern bool isInserted[];

// filetypes.cpp: file extensions
void StripExt(char* string);
void GetExt(char *file, char *ext);
bool IsPlaylistExt(char *ext);
bool IsVideoExt(char *ext);
bool IsAudioExt(char *ext);
bool IsImageExt(char *ext);
bool IsSubtitleExt(char *ext); // .srt, .sub, ...: shown next to the video
bool IsAllowedExt(char *ext);
bool IsAllowedProtocol(char *file);
bool IsWebAddress(const char *file);
bool IsInternetStream(char *file);

// playlistparse.cpp: playlists and online media lists
int ParsePlaylistFile();
bool PlaylistIsOneStation();        // the last list read = one station on several servers (fix262)
const char *PlaylistStationTitle(); // its title ("" if the list has none)
int ParseOnlineMedia();

// fileop.cpp: folder reading, sorting, file load/save
void ResumeParseThread();
void SuspendParseThread(); // a pause: the folder being read stays open
void CancelParse(); // stop and close the folder being read (before the list is refilled)
void StopParseThread();
void ResortBrowser(); // sort the current folder again with CurrentSortMode(), cursor to the top
void ResortBrowserKeepCursor(int rows); // same, the cursor stays on its entry (fix189)
void CancelFileOp();
int FileSortCallback(const void *f1, const void *f2); // the order of the browser entries
int CurrentSortMode(); // WiiSettings.musicSortMode in Music, sortMode elsewhere (fix189)
bool CurrentSortDescending(); // musicSortDescending in Music, sortDescending elsewhere (fix203)
void FindFile();
void FindDirectory();
bool ParseDone();
int ParseDirectory(bool waitParse = false);
int ParseJPEG();
size_t LoadFile (char * buffer, size_t buffersize, char *filepath, bool silent);
size_t SaveFile (char * buffer, char *filepath, size_t datasize, bool silent);
extern int findLoadedFile;
extern bool selectLoadedFile;
extern bool foundArt;
extern size_t loadOffset, loadSize;

#endif
