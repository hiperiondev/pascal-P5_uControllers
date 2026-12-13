(* Host functions of the modules 'demo' and 'ffi_print' (ffi_pascal/ext_demo.c).
   Put the include directive after the var part of the program, where routine declarations start.

   A character buffer is an unpacked array of char, passed by the address of its first element: say(s[1], 5).
   A packed array cannot be passed that way; fill an unpacked array from a packed string with unpack. *)
{$x+}

function twice(x: integer): integer; external 'demo';
function hyp(a, b: real): real; external 'demo';
procedure scale(var x: real; k: real); external 'demo';
procedure swap(var a, b: integer); external 'demo';
procedure say(var first: char; n: integer); external 'demo';
procedure upcase(var first: char; n: integer); external 'demo';
procedure fail; external 'demo';
procedure leak(x: integer); external 'demo';

{ The foreign function ffi_print of the VM, unchanged: it prints an integer and a new line. }
procedure print(n: integer); external 'ffi_print';
