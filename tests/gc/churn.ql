// Allocates far more than the 1 MB first GC threshold; only a small part is
// live at any time. Checks the live data survives every collection.
let keep = [];
for i in 0..200000 {
  let garbage = [str(i), str(i) + "!", [i]];
  if (i % 20000 == 0) push(keep, garbage[1]);
}
print keep;  // expect: ["0!", "20000!", "40000!", "60000!", "80000!", "100000!", "120000!", "140000!", "160000!", "180000!"]
