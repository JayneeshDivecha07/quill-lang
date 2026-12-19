let a = 1;
let b;
print b;            // expect: nil
a = a + 1;
print a;            // expect: 2
a += 10; a *= 2; a -= 4; a /= 2;
print a;            // expect: 10
let x = "global";
{
  let x = "outer";
  {
    let x = "inner";
    print x;        // expect: inner
  }
  print x;          // expect: outer
}
print x;            // expect: global
print a = b = 3;    // expect: 3
