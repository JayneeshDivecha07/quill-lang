let greeting = "Hello" + ", " + "world";
print greeting;               // expect: Hello, world
print len(greeting);          // expect: 12
print greeting[0];            // expect: H
print greeting[-1];           // expect: d
print "tab\tand \"quotes\"";  // expect: tab	and "quotes"
print "a" + str(1) + str(true); // expect: a1true
// Strings are interned, so ones built at runtime compare equal by identity.
print "ab" == "a" + "b";      // expect: true
