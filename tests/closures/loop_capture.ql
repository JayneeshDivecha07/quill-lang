// Each iteration of a for loop has its own variable.
let fns = [];
for i in 0..3 { push(fns, fn () { return i; }); }
print fns[0]();   // expect: 0
print fns[1]();   // expect: 1
print fns[2]();   // expect: 2
// Captured variables are closed over correctly when `continue` leaves the body.
let kept = [];
for i in 0..4 {
  let j = i * 10;
  if (i == 1) continue;
  push(kept, fn () { return j; });
}
print kept[0]() + kept[1]() + kept[2]();  // expect: 50
