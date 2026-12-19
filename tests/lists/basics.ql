let xs = [1, 2, 3];
print xs;             // expect: [1, 2, 3]
print len(xs);        // expect: 3
print xs[0] + xs[-1]; // expect: 4
xs[1] = "two";
print xs;             // expect: [1, "two", 3]
push(xs, [4]);
print xs;             // expect: [1, "two", 3, [4]]
print pop(xs);        // expect: [4]
print [];             // expect: []
let ys = xs;
push(ys, 99);
print len(xs);        // expect: 4
print type(xs);       // expect: list
