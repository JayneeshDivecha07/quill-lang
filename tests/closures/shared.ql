// Two closures over the same variable share it, even after the function returns.
let get;
let set;
fn make() {
  let value = "first";
  get = fn () { return value; };
  set = fn (v) { value = v; };
}
make();
print get();      // expect: first
set("second");
print get();      // expect: second
