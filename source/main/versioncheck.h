/****************************************************************************
 * WitFLIX versioncheck.h
 * "New version" notice: a thread starts the network (silently) if nothing
 * has, then reads a small text file of the GitHub repository:
 *   line 1: the newest version, as 2.7.2
 *   line 2: (optional) a short message to show with it
 * and, when it is newer than APPVERSION, the menu shows a notice once.
 * Nothing is downloaded or installed. Off with Settings - General.
 ***************************************************************************/
#ifndef _VERSIONCHECK_H_
#define _VERSIONCHECK_H_

// the menu is on screen: the thread starts (once)
void VersionCheckStart();
// menu thread, called often: shows the notice when a newer version was found
void VersionCheckNotice();
// Settings - General: checks now, in the menu thread, and says the result
void VersionCheckNow();

#endif
