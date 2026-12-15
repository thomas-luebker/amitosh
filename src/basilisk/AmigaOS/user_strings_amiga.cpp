/*
 *  user_strings_amiga.cpp - AmigaOS-specific localizable strings
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "sysdeps.h"
#include "user_strings.h"


// Platform-specific string definitions
user_string_def platform_strings[] = {
	// Common strings that have a platform-specific variant
	{STR_VOLUME_IS_MOUNTED_WARN, "The volume '%s' is mounted under AmigaOS. Amitosh will try to unmount it."},
	{STR_EXTFS_CTRL, "Amiga Root"},
	{STR_EXTFS_NAME, "Amiga Directory Tree"},
	{STR_EXTFS_VOLUME_NAME, "Amiga"},

	// The start-up checks (src/amiga/gui/precheck.c) say this with the file name
	// before the ROM is loaded; these are for what is left (a file that changed since)
	{STR_NO_ROM_FILE_ERR, "Cannot open the Mac ROM file. Amitosh needs your own copy of the 1 MB ROM of a Quadra 610, 650, 700, 800, 900 or 950 or a Centris 610 or 650. Choose it in the Macintosh tab of the settings, or run the First Boot Assistant."},
	{STR_ROM_FILE_READ_ERR, "Cannot read the Mac ROM file. Check the drive, or copy the ROM file again."},
	{STR_ROM_SIZE_ERR, "The Mac ROM file has the wrong size. Amitosh needs a 1 MB ROM: your own copy of the ROM of a Quadra 610, 650, 700, 800, 900 or 950 or a Centris 610 or 650."},
	{STR_UNSUPPORTED_ROM_TYPE_ERR, "This Mac ROM is from a Mac Amitosh cannot run. Amitosh needs version 067C: the 1 MB ROM of a Quadra 610, 650, 700, 800, 900 or 950 or a Centris 610 or 650."},

	// Purely platform-specific strings
	{STR_NO_PREPARE_EMUL_ERR, "Low memory is not reserved. Double-click \"Prepare Amitosh\" in the Amitosh drawer once (it restarts the Amiga), then start Amitosh again."},
	{STR_NO_GADTOOLS_LIB_ERR, "Cannot open gadtools.library V39."},
	{STR_NO_IFFPARSE_LIB_ERR, "Cannot open iffparse.library V39."},
	{STR_NO_ASL_LIB_ERR, "Cannot open asl.library V36."},
	{STR_NO_TIMER_DEV_ERR, "Cannot open timer.device."},
	{STR_NO_P96_MODE_ERR, "The selected screen mode is not a Picasso96 or CyberGraphX mode."},
	{STR_NO_VIDEO_MODE_ERR, "Cannot obtain selected video mode."},
	{STR_WRONG_SCREEN_DEPTH_ERR, "Amitosh only supports 8, 16 or 24 bit screens."},
	{STR_WRONG_SCREEN_FORMAT_ERR, "Amitosh only supports big-endian chunky ARGB screen modes."},
	{STR_ENFORCER_RUNNING_ERR, "Enforcer/CyberGuard is running. Remove and then try again to start Amitosh."},

	{STR_NOT_ETHERNET_WARN, "The selected network device is not an Ethernet device. Networking will be disabled."},
	{STR_NO_MULTICAST_WARN, "Your Ethernet card does not support multicast and is not usable with AppleTalk. Please report this to the manufacturer of the card."},
	{STR_NO_GTLAYOUT_LIB_WARN, "Cannot open gtlayout.library V39. The preferences editor GUI will not be available."},
	{STR_NO_AHI_WARN, "Cannot open ahi.device V2. Audio output will be disabled."},
	{STR_NO_AHI_CTRL_WARN, "Cannot open AHI control structure. Audio output will be disabled."},
	{STR_NOT_ENOUGH_MEM_WARN, "Could not get %lu MBytes of memory.\nShould I use the largest Block (%lu MBytes) instead ?"},

	{STR_AHI_MODE_CTRL, "AHI Mode"},
	{STR_SCSI_MEMTYPE_CTRL, "Buffer Memory Type"},
	{STR_MEMTYPE_CHIP_LAB, "Chip"},
	{STR_MEMTYPE_24BITDMA_LAB, "24-Bit DMA"},
	{STR_MEMTYPE_ANY_LAB, "Any"},
	{STR_SCSI_DEVICES_CTRL, "Virtual SCSI Devices"},

	{STR_QUIT_REQ_TITLE, "Amitosh"},
	{STR_QUIT_REQ_TEXT, "Quit Amitosh?\n\n"
		"Shut down Mac: the Mac shuts down as with Special > Shut Down\n"
		"(programs ask to save their documents), then Amitosh quits.\n\n"
		"Quit now: Amitosh ends at once, unsaved Mac data is lost.\n"
		"For a Mac that no longer responds."},
	{STR_QUIT_REQ_GADGETS, "Shut down Mac|Quit now|Cancel"},
	{STR_QUIT_WAIT_TEXT, "The Mac has not shut down yet.\n\n"
		"It may be waiting for an answer in a dialog\n"
		"(for example to save a document), or it does not respond.\n\n"
		"Quit now: Amitosh ends at once, unsaved Mac data is lost.\n"
		"Back to the Mac: stop waiting (the Shut Down was cancelled)."},
	{STR_QUIT_WAIT_GADGETS, "Keep waiting|Quit now|Back to the Mac"},
	{STR_QUIT_SHUTTING_DOWN, "Amitosh - the Mac is shutting down..."},

	{-1, NULL}	// End marker
};


/*
 *  Fetch pointer to string, given the string number
 */

const char *GetString(int num)
{
	// First search for platform-specific string
	int i = 0;
	while (platform_strings[i].num >= 0) {
		if (platform_strings[i].num == num)
			return platform_strings[i].str;
		i++;
	}

	// Not found, search for common string
	i = 0;
	while (common_strings[i].num >= 0) {
		if (common_strings[i].num == num)
			return common_strings[i].str;
		i++;
	}
	return NULL;
}
