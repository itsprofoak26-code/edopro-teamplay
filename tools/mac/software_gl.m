// For the test on GitHub only: its Macs have no graphics chip, and the game asks macOS for a real one.
// Loaded into the unchanged app, this lets macOS draw in software instead.
#import <AppKit/AppKit.h>
#import <objc/runtime.h>

@implementation NSOpenGLPixelFormat (SoftwareForTests)
- (instancetype)test_initWithAttributes:(const NSOpenGLPixelFormatAttribute*)from {
	NSOpenGLPixelFormatAttribute to[64];
	int n = 0;
	for(; *from && n < 60; ++from) {
		if(*from == 72 || *from == 73) // no recovery, accelerated
			continue;
		to[n++] = *from;
		switch(*from) { // these are followed by a value
		case 7: case 8: case 11: case 12: case 13: case 14: case 55: case 56: case 70: case 84: case 99:
			to[n++] = *++from;
		}
	}
	to[n] = 0;
	id made = [self test_initWithAttributes:to];
	fprintf(stderr, "software drawing: %s\n", made ? "yes" : "refused");
	return made;
}
+ (void)load {
	method_exchangeImplementations(class_getInstanceMethod(self, @selector(initWithAttributes:)),
	                               class_getInstanceMethod(self, @selector(test_initWithAttributes:)));
}
@end
