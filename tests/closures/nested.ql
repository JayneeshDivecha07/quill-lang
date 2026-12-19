// A variable captured through several levels of nesting.
fn outer() {
  let x = "outer x";
  fn middle() {
    fn inner() { return x; }
    return inner;
  }
  return middle();
}
print outer()();  // expect: outer x
