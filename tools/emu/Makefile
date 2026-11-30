include $(DEVKITPRO)/libogc2/wii_rules
M := ../../source/mplayer
audio.elf: audio.c
	$(CC) -O2 -std=gnu99 $(MACHDEP) -DGEKKO -DHAVE_AV_CONFIG_H -I$(M) -I$(M)/ffmpeg -I$(LIBOGC_INC) -I../../source/utils $< ../../source/utils/mem2_manager.c $(MACHDEP) \
	  -Wl,--start-group $(M)/ffmpeg/libavcodec/libavcodec.a $(M)/ffmpeg/libavutil/libavutil.a -Wl,--end-group -L$(LIBOGC_LIB) -logc -lz -L$(PORTLIBS_PATH)/ppc/lib -lm -o $@
audio.dol: audio.elf
	elf2dol $< $@
cache.elf: cache.c $(M)/stream/cache2.c
	$(CC) -O2 -std=gnu99 $(MACHDEP) -DGEKKO -DHW_RVL -D_LARGEFILE_SOURCE -D_FILE_OFFSET_BITS=64 \
	  -DCACHE_STALL_MS=5000 -DCACHE_STOP_MS=4000 \
	  -Wno-incompatible-pointer-types -Wno-implicit-function-declaration -Wno-int-conversion \
	  -I$(M) -I$(M)/ffmpeg -I$(LIBOGC_INC) -I../../source/utils \
	  $< $(M)/stream/cache2.c ../../source/utils/mem2_manager.c ../../source/utils/loadstatus.c $(MACHDEP) -L$(LIBOGC_LIB) -logc -lm -o $@
cache.dol: cache.elf
	elf2dol $< $@
