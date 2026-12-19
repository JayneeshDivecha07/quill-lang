fn sign(n) {
  if (n < 0) return "negative";
  else if (n == 0) return "zero";
  else return "positive";
}
print sign(-5);  // expect: negative
print sign(0);   // expect: zero
print sign(7);   // expect: positive
if (0) print "0 is truthy";  // expect: 0 is truthy
if (nil) print "no"; else print "nil is falsey";  // expect: nil is falsey
