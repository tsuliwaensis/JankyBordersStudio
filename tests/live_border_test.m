// Live integration test against a running borders instance.
//
// Opens its own windows, moves / resizes / focuses / minimizes / hides /
// closes them and changes the borders configuration at runtime. After every
// step it verifies (through the public window list) that the border windows
// owned by borders exactly cover the expected border frame of each test
// window, either as one full window or as the four strip windows
// (top, bottom, left, right), and that no stray border windows are left.
//
// usage: live_border_test <borders pid> <borders client binary> [strips]
// With `strips` the exact piece count (1 or 4) is verified as well.
// The running instance is expected to use width=8 and no background.
#import <AppKit/AppKit.h>
#include <bootstrap.h>
#include <mach/mach.h>

#define PADDING 8.0

static pid_t g_borders_pid;
static const char* g_client;
static bool g_expect_strips = false; // verify the strip layout is used
static int g_expect_pieces = 4;       // with g_expect_strips: 1 or 4
static int g_failures = 0;
static int g_checks = 0;

struct tracked {
  NSWindow* window;
  CGFloat width;      // expected border width of this window
  bool expect_border; // whether a border is expected at all
};

static struct tracked g_windows[8];
static int g_window_count = 0;

static void pump(double seconds) {
  // This standalone fixture has no NSApplication.run() loop. Dispatch AppKit
  // events so WindowServer observes the requested focus and window ordering.
  NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:seconds];
  while (deadline.timeIntervalSinceNow > 0) {
    NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:deadline
                                           inMode:NSDefaultRunLoopMode dequeue:YES];
    if (event) [NSApp sendEvent:event];
    [NSApp updateWindows];
  }
}

static void send_config(NSArray<NSString*>* args) {
  NSTask* task = [NSTask new];
  task.executableURL = [NSURL fileURLWithPath:@(g_client)];
  task.arguments = args;
  [task launchAndReturnError:nil];
  [task waitUntilExit];
  pump(0.8);
}

static CGRect cg_bounds(NSDictionary* info) {
  CGRect rect;
  CGRectMakeWithDictionaryRepresentation(
                      (__bridge CFDictionaryRef)info[(id)kCGWindowBounds],
                      &rect                                              );
  return rect;
}

static NSArray<NSDictionary*>* window_list(void) {
  return CFBridgingRelease(CGWindowListCopyWindowInfo(
                                           kCGWindowListOptionOnScreenOnly,
                                           kCGNullWindowID                 ));
}

// The window server places windows on whole points (origins are floored,
// sizes rounded up), so allow up to one point of difference.
#define EPS 1.0

static bool rect_eq(CGRect a, CGRect b) {
  return fabs(a.origin.x - b.origin.x) <= EPS
         && fabs(a.origin.y - b.origin.y) <= EPS
         && fabs(a.size.width - b.size.width) <= EPS
         && fabs(a.size.height - b.size.height) <= EPS;
}

static bool near(CGFloat a, CGFloat b) { return fabs(a - b) <= EPS; }

static void check_popover_dismissal(NSWindow* parent) {
  NSPopover* popover = [NSPopover new];
  NSViewController* controller = [NSViewController new];
  controller.view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 180, 90)];
  popover.contentViewController = controller;
  popover.behavior = NSPopoverBehaviorTransient;
  [popover showRelativeToRect:NSMakeRect(220, 230, 20, 20)
                       ofView:parent.contentView preferredEdge:NSMinYEdge];
  pump(0.4);

  CGRect bounds = CGRectNull;
  for (NSDictionary* info in window_list()) {
    if ([info[(id)kCGWindowNumber] integerValue] == controller.view.window.windowNumber) {
      bounds = cg_bounds(info);
      break;
    }
  }
  [popover performClose:nil];
  // A check after the animation settles misses the brief detached window.
  CGRect search = CGRectInset(bounds, -(8 + PADDING + EPS), -(8 + PADDING + EPS));
  bool ghost = false;
  NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:0.6];
  while (deadline.timeIntervalSinceNow > 0 && !ghost && !CGRectIsNull(bounds)) {
    for (NSDictionary* info in window_list()) {
      if ([info[(id)kCGWindowOwnerPID] intValue] == g_borders_pid
          && CGRectContainsRect(search, cg_bounds(info))) {
        ghost = true;
        break;
      }
    }
    pump(0.005);
  }
  g_checks++;
  bool passed = !CGRectIsNull(bounds) && !ghost;
  if (!passed) g_failures++;
  printf("%s popover dismissal%s\n", passed ? "ok  " : "FAIL",
         CGRectIsNull(bounds) ? " (popover missing)" : ghost ? " (ghost border)" : "");
}

// Finds the border of `expected` among the candidate windows (which may also
// contain strips of neighbouring borders when windows are close together).
// Returns the number of pieces the border consists of, 0 for no border and
// -1 for an invalid border layout. Matched windows are added to `matched`.
static int verify_border(CGRect target, CGRect expected, NSArray<NSDictionary*>* candidates, NSMutableArray<NSDictionary*>* matched, NSString** error) {
  if (candidates.count == 0) return 0;

  for (NSDictionary* info in candidates) {
    if (rect_eq(cg_bounds(info), expected)) {
      [matched addObject:info];
      return 1;
    }
  }

  NSDictionary *top = nil, *bottom = nil, *left = nil, *right = nil;
  for (NSDictionary* info in candidates) {
    CGRect r = cg_bounds(info);
    if (near(r.origin.x, expected.origin.x)
        && near(r.origin.y, expected.origin.y)
        && near(r.size.width, expected.size.width)) {
      top = info;
    }
  }

  if (top) {
    CGFloat t = cg_bounds(top).size.height;
    for (NSDictionary* info in candidates) {
      CGRect r = cg_bounds(info);
      if (near(r.origin.x, expected.origin.x)
          && near(CGRectGetMaxY(r), CGRectGetMaxY(expected))
          && near(r.size.width, expected.size.width)) {
        bottom = info;
      } else if (near(r.origin.x, expected.origin.x)
                 && near(r.origin.y, expected.origin.y + t)
                 && near(r.size.width, t)) {
        left = info;
      } else if (near(CGRectGetMaxX(r), CGRectGetMaxX(expected))
                 && near(r.origin.y, expected.origin.y + t)
                 && near(r.size.width, t)) {
        right = info;
      }
    }
  }

  if (top && bottom && left && right) {
    CGRect b = cg_bounds(bottom), l = cg_bounds(left), r = cg_bounds(right);
    CGFloat t = cg_bounds(top).size.height;
    // The strips have to be contiguous and the uncovered hole has to lie
    // inside the target window, otherwise part of the border is missing.
    CGRect hole = CGRectMake(CGRectGetMaxX(l),
                             expected.origin.y + t,
                             r.origin.x - CGRectGetMaxX(l),
                             b.origin.y - expected.origin.y - t);
    bool ok = near(CGRectGetMaxY(l), b.origin.y)
              && near(CGRectGetMaxY(r), b.origin.y)
              && CGRectContainsRect(CGRectInset(target, -EPS, -EPS), hole);
    if (ok) {
      [matched addObjectsFromArray:@[ top, bottom, left, right ]];
      return 4;
    }
  }

  // Candidates that are fully contained but are not this border can be
  // strips of a neighbouring border: only fail when something of this
  // border was found but it is not complete.
  bool partial = top || bottom || left || right;
  if (!partial) return 0;

  NSMutableString* list = [NSMutableString new];
  for (NSDictionary* info in candidates) {
    [list appendFormat:@" %@", NSStringFromRect(cg_bounds(info))];
  }
  *error = [NSString stringWithFormat:@"incomplete border for %@:%@",
            NSStringFromRect(expected), list];
  return -1;
}

static NSArray<NSNumber*>* visible_border_ids(struct tracked target) {
  NSArray* list = window_list();
  CGRect frame = CGRectNull;
  for (NSDictionary* info in list) {
    if ([info[(id)kCGWindowNumber] integerValue] == target.window.windowNumber) {
      frame = cg_bounds(info);
      break;
    }
  }
  if (CGRectIsNull(frame)) return @[];
  CGRect expected = CGRectInset(frame, -target.width - PADDING, -target.width - PADDING);
  NSMutableArray* candidates = [NSMutableArray new];
  for (NSDictionary* info in list) {
    if ([info[(id)kCGWindowOwnerPID] intValue] == g_borders_pid
        && CGRectContainsRect(CGRectInset(expected, -EPS, -EPS), cg_bounds(info))) {
      [candidates addObject:info];
    }
  }
  NSMutableArray* matched = [NSMutableArray new];
  NSString* error = nil;
  if (verify_border(frame, expected, candidates, matched, &error) <= 0) return @[];
  return [matched valueForKey:(id)kCGWindowNumber];
}

static void check_inactive_surfaces(struct tracked a, struct tracked b, NSString* renderer, int fade_ms) {
  send_config(@[renderer, @"active_only=off", @"inactive_color=0x00000000",
                @"ax_focus=off", [NSString stringWithFormat:@"fade_duration=%d", fade_ms]]);
  NSArray* old = visible_border_ids(a);
  [b.window makeKeyAndOrderFront:nil];
  pump(0.15);
  bool fading = !fade_ms || (visible_border_ids(a).count == old.count && visible_border_ids(b).count > 0);
  pump(fade_ms / 1000.0 + 0.25);

  // On-screen enumeration alone passes when the daemon merely orders out the old border.
  NSArray* all = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionAll, kCGNullWindowID));
  NSSet* allocated = [NSSet setWithArray:[all valueForKey:(id)kCGWindowNumber] ?: @[]];
  BOOL released = all && ![allocated intersectsSet:[NSSet setWithArray:old]];
  BOOL switched = visible_border_ids(b).count == old.count;
  [a.window makeKeyAndOrderFront:nil];
  pump(fade_ms / 1000.0 + 0.25);
  BOOL restored = visible_border_ids(a).count == old.count;
  BOOL passed = old.count && fading && released && switched && restored;
  g_checks++;
  if (!passed) g_failures++;
  printf("%s inactive surfaces %s, fade=%dms (initial=%lu, fading=%d, released=%d, switched=%d, restored=%d)\n",
         passed ? "ok  " : "FAIL", renderer.UTF8String, fade_ms, (unsigned long)old.count,
         fading, released, switched, restored);
}

static void check(NSString* step) {
  NSArray<NSDictionary*>* list = window_list();
  NSMutableArray<NSDictionary*>* border_windows = [NSMutableArray new];
  for (NSDictionary* info in list) {
    if ([info[(id)kCGWindowOwnerPID] intValue] == g_borders_pid) {
      [border_windows addObject:info];
    }
  }

  NSMutableSet<NSNumber*>* claimed = [NSMutableSet new];
  for (int i = 0; i < g_window_count; i++) {
    struct tracked* tracked = &g_windows[i];
    if (!tracked->window) continue;
    g_checks++;

    CGRect target = CGRectNull;
    bool visible = false;
    for (NSDictionary* info in list) {
      if ([info[(id)kCGWindowNumber] integerValue]
          == tracked->window.windowNumber) {
        target = cg_bounds(info);
        visible = true;
      }
    }

    CGFloat offset = tracked->width + PADDING;
    CGRect expected = CGRectInset(target, -offset, -offset);
    NSMutableArray<NSDictionary*>* candidates = [NSMutableArray new];
    if (visible) {
      for (NSDictionary* info in border_windows) {
        CGRect bounds = cg_bounds(info);
        if (CGRectContainsRect(CGRectInset(expected, -EPS, -EPS), bounds)) {
          [candidates addObject:info];
        }
      }
    }

    NSString* error = nil;
    NSMutableArray<NSDictionary*>* matched = [NSMutableArray new];
    int count = verify_border(target, expected, candidates, matched, &error);
    for (NSDictionary* info in matched) {
      [claimed addObject:info[(id)kCGWindowNumber]];
    }
    bool expect = visible && tracked->expect_border;
    bool failed = count < 0 || (expect && count == 0)
                  || (!expect && count != 0);
    if (!failed && expect && g_expect_strips && count != g_expect_pieces) {
      failed = true;
      error = [NSString stringWithFormat:@"%d pieces, expected %d",
               count, g_expect_pieces];
    }
    NSWindow* sheet = tracked->window.attachedSheet;
    if (!failed && sheet && count > 0) {
      // CGWindowList is front to back. Every visible piece of the parent's
      // border must come after the attached sheet.
      for (NSDictionary* info in list) {
        if ([info[(id)kCGWindowNumber] integerValue] == sheet.windowNumber) break;
        if ([matched containsObject:info]) {
          failed = true;
          error = @"parent border is in front of its sheet";
          break;
        }
      }
    }
    if (failed && getenv("VERBOSE")) {
      printf("     target %s expected %s\n",
             NSStringFromRect(target).UTF8String,
             NSStringFromRect(expected).UTF8String);
      for (NSDictionary* info in border_windows) {
        CGRect bounds = cg_bounds(info);
        if (CGRectIntersectsRect(CGRectInset(expected, -4, -4), bounds)) {
          printf("     border window %s\n", NSStringFromRect(bounds).UTF8String);
        }
      }
    }
    if (failed) {
      g_failures++;
      printf("FAIL %-40s window %d: %s\n",
             step.UTF8String,
             i,
             error ? error.UTF8String
                   : (expect ? "border missing" : "unexpected border"));
    } else {
      printf("ok   %-40s window %d: %s\n",
             step.UTF8String,
             i,
             count == 4 ? "4 strips" : count == 1 ? "1 window" : "no border");
    }
  }

  // Border windows that belong to none of our windows must belong to some
  // other on screen window, i.e. no leftovers of closed / hidden windows.
  for (NSDictionary* info in border_windows) {
    if ([claimed containsObject:info[(id)kCGWindowNumber]]) continue;
    CGRect bounds = cg_bounds(info);
    bool owned = false;
    for (NSDictionary* other in list) {
      if ([other[(id)kCGWindowOwnerPID] intValue] == g_borders_pid) continue;
      if ([other[(id)kCGWindowOwnerPID] intValue] == getpid()) continue;
      CGRect o = cg_bounds(other);
      if (CGRectIntersectsRect(CGRectInset(o, -80, -80), bounds)) {
        owned = true;
        break;
      }
    }
    if (!owned) {
      g_failures++;
      printf("FAIL %-40s stray border window %s\n",
             step.UTF8String,
             NSStringFromRect(bounds).UTF8String);
    }
  }
}

// Simulates the messages yabai sends to borders while it animates a window
// (event 1325: animation with proxy window begins, 1326: it ends).
static void send_yabai_event(uint32_t event, uint32_t proxy_wid, uint32_t real_wid) {
  mach_port_t bs_port, port;
  task_get_special_port(mach_task_self(), TASK_BOOTSTRAP_PORT, &bs_port);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  if (bootstrap_look_up(bs_port, "git.felix.jbevent", &port) != KERN_SUCCESS) {
    printf("FAIL yabai: borders event port not found\n");
    g_failures++;
    return;
  }
#pragma clang diagnostic pop

  static struct {
    uint32_t event;
    uint32_t count;
    uint32_t proxy_wid[512];
    uint32_t real_wid[512];
  } payload;
  payload.event = event;
  payload.count = 1;
  payload.proxy_wid[0] = proxy_wid;
  payload.real_wid[0] = real_wid;

  struct {
    mach_msg_header_t header;
    mach_msg_size_t msgh_descriptor_count;
    mach_msg_ool_descriptor_t descriptor;
  } msg = { 0 };
  msg.header.msgh_remote_port = port;
  msg.header.msgh_bits = MACH_MSGH_BITS_SET(MACH_MSG_TYPE_COPY_SEND, 0, 0,
                                            MACH_MSGH_BITS_COMPLEX       );
  msg.header.msgh_size = sizeof(msg);
  msg.msgh_descriptor_count = 1;
  msg.descriptor.address = &payload;
  msg.descriptor.size = sizeof(payload);
  msg.descriptor.copy = MACH_MSG_VIRTUAL_COPY;
  msg.descriptor.type = MACH_MSG_OOL_DESCRIPTOR;
  mach_msg(&msg.header, MACH_SEND_MSG, sizeof(msg), 0, MACH_PORT_NULL,
           MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);
}

// Verifies the border state of window `i` during (or after) a yabai proxy
// animation: during the animation the regular border windows have to be
// invisible (alpha 0) while a visible proxy border exists, afterwards the
// regular border has to be visible again and the proxy border gone.
static void check_proxy(NSString* step, int i, bool animating) {
  g_checks++;
  NSArray<NSDictionary*>* list = window_list();
  CGRect target = CGRectNull;
  for (NSDictionary* info in list) {
    if ([info[(id)kCGWindowNumber] integerValue]
        == g_windows[i].window.windowNumber) {
      target = cg_bounds(info);
    }
  }
  CGFloat offset = g_windows[i].width + PADDING;
  CGRect expected = CGRectInset(target, -offset, -offset);

  int hidden = 0, visible = 0;
  NSMutableString* seen = [NSMutableString new];
  for (NSDictionary* info in list) {
    if ([info[(id)kCGWindowOwnerPID] intValue] != g_borders_pid) continue;
    CGRect bounds = cg_bounds(info);
    if (!CGRectIntersectsRect(bounds, CGRectInset(target, 1, 1))) continue;
    if (!CGRectContainsRect(CGRectInset(expected, -EPS, -EPS), bounds)) continue;
    float alpha = [info[(id)kCGWindowAlpha] floatValue];
    if (alpha > 0.f) visible++;
    else hidden++;
    [seen appendFormat:@" %@@%.0f", NSStringFromRect(bounds), alpha];
  }

  bool ok;
  if (animating) {
    // regular border (1 or 4 windows) hidden + the visible proxy border
    ok = (hidden == 1 || hidden == 4) && visible == 1;
  } else {
    ok = hidden == 0 && (visible == 1 || visible == 4);
  }
  if (!ok) g_failures++;
  printf("%s %-40s window %d: %d hidden, %d visible border windows%s\n",
         ok ? "ok  " : "FAIL",
         step.UTF8String,
         i,
         hidden,
         visible,
         (!ok || getenv("VERBOSE")) ? seen.UTF8String : "");
}

static int add_window(NSRect frame) {
  NSWindow* window = [[NSWindow alloc]
                       initWithContentRect:frame
                       styleMask:NSWindowStyleMaskTitled
                                 | NSWindowStyleMaskClosable
                                 | NSWindowStyleMaskMiniaturizable
                                 | NSWindowStyleMaskResizable
                       backing:NSBackingStoreBuffered
                       defer:NO                          ];
  window.releasedWhenClosed = NO;
  window.title = [NSString stringWithFormat:@"borders test %d", g_window_count];
  [window makeKeyAndOrderFront:nil];
  g_windows[g_window_count] = (struct tracked){ window, 8.0, true };
  return g_window_count++;
}

static void set_width(CGFloat width) {
  for (int i = 0; i < g_window_count; i++) g_windows[i].width = width;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: %s <borders pid> <borders binary>\n", argv[0]);
    return 2;
  }
  g_borders_pid = atoi(argv[1]);
  g_client = argv[2];
  g_expect_strips = argc > 3 && strcmp(argv[3], "strips") == 0;

  @autoreleasepool {
    [NSApplication sharedApplication];
    [NSWindow setAllowsAutomaticWindowTabbing:NO];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp finishLaunching];
    [NSApp activateIgnoringOtherApps:YES];

    int a = add_window(NSMakeRect(120, 200, 600, 400));
    int b = add_window(NSMakeRect(900, 150, 500, 500));
    pump(1.5);
    check(@"create");
    check_popover_dismissal(g_windows[b].window);

    [g_windows[a].window setFrameOrigin:NSMakePoint(200, 260)];
    pump(0.5);
    check(@"move");

    [g_windows[b].window setFrame:NSMakeRect(880, 120, 640, 380) display:YES];
    pump(0.5);
    check(@"resize");

    for (int i = 0; i < 40; i++) {
      [g_windows[b].window setFrame:NSMakeRect(880 + i, 120 + i, 400 + 7*i, 300 + 5*i)
                            display:YES];
      pump(0.016);
    }
    pump(0.8);
    check(@"rapid resize");

    [g_windows[b].window setFrame:NSMakeRect(880, 120, 150, 110) display:YES];
    pump(0.6);
    check(@"resize small");

    [g_windows[b].window setFrame:NSMakeRect(880, 120, 520, 420) display:YES];
    pump(0.6);
    check(@"resize back");

    [g_windows[b].window makeKeyAndOrderFront:nil];
    pump(0.4);
    [g_windows[a].window makeKeyAndOrderFront:nil];
    pump(0.4);
    check(@"focus change");

    NSWindow* sheet = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 720, 440)
                                                  styleMask:NSWindowStyleMaskTitled
                                                    backing:NSBackingStoreBuffered
                                                      defer:NO];
    int sheet_index = g_window_count++;
    g_windows[sheet_index] = (struct tracked){ sheet, 8.0, true };
    [NSApp activateIgnoringOtherApps:YES];
    [g_windows[a].window makeKeyAndOrderFront:nil];
    pump(0.3);
    if (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != getpid()) {
      fprintf(stderr, "Sheet focus checks require the test app to be frontmost in an unlocked session.\n");
      return 2;
    }
    g_windows[b].expect_border = false;
    for (NSString* renderer in @[ @"renderer=cg", @"renderer=layer" ]) {
      check_inactive_surfaces(g_windows[a], g_windows[b], renderer, 0);
      check_inactive_surfaces(g_windows[a], g_windows[b], renderer, 600);
    }
    send_config(@[ @"renderer=cg", @"fade_duration=0" ]);
    for (NSString* mode in @[ @"active_only=off", @"active_only=on" ]) {
      send_config(@[mode, @"inactive_color=0x00000000", @"order=above", @"ax_focus=off"]);
      [g_windows[a].window beginSheet:sheet completionHandler:nil];
      g_windows[a].expect_border = false;
      pump(0.8);
      check([@"sheet focused, " stringByAppendingString:mode]);

      [g_windows[a].window endSheet:sheet];
      g_windows[a].expect_border = true;
      pump(0.8);
      check([@"sheet dismissed, " stringByAppendingString:mode]);
    }
    g_windows[b].expect_border = true;
    send_config(@[ @"active_only=off", @"inactive_color=0xff7aa2f7" ]);
    [g_windows[a].window beginSheet:sheet completionHandler:nil];
    pump(0.8);
    check(@"sheet above visible inactive border");
    [g_windows[a].window endSheet:sheet];
    pump(0.8);
    g_window_count--;
    send_config(@[ @"order=below" ]);

    [g_windows[a].window miniaturize:nil];
    pump(1.2);
    check(@"minimize");
    [g_windows[a].window deminiaturize:nil];
    pump(1.2);
    check(@"deminiaturize");

    [g_windows[b].window orderOut:nil];
    pump(0.6);
    check(@"order out");
    [g_windows[b].window makeKeyAndOrderFront:nil];
    pump(0.6);
    check(@"order in");

    // Simulated yabai window animation with a proxy window
    NSWindow* proxy = [[NSWindow alloc]
                        initWithContentRect:g_windows[a].window.frame
                        styleMask:NSWindowStyleMaskBorderless
                        backing:NSBackingStoreBuffered
                        defer:NO                                     ];
    proxy.releasedWhenClosed = NO;
    // yabai proxies do not get borders of their own
    proxy.collectionBehavior = NSWindowCollectionBehaviorIgnoresCycle;
    proxy.level = NSFloatingWindowLevel;
    proxy.backgroundColor = NSColor.clearColor;
    proxy.opaque = NO;
    [proxy orderFront:nil];
    pump(0.3);
    send_yabai_event(1325, (uint32_t)proxy.windowNumber,
                           (uint32_t)g_windows[a].window.windowNumber);
    pump(0.6);
    check_proxy(@"yabai animation begin", a, true);
    NSRect moved = NSOffsetRect(g_windows[a].window.frame, 40, -30);
    [proxy setFrame:moved display:YES];
    [g_windows[a].window setFrame:moved display:YES];
    pump(0.3);
    send_yabai_event(1326, (uint32_t)proxy.windowNumber,
                           (uint32_t)g_windows[a].window.windowNumber);
    pump(0.8);
    [proxy close];
    pump(0.5);
    check_proxy(@"yabai animation end", a, false);
    check(@"after yabai animation");

    NSArray* configs = @[
      @[ @"style=square" ], @[ @"style=uniform" ], @[ @"style=round" ],
      @[ @"order=above" ], @[ @"order=below" ],
      @[ @"hidpi=off" ], @[ @"hidpi=on" ],
      @[ @"active_color=glow(0xff00ff00)" ],
      @[ @"active_color=gradient(top_left=0xffff0000,bottom_right=0xff0000ff)" ],
      @[ @"inactive_color=gradient(top_right=0xffff0000,bottom_left=0xff0000ff)" ],
      @[ @"active_color=0xff76f78e", @"inactive_color=0xff7aa2f7" ],
      @[ @"background_color=0x40ffffff" ],
      @[ @"background_color=0x00000000" ],
    ];
    for (NSArray* config in configs) {
      g_expect_pieces = [config[0] isEqualToString:@"background_color=0x40ffffff"]
                        ? 1 : 4;
      send_config(config);
      check([config componentsJoinedByString:@" "]);
    }

    float widths[] = { 2.5, 13.3, 1.0, 30.0, 8.0 };
    for (int i = 0; i < sizeof(widths) / sizeof(*widths); i++) {
      set_width(widths[i]);
      // Fractional frame sizes keep a single window
      g_expect_pieces = (2.f * widths[i] == floorf(2.f * widths[i])) ? 4 : 1;
      send_config(@[ [NSString stringWithFormat:@"width=%g", widths[i]] ]);
      check([NSString stringWithFormat:@"width=%g", widths[i]]);
      [g_windows[b].window setFrame:NSMakeRect(860, 140, 500 + 3*i, 400 + 3*i)
                            display:YES];
      pump(0.5);
      check([NSString stringWithFormat:@"width=%g + resize", widths[i]]);
    }

    NSString* name = NSProcessInfo.processInfo.processName;
    for (int i = 0; i < g_window_count; i++) g_windows[i].expect_border = false;
    send_config(@[ [NSString stringWithFormat:@"blacklist=%@", name] ]);
    pump(0.5);
    check(@"blacklist");
    for (int i = 0; i < g_window_count; i++) {
      g_windows[i].expect_border = true;
      g_windows[i].width = 8.0;
    }
    send_config(@[ @"blacklist=" ]);
    pump(0.5);
    check(@"blacklist cleared");

    // Per window override
    g_expect_pieces = 4;
    g_windows[b].width = 20.0;
    send_config(@[ [NSString stringWithFormat:@"apply-to=%ld",
                    (long)g_windows[b].window.windowNumber],
                   @"width=20" ]);
    check(@"apply-to width=20");

    g_windows[a].width = 10.0;
    send_config(@[ @"width=10" ]);
    check(@"pinned width survives global change");

    g_windows[b].width = 10.0;
    send_config(@[ [NSString stringWithFormat:@"reset-override=%ld",
                    (long)g_windows[b].window.windowNumber] ]);
    check(@"reset pin uses current global width");

    set_width(8.0);
    send_config(@[ @"width=8" ]);
    int c = add_window(NSMakeRect(300, 700, 300, 200));
    pump(1.0);
    check(@"create third");
    [g_windows[a].window close];
    g_windows[a].window = nil;
    [g_windows[c].window close];
    g_windows[c].window = nil;
    pump(1.0);
    check(@"close");

    [g_windows[b].window close];
    g_windows[b].window = nil;
    pump(1.0);
    check(@"close all");
  }

  printf("%d/%d checks passed\n", g_checks - g_failures, g_checks);
  return g_failures ? 1 : 0;
}
