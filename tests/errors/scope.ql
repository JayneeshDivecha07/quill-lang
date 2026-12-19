{
  let a = 1;
  let a = 2;  // error: [line 3] Error: Already a variable named 'a' in this scope.
}
return 1;     // error: [line 5] Error: Can't return from top-level code.
break;        // error: [line 6] Error: Can't use 'break' outside a loop.
{ let b = b; } // error: [line 7] Error: Can't read local variable 'b' in its own initializer.
