// SPDX-License-Identifier: MIT
// move.js [SECS]: moves a window of its own back and forth, one move a frame at most (60 Hz), and says how many
// moves WindowServer let through: the "scripted window move" rate in docs/METRICS.md. Run as the logged-in user:
// osascript -l JavaScript move.js 10
ObjC.import('AppKit');
function run(argv) {
  var secs = Number(argv[0] || 10);
  $.NSApplication.sharedApplication.setActivationPolicy($.NSApplicationActivationPolicyAccessory);
  var w = $.NSWindow.alloc.initWithContentRectStyleMaskBackingDefer($.NSMakeRect(300, 300, 700, 450), 15, 2, false);
  w.title = 'move test'; w.makeKeyAndOrderFront(null); $.NSApp.activateIgnoringOtherApps(true);
  $.NSRunLoop.currentRunLoop.runUntilDate($.NSDate.dateWithTimeIntervalSinceNow(2));
  var t0 = $.NSDate.date, n = 0;
  while (-t0.timeIntervalSinceNow < secs) {
    n++;
    var x = 300 + 300 * Math.sin(n / 20);
    w.setFrameOrigin($.NSMakePoint(x, 300));
    $.NSRunLoop.currentRunLoop.runUntilDate($.NSDate.dateWithTimeIntervalSinceNow(1 / 60));
  }
  w.close;
  return 'moves ' + n + ' in ' + (-t0.timeIntervalSinceNow).toFixed(1) + ' s';
}
