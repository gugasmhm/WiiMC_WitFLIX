/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * menu_artwork.cpp
 * Split from menu.cpp: cover art and banners (the thumb thread)
 ***************************************************************************/

#include <gccore.h>
#include <ogcsys.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <ctype.h>
#include <dirent.h>
#include <wiiuse/wpad.h>
#include "menu_draw.h" // DrawSetup2D

#include "libwiigui/gui.h"
#include "menu.h"
#include "netmanager.h"   // NetUpCount
#include "menu_internal.h"
#include "wiimc.h"
#include "settings.h"
#include "player.h"
#include "fileop.h"
#include "filebrowser.h"
#include "utils/http.h"
#include "filelist.h"
#include "utils/embedded_pic.h" // embedded_pic: a cover from inside the music file is waiting

extern "C" {
extern unsigned int *xfb[2];
extern u8 whichfb;
extern bool flip_pending;
}

extern int cover_fade;
extern int forceArtVal;
extern char onlineBNR[];

u16 numarray[8192];
static bool shuffleOnce = true;
unsigned get_inf = time(0);

static bool BNRonce = true;

//Shuffle ss banners, stackoverflow.com

void ShuffleBanners()
{
	//if(WiiSettings.bannerLimit == 1)
		//return;
	
	WiiSettings.bannerLimit = ParseJPEG();

	int low = 0;
	int	high = WiiSettings.bannerLimit-1;

    int arraylength = high - low + 1; //not sure why, but it's including 0 so the 2 fixes that.
    //numarray[arraylength];

    /* Create array from low and high numbers provided. */
    int i;
    int j = low;
    for (i = 0; i < arraylength; i++)
    {
       numarray[i] = j + i;
     //  printf("%d\t", numarray[i]);
    }

    /* Shuffle array. */
    int temp;
    int randindex;
    for (i = 0; i < arraylength; i++)
    {
        temp = numarray[i];
        randindex = rand_r(&get_inf) % arraylength;
        if (numarray[i] == numarray[randindex])
        {
            i = i - 1;
        }
        else
        {
            numarray[i] = numarray[randindex];
            numarray[randindex] = temp;
        }
    }
}

BROWSERENTRY *thumbIndex = NULL;
//static bool thumbLoad = false;

char locate_paths[1024] = { 0 };
char actual_path[1024] = { 0 };
char art_disp[1024] = { 0 };
char art_disp_2[1024] = { 0 };
static bool thumbHaveInfo = false; // year_txt/desc_txt hold the info of the cover being loaded
bool same_dir = false;
bool secure_type = false; // Make sure xml info doesn't stick with other types

char year_txt[32] = { 0 };
char desc_txt[1024] = { 0 };

//bool use_thumbs = true;

//int debug_space = 0;
//int artCounter = 0;


// Copies the year/description read from the artwork xml and frees the originals
static void TakeThumbInfo()
{
	snprintf(year_txt, sizeof(year_txt), "%s", WiiSettings.yearNum ? WiiSettings.yearNum : "");
	snprintf(desc_txt, sizeof(desc_txt), "%s", WiiSettings.descTxt ? WiiSettings.descTxt : "");
	mem2_free(WiiSettings.descTxt, MEM2_DESC);
	mem2_free(WiiSettings.yearNum, MEM2_DESC);
	WiiSettings.descTxt = NULL;
	WiiSettings.yearNum = NULL;
	thumbHaveInfo = true;
}

// The cover inside the song that is playing (menu_songcover.cpp) is kept
// apart from the artwork of the selected entry: songThumb is this thread's
// own copy. While the song plays it is shown whenever the entry under the
// pointer has no artwork of its own: the selection follows the pointer, and
// before this the cover vanished as soon as the pointer moved.
static GuiImageData *songThumb = NULL;
static u32 songThumbVersion = 0;

static bool SongCoverValid()
{
	return songThumb != NULL;
}

// take an image off the screen before its data is deleted
// the panel shows a picture at most 256 px wide: a PNG logo (often
// 1000-2000 px, e.g. from imgur) was decoded up to 800x800, 2.5 MB of the
// 7.5 MB GUI area, two of them while one replaces the other. With a video
// paused behind the menu the area ran out: dialogs without their box or
// buttons (fix273, user's photo). 448 as the JPEGs (jmemsrc.cpp)
#define THUMB_MAX_SIDE 448

// The cover panel on the right (menu_browse.cpp): its top right corner,
// under the line with the path. Kept here so whoever moves the cover away
// (the screensaver) can put it back where the panel is: the screensaver put
// it back at its old place, from before the line with the path, over that
// line (user's video 17/11, after listening to a radio with the remote off).
static int panelRight = -34, panelTop = 91;

void ArtworkPanelPlace(int right, int top)
{
	panelRight = right;
	panelTop = top;
	ArtworkPanelRestore();
}

void ArtworkPanelRestore()
{
	if(!thumbImg)
		return;
	thumbImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	thumbImg->SetPosition(panelRight, panelTop);
}

static void DeleteThumbData(GuiImageData *data)
{
	if(!data)
		return;
	SuspendGui();
	if(thumbImg->GetImage() == data->GetImage()) {
		thumbImg->SetVisible(false);
		thumbImg->SetImage(NULL);
	}
	ResumeGui();
	delete data;
}

void *ThumbThread (void *arg)
{
	GuiImageData *thumb = NULL;
	char *thumbBuffer = (char *)mem2_malloc(880*1024, MEM2_OTHER);
	thumbLoad = false;
	// thumbThreadHalt is cleared by the creator before the thread starts
	char *dlBNR = (char *)mem2_malloc(4, MEM2_DESC);

	// a cover from the web that did not come: the entry and the count of the
	// network's comings up then (user 24/11: right after the start, with the
	// network not up yet, the selected radio never got its cover until the
	// selection moved). Tried again when the network comes up, if that entry
	// is still the selected one
	BROWSERENTRY *retryIndex = NULL;
	unsigned retryUp = 0;

	while(!thumbThreadHalt)
	{
		// (the panel shows the artwork of the selected entry only; the cover of
		// the song playing is shown by the music player screen)
		if(!thumbLoad && retryIndex && NetUpCount() != retryUp)
		{
			if(retryIndex == thumbIndex)
			{
				printf("artwork: the network is up, the cover tried again\n");
				thumbLoad = true;
			}
			retryIndex = NULL;
		}

		if(thumbBuffer && thumbLoad)
		{
			thumbLoad = false;

			GuiImageData *oldSong = NULL; // may be on screen: deleted after the swap
			bool newSong = false;
			if(0 && SongCoverVersion() != songThumbVersion) { // off: see above
				songThumbVersion = SongCoverVersion();
				oldSong = songThumb;
				HeapCheck("before decoding a cover from the music file");
				songThumb = SongCoverDecode();
				HeapCheck("cover from the music file decoded");
				newSong = (songThumb != NULL);
			}

			// a song cover stays on screen until something else is ready
			bool keepSong = (songThumb || oldSong) && !banner_pic;
			GuiImageData *oldThumb = NULL;
			if(keepSong) {
				oldThumb = thumb; // may still be on screen: deleted after the swap
				thumb = NULL;
			}

			if(!keepSong) {
			SuspendGui();
			//Only enable this if fades are off
			if(!cover_fade || !screensaverThreadHalt) {
				thumbImg->SetVisible(false);
				thumbImg->SetImage(NULL);
			}
			ResumeGui();

			if(thumb)
			{
				if(cover_fade != 0 && screensaverThreadHalt) {
					thumbImg->SetEffect(EFFECT_FADE, -cover_fade);
					// If the images load fast enough, the fade is useless
					// (at most 1 s: with the GUI stopped the fade never ends and the
					// menu hung waiting for this thread)
					for(int waited = 0; waited < 1000*1000 && !thumbThreadHalt; waited += 1000) {
						usleep(1000);
						//for some reason EFFECT_FADE is not reset when exiting ssaver
						if(!thumbImg->IsVisible() || thumbImg->GetEffect() != EFFECT_FADE)
							break;
					}
				}
				// the image was still attached while its data was deleted
				SuspendGui();
				thumbImg->SetVisible(false);
				thumbImg->SetImage(NULL);
				ResumeGui();
				delete thumb;
				thumb = NULL;
			}
			} // !keepSong

			if(thumbIndex || banner_pic || keepSong)
			{
				BROWSERENTRY *loadIndex = thumbIndex;
				// only an entry still in the list: after the list was read again
				// (another folder, back from the music player) thumbIndex pointed
				// to freed memory, and the code below wrote into the entry's
				// names (heap of the file list damaged -> crash in mem2_size).
				// The check and the copies are made under the list lock; the
				// slow part (files, network) then works on the copies only, and
				// the entry is written once at the end, under the lock again.
				static char loadImage[MAXPATHLEN]; // copy of loadIndex->image
				static char loadXml[MAXPATHLEN];   // copy of loadIndex->xml
				bool loadHasImage = false, loadHasXml = false, selIsHttp = false;
				BrowserLock();
				if(loadIndex && !BrowserHasEntry(&browser, loadIndex))
					loadIndex = thumbIndex = NULL;
				if(loadIndex)
				{
					loadHasImage = loadIndex->image != NULL;
					loadHasXml = loadIndex->xml != NULL;
					snprintf(loadImage, sizeof(loadImage), "%s", loadHasImage ? loadIndex->image : "");
					snprintf(loadXml, sizeof(loadXml), "%s", loadHasXml ? loadIndex->xml : "");
				}
				selIsHttp = browser.selIndex && browser.selIndex->file &&
					IsWebAddress(browser.selIndex->file);
				BrowserUnlock();
				int read = 0;
				//if(!bannerSSactive && loadIndex->image && strncmp(loadIndex->image, "http:", 5) == 0) {
				thumbHaveInfo = false;
				if(!loadIndex && !banner_pic)
					; // nothing to load
				else if(!loadIndex)
					; // only an embedded picture or a banner (loadIndex was dereferenced while NULL)
				else if(!bannerSSactive && loadHasImage && selIsHttp) {
					read = loadImage[0] == 'h' ? http_request(loadImage, NULL, thumbBuffer, 880*1024, SILENT)
						//load from sd or usb
						: LoadFile(thumbBuffer, 880*1024, loadImage, SILENT);
					
					LoadThumbsFileHTTP(loadHasXml ? loadXml : NULL);
					
					if (WiiSettings.numThumb > 0) {
						TakeThumbInfo();
						WiiSettings.numThumb = 0;
					}
					// loadIndex->year/desc were set to freed memory here and then freed
					// again (in the wrong heap) when the list was cleared: heap corruption
					secure_type = false;
					if(read <= 0 && loadImage[0] == 'h')
					{
						retryIndex = loadIndex; // again when the network comes up
						retryUp = NetUpCount();
					}
					else
						retryIndex = NULL;
				} else if(!bannerSSactive && (!loadHasImage || strncmp(loadImage, "smb", 3) == 0)) // SMB crashes; no image = nothing to do
					read = 0;
				else if(!bannerSSactive) {
					// on the copies: the entry itself is not changed here
					StripExt(loadImage);
					if(loadHasXml) StripExt(loadXml);
					snprintf(art_disp, sizeof(art_disp), "%s", loadImage); // Copy regular path (a '%' in the name crashed)
					char *slash = strrchr(loadImage, '/');
					if(slash) memmove(loadImage, slash+1, strlen(slash+1)+1);
					char *slash_2 = loadHasXml ? strrchr(loadXml, '/') : NULL;
					if(slash_2) memmove(loadXml, slash_2+1, strlen(slash_2+1)+1);
					snprintf(art_disp_2, sizeof(art_disp_2), "%s", loadXml); // For LoadThumbsFile to always load xml
					
					snprintf(locate_paths, sizeof(locate_paths), "%s%s.xml", WiiSettings.artworkFolder, art_disp_2);
				//	usleep(6000);
					LoadThumbsFile(locate_paths);
				/*	LoadThumbsFile(locate_paths);
					LoadThumbsFile(locate_paths);
					LoadThumbsFile(locate_paths);
					LoadThumbsFile(locate_paths); */
					//memset(locate_paths,0,strlen(locate_paths));
					//printf("THUMBS: %s", locate_paths);
					if (WiiSettings.numThumb > 0) {
						int rand_jpg = rand_r(&get_inf) % (WiiSettings.numThumb + 1 - 1) + 1;
						if(forceArtVal > 0)
							rand_jpg = forceArtVal > WiiSettings.numThumb ? 1 : forceArtVal;
						
						/* art_disp_2 has the og title(without the _xx appended)
						 * so it's the best way to maintain the actual_path fresh. */
						snprintf(actual_path, sizeof(actual_path), "%s%s_%02d.jpg", WiiSettings.artworkFolder, art_disp_2, rand_jpg);
						TakeThumbInfo();
						
					//	++get_num;
				//		printf("THUMBS: %s", actual_path);
						WiiSettings.numThumb = 0;
						same_dir = false;
						secure_type = false;
					} else {
						// Try to look for regular art.
						snprintf(actual_path, sizeof(actual_path), "%s%s.jpg", WiiSettings.artworkFolder, loadImage);
						struct stat st;
						if(stat(actual_path, &st) == 0) {
							same_dir = false;
							secure_type = true;
						} else
							same_dir = true;
					}
					if (same_dir) {
						snprintf(actual_path, sizeof(actual_path), "%s.jpg", art_disp);
						same_dir = false;
						secure_type = true;
					}
					{
						// the only write into the entry: under the lock, and only if
						// the entry is still in the list (it may have been freed while
						// the files above were read)
						char *newImage = mem2_strdup(actual_path, MEM2_BROWSER);
						bool stored = false;
						if(newImage) {
							BrowserLock();
							if(BrowserHasEntry(&browser, loadIndex)) {
								mem2_free(loadIndex->image, MEM2_BROWSER); // was leaked
								loadIndex->image = newImage;
								stored = true;
							}
							BrowserUnlock();
							if(!stored)
								mem2_free(newImage, MEM2_BROWSER);
						}
					}
					read = LoadFile(thumbBuffer, 880*1024, actual_path, SILENT);
					//memset(art_disp,0,strlen(art_disp));
					//memset(art_disp_2,0,strlen(art_disp_2));
					//memset(actual_path,0,strlen(actual_path));
				//	printf("THUMBS: %s", loadIndex->year);
				
				
				}
				//banner pic
					if(banner_pic == 1) {
						//http banners
						// from the internet only if an address came at start (the argument
						// onlineBanners, wiimc.cpp), else the Banner Folder (user 27/11)
						if(onlineBNR[0]) {
							int BNRread = 0;
							BNRread = http_request(onlineBNR, NULL, dlBNR, 4, SILENT);
							if(BNRonce) {
								BNRonce = false;
								if(BNRread) {
									uint16_t value = (dlBNR[0] << 8) | dlBNR[1];
									WiiSettings.bannerLimit = value;
									
									// remove the file from the link
									char* loc_dot;
									loc_dot = strrchr(onlineBNR, 0x2F); // /
									if (loc_dot != NULL)
										*loc_dot = 0;
								}
							}
						}
						//testing every banner
				//		if(cnt_tes > WiiSettings.bannerLimit) {
				//			cnt_tes = 0;
				//			shuffleOnce = true;
				//		}
						if(shuffleOnce) {
							ShuffleBanners();
							shuffleOnce = false;
						}
						if(!onlineBNR[0]) {
						#if 0
							sprintf(banner_path,"%s%04d.jpg", WiiSettings.bannerFolder, numarray[cnt_tes]);
							read = LoadFile(thumbBuffer, 880*1024, banner_path, SILENT);
						#else
							// Do it regardless of name
							DIR *dir;
							struct dirent *entry;
							dir = opendir(WiiSettings.bannerFolder);
							if (dir!=NULL) {
								u32 index = 0;
								
								while ((entry = readdir(dir)))
								{
									size_t length = strlen(entry->d_name);
									int i = 0;
									while(entry->d_name[i] != 0)
									{
										if(entry->d_name[i] == 0x2F) { // assume dir
											length = 0;
											break;
										}
										++i;
									}
									if(length < 4)
										continue;
									
									if (numarray[cnt_tes]==index++)
										break;
								}
								
								snprintf(banner_path, sizeof(banner_path),"%s%s", WiiSettings.bannerFolder, entry->d_name);
								closedir(dir);
								read = LoadFile(thumbBuffer, 880*1024, banner_path, SILENT);
								
								if(cnt_tes > (WiiSettings.bannerLimit-2)) {
									cnt_tes = 0;
									shuffleOnce = true;
								}
							}
						#endif
						} else {
							snprintf(banner_path, sizeof(banner_path),"%s/%04d.jpg", onlineBNR, numarray[cnt_tes]);
							read = http_request(banner_path, NULL, thumbBuffer, 880*1024, SILENT);
						}
						cnt_tes++;
						//read = LoadFile(thumbBuffer, 880*1024, "sd1:/apps/wiimcplus/Toradora!_03.jpg", SILENT);
						//banner_pic = 0;
					}

				GuiImageData *shown = NULL;

				if(newSong && !banner_pic)
					shown = songThumb; // the song's cover has just arrived
				else if((read > 0 && loadIndex == thumbIndex) || (read > 0 && banner_pic)) // file loaded and index has not changed
				{
					HeapCheck("before decoding a cover");
					thumb = new GuiImageData((u8 *)thumbBuffer, read, GX_TF_RGBA8, THUMB_MAX_SIDE); // fix273
					HeapCheck("cover decoded");
					if(thumb->GetImage())
						shown = thumb;
					else {
						delete thumb;
						thumb = NULL;
					}
				}
				if(!shown && SongCoverValid() && !banner_pic)
					shown = songThumb; // the entry has no artwork: the song's cover
				banner_pic = 0;

				{
					if(shown && !thumbThreadHalt) // leaving the menu: the GUI is being torn down
					{
						// made the size of the panel here, before it is shown, and
						// drawn at its size: the picture handed over with its scale
						// a moment later showed big for a frame on the Wii (user's
						// video 21/11). The box as before: 256 wide (188 for the
						// narrower pictures), the height of the screen less 100
						bool resized = false;
						{
							// WitFLIX: in Online Media never wider than the card, so it
							// does not cover the names of the list
							int boxW = shown->GetWidth() == 256 && menuCurrent != MENU_BROWSE_ONLINEMEDIA ? 256 : 188, boxH = screenheight - 100;
							float k = (shown->GetWidth() / (float)shown->GetHeight() > boxW / (float)boxH) ?
								boxW / (float)shown->GetWidth() : boxH / (float)shown->GetHeight();
							int nw = ((int)(shown->GetWidth() * k + 2)) & ~3, nh = ((int)(shown->GetHeight() * k + 2)) & ~3;
							if(nw >= 4 && nh >= 4)
								resized = shown->ResizeTo(nw, nh); // no memory: drawn with its scale as before
						}
						//Store current height for screensaver
						thumbHeight = shown->GetHeight();
						SuspendGui();
						thumbImg->SetImage(shown);
						if (resized)
							thumbImg->SetScale(1); // already the size of the panel
						else if (thumbImg->GetWidth() == 256)
							thumbImg->SetScale(256, screenheight-100);
						else
							thumbImg->SetScale(188, screenheight-100);
						
						//Fade in effect makes scrolling through art not flashy
						if(cover_fade != 0 && screensaverThreadHalt)
							thumbImg->SetEffect(EFFECT_FADE, cover_fade);
						
						//For ss set to full
						if((!screensaverThreadHalt && WiiSettings.screensaverArt >= ART_FULL) ||
							(!screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0)) {
							thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
							thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
							thumbImg->SetScale(448, screenheight-32);
						}
						
						//Video tab screensaver = banners
						if(!screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) {
							thumbImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
							thumbImg->SetPosition(((thumbImg->GetWidth()*thumbImg->GetScaleX())-screenwidth)/2, (448-screenheight)/2);
							thumbImg->SetScale(978, 550);
							
							//fade-in effect
							for(int j = 255; j >= 0; j -= 15)
							{
								//Avoid issue with scaling in 4:3 mode
								if(CONF_GetAspectRatio() != CONF_ASPECT_16_9) {
									for(int j = 255; j >= 0; j -= 15)
									{
										mainWindow->Draw();
										Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, j},1);
										Menu_Render();
									}
									break;
								}
								DrawSetup2D(); // no depth test (menu_draw.cpp)
								GX_DrawDone();
								DrawFlip(); // the only swap of the screen buffers (menu_draw.cpp)
		
								int half_ht = vmode->efbHeight; // >> 2 causes trouble, but let's not do height.
								int half_wh = vmode->fbWidth / 2;
								bool pad_wh = (half_wh / 8) % 2;
								int corr_wh = half_wh + (8 * pad_wh);
								int y = 0;
								for (int x = 0; x < 2; x++)
								{
									int hor_offset = (half_wh - (8 * pad_wh)) * x;

									GX_SetScissor(hor_offset, half_ht * y, corr_wh + ((8 * pad_wh) * x), half_ht);
									GX_SetScissorBoxOffset(hor_offset, half_ht * y);
									GX_SetDispCopySrc(0, 0, corr_wh, half_ht);

									mainWindow->Draw();
									Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, j},1);

          							u32 xfb_offset = (((vmode->fbWidth * VI_DISPLAY_PIX_SZ) * (vmode->xfbHeight / 2)) * y) + ((half_wh * VI_DISPLAY_PIX_SZ) * x);
									GX_CopyDisp((void *)((u32)xfb[whichfb] + xfb_offset), GX_TRUE);
								}
							}
						}
						
						// Should work but because of the 768px difference I increase it depending on size.
						//thumbImg->SetScaleX(thumbImg->GetWidth() == 256 ? (float)192/thumbImg->GetWidth() : (float)138/thumbImg->GetWidth());
						
						//printf("get that width: %.4f", thumbImg->GetScaleX());
						thumbHeight *= thumbImg->GetScaleY();
						//banner ss, I think this was to avoid a glitch
						//but it makes the banner ss black screen unless cover art is loaded.
					//	if(!screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS)
					//		;
					//	else
						thumbImg->SetVisible(true);
						
						// the texts are copies: WiiSettings.descTxt/yearNum had already been freed here
						if(thumbHaveInfo && !secure_type) {
							fileInfo->SetText(desc_txt);
							fileYear->SetText(year_txt);
						}
						
						ResumeGui();
					}
					else if(!shown && keepSong)
					{
						SuspendGui();
						thumbImg->SetVisible(false);
						thumbImg->SetImage(NULL);
						ResumeGui();
					}
				}
				// now nothing on screen uses them any more
				if(oldThumb && oldThumb != shown) { DeleteThumbData(oldThumb); oldThumb = NULL; }
				if(oldSong) { DeleteThumbData(oldSong); oldSong = NULL; }
			}
			if(oldThumb) { DeleteThumbData(oldThumb); oldThumb = NULL; }
			if(oldSong) { DeleteThumbData(oldSong); oldSong = NULL; }
		}
		usleep(THREAD_SLEEP);
	}
	if(songThumb) { DeleteThumbData(songThumb); songThumb = NULL; }
	songThumbVersion = 0; // decode it again next time the thread starts
	if(thumb) delete thumb;
	if(thumbBuffer) mem2_free(thumbBuffer, MEM2_OTHER);
	if(dlBNR) mem2_free(dlBNR, MEM2_DESC);
	//if(pos_pic) mem2_free(pos_pic, MEM2_OTHER);
	return NULL;
}
