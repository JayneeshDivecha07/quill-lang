print true and false;   // expect: false
print nil or "default"; // expect: default
print 1 and 2;          // expect: 2
print false or nil;     // expect: nil
// Short-circuiting: the right side is never evaluated.
fn boom() { print "evaluated"; return true; }
print false and boom(); // expect: false
print true or boom();   // expect: true
