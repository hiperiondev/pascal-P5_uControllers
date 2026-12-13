program external_modules(output);
{ Generated include files: the module strs (native string adapter) and vmreal (a raw VM function with real
  arguments registered with a signature). }
var
  s, t, pat: array [1..16] of char;
  p: packed array [1..16] of char;
  n: integer;
  r: real;

{$include 'strs.inc'}
{$include 'vmreal.inc'}

begin
  p := 'Hello World     ';
  unpack(p, s, 1);
  writeln('trimlen=', trimlen(s[1], 16): 1);
  p := 'World           ';
  unpack(p, pat, 1);
  writeln('pos=', pos(pat[1], 5, s[1], 16): 1);
  writeln('pos missing=', pos(pat[1], 5, s[1], 5): 1);
  assign(t[1], 16, s[1], 5);
  writeln('trimlen copy=', trimlen(t[1], 16): 1);
  writeln('compare=', compare(s[1], 5, t[1], 5): 1, compare(s[1], 4, t[1], 5): 2, compare(t[1], 5, s[1], 4): 2);
  upper(s[1], 16);
  lower(t[1], 16);
  writeln(s[1], s[2], s[3], s[4], s[5], ' ', t[1], t[2], t[3], t[4], t[5]);
  fill(t[1], 3, '*');
  writeln(t[1], t[2], t[3], t[4]);
  { a raw VM function: reals are converted to 32-bit values and back }
  r := fmul(1.5, 4);
  writeln('fmul=', r: 6: 2);
  r := fmul(r, 0.5);
  writeln('fmul=', r: 6: 2)
end.
