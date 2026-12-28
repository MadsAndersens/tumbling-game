// Only for packaging/check.sh on GitHub's Macs, never in a download. GLFW asks macOS for
// accelerated OpenGL, which those machines lack. Loaded with DYLD_INSERT_LIBRARIES, this drops
// that one wish, so the finished game can be checked with Apple's software renderer.
#define GL_SILENCE_DEPRECATION
#import <AppKit/AppKit.h>
#import <objc/runtime.h>

typedef id (*Init)(id, SEL, const NSOpenGLPixelFormatAttribute*);
static Init original;

static id initAny(id self, SEL cmd, const NSOpenGLPixelFormatAttribute* attribs) {
    if (attribs && attribs[0] == NSOpenGLPFAAccelerated) ++attribs;   // GLFW puts it first
    return original(self, cmd, attribs);
}

__attribute__((constructor)) static void install(void) {
    Method m = class_getInstanceMethod([NSOpenGLPixelFormat class], @selector(initWithAttributes:));
    original = (Init)method_setImplementation(m, (IMP)initAny);
}
