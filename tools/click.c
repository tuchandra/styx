// Click at screen point (x, y) in macOS points, for driving the game UI in tests. Needs Accessibility permission
// for the terminal app. Usage: click <x> <y>   (build: clang -framework ApplicationServices -o click click.c)
#include <ApplicationServices/ApplicationServices.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    CGPoint p = CGPointMake(atof(argv[1]), atof(argv[2]));
    CGEventRef move = CGEventCreateMouseEvent(NULL, kCGEventMouseMoved, p, kCGMouseButtonLeft);
    CGEventPost(kCGHIDEventTap, move);
    usleep(150000);
    CGEventRef down = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDown, p, kCGMouseButtonLeft);
    CGEventRef up = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseUp, p, kCGMouseButtonLeft);
    CGEventPost(kCGHIDEventTap, down);
    usleep(80000);
    CGEventPost(kCGHIDEventTap, up);
    CFRelease(move); CFRelease(down); CFRelease(up);
    return 0;
}
