// Several errors are reported in one run.
let = 1;    // error: [line 2] Error at '=': Expect variable name.
print 1 +;  // error: [line 3] Error at ';': Expect expression.
1 = 2;      // error: [line 4] Error at '=': Invalid assignment target.
