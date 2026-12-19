let i = 0;
let total = 0;
while (i < 5) { total += i; i += 1; }
print total;   // expect: 10
// break and continue
let n = 0;
let odd = 0;
while (true) {
  n += 1;
  if (n > 10) break;
  if (n % 2 == 0) continue;
  odd += 1;
}
print odd;     // expect: 5
