/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * devices.cpp
 * SD, USB and DVD devices, partitions and paths
 * Split from fileop.cpp
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ogcsys.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>

#ifdef WANT_NTFS
#include <ntfs.h>
#endif

#ifdef WANT_EXT2
#include <ext2.h>
#endif

#include <fat.h>
#include <iso9660.h>
#include <sdcard/wiisd_io.h>
#include <ogc/usbstorage.h>
#include <ogc/machine/processor.h> // bswap32
#include <ogc/lwp_watchdog.h>      // gettime, diff_sec

#include "wiimc.h"
#include "fileop.h"
#include "networkop.h"
#include "menu.h"
#include "filebrowser.h"
#include "settings.h"
#include "player.h"

#define THREAD_SLEEP 100 // us; the same value as in fileop.cpp
#define DEVICESTACK (32*1024)

static u8 devicestack[DEVICESTACK] ATTRIBUTE_ALIGN (32);

bool isInserted[3] = { false, false, false }; // SD, USB (a terceira: DVD, removido)
bool devicesChanged = false;

static char prefix[2][4] = { "sd", "usb" };

static DISC_INTERFACE* sd = &__io_wiisd;
static DISC_INTERFACE* usb = &__io_usbstorage;

// device thread
static lwp_t devicethread = LWP_THREAD_NULL;
static int deviceHalt = 0;

/****************************************************************************
 * devicecallback
 *
 * This checks our devices for changes (SD/USB/DVD)
 ***************************************************************************/
static int devsleep;
static bool MountPartitions(int device, int silent);
static void UnmountPartitions(int device);

static void * devicecallback (void *arg)
{
	devsleep = 200*1000;

	while(devsleep > 0)
	{
		if(deviceHalt == 1)
			LWP_SuspendThread(devicethread);

		usleep(THREAD_SLEEP);
		devsleep -= THREAD_SLEEP;
	}

	while (1)
	{
		if(isInserted[DEVICE_SD])
		{
			if(!sd->isInserted(sd)) // device was removed
			{
				UnmountPartitions(DEVICE_SD);
				sd->shutdown(sd);

				if(strlen(loadedFile) > 2 && strncmp(loadedFile, "sd", 2) == 0)
				{
					loadedFile[0] = 0;
					Player_Stop();
					DisableVideoImg();
				}
				isInserted[DEVICE_SD] = false;
				devicesChanged = true;
			}
		}
		else if(sd->startup(sd) && sd->isInserted(sd)) // device was inserted
		{
			MountPartitions(DEVICE_SD, SILENT);
			isInserted[DEVICE_SD] = true;
			devicesChanged = true;
		}

		if(isInserted[DEVICE_USB])
		{
			if(!usb->isInserted(usb)) // device was removed
			{
				UnmountPartitions(DEVICE_USB);
				usb->shutdown(usb);

				if(strlen(loadedFile) > 3 && strncmp(loadedFile, "usb", 3) == 0)
				{
					loadedFile[0] = 0;
					Player_Stop();
					DisableVideoImg();
				}
				isInserted[DEVICE_USB] = false;
				devicesChanged = true;
			}
		}
		else if(usb->startup(usb) && usb->isInserted(usb)) // device was inserted
		{
			MountPartitions(DEVICE_USB, SILENT);
			isInserted[DEVICE_USB] = true;
			devicesChanged = true;
		}

		devsleep = 1000*1000*2; // 2 sec

		while(devsleep > 0)
		{
			if(deviceHalt == 1)
				LWP_SuspendThread(devicethread);

			if(deviceHalt == 2)
				return NULL;

			usleep(THREAD_SLEEP);
			devsleep -= THREAD_SLEEP;
		}
		
	}
	return NULL;
}

/****************************************************************************
 * ResumeDeviceThread
 *
 * Signals the device thread to start, and resumes the thread
 ***************************************************************************/
void ResumeDeviceThread()
{
	deviceHalt = 0;
	
	if(devicethread == LWP_THREAD_NULL)
		LWP_CreateThread (&devicethread, devicecallback, NULL, devicestack, DEVICESTACK, 40);
	else
		LWP_ResumeThread(devicethread);
}

/****************************************************************************
 * SuspendDeviceThread
 *
 * Signals the device thread to stop
 ***************************************************************************/
void SuspendDeviceThread()
{
	deviceHalt = 1;

	if(devicethread == LWP_THREAD_NULL)
		return;

	// wait for thread to finish
	while(!LWP_ThreadIsSuspended(devicethread))
		usleep(THREAD_SLEEP);
}

/****************************************************************************
 * StopDeviceThread
 *
 * Signals the device thread to stop
 ***************************************************************************/
void StopDeviceThread()
{
	deviceHalt = 2;

	if(devicethread == LWP_THREAD_NULL)
		return;

	if(LWP_ThreadIsSuspended(devicethread))
		LWP_ResumeThread(devicethread);

	// wait for thread to finish
	LWP_JoinThread(devicethread, NULL);
	devicethread = LWP_THREAD_NULL;
}

/****************************************************************************
 * FindPartitions
 *
 * Finds all partitions on the specified device
 ***************************************************************************/

#define le32_to_cpu(x) bswap32(x)

#define BYTES_PER_SECTOR 4096
#define NTFS_OEM_ID                         (0x4e54465320202020ULL)

#define PARTITION_TYPE_EMPTY                0x00 /* Empty */
#define PARTITION_TYPE_DOS33_EXTENDED       0x05 /* DOS 3.3+ extended partition */
#define PARTITION_TYPE_NTFS                 0x07 /* Windows NT NTFS */
#define PARTITION_TYPE_WIN95_EXTENDED       0x0F /* Windows 95 extended partition */
#define PARTITION_TYPE_LINUX                0x83 /* EXT2/3/4 */

#define PARTITION_STATUS_NONBOOTABLE        0x00 /* Non-bootable */
#define PARTITION_STATUS_BOOTABLE           0x80 /* Bootable (active) */

#define MBR_SIGNATURE                       (0x55AA)
#define EBR_SIGNATURE                       (0x55AA)

#define BPB_FAT16_fileSysType  0x36
#define BPB_FAT32_fileSysType  0x52

#define T_FAT		1
#define T_NTFS		2
#ifdef WANT_EXT2
#define T_EXT2		3
#define T_ISO9660	4
#else
#define T_ISO9660	3
#endif

static const char FAT_SIG[3] = {'F', 'A', 'T'};

/**
 * PRIMARY_PARTITION - Block device partition record
 */
typedef struct _PARTITION_RECORD {
    u8 status;                              /* Partition status; see above */
    u8 chs_start[3];                        /* Cylinder-head-sector address to first block of partition */
    u8 type;                                /* Partition type; see above */
    u8 chs_end[3];                          /* Cylinder-head-sector address to last block of partition */
    u32 lba_start;                          /* Local block address to first sector of partition */
    u32 block_count;                        /* Number of blocks in partition */
} __attribute__((__packed__)) PARTITION_RECORD;

/**
 * MASTER_BOOT_RECORD - Block device master boot record
 */
typedef struct _MASTER_BOOT_RECORD {
    u8 code_area[446];                      /* Code area; normally empty */
    PARTITION_RECORD partitions[4];         /* 4 primary partitions */
    u16 signature;                          /* MBR signature; 0xAA55 */
} __attribute__((__packed__)) MASTER_BOOT_RECORD;

/**
 * struct BIOS_PARAMETER_BLOCK - BIOS parameter block (bpb) structure.
 */
typedef struct {
	u16 bytes_per_sector;					/* Size of a sector in bytes. */
	u8  sectors_per_cluster;				/* Size of a cluster in sectors. */
	u16 reserved_sectors;					/* zero */
	u8  fats;								/* zero */
	u16 root_entries;						/* zero */
	u16 sectors;							/* zero */
	u8  media_type;							/* 0xf8 = hard disk */
	u16 sectors_per_fat;					/* zero */
	u16 sectors_per_track;					/* Required to boot Windows. */
	u16 heads;								/* Required to boot Windows. */
	u32 hidden_sectors;						/* Offset to the start of the partition */
	u32 large_sectors;						/* zero */
} __attribute__((__packed__)) BIOS_PARAMETER_BLOCK;

/**
 * struct NTFS_BOOT_SECTOR - NTFS boot sector structure.
 */
typedef struct {
	u8  jump[3];							/* Irrelevant (jump to boot up code).*/
	u64 oem_id;								/* Magic "NTFS    ". */
	BIOS_PARAMETER_BLOCK bpb;				/* See BIOS_PARAMETER_BLOCK. */
	u8 physical_drive;						/* 0x00 floppy, 0x80 hard disk */
	u8 current_head;						/* zero */
	u8 extended_boot_signature; 			/* 0x80 */
	u8 reserved2;							/* zero */
	s64 number_of_sectors;					/* Number of sectors in volume. */
	s64 mft_lcn;							/* Cluster location of mft data. */
	s64 mftmirr_lcn;						/* Cluster location of copy of mft. */
	s8  clusters_per_mft_record;			/* Mft record size in clusters. */
	u8  reserved0[3];						/* zero */
	s8  clusters_per_index_record;			/* Index block size in clusters. */
	u8  reserved1[3];						/* zero */
	u64 volume_serial_number;				/* Irrelevant (serial number). */
	u32 checksum;							/* Boot sector checksum. */
	u8  bootstrap[426];						/* Irrelevant (boot up code). */
	u16 end_of_sector_marker;				/* End of bootsector magic. */
} __attribute__((__packed__)) NTFS_BOOT_SECTOR;

/**
 * EXTENDED_PARTITION - Block device extended boot record
 */
typedef struct _EXTENDED_BOOT_RECORD {
    u8 code_area[446];                      /* Code area; normally empty */
    PARTITION_RECORD partition;             /* Primary partition */
    PARTITION_RECORD next_ebr;              /* Next extended boot record in the chain */
    u8 reserved[32];                        /* Normally empty */
    u16 signature;                          /* EBR signature; 0xAA55 */
} __attribute__((__packed__)) EXTENDED_BOOT_RECORD;

//#define DEBUG_MOUNTALL

#ifdef DEBUG_MOUNTALL
#define debug_printf(fmt, args...) \
	fprintf(stderr, "%s:%d:" fmt, __FUNCTION__, __LINE__, ##args)
#else
#define debug_printf(fmt, args...)
#endif

DEVICE_STRUCT part[2][MAX_DEVICES];

static void AddPartition(sec_t sector, int device, int type, int *devnum)
{
	int i;
	
	if (*devnum >= MAX_DEVICES)
		return;

	for(i=0; i < *devnum; i++)
		if(part[device][i].sector == sector) return; // to avoid mount same partition again

	DISC_INTERFACE *disc = (DISC_INTERFACE *)sd;

	if(device == DEVICE_USB)
		disc = (DISC_INTERFACE *)usb;

	char mount[10];
	snprintf(mount, sizeof(mount), "%s%i", prefix[device], *devnum+1);
	char *name;

	switch(type)
	{
		case T_FAT:
			if(!fatMount(mount, disc, sector, 2, 64))
				return;
			fatGetVolumeLabel(mount, part[device][*devnum].name);
			break;
#ifdef WANT_NTFS
		case T_NTFS:
			if(!ntfsMount(mount, disc, sector, 2, 64, NTFS_DEFAULT | NTFS_RECOVER))
				return;

			name = (char *)ntfsGetVolumeName(mount);

			if(name && name[0])
				strcpy(part[device][*devnum].name, name);
			else
				part[device][*devnum].name[0] = 0;
			break;
#endif
#ifdef WANT_EXT2
		case T_EXT2:
			if(!ext2Mount(mount, disc, sector, 2, 128, EXT2_FLAG_DEFAULT))
				return;

			name = (char *)ext2GetVolumeName(mount);

			if(name && name[0])
				strcpy(part[device][*devnum].name, name);
			else
				part[device][*devnum].name[0] = 0;
			break;
#endif
	}

	int c=strlen(part[device][*devnum].name)-1;

	while (c >= 0 && part[device][*devnum].name[c]==' ')
		part[device][*devnum].name[c--] = 0;

	strcpy(part[device][*devnum].mount, mount);
	part[device][*devnum].interface = disc;
	part[device][*devnum].sector = sector;
	part[device][*devnum].type = type;
	++*devnum;
}

static int FindPartitions(int device)
{
	int i;
	int devnum = 0;

	// clear list
	for(i=0; i < MAX_DEVICES; i++)
	{
		part[device][i].name[0] = 0;
		part[device][i].mount[0] = 0;
		part[device][i].sector = 0;
		part[device][i].interface = NULL;
		part[device][i].type = 0;
	}

	DISC_INTERFACE *interface;

	if(device == DEVICE_SD)
		interface = (DISC_INTERFACE *)sd;
	else
		interface = (DISC_INTERFACE *)usb;

	MASTER_BOOT_RECORD mbr;
	PARTITION_RECORD *partition = NULL;
	devnum = 0;
	sec_t part_lba = 0;

	union
	{
		u8 buffer[BYTES_PER_SECTOR];
		MASTER_BOOT_RECORD mbr;
		EXTENDED_BOOT_RECORD ebr;
		NTFS_BOOT_SECTOR boot;
	} sector;

	if (device == DEVICE_USB && USBStorage_IsDVD())
	{
		AddPartition(0, device, T_ISO9660, &devnum);
		return devnum;
	}

	// Read the first sector on the device
	if (!interface->readSectors(interface, 0, 1, &sector.buffer))
	{
		errno = EIO;
		return -1;
	}

	// If this is the devices master boot record
	debug_printf("0x%x\n", sector.mbr.signature);
	if (sector.mbr.signature == MBR_SIGNATURE)
	{
		memcpy(&mbr, &sector, sizeof(MASTER_BOOT_RECORD));
		debug_printf("Valid Master Boot Record found\n");

		// Search the partition table for all partitions (max. 4 primary partitions)
		for (i = 0; i < 4; i++)
		{
			partition = &mbr.partitions[i];
			part_lba = le32_to_cpu(mbr.partitions[i].lba_start);

			debug_printf(
					"Partition %i: %s, sector %u, type 0x%x\n",
					i + 1,
					partition->status == PARTITION_STATUS_BOOTABLE ? "bootable (active)"
							: "non-bootable", part_lba, partition->type);

			// Figure out what type of partition this is
			switch (partition->type)
			{
				// NTFS partition
				case PARTITION_TYPE_NTFS:
				{
					debug_printf("Partition %i: Claims to be NTFS\n", i + 1);

					// Read and validate the NTFS partition
					if (interface->readSectors(interface, part_lba, 1, &sector))
					{
						debug_printf("sector.boot.oem_id: 0x%x\n", sector.boot.oem_id);
						debug_printf("NTFS_OEM_ID: 0x%x\n", NTFS_OEM_ID);
						if (sector.boot.oem_id == NTFS_OEM_ID)
						{
							debug_printf("Partition %i: Valid NTFS boot sector found\n", i + 1);
							AddPartition(part_lba, device, T_NTFS, &devnum);
						}
						else
						{
							debug_printf("Partition %i: Invalid NTFS boot sector, not actually NTFS\n", i + 1);
						}
					}
					break;
				}
				// DOS 3.3+ or Windows 95 extended partition
				case PARTITION_TYPE_DOS33_EXTENDED:
				case PARTITION_TYPE_WIN95_EXTENDED:
				{
					debug_printf("Partition %i: Claims to be Extended\n", i + 1);

					// Walk the extended partition chain, finding all NTFS partitions within it
					sec_t ebr_lba = part_lba;
					sec_t next_erb_lba = 0;
					do
					{
						// Read and validate the extended boot record
						if (interface->readSectors(interface, ebr_lba + next_erb_lba, 1, &sector))
						{
							if (sector.ebr.signature == EBR_SIGNATURE)
							{
								debug_printf(
										"Logical Partition @ %d: %s type 0x%x\n",
										ebr_lba + next_erb_lba,
										sector.ebr.partition.status
												== PARTITION_STATUS_BOOTABLE ? "bootable (active)"
												: "non-bootable",
										sector.ebr.partition.type);

								// Get the start sector of the current partition
								// and the next extended boot record in the chain
								part_lba = ebr_lba + next_erb_lba
										+ le32_to_cpu(
												sector.ebr.partition.lba_start);
								next_erb_lba = le32_to_cpu(
										sector.ebr.next_ebr.lba_start);
#ifdef WANT_EXT2
								if(sector.ebr.partition.type==PARTITION_TYPE_LINUX)
								{
									debug_printf("Partition : type ext2/3/4 found\n");
									AddPartition(part_lba, device, T_EXT2, &devnum);
								}
								// Check if this partition has a valid NTFS boot record
								else if (interface->readSectors(interface, part_lba, 1, &sector))
#else
								if (interface->readSectors(interface, part_lba, 1, &sector))
#endif
								{
									if (sector.boot.oem_id == NTFS_OEM_ID)
									{
										debug_printf(
												"Logical Partition @ %d: Valid NTFS boot sector found\n",
												part_lba);
										if (sector.ebr.partition.type
												!= PARTITION_TYPE_NTFS)
										{
											debug_printf(
													"Logical Partition @ %d: Is NTFS but type is 0x%x; 0x%x was expected\n",
													part_lba,
													sector.ebr.partition.type,
													PARTITION_TYPE_NTFS);
										}
										AddPartition(part_lba, device, T_NTFS, &devnum);
									}
									else if (!memcmp(sector.buffer
											+ BPB_FAT16_fileSysType, FAT_SIG,
											sizeof(FAT_SIG)) || !memcmp(
											sector.buffer
													+ BPB_FAT32_fileSysType,
											FAT_SIG, sizeof(FAT_SIG)))
									{
										debug_printf("Partition : Valid FAT boot sector found\n");
										AddPartition(part_lba, device, T_FAT, &devnum);
									}
								}
							}
							else
							{
								next_erb_lba = 0;
							}
						}
					} while (next_erb_lba);
					break;
				}
#ifdef WANT_EXT2
				case PARTITION_TYPE_LINUX:
				{
					debug_printf("Partition %i: Claims to be LINUX\n", i + 1);

					// Read and validate the EXT2 partition
					AddPartition(part_lba, device, T_EXT2, &devnum);
					break;
				}
#endif
				// Ignore empty partitions
				case PARTITION_TYPE_EMPTY:
					debug_printf("Partition %i: Claims to be empty\n", i + 1);
				// Unknown or unsupported partition type
				default:
				{
					// Check if this partition has a valid NTFS boot record anyway,
					// it might be misrepresented due to a lazy partition editor
					if (interface->readSectors(interface, part_lba, 1, &sector))
					{
						if (sector.boot.oem_id == NTFS_OEM_ID)
						{
							debug_printf("Partition %i: Valid NTFS boot sector found\n",i + 1);
							if (partition->type != PARTITION_TYPE_NTFS)
							{
								debug_printf(
										"Partition %i: Is NTFS but type is 0x%x; 0x%x was expected\n",
										i + 1, partition->type,
										PARTITION_TYPE_NTFS);
							}
							AddPartition(part_lba, device, T_NTFS, &devnum);
						}
						else if (!memcmp(sector.buffer + BPB_FAT16_fileSysType,
								FAT_SIG, sizeof(FAT_SIG)) || !memcmp(
								sector.buffer + BPB_FAT32_fileSysType, FAT_SIG,
								sizeof(FAT_SIG)))
						{
							debug_printf("Partition : Valid FAT boot sector found\n");
							AddPartition(part_lba, device, T_FAT, &devnum);
						}
#ifdef WANT_EXT2
						else
						{
							debug_printf("Trying : ext partition\n");
							AddPartition(part_lba, device, T_EXT2, &devnum);
						}
#endif
					}
					break;
				}
			}
		}
	}
	if(devnum==0) // it is assumed this device has no master boot record or no partitions found
	{
		debug_printf("No Master Boot Record was found or no partitions found!\n");

		// As a last-ditched effort, search the first 64 sectors of the device for stray NTFS/FAT partitions
		for (i = 0; i < 64; i++)
		{
			if (interface->readSectors(interface, i, 1, &sector))
			{
				if (sector.boot.oem_id == NTFS_OEM_ID)
				{
					debug_printf("Valid NTFS boot sector found at sector %d!\n", i);
					AddPartition(i, device, T_NTFS, &devnum);
					break;
				}
				else if (!memcmp(sector.buffer + BPB_FAT16_fileSysType, FAT_SIG,
						sizeof(FAT_SIG)) || !memcmp(sector.buffer
						+ BPB_FAT32_fileSysType, FAT_SIG, sizeof(FAT_SIG)))
				{
					debug_printf("Partition : Valid FAT boot sector found\n");
					AddPartition(i, device, T_FAT, &devnum);
					break;
				}
#ifdef WANT_EXT2
				else
				{
					debug_printf("Trying : ext partition\n");
					AddPartition(part_lba, device, T_EXT2, &devnum);
				}
#endif
			}
		}
	}
	return devnum;
}

static void UnmountPartitions(int device)
{
	char mount[11];

	for(int i=0; i < MAX_DEVICES; i++)
	{
		switch(part[device][i].type)
		{
			case T_FAT:
				part[device][i].type = 0;
				snprintf(mount, sizeof(mount), "%s:", part[device][i].mount);
				fatUnmount(mount);
				break;
#ifdef WANT_NTFS
			case T_NTFS:
				part[device][i].type = 0;
				ntfsUnmount(part[device][i].mount, false);
				break;
#endif
#ifdef WANT_EXT2
			case T_EXT2:
				part[device][i].type = 0;
				ext2Unmount(part[device][i].mount);
				break;
#endif
			case T_ISO9660:
				part[device][i].type = 0;
				snprintf(mount, sizeof(mount), "%s:", part[device][i].mount);
				ISO9660_Unmount(mount);
				break;
		}
		part[device][i].name[0] = 0;
		part[device][i].mount[0] = 0;
		part[device][i].sector = 0;
		part[device][i].interface = NULL;
	}
}

void UnmountAllDevices()
{
	UnmountPartitions(DEVICE_SD);
	if(appPath[0] == 'u') // avoid unmounting usb, if sd is used.
		UnmountPartitions(DEVICE_USB);
}

/****************************************************************************
 * MountPartitions
 * Attempts to mount all partitions on the specified device
 ***************************************************************************/

static bool MountPartitions(int device, int silent)
{
	bool mounted = false;
	int retry = 1;
	
	if(device != DEVICE_SD && device != DEVICE_USB)
		return false; // unknown device

	while(retry)
	{
		if(FindPartitions(device) > 0)
			mounted = true;

		if(mounted || silent)
			break;

		if(device == DEVICE_SD)
			retry = ErrorPromptRetry("SD card not found!");
		else
			retry = ErrorPromptRetry("USB drive not found!");
	}
	return mounted;
}

bool Remount(int device, int silent)
{
	DISC_INTERFACE *disc = NULL;

	if(device == DEVICE_SD)
		disc = (DISC_INTERFACE *)sd;
	else if(device == DEVICE_USB)
		disc = (DISC_INTERFACE *)usb;
	else
		return false;

	SuspendDeviceThread();

	// unmount
	if(isInserted[device])
	{
		UnmountPartitions(device);
		disc->shutdown(disc);

		if(strlen(loadedFile) > 3 && strncmp(loadedFile, prefix[device], strlen(prefix[device])) == 0)
		{
			loadedFile[0] = 0;
			Player_Stop();
			DisableVideoImg();
		}
	}

	// try to remount
	if(!silent)
		ShowAction("Loading...");

	bool mounted = false;

	usleep(250000); // 1/4 sec

	if(disc->startup(disc) && disc->isInserted(disc))
	{
		mounted = true;
		MountPartitions(device, SILENT);
	}

	if(!silent)
		CancelAction();

	isInserted[device] = mounted;
	devicesChanged = true;
	ResumeDeviceThread();
	return mounted;
}

static void FindAppPathOnly()
{
	char filepath[MAXPATHLEN];
	DIR *dir;

	if(sd->startup(sd) && sd->isInserted(sd))
	{
		isInserted[DEVICE_SD] = true;
		MountPartitions(DEVICE_SD, SILENT);
		if(CheckMount(DEVICE_SD, 1))
		{
			snprintf(filepath, sizeof(filepath), "sd1:/apps/%s", APPFOLDER);
			dir = opendir(filepath);
			if(dir)
			{
				closedir(dir);
				strcpy(appPath, filepath);
				return;
			}
		}		
	}

	u64 start = gettime();
	usleep(20000);

	while(diff_sec(start, gettime()) < 5) // 5 sec
	{
		if(usb->startup(usb) && usb->isInserted(usb))
		{
			isInserted[DEVICE_USB] = true;
			break;
		}
		usleep(250000); // 1/4 sec
	}

	if(isInserted[DEVICE_USB])
	{
		MountPartitions(DEVICE_USB, SILENT);
			
		for(int m=1; m<6; m++)
		{
			if(CheckMount(DEVICE_USB, m))
			{
				snprintf(filepath, sizeof(filepath), "usb%d:/apps/%s", m, APPFOLDER);
				dir = opendir(filepath);
				if(dir)
				{
					closedir(dir);
					strcpy(appPath, filepath);
					return;
				}
			}
		}
	}
}

void FindAppPath()
{
	FindAppPathOnly();
}


extern "C" {
// WitFLIX: sem DVD; o libdvdcss do MPlayer ainda procura esta funcao
bool StartDVDMotor() { return false; }

bool WakeupUSB()
{
	if(USBStorage_IsDVD())
		return true;

	char buf[BYTES_PER_SECTOR];
	return usb->readSectors(usb, 0, 1, buf);
}
}

bool FindDevice(char * filepath, int * device, int * devnum)
{
	if(!filepath || filepath[0] == 0)
		return false;

	int tmp = -1;

	if(strncmp(filepath, "dvd:", 4) == 0)
	{
		if(device) *device = DEVICE_DVD;
		return true;
	}

	if(IsAllowedProtocol(filepath))
	{
		if(device) *device = DEVICE_INTERNET;
		return true;
	}

	if(strncmp(filepath, "dlna:", 5) == 0)
	{
		if(devnum) *devnum = 1;
		if(device) *device = DEVICE_DLNA;
		return true;
	}

	if(strncmp(filepath, "sd", 2) == 0)
	{
		tmp = atoi(&filepath[2]);

		if(tmp > 0 && tmp < 10)
		{
			if(devnum) *devnum = tmp;
			if(device) *device = DEVICE_SD;
			return true;
		}
		else
		{
			return false;
		}
	}

	tmp = atoi(&filepath[3]);

	if(tmp > 0 && tmp < 10)
	{
		if(devnum) *devnum = tmp;

		if(strncmp(filepath, "usb", 3) == 0)
		{
			if(device) *device = DEVICE_USB;
			return true;
		}
		else if(strncmp(filepath, "smb", 3) == 0)
		{
			if(device) *device = DEVICE_SMB;
			return true;
		}
		else if(strncmp(filepath, "ftp", 3) == 0)
		{
			if(device) *device = DEVICE_FTP;
			return true;
		}
	}
	return false;
}

bool IsDeviceRoot(char * path)
{
	if(path == NULL || path[0] == 0)
		return false;

	int pathlen = strlen(path);

	if((strncmp(path, "sd", 2) == 0 && pathlen == 5) ||
		(strncmp(path, "usb", 3) == 0 && pathlen == 6) ||
		strcmp(path, "dvd:/") == 0 ||
		(strncmp(path, "smb", 3) == 0 && pathlen == 6) ||
		(strncmp(path, "ftp", 3) == 0 && pathlen == 6) ||
		strcmp(path, "dlna:/") == 0)
	{
		return true;
	}
	return false;
}

bool IsOnlineMediaPath(char *path)
{
	int filepathLen;

	int dirLen = strlen(path);

	if(dirLen < 2 || path[dirLen-1] != '/')
		return false;

	BROWSERENTRY *i;
	i=browserOnlineMedia.first;
	while(i!=NULL)
	{
		if(i->file)
		{
			filepathLen = strlen(i->file);
			if(filepathLen >= dirLen && strncmp(path, i->file, dirLen) == 0)
				return true;
		}
		i=i->next;
	}	

	return false;
}

/****************************************************************************
 * CleanupPath()
 * Cleans up the filepath
 * Replaces \ with /
 * Removes double //
 * Removes ../
 ***************************************************************************/
void CleanupPath(char * path)
{
	if(!path || path[0] == 0)
		return;

	int device = -1;
	int devnum = -1;
	FindDevice(path, &device, &devnum);

	// path is invalid - wipe it
	if(device == -1)
	{
		path[0] = 0;
		return;
	}
	
	if(IsAllowedProtocol(path))
	{
		char *c = strchr(path, ':');
		c += 2;
		if(strchr(c, '/') == NULL)
			 strcat(path, "/"); // should be at least one / in URL
		return;
	}

	int pathlen = strlen(path);
	int i, j = 0;
	for(i=0; i < pathlen && i < MAXPATHLEN; i++)
	{
		if(path[i] == '\\')
			path[i] = '/';

		if(j == 0 || !(path[j-1] == '/' && path[i] == '/'))
			path[j++] = path[i];
	}

	// Remove ../
	if(strstr(path, "../"))
	{
		int total=0;
		int parentCount=0;
		int dirCount=0;
		int firstParent=0;

		// tokenize
		char buffer[2048];
		char *pathPtr = buffer;
		char *pathArray[20];
		char *tok = strtok(path, "/");

		while (tok != NULL)
		{
			if(total == 20)
			{
				path[0] = 0;
				return;
			}

			pathArray[total] = pathPtr;
			pathPtr += strlen(tok)+1;

			if(!pathArray[total])
			{
				path[0] = 0;
				return;
			}

			strcpy(pathArray[total], tok);
			total++;
			tok = strtok(NULL,"/");
		}

		// count ..
		for(i=0; i < total; i++)
		{
			if(strcmp(pathArray[i], "..") == 0)
			{
				if(parentCount == 0)
					firstParent = i;
				parentCount++;
			}
		}

		dirCount = total - parentCount - 2;

		if(parentCount > dirCount)
		{
			path[0] = 0;
			return;
		}

		sprintf(path, "%s/", pathArray[0]);

		for(i=1; i < total-1; i++)
		{
			if(i > (firstParent - parentCount - 1) && i < (firstParent + parentCount))
				continue;

			strcat(path, pathArray[i]);
			strcat(path, "/");
		}

		strcat(path, pathArray[total-1]);
	}

	char ext[7];
	GetExt(path, ext);

	if(ext[0] == 0 && path[j-1] != '/')
		path[j++] = '/'; // add trailing slash

	path[j] = 0;
}

char *GetPartitionLabel(char *path)
{
    int device, devnum;

	if(!FindDevice(path, &device, &devnum))
	    return NULL;
	
	if (device != DEVICE_SD && device != DEVICE_USB)
	    return NULL;
	    
	return part[device][devnum-1].name;
	   
}

void GetFullPath(BROWSERENTRY *entry, char *path)
{
	if(!entry)
	{
		path[0] = 0;
		return;
	}

	if(FindDevice(entry->file, NULL, NULL))
		sprintf(path, "%s", entry->file);
	else
		sprintf(path, "%s%s", browser.dir, entry->file);
}

bool CheckMount(int device, int devnum)
{
	if(devnum < 1 || devnum > 9 || (device != DEVICE_SD && device != DEVICE_USB))
		return false;

	if(isInserted[device] && part[device][devnum-1].type > 0)
		return true;

	return false;
}

/****************************************************************************
 * ChangeInterface
 * Attempts to mount/configure the device specified
 ***************************************************************************/
bool ChangeInterface(int device, int devnum, bool silent)
{
	bool mounted = false;
	
	switch(device)
	{
		case DEVICE_SD:
		case DEVICE_USB:
			mounted = CheckMount(device, devnum);
			break;
		case DEVICE_INTERNET:
			mounted = InitializeNetwork(silent);
			break;
	}

	return mounted;
}

bool ChangeInterface(char * filepath, bool silent)
{
	if(!filepath || filepath[0] == 0)
		return false;

	int device = -1;
	int devnum = -1;

	if(!FindDevice(filepath, &device, &devnum))
		return false;
	return ChangeInterface(device, devnum, silent);
}
