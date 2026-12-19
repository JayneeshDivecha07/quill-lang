fn fib(n) { if (n < 2) return n; return fib(n - 1) + fib(n - 2); }
print fib(20);          // expect: 6765
fn outer() {
  // A local function can call itself.
  fn fact(n) { if (n <= 1) return 1; return n * fact(n - 1); }
  return fact(10);
}
print outer();          // expect: 3628800
// Mutual recursion between globals.
fn isEven(n) { if (n == 0) return true; return isOdd(n - 1); }
fn isOdd(n) { if (n == 0) return false; return isEven(n - 1); }
print isEven(10);       // expect: true
