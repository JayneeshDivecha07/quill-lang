// Closures and their captured variables must survive collections triggered
// while they are being created.
fn adder(n) { return fn (x) { return x + n; }; }
let adders = [];
for i in 0..2000 { push(adders, adder(i)); let junk = str(i) + str(i); }
let total = 0;
for i in 0..2000 { total += adders[i](1); }
print total;  // expect: 2001000
