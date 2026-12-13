program external(output);
{ External routines: host functions declared in include/demo.inc, called as ordinary routines. }
var
  a, b, i, total: integer;
  r: real;
  text: array [1..11] of char;
  packedtext: packed array [1..11] of char;

{$include 'demo.inc'}

function sumtwice(n: integer): integer;
begin
  if n = 0 then sumtwice := 0 else sumtwice := twice(n) + sumtwice(n - 1)
end;

procedure show(n: integer);
begin
  write('show ');
  print(n)
end;

begin
  { a function in an expression, a procedure of the VM (ffi_print), and the order of the output }
  write('before ');
  print(twice(21));
  writeln('after');

  { VAR parameters: the host function writes the variables }
  a := 3;
  b := 4;
  swap(a, b);
  writeln('a=', a: 1, ' b=', b: 1);

  { reals travel as 64-bit values, by value and by address }
  r := hyp(3.0, 4.0);
  writeln('hyp=', r: 6: 2);
  scale(r, 2);
  writeln('scaled=', r: 6: 2);
  scale(r, 0.5);
  writeln('back=', r: 6: 2);

  { characters: one cell per character, passed by the address of the first element }
  packedtext := 'hello world';
  unpack(packedtext, text, 1);
  upcase(text[7], 5);
  say(text[1], 11);

  { calls inside loops, nested calls and recursion }
  total := 0;
  for i := 1 to 5 do
    total := total + twice(twice(i));
  writeln('total=', total: 1);
  writeln('sumtwice=', sumtwice(10): 1);
  show(twice(sumtwice(3)));

  { an argument that is an integer is converted to the real parameter }
  writeln('hyp(6,8)=', hyp(6, 8): 5: 1)
end.
