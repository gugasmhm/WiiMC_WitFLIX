/****************************************************************************
 * WitFLIX versioncheck.h
 * "New version" notice: once the network is up (it is never started for
 * this), a thread reads a small text file of the GitHub repository:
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

#endif
