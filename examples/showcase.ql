// A tour of Quill's features.

// Functions are values; lambdas are written `fn (args) { ... }`.
fn map(xs, f) {
  let out = [];
  for i in 0..len(xs) { push(out, f(xs[i])); }
  return out;
}

fn filter(xs, keep) {
  let out = [];
  for i in 0..len(xs) { if (keep(xs[i])) push(out, xs[i]); }
  return out;
}

// Closures capture variables, not values.
fn makeAccount(balance) {
  fn deposit(amount) { balance += amount; return balance; }
  fn withdraw(amount) {
    if (amount > balance) return "insufficient funds";
    balance -= amount;
    return balance;
  }
  return [deposit, withdraw];
}

let account = makeAccount(100);
let deposit = account[0];
let withdraw = account[1];
print deposit(50);      // 150
print withdraw(500);    // insufficient funds
print withdraw(30);     // 120

// Sieve of Eratosthenes.
fn primesBelow(n) {
  let isPrime = [];
  for i in 0..n { push(isPrime, i >= 2); }
  for i in 2..n {
    if (isPrime[i]) {
      let j = i * i;
      while (j < n) { isPrime[j] = false; j += i; }
    }
  }
  return filter(rangeList(n), fn (i) { return isPrime[i]; });
}

fn rangeList(n) { let xs = []; for i in 0..n { push(xs, i); } return xs; }

print primesBelow(50);
print map(rangeList(6), fn (x) { return x * x; });
