#pragma once

static void clear_gif_preview(GifPreview *gif) {
    if (gif->source) CFRelease(gif->source);
    free(gif->pixels);
    *gif = (GifPreview){.generation = gif->generation + 1};
}

static double gif_frame_delay(CGImageSourceRef src, size_t index) {
    NSDictionary *properties = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(src, index, NULL));
    NSDictionary *gif = properties[(__bridge NSString *)kCGImagePropertyGIFDictionary];
    NSNumber *duration = gif[(__bridge NSString *)kCGImagePropertyGIFUnclampedDelayTime]
                      ?: gif[(__bridge NSString *)kCGImagePropertyGIFDelayTime];
    double delay = duration.doubleValue;
    return delay < 0.011 ? 0.1 : delay;
}

static CGImageSourceRef open_gif_preview(NSData *path) {
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, path.bytes, path.length, false);
    if (!url) return NULL;
    CGImageSourceRef src = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    if (!src) return NULL;
    CFStringRef type = CGImageSourceGetType(src);
    size_t count = CGImageSourceGetCount(src);
    NSDictionary *props = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(src, 0, NULL));
    NSUInteger w = [props[(__bridge NSString *)kCGImagePropertyPixelWidth] unsignedIntegerValue];
    NSUInteger h = [props[(__bridge NSString *)kCGImagePropertyPixelHeight] unsignedIntegerValue];
    if (!type || !CFEqual(type, CFSTR("com.compuserve.gif")) || count < 2 || count > 1000 ||
        !w || !h || w > 4096 || h > 4096 || w * h > 4194304) {
        CFRelease(src);
        return NULL;
    }
    return src;
}

static uint64_t gif_preview(SwitchbladeThumbCache *tc, const uint8_t *spec, size_t len,
                            uint16_t w, uint16_t h, uint16_t radius, float scale) {
    uint64_t key = thumb_cache_key(SWITCHBLADE_THUMB_GIF, w, h, radius, spec, len);
    GifPreview *gif = &tc->gif;
    double now = NSProcessInfo.processInfo.systemUptime;
    pthread_mutex_lock(&tc->mu);
    if (gif->key != key) {
        clear_gif_preview(gif);
        gif->key = key;
        for (uint32_t i = 0; i < THUMB_SLOT_CAP; i++) {
            if (tc->slots[i].used && tc->slots[i].key == key) { gif->slot = i + 1; break; }
        }
        gif->path_hash = g2_fnv1a64_nonzero(spec, len);
    }
    uint32_t slot = gif->slot;
    if (slot && (!tc->slots[slot - 1].used || tc->slots[slot - 1].key != key)) slot = 0;
    uint8_t *pixels = NULL;
    if (now >= gif->due && gif->pixels) {
        pixels = gif->pixels;
        gif->pixels = NULL;
        gif->due = now + gif->delay;
    }
    if (!gif->pending && !gif->pixels && gif->due != INFINITY) {
        gif->pending = true;
        uint64_t generation = gif->generation;
        size_t index = gif->frame;
        CGImageSourceRef source = gif->source;
        if (source) CFRetain(source);
        NSData *path = source ? nil : [NSData dataWithBytes:spec length:len];
        dispatch_async(tc->q, ^{
            @autoreleasepool {
                pthread_mutex_lock(&tc->mu);
                bool stale = gif->generation != generation || atomic_load(&tc->shutdown);
                pthread_mutex_unlock(&tc->mu);
                if (stale) {
                    if (source) CFRelease(source);
                    return;
                }
                CGImageSourceRef src = source ?: open_gif_preview(path);
                uint16_t pw = 0, ph = 0;
                uint8_t *next = src ? raster_thumb(src, index, SWITCHBLADE_THUMB_CARD, w, h, radius, scale, &pw, &ph) : NULL;
                double delay = next ? gif_frame_delay(src, index) : 0;
                pthread_mutex_lock(&tc->mu);
                if (gif->generation == generation) {
                    gif->pending = false;
                    if (next) {
                        gif->pixels = next;
                        next = NULL;
                        gif->delay = delay;
                        gif->frame = (index + 1) % CGImageSourceGetCount(src);
                        if (!gif->source) gif->source = (CGImageSourceRef)CFRetain(src);
                    } else {
                        gif->due = INFINITY;
                    }
                }
                pthread_mutex_unlock(&tc->mu);
                if (src) CFRelease(src);
                free(next);
            }
        });
    }
    pthread_mutex_unlock(&tc->mu);
    if (pixels) {
        if (!slot) slot = upload_into_cache(tc, key, gif->path_hash, w, h, pixels);
        else (void)blood_ui_image(tc->host, slot, pixels, (uint64_t)w * h * 4, w, h);
        gif->slot = slot;
        free(pixels);
    }
    if (!slot) return 0;
    tc->slots[slot - 1].lru_seq = ++tc->lru_clock;
    return (uint64_t)slot | ((uint64_t)w << 32) | ((uint64_t)h << 48);
}
