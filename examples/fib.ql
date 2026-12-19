// Benchmark: naive recursive Fibonacci, dominated by function calls.
fn fib(n) {
  if (n < 2) return n;
  return fib(n - 1) + fib(n - 2);
}
let start = clock();
print fib(30);
print "fib(30) took " + str(clock() - start) + " s";
