// Insertion sort, to exercise indexing and loops together.
fn sort(xs) {
  for i in 1..len(xs) {
    let j = i;
    while (j > 0 and xs[j - 1] > xs[j]) {
      let t = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = t;
      j -= 1;
    }
  }
  return xs;
}
print sort([5, 2, 9, 1, 5, 6]);  // expect: [1, 2, 5, 5, 6, 9]
fn map(xs, f) { let out = []; for i in 0..len(xs) { push(out, f(xs[i])); } return out; }
print map([1, 2, 3], fn (x) { return x * x; });  // expect: [1, 4, 9]
print sqrt(16) + floor(2.7);  // expect: 6
