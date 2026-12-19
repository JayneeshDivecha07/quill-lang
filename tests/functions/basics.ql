fn add(a, b) { return a + b; }
print add(2, 3);        // expect: 5
fn nothing() {}
print nothing();        // expect: nil
print add;              // expect: <fn add>
let square = fn (x) { return x * x; };
print square(9);        // expect: 81
fn apply(f, x) { return f(x); }
print apply(fn (x) { return x + 1; }, 41);  // expect: 42
print clock;            // expect: <native clock>
