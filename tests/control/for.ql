let sum = 0;
for i in 0..5 { sum += i; }
print sum;     // expect: 10
for i in 3..3 { print "never"; }
// Nested loops with break only leaving the inner one.
let pairs = 0;
for a in 0..4 {
  for b in 0..4 {
    if (b > a) break;
    pairs += 1;
  }
}
print pairs;   // expect: 10
// continue jumps to the increment.
let evens = [];
for i in 0..7 { if (i % 2 == 1) continue; push(evens, i); }
print evens;   // expect: [0, 2, 4, 6]
// The range end is evaluated once.
let limit = 3;
let count = 0;
for i in 0..limit { limit = 100; count += 1; }
print count;   // expect: 3
