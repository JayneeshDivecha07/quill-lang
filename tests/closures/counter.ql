fn makeCounter() {
  let count = 0;
  return fn () { count += 1; return count; };
}
let a = makeCounter();
let b = makeCounter();
a(); a();
print a();   // expect: 3
print b();   // expect: 1
