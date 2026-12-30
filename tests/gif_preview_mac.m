// Run this test from the repository root.
//   xcrun clang -std=c23 -fobjc-arc -Wall -Wextra -Werror -Ilibs/ui/mac \
//     -framework Cocoa -framework ImageIO tests/gif_preview_mac.m \
//     -o /tmp/gif_preview_mac && /tmp/gif_preview_mac
#import "../libs/switchblade_host/mac/thumb_mac.m"
#include <assert.h>

static uint32_t pixel;
static size_t uploads;

uint64_t switchblade_contacts_generation(void) { return 0; }
NSData *switchblade_contact_thumbnail(uint64_t token) { (void)token; return nil; }
uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b) {
    (void)host; (void)kind; (void)mods; (void)a; (void)b;
    return 1;
}
uint64_t blood_ui_image(uint64_t host, uint64_t image, const uint8_t *rgba, uint64_t len, uint64_t w, uint64_t h) {
    assert(host && rgba && len == w * h * 4);
    memcpy(&pixel, rgba + (h / 2 * w + w / 2) * 4, sizeof pixel);
    uploads++;
    return image;
}
uint64_t blood_ui_image_release(uint64_t host, uint64_t image) {
    assert(host && image);
    return 1;
}

static void write_gif(NSURL *url) {
    CGImageDestinationRef dest = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("com.compuserve.gif"), 2, NULL);
    assert(dest);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(NULL, 8, 8, 8, 32, cs, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    for (int i = 0; i < 2; i++) {
        CGContextSetRGBFillColor(ctx, i, 0, 1-i, 1);
        CGContextFillRect(ctx, CGRectMake(0, 0, 8, 8));
        CGImageRef image = CGBitmapContextCreateImage(ctx);
        NSDictionary *props = @{(__bridge NSString *)kCGImagePropertyGIFDictionary:
            @{(__bridge NSString *)kCGImagePropertyGIFDelayTime: @0.25}};
        CGImageDestinationAddImage(dest, image, (__bridge CFDictionaryRef)props);
        CGImageRelease(image);
    }
    assert(CGImageDestinationFinalize(dest));
    CFRelease(dest);
    CGContextRelease(ctx);
    CGColorSpaceRelease(cs);
}

int main(void) {
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString]];
        write_gif(url);
        SwitchbladeThumbCache *tc = switchblade_thumbs_create(1, true);
        NSData *path = [url.path dataUsingEncoding:NSUTF8StringEncoding];
        uint64_t (^resolve)(void) = ^uint64_t{
            uint64_t id = switchblade_thumbs_resolve(tc, SWITCHBLADE_THUMB_GIF, path.bytes, path.length, 256, 256, 16, 1);
            dispatch_sync(tc->q, ^{});
            return id;
        };
        assert(resolve());
        uint64_t first = resolve();
        assert(first && tc->gif.frame == 0 && tc->gif.pixels && fabs(tc->gif.delay - 0.25) < 0.01);
        uint32_t blue = pixel;
        size_t count = uploads;
        tc->gif.due = NSProcessInfo.processInfo.systemUptime + 60;
        assert(resolve() == first && uploads == count);
        tc->gif.due = 0;
        assert(resolve() == first && pixel != blue);
        tc->gif.due = 0;
        assert(resolve() == first && pixel == blue);
        assert(switchblade_thumbs_evict(tc, path.bytes, path.length) == 2);
        assert(!tc->gif.source && !tc->gif.pixels && !tc->gif.slot);
        for (size_t i = 0; i < 100; i++) {
            (void)switchblade_thumbs_resolve(tc, SWITCHBLADE_THUMB_GIF, path.bytes, path.length, 256, 256, 16, 1);
            switchblade_thumbs_evict(tc, path.bytes, path.length);
        }
        assert(resolve());
        (void)switchblade_thumbs_resolve(tc, SWITCHBLADE_THUMB_GIF, path.bytes, path.length, 256, 256, 16, 1);
        switchblade_thumbs_destroy(tc);
        assert([NSFileManager.defaultManager removeItemAtURL:url error:nil]);
        puts("GIF preview: frame delay, slot reuse, loop and eviction PASS");
    }
}
